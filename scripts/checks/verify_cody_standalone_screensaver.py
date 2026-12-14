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


# image: Retired native Clock frame.
# band: Full scan box for one row of Calendar or Clock tiles.
# Exception: None. Returns the horizontal span of each independent plate.
def clock_tile_spans(image, band):
    crop = image.crop(band).convert("RGB")
    # Count the neutral gray plates and bright ink through the dark hinge.
    # The blue case reflection and colored time separator are not part of a plate.
    pixels = crop.tobytes()
    colors = zip(pixels[::3], pixels[1::3], pixels[2::3], strict=True)
    plate_pixels = [min(rgb) >= 28 and (max(rgb) - min(rgb) <= 14 or min(rgb) >= 120) for rgb in colors]
    rows = [plate_pixels[i:i + crop.width] for i in range(0, len(plate_pixels), crop.width)]
    coverage = [sum(column) for column in zip(*rows, strict=True)]
    minimum = max(9, max(coverage) // 2)
    spans = []
    start = None
    for x, count in enumerate(coverage + [0], band[0]):
        if count >= minimum and start is None:
            start = x
        elif count < minimum and start is not None:
            if x - start >= 9:
                spans.append((start, x))
            start = None
    return spans


# image: Retired Clock frame with the rollers at rest.
# bands: Scan boxes for the three roller rows, in screen order.
# labels: Expected text; spaces and the clock colon do not have their own plates.
# Returns the per-row plate spans. Raises if plates are merged or missing their glyphs.
def require_clock_tiles(image, bands, labels):
    rows = []
    for band, label in zip(bands, labels, strict=True):
        spans = clock_tile_spans(image, band)
        characters = [character for character in label if character.isalnum()]
        if len(spans) != len(characters):
            raise AssertionError(f"Clock {label!r} had {len(spans)} separate plates, expected {len(characters)}: {spans}")
        for (left, right), character in zip(spans, characters, strict=True):
            ink = image.crop((left, band[1], right, band[3])).convert("L").histogram()
            if sum(ink[130:]) < 16:
                raise AssertionError(f"Clock {label!r} had a blank plate for {character!r} at x={left}")
        rows.append(spans)
    return rows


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
    snapshot["clock"]["epoch_seconds"] = int(datetime(2026, 9, 30, 23, 59, 56, tzinfo=timezone.utc).timestamp())
    device.apply_snapshot(snapshot)
    time.sleep(.6)
    weekday = (25, 73, 441, 145)
    calendar = (25, 148, 441, 225)
    time_reels = (25, 229, 441, 364)
    zone = (156, 372, 310, 398)
    roller_bands = (weekday, calendar, time_reels)

    # image: Retired native Clock frame; the text and number reels stay inside these bands.
    def clock_visible(image):
        return all(image.crop(band).convert("L").getextrema()[1] > 130 for band in (*roller_bands, zone))

    before_text = ("Wednesday", "30 September", "23:59")
    before = await_frame(clock_visible, 2, "the widest weekday and month, and the lower time rollers", yaw=12)
    before.save(directory / "clock-wednesday-30-september.png")
    _, widest_date, _ = require_clock_tiles(before, roller_bands, before_text)
    date_width = widest_date[-1][1] - widest_date[0][0]
    if date_width < 330:
        raise AssertionError(f"Clock squeezed its widest calendar date into {date_width} px")
    before_bands = tuple(before.crop(band).tobytes() for band in roller_bands)

    # image: Retired Clock frame during or after the genuine midnight rollover.
    def clock_changed(image):
        return all(image.crop(band).tobytes() != original
                   for band, original in zip(roller_bands, before_bands, strict=True))

    rolling = await_frame(clock_changed, 6, "all three Clock bands rolling at midnight", yaw=12)
    rolling.save(directory / "clock-midnight-rolling.png")
    time.sleep(.65)
    after = await_frame(lambda image: clock_visible(image) and clock_changed(image), 2,
                        "the next date and time after the rollover", yaw=12)
    after.save(directory / "clock-after-midnight.png")
    if any(rolling.crop(band).tobytes() == after.crop(band).tobytes() for band in roller_bands):
        raise AssertionError("A Clock row switched directly to the new date without an intermediate roller frame")
    after_text = ("Thursday", "1 October", "00:00")
    require_clock_tiles(after, roller_bands, after_text)

    snapshot["clock"]["epoch_seconds"] = int(datetime(2026, 12, 15, 14, 5, tzinfo=timezone.utc).timestamp())
    device.apply_snapshot(snapshot)
    # Compare the weekday band to wait for the new snapshot to retire.
    midnight_weekday = after.crop(weekday).tobytes()
    tuesday = await_frame(lambda image: clock_visible(image) and image.crop(weekday).tobytes() != midnight_weekday,
                          2, "Tuesday 15 December at 14:05", yaw=12)
    tuesday.save(directory / "clock-tuesday-15-december.png")
    tuesday_text = ("Tuesday", "15 December", "14:05")
    require_clock_tiles(tuesday, roller_bands, tuesday_text)

    first_time_rollers = tuesday.crop(time_reels).tobytes()
    scenario.tap(233, 238)
    twin = await_frame(lambda image: clock_visible(image) and image.crop(time_reels).tobytes() != first_time_rollers,
                       2, "the second face's time rollers", yaw=12)
    twin.save(directory / "clock-second-roller-face.png")
    require_clock_tiles(twin, roller_bands, tuesday_text)
    print(f"Standalone Clock rollers and motion-aware screensaver passed: {directory}")


if __name__ == "__main__":
    main()
