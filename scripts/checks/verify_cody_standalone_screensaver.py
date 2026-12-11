"""Check the standalone globe starts at the configured delay and can hide its clock."""

import time
from uuid import uuid4

from verify_cody_standalone_live import ROOT, Scenario


def main():
    directory = ROOT / "artifacts" / "simulator" / "standalone-screensaver" / uuid4().hex
    directory.mkdir(parents=True)
    scenario = Scenario(directory, settings={b"cody_saver": 1, b"cody_sav_delay": 5, b"cody_sav_clock": 0})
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
