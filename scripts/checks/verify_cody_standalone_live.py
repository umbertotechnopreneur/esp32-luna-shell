"""Drive interruption and reconnection journeys against the native Cody Standalone simulator."""
from ctypes import c_bool, c_int, c_int16, c_size_t, c_uint32, POINTER
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys
import time
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[2]
WINDOWS = ROOT / "cody-device" / "simulator" / "windows"
OUTPUT = ROOT / "artifacts" / "simulator" / "standalone-live"
IDLE, CONNECTING, LIVE = 0, 11, 12
FIELDS = ("phase", "speaking", "resuming", "error", "opened", "ready",
          "interruptions", "canceled", "late_rejected", "workers", "correction_1", "correction_2")


def seed_home_settings(path, overrides):
    # Start behavioral fixtures after the Standalone tour. First-run checks own their own NVS.
    namespace = b"LUNASHELL_user"
    settings = {b"pet_firstboot": False, b"pet_birth": False, b"pet_firstmusic": False,
                b"pet_tour_v1": 5}  # OnboardingTourStep::Completed
    settings.update(overrides or {})
    data = bytearray(b"CODYNVS\x01" + struct.pack("<I", len(settings)))
    for key, value in sorted(settings.items()):
        value_type, encoded = (1, struct.pack("<B", value)) if type(value) is bool else (4, struct.pack("<I", value))
        data.extend(struct.pack("<IIII", len(namespace), len(key), value_type, len(encoded)))
        data.extend(namespace + key + encoded)
    checksum = 14695981039346656037
    for byte in data:
        checksum = ((checksum ^ byte) * 1099511628211) & ((1 << 64) - 1)
    data.extend(struct.pack("<Q", checksum))
    path.write_bytes(data)


