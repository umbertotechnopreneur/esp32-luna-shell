"""Record the native display while a simulated, already-paired PC publishes READY.

Run with scripts/device.ps1 generate -Generator cody-pc-connection-replay.
Each PNG is an unmodified retired 466 x 466 frame from the same display worker.
"""

import ctypes
import hashlib
import json
from pathlib import Path
import sys
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))

from cody_native_device import NativeDevice
from cody_native_snapshot import ERRORS, checked
from cody_studio_runner import StudioRunner, verify_current_build
from cody_studio_scenario import default_scenario

STEP_MS = 80
READY_AFTER_MS = 960
FIRST_CONNECTED_MS = READY_AFTER_MS + STEP_MS
LAST_GREETING_MS = FIRST_CONNECTED_MS + 1440
WAITING = "cody.codex.discovering"
CONNECTED = "cody.codex.connected"
# Display coordinates inside the native PC portrait, clear of the title and captions.
PORTRAIT_BOX = (148, 135, 318, 298)


# No parameters. Capture one new isolated run under simulator artifacts.
# Raises the original preparation, transport, validation or filesystem error.
def main():
    directory = ROOT / "artifacts/simulator/pc-connection-replay" / uuid4().hex
    directory.mkdir(parents=True, exist_ok=False)
    device = NativeDevice({"reason": "SIMULATED-STUDIO-PC-CONNECTION"}, directory / "session.nvs",
                          80, True, 1, deterministic_clock=True, audio_mode="silent")
    device.start()
    runner = StudioRunner(device)
    origin = default_scenario("S26")
    revision = runner.prepare(origin)
    confirm = device.api.cody_host_studio_confirm_pc
    confirm.argtypes, confirm.restype = [ctypes.c_uint32], ctypes.c_int
    frames = []
    # The firmware's explicit Wi-Fi and retained peer observations already exist.
    # The independent PC observation is published only after the last waiting frame.
    for moment in range(0, LAST_GREETING_MS + 2 * STEP_MS, STEP_MS):
        image, identity, receipt = device.replay_studio_worker(revision, moment)
        target = identity["target"]
        if moment <= READY_AFTER_MS and target != WAITING:
            raise RuntimeError(f"Wi-Fi alone left the waiting screen at {moment} ms: {target}")
        if FIRST_CONNECTED_MS <= moment <= LAST_GREETING_MS and target != CONNECTED:
            raise RuntimeError(f"PC greeting did not own the display at {moment} ms: {target}")
        if (moment > LAST_GREETING_MS and target not in
                {"cody.home.muse", "cody.activity.events", "cody.runtime.dashboard", "cody.runtime.counter", "cody.guide.thanks"}):
            raise RuntimeError(f"Normal navigation did not resume after the PC greeting: {target}")
        if (receipt["tick_count"] != len(frames) + 1 or receipt["frame_at_ms"] != moment or
                image.size != (466, 466) or image.mode != "RGB" or
                (frames and identity["frame_revision"] <= frames[-1]["receipt"]["frame_revision"])):
            raise RuntimeError(f"Incomplete native frame retirement at {moment} ms")
        name = f"frame-{moment:04d}.png"
        image.save(directory / name)
        frames.append({"at_ms": moment, "target": target, "file": name, "receipt": receipt,
                       "portrait_sha256": hashlib.sha256(image.crop(PORTRAIT_BOX).tobytes()).hexdigest(),
                       "pixel_sha256": hashlib.sha256(image.tobytes()).hexdigest()})
        if moment == READY_AFTER_MS:
            # A mismatched attempt and duplicate confirmation must leave the owner alone.
            if confirm(2) != ERRORS["ESP_ERR_INVALID_STATE"]:
                raise RuntimeError("A foreign simulated PC attempt was accepted")
            checked("retained PC READY and app presence", confirm(1))
            if confirm(1) != ERRORS["ESP_ERR_INVALID_STATE"]:
                raise RuntimeError("A repeated simulated PC READY was accepted")
    portraits = {frame["at_ms"]: frame["portrait_sha256"] for frame in frames}
    # Sample inside each authored hold to catch an unchanged face behind a valid scene receipt.
    poses = [portraits[at_ms] for at_ms in (
        READY_AFTER_MS, FIRST_CONNECTED_MS + STEP_MS, FIRST_CONNECTED_MS + 480, LAST_GREETING_MS)]
    if len(set(poses)) != len(poses) or portraits[LAST_GREETING_MS - STEP_MS] != poses[-1]:
        raise RuntimeError("Cody did not visibly look aside, turn, smile and settle on the native display")
    if verify_current_build() != runner.build:
        raise RuntimeError("Native renderer inputs changed during the connection replay")
    result = {"schema": "cody.native.pc-connection-replay.v1", "origin": origin,
              "origin_revision": revision, "library_sha256": runner.build["library_sha256"],
              "sample_interval_ms": STEP_MS, "ready_published_after_frame_ms": READY_AFTER_MS,
              "first_connected_frame_ms": FIRST_CONNECTED_MS, "last_greeting_frame_ms": LAST_GREETING_MS,
              "return_target": frames[-1]["target"], "frames": frames}
    manifest = directory / "manifest.json"
    manifest.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(manifest, flush=True)


if __name__ == "__main__":
    main()
