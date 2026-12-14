"""Check the Standalone globe's motion policy and the Clock calendar rollers."""

import ctypes
from datetime import datetime, timezone
import time
from uuid import uuid4

from verify_cody_standalone_live import ROOT, Scenario


# image: Retired native frame containing the character or the idle globe.
# Exception: None. Sample Cody's warm silhouette separately from the blue globe.
def mascot_visible(image):
    warm = 0
    for y in range(185, 287, 4):
        for x in range(181, 286, 4):
            red, green, blue = image.getpixel((x, y))
            warm += red + 3 >= green >= max(86, blue + 12)
    return warm >= 40


def main():
    directory = ROOT / "artifacts" / "simulator" / "standalone-screensaver" / uuid4().hex
    directory.mkdir(parents=True)
    scenario = Scenario(directory, settings={b"cody_saver": 1, b"cody_sav_delay": 5, b"cody_sav_clock": 0})
    device = scenario.device
    snapshot = {
        "network": {"connected": False, "ssid": "", "rssi": None},
        "battery": {"level_percent": 79},
        "clock": {"epoch_seconds": 1793792520, "utc_offset_minutes": 0},
    }
    device.apply_snapshot(snapshot)
    motion = device.api.cody_host_simulated_motion_sample
    motion.argtypes = [ctypes.c_int64, ctypes.c_float, ctypes.c_float, ctypes.c_float, ctypes.c_float]
    motion.restype = ctypes.c_int

    # yaw: Current synthetic angular speed around the screen axis in degrees per second.
    # x: Small optional acceleration used to exercise still-device measurement noise.
    def inject_motion(yaw, x=0):
        error = motion(device.monotonic_us(), x, 0, 9.80665, yaw)
        if error:
            raise RuntimeError(f"Could not publish Standalone motion: {error:#x}")

    # condition: Predicate over the current retired frame.
    # seconds: Maximum elapsed wall time on the isolated simulator worker.
    # description: Expected visible behavior.
    # yaw: Angular speed to hold during the wait, including zero for measured stillness.
    def await_frame(condition, seconds, description, yaw=0):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            inject_motion(yaw, .04 if yaw == 0 else 0)
            frame, _ = device.frame()
            if condition(frame):
                return frame
            time.sleep(.055)
        frame.save(directory / "last-frame.png")
        raise AssertionError(f"Standalone did not show {description}")

    # image: Retired image. The configured saver has no date or time in its bottom band.
    def globe_visible(image):
        center = image.crop((157, 137, 309, 326)).convert("L").getextrema()[1]
        readout = image.crop((170, 370, 296, 403)).convert("L").getextrema()[1]
        return center > 75 and readout < 40 and not mascot_visible(image)

    awake = await_frame(mascot_visible, 3, "Cody on the Home screen", yaw=12)
    awake.save(directory / "before-delay.png")
    deadline = time.monotonic() + 6.1
    while time.monotonic() < deadline:
        inject_motion(12)
        frame, _ = device.frame()
        if not mascot_visible(frame):
            frame.save(directory / "unexpected-saver-during-motion.png")
            raise AssertionError("The globe replaced Cody while the device was moving")
        time.sleep(.1)
    frame.save(directory / "home-while-moving.png")

    globe = await_frame(globe_visible, 8, "the clockless globe after settling")
    globe.save(directory / "globe-clock-hidden.png")
    awoken = await_frame(mascot_visible, 2, "Cody after moving the active saver", yaw=12)
    awoken.save(directory / "globe-dismissed-by-motion.png")

    device.boot()
    time.sleep(.8)
    scenario.tap(316, 245)
    time.sleep(.55)
    scenario.tap(233, 326)
    time.sleep(.5)
    snapshot["clock"]["epoch_seconds"] = int(datetime(2026, 12, 15, 23, 59, 56, tzinfo=timezone.utc).timestamp())
    device.apply_snapshot(snapshot)
    time.sleep(.6)
    weekday = (126, 83, 340, 137)
    calendar = (110, 152, 356, 216)
    time_reels = (100, 259, 366, 358)
    zone = (156, 372, 310, 398)

    # image: Retired native Clock frame; the text and number reels stay inside these bands.
    def clock_visible(image):
        return all(image.crop(band).convert("L").getextrema()[1] > 130
                   for band in (weekday, calendar, time_reels, zone))

    before = await_frame(clock_visible, 2, "the large weekday, date and lower time reels", yaw=12)
    before.save(directory / "clock-tuesday-15-december.png")
    before_bands = tuple(before.crop(band).tobytes() for band in (weekday, calendar, time_reels))

    # image: Retired Clock frame during or after the genuine midnight rollover.
    def clock_changed(image):
        return all(image.crop(band).tobytes() != original
                   for band, original in zip((weekday, calendar, time_reels), before_bands, strict=True))

    rolling = await_frame(clock_changed, 6, "all three Clock bands rolling at midnight", yaw=12)
    rolling.save(directory / "clock-midnight-rolling.png")
    time.sleep(.65)
    after = await_frame(lambda image: clock_visible(image) and clock_changed(image), 2,
                        "the next date and time after the rollover", yaw=12)
    if all(rolling.crop(band).tobytes() == after.crop(band).tobytes()
           for band in (weekday, calendar, time_reels)):
        raise AssertionError("Clock switched directly to the new date without an intermediate roller frame")
    after.save(directory / "clock-after-midnight.png")
    print(f"Standalone Clock rollers and motion-aware screensaver passed: {directory}")


if __name__ == "__main__":
    main()
