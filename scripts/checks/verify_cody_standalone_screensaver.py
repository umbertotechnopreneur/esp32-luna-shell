"""Check the standalone globe starts at the configured delay and can hide its clock."""

import struct
import time
from uuid import uuid4

from verify_cody_standalone_live import ROOT, Scenario


def seed_settings(path):
    # Native-host fixture only. This isolated file contains no real device data.
    namespace = b"LUNASHELL_user"
    settings = {b"cody_saver": 1, b"cody_sav_delay": 5, b"cody_sav_clock": 0}
    data = b"CODYNVS" + b"\x01" + struct.pack("<I", len(settings))
    for key, value in sorted(settings.items()):
        data += struct.pack("<IIII", len(namespace), len(key), 4, 4)
        data += namespace + key + struct.pack("<I", value)
    checksum = 14695981039346656037
    for byte in data:
        checksum = ((checksum ^ byte) * 1099511628211) & ((1 << 64) - 1)
    path.write_bytes(data + struct.pack("<Q", checksum))


def main():
    directory = ROOT / "artifacts" / "simulator" / "standalone-screensaver" / uuid4().hex
    directory.mkdir(parents=True)
    seed_settings(directory / "session.nvs")
    scenario = Scenario(directory)
    scenario.device.apply_snapshot({
        "network": {"connected": False, "ssid": "", "rssi": None},
        "battery": {"level_percent": 79},
        "clock": {"epoch_seconds": 1793792520, "utc_offset_minutes": 0},
    })
    button_and_clock_band = (180, 370, 286, 393)
    initial, _ = scenario.device.frame()
    if initial.crop(button_and_clock_band).convert("L").getextrema()[1] < 140:
        raise AssertionError("Expected the Home keys before the five-second delay")
    initial.save(directory / "before-delay.png")
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        frame, _ = scenario.device.frame()
        lit = frame.crop(button_and_clock_band).convert("L").getextrema()[1]
        globe = frame.crop((157, 137, 309, 326)).convert("L").getextrema()[1]
        if lit < 40 and globe > 100:
            frame.save(directory / "globe-clock-hidden.png")
            print(f"Standalone five-second globe with hidden clock: {directory}")
            return
        time.sleep(0.1)
    raise AssertionError("The globe without its clock did not replace Home before the default delay")


if __name__ == "__main__":
    main()