class Scenario:
    # directory: Isolated synthetic settings and captured frames for the worker.
    # settings: Optional overrides for the persisted native simulator settings.
    # Raises if the native simulator fails to initialize a linked, online home.
    def __init__(self, directory, *, settings=None):
        os.environ["CODY_SIMULATOR_PROFILE"] = "standalone"
        sys.path.insert(0, str(WINDOWS))
        from cody_native_device import NativeDevice
        self.directory = directory
        settings_path = directory / "session.nvs"
        seed_home_settings(settings_path, settings)
        self.device = NativeDevice({"reason": "SIMULATED-STANDALONE-LIVE"},
                                   settings_path, 80, True, 1,
                                   audio_mode="test-probe")
        self.api = self.device.api
        self.invoke("seed")
        existing_login = self.api.cody_host_simulate_existing_login
        existing_login.argtypes, existing_login.restype = [], None
        existing_login()
        self.device.apply_snapshot({
            "network": {"connected": True, "ssid": "Simulated Live", "rssi": -48},
            "battery": {"level_percent": 79},
            "clock": {"epoch_seconds": 1788610000, "utc_offset_minutes": 0},
        })
        self.device.start()
        self.device.boot_completed()
        self.invoke("enable")
        self.verify_codex()
        time.sleep(2.1)

    def invoke(self, suffix, arguments=(), values=(), returns=c_int):
        function = getattr(self.api, "cody_host_standalone_live_" + suffix)
        function.argtypes, function.restype = list(arguments), returns
        result = function(*values)
        if returns is not None and result:
            raise RuntimeError(f"Standalone Live simulator {suffix}: {result:#x}")

    # No arguments. Confirms the Codex service on the fixture's current Wi-Fi route.
    # Raises if the synthetic authenticated read cannot succeed.
    def verify_codex(self):
        function = self.api.cody_host_simulate_codex_connection
        function.argtypes, function.restype = [c_bool], c_int
        error = function(True)
        if error:
            raise RuntimeError(f"Could not verify simulated Codex connection: {error:#x}")

    def state(self):
        data = (c_uint32 * len(FIELDS))()
        self.invoke("state", (POINTER(c_uint32), c_size_t), (data, len(data)))
        return dict(zip(FIELDS, data, strict=True))

    def wait(self, description, matches, timeout=12):
        until = time.monotonic() + timeout
        while time.monotonic() < until:
            state = self.state()
            if matches(state):
                return state
            time.sleep(.015)
        raise AssertionError(f"{description}: {self.state()}")

    def capture(self, label, expected_phase, *, speaking=False):
        time.sleep(.16)
        state = self.state()
        if state["phase"] != expected_phase or state["error"] or (speaking and not state["speaking"]):
            raise AssertionError(f"Unexpected phase for {label}: {state}")
        from cody_native_display import completed_rgb565_frame
        from cody_native_rgb565 import LOGICAL_FRAME_SIZE, native_rgb565_to_rgb
        pixels, _ = completed_rgb565_frame(self.api)
        width, height = LOGICAL_FRAME_SIZE
        ppm = f"P6\n{width} {height}\n255\n".encode("ascii") + native_rgb565_to_rgb(pixels)
        # Export after the scenario. Starting an image encoder here can outlast a reply.
        (self.directory / f"{label}.ppm").write_bytes(ppm)


    def tap(self, x, y):
        self.device.touch(True, x, y)
        time.sleep(.08)
        self.device.touch(False, x, y)

    def release_socket(self, index):
        self.invoke("ready", (c_uint32,), (index,), None)
        self.wait(f"speaker on connection {index}",
                  lambda s: s["ready"] == index and s["phase"] == LIVE and s["speaking"])

    def start(self):
        self.reveal_voice_actions()
        self.tap(143, 385)
        self.wait("first connection held", lambda s: s["opened"] == 1 and s["phase"] == CONNECTING)
        self.release_socket(1)
        self.capture("01-speaking", LIVE, speaking=True)

    # No arguments. Reveal the connected Mascot Home actions before an explicit action tap.
    def reveal_voice_actions(self):
        self.tap(233, 230)
        time.sleep(.25)

    def cut(self, index, *, touch=False):
        self.wait(f"speaker still active before cut {index}", lambda s: s["speaking"], timeout=2)
        if touch:
            self.tap(302, 394)
        else:
            # Quiet AFE blocks rearm the detector before the simulated correction.
            for sample, speech, blocks in ((0, False, 7), (index * 1111, True, 4)):
                for _ in range(blocks):
                    self.invoke("feed", (c_int16, c_bool, c_uint32), (sample, speech, 320))
                    time.sleep(.02)
        self.wait(f"cut {index}, old block rejected",
                  lambda s: s["opened"] == index + 1 and s["phase"] == CONNECTING
                  and s["resuming"] and not s["speaking"] and s["late_rejected"] == index)
        self.capture(f"0{index * 2}-reconnecting", CONNECTING)

    def assert_correction(self, index):
        state = self.wait(f"correction {index} reached replacement",
                          lambda s: s[f"correction_{index}"] >= 960)
        if state["interruptions"] != index or state["late_rejected"] != index:
            raise AssertionError(f"Duplicate or stale interruption: {state}")
        return state

    def end(self, expected_opened, rejected, *, reconnect_during_press=False):
        x, y = 171, 390
        if reconnect_during_press:
            self.device.touch(True, x, y)
            time.sleep(.12)
            self.invoke("ready", (c_uint32,), (expected_opened,), None)
            self.wait("replacement ready while End is held",
                      lambda s: s["ready"] == expected_opened and s["phase"] == LIVE)
            self.capture("03-ready-with-end-held", LIVE)
            self.device.touch(False, x, y)
        else:
            self.tap(x, y)
        self.wait("return to Home and worker retired",
                  lambda s: s["phase"] == IDLE and s["workers"] == 0 and s["late_rejected"] == rejected,
                  timeout=4)
        self.invoke("ready", (c_uint32,), (expected_opened,), None)
        time.sleep(.6)
        state = self.state()
        if state["opened"] != expected_opened or state["speaking"] or state["phase"] != IDLE:
            raise AssertionError(f"Ended call reopened: {state}")
        self.capture("06-home", IDLE)


