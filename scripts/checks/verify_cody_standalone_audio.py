"""Verify the two native Standalone audio pages and their persisted controls."""

import struct
import time
from uuid import uuid4

from PIL import Image

from verify_cody_standalone_live import ROOT, Scenario


VOLUME = b"cody_outvol"
GAIN = b"cody_ingain"
READOUT = (135, 194, 331, 240)
KEYS = (89, 328, 377, 388)


def audio_settings(path):
    # Parse only the simulator's synthetic NVS file. Ignore every unrelated entry.
    data = path.read_bytes()
    if data[:8] != b"CODYNVS\x01":
        raise AssertionError("Unexpected native simulator NVS format")
    count, = struct.unpack_from("<I", data, 8)
    values, offset = {}, 12
    for _ in range(count):
        ns_size, key_size, value_type, value_size = struct.unpack_from("<IIII", data, offset)
        offset += 16
        namespace = data[offset:offset + ns_size]
        offset += ns_size
        key = data[offset:offset + key_size]
        offset += key_size
        if namespace == b"LUNASHELL_user" and key in (VOLUME, GAIN):
            if value_type != 4 or value_size != 4:
                raise AssertionError(f"Unexpected audio preference type for {key!r}")
            values[key], = struct.unpack_from("<I", data, offset)
        offset += value_size
    return values


def wait_for(description, read, matches, timeout=5):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = read()
        if matches(result):
            return result
        time.sleep(0.06)
    raise AssertionError(description)


def split_audio_page(image, *, speaker):
    # Sample the tab fills away from their labels. The active tab is mint and the other is violet.
    left = image.getpixel((103, 159))
    right = image.getpixel((249, 159))
    active, inactive = (left, right) if speaker else (right, left)
    return active[1] >= 160 and active[1] > active[2] and inactive[2] >= 160 and inactive[2] > inactive[1]


def main():
    directory = ROOT / "artifacts" / "simulator" / "standalone-audio" / uuid4().hex
    directory.mkdir(parents=True)
    session_path = directory / "session.nvs"
    # Keep confirmation cues out of this touch-only test.
    scenario = Scenario(directory, settings={b"cody_sounds": 0})

    def frame():
        return scenario.device.frame()[0]

    def settings(expected):
        return wait_for(f"Audio preferences should be {expected}", lambda: audio_settings(session_path),
                        lambda observed: observed == expected)

    def tap(x, y):
        scenario.tap(x, y)
        time.sleep(0.35)

    settings({VOLUME: 100, GAIN: 30})
    scenario.device.boot()
    time.sleep(1.2)
    tap(149, 150)  # Menu > Settings
    time.sleep(0.7)
    tap(233, 330)  # Preferences > Audio
    time.sleep(0.7)
    tap(233, 270)  # Audio > Audio levels

    speaker = wait_for("Speaker page did not present the volume and keyboard-style keys",
                       frame, lambda image: split_audio_page(image, speaker=True)
                       and image.crop(READOUT).convert("L").getextrema()[1] > 150
                       and image.crop(KEYS).convert("L").getextrema()[1] > 200)
    speaker.save(directory / "speaker.png")
    initial_value = speaker.crop(READOUT).tobytes()
    tap(128, 357)
    settings({VOLUME: 90, GAIN: 30})
    wait_for("Speaker readout did not follow the confirmed volume", frame,
             lambda image: image.crop(READOUT).tobytes() != initial_value)
    tap(338, 357)
    settings({VOLUME: 100, GAIN: 30})
    tap(128, 357)
    settings({VOLUME: 90, GAIN: 30})
    tap(233, 357)
    settings({VOLUME: 100, GAIN: 30})

    tap(306, 159)
    microphone = wait_for("Microphone tab did not open a separate page",
                          frame, lambda image: split_audio_page(image, speaker=False)
                          and image.crop(READOUT).tobytes() != initial_value)
    microphone.save(directory / "microphone.png")
    # The native simulator has no input codec. Its microphone controls must
    # remain inert while the stored physical-device default is unavailable.
    for x in (128, 233, 338):
        tap(x, 357)
    if audio_settings(session_path) != {VOLUME: 100, GAIN: 30}:
        raise AssertionError("Unavailable microphone page changed an audio preference")
    tap(153, 159)
    wait_for("Speaker tab did not restore its confirmed readout", frame,
             lambda image: split_audio_page(image, speaker=True) and image.crop(READOUT).tobytes() == initial_value)

    preview = Image.new("RGB", (speaker.width + microphone.width, speaker.height))
    preview.paste(speaker, (0, 0))
    preview.paste(microphone, (speaker.width, 0))
    preview.save(directory / "audio-pages.png")
    print(f"Standalone audio settings and touch controls passed: {directory}")


if __name__ == "__main__":
    main()