def run_worker(directory, case):
    directory.mkdir(parents=True, exist_ok=True)
    test = Scenario(directory)
    test.start()
    test.cut(1, touch=case != "twice")
    if case == "twice":
        test.release_socket(2)
        test.assert_correction(1)
        test.capture("03-speaking", LIVE, speaking=True)
        test.cut(2)
        test.release_socket(3)
        test.assert_correction(2)
        test.capture("05-speaking", LIVE, speaking=True)
        test.end(3, 3)
    elif case in ("end", "end-at-ready"):
        ready_before_release = case == "end-at-ready"
        test.end(2, 2, reconnect_during_press=ready_before_release)
        state = test.state()
        expected_ready = 2 if ready_before_release else 1
        if state["ready"] != expected_ready or state["canceled"] != 1 or state["correction_1"]:
            raise AssertionError(f"Unexpected replacement activity after End: {state}")
    else:
        raise ValueError(f"Unknown Standalone Live scenario: {case}")
    print(f"{case}: synthetic Live scenario passed.")


def render_storyboard(directory):
    tiles = [
        ("1. Cody parla", ("twice", "01-speaking")),
        ("2. Prima interruzione", ("twice", "02-reconnecting")),
        ("3. Nuova risposta", ("twice", "03-speaking")),
        ("4. Seconda interruzione", ("twice", "04-reconnecting")),
        ("5. Risposta alla correzione", ("twice", "05-speaking")),
        ("1. Cody parla", ("end", "01-speaking")),
        ("2. Riconnessione in corso", ("end", "02-reconnecting")),
        ("3. End riporta a Muse", ("end", "06-home")),
    ]
    fonts = Path(os.environ.get("WINDIR", "C:/Windows")) / "Fonts"
    headline = fonts / "segoeuib.ttf"
    caption = fonts / "segoeui.ttf"
    command = ["magick", "-size", "1355x705", "xc:#edeae3", "-fill", "#17241f",
               "-font", headline.as_posix(), "-pointsize", "24",
               "-annotate", "+24+36", "Due interruzioni di fila",
               "-annotate", "+24+378", "End durante la riconnessione"]
    for index, (text, (case, frame)) in enumerate(tiles):
        column = index if index < 5 else index - 5
        y = 53 if index < 5 else 397
        x = 22 + column * 265
        command += ["(", str(directory / case / f"{frame}.ppm"), "-resize", "240x240", ")",
                    "-geometry", f"+{x}+{y}", "-composite",
                    "-font", caption.as_posix(), "-pointsize", "16",
                    "-annotate", f"+{x}+{y + 265}", text]
    subprocess.run([*command, str(directory / "cody-live-simulator.png")], check=True, timeout=30)


def main():
    if sys.argv[1:2] == ["--worker"]:
        directory = Path(sys.argv[2]).resolve()
        if not directory.is_relative_to(OUTPUT):
            raise ValueError("Standalone Live scenario output must stay in the simulator artifacts")
        run_worker(directory, sys.argv[3])
        return
    if not shutil.which("magick"):
        raise RuntimeError("ImageMagick must already be available to capture the simulator screenshots")
    directory = OUTPUT / uuid4().hex
    directory.mkdir(parents=True)
    failures = []
    for case in ("twice", "end", "end-at-ready"):
        output = directory / case
        output.mkdir()
        log = output / "native.log"
        with log.open("wb") as diagnostics:
            result = subprocess.run([sys.executable, "-B", __file__, "--worker", str(output), case],
                                    cwd=ROOT, stdout=diagnostics, stderr=subprocess.STDOUT, timeout=90)
        if result.returncode != 0:
            failures.append(f"{case} failed in {output}\n{log.read_text(encoding='utf-8', errors='replace')[-4400:]}")
    if failures:
        raise RuntimeError("\n".join(failures))
    render_storyboard(directory)
    print(f"Standalone Live scenarios passed: {directory}")


if __name__ == "__main__":
    main()
