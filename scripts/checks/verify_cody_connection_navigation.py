"""Reproduce setup, Wi-Fi and Notifications navigation through native device touch."""

from concurrent.futures import ThreadPoolExecutor
import ctypes
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time
from uuid import uuid4
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))
OUTPUT = ROOT / "artifacts/simulator/connection-navigation"
BOOT_ABOUT = (151, 333)
BOOT_CODEX = (316, 333)
CODEX_CHOICE_CONNECT = (233, 311)
CODEX_CHOICE_NOT_NOW = (233, 372)
NOTICE_AUDIO_CASES = ("--notification-quiet-audio", "--notification-audio-control")
VOICE_CASES = ("--test-voice", "--test-voice-host-output")
AUDIO_TEST_NOON = int(datetime(2026, 11, 15, 12, tzinfo=timezone.utc).timestamp())
EVENT_AUDIO_CASES = ("--event-playback", "--event-playback-host-output")
NOTICE_CUE_ID = 0x43430019  # CodexAudioCue::ActivityOpen, used by the informational Notice owner.
PC_CONNECTED_CUE_ID = 0x43430024
PC_LOST_CUE_ID = 0x43430025


class PlaybackProbe(ctypes.Structure):
    """Current playback observation from the native test-sink API."""

    _fields_ = [("abi", ctypes.c_uint32), ("size", ctypes.c_uint32),
                ("state", ctypes.c_uint32), ("cue_id", ctypes.c_uint32),
                ("last_error", ctypes.c_int32), ("data_valid", ctypes.c_uint32),
                ("data_stale", ctypes.c_uint32), ("sample_rate", ctypes.c_uint32),
                ("volume", ctypes.c_uint32), ("observed_at_us", ctypes.c_int64)]


def save_native_pcm(device, path, before, after, first_frame=None):
    """Write the requested tail of the codec's native PCM."""
    from cody_native_snapshot import checked

    if after.truncated or after.stored_frames != after.frames or after.nonzero_frames <= before.nonzero_frames:
        raise AssertionError(
            f"{path.name}: native PCM frames {before.frames}->{after.frames}, "
            f"nonzero {before.nonzero_frames}->{after.nonzero_frames}, "
            f"retained {after.stored_frames}, truncated {bool(after.truncated)}")
    samples = (ctypes.c_int16 * after.stored_frames)()
    written = ctypes.c_size_t()
    read = device.api.cody_host_audio_test_read
    read.argtypes = [ctypes.POINTER(ctypes.c_int16), ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    read.restype = ctypes.c_int
    checked("Read native playback PCM", read(samples, len(samples), ctypes.byref(written)))
    if written.value != after.stored_frames:
        raise AssertionError("Native PCM changed while it was read")
    start = before.frames if first_frame is None else first_frame
    if not before.frames <= start < after.frames or not any(samples[start:]):
        raise AssertionError(f"{path.name}: the requested native PCM segment is missing or silent")
    with wave.open(str(path), "wb") as audio:
        audio.setparams((1, 2, after.last_rate, 0, "NONE", "not compressed"))
        audio.writeframes(bytes(samples)[2 * start:])


# device: Native Cody runtime using its isolated real-time PCM test sink.
# pcm: Reads current buffered frame counts from the codec boundary.
# Raises on a missing marker, a DMA-length silence between markers or stale audio after Stop.
def exercise_stream_gap_and_discard(device, pcm):
    from cody_native_snapshot import checked

    exercise = device.api.cody_host_audio_test_speech_stream
    exercise.argtypes, exercise.restype = [ctypes.c_uint32], ctypes.c_int
    read = device.api.cody_host_audio_test_read
    read.argtypes = [ctypes.POINTER(ctypes.c_int16), ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    read.restype = ctypes.c_int
    for discard in (False, True):
        start = pcm().frames
        checked("Synthetic speech markers through the firmware mixer", exercise(int(discard)))
        end = pcm()
        if end.truncated or end.frames != end.stored_frames:
            raise AssertionError("PCM probe capacity was exceeded during the stream check")
        samples = (ctypes.c_int16 * max(1, end.stored_frames))()
        written = ctypes.c_size_t()
        checked("Read native stream markers", read(samples, len(samples), ctypes.byref(written)))
        segment = samples[start:written.value]
        negative = next((i for i, value in enumerate(segment) if value < -100), None)
        if discard:
            if negative is not None:
                raise AssertionError("The mixer rendered the second marker after its generation was discarded")
        else:
            if negative is None:
                raise AssertionError("The mixer lost the second speech block after a short producer gap")
            positive = next((i for i in range(negative) if segment[i] > 100), None)
            if positive is None:
                raise AssertionError("The first PCM marker was missing from the codec output")
            # The sink records actual writes. Include the whole positive marker because
            # the resampler may emit a final interpolated positive sample after a bad fill.
            quiet = 0
            for value in segment[positive:negative]:
                quiet = quiet + 1 if abs(value) <= 100 else 0
                if quiet > 3:
                    raise AssertionError("The mixer inserted silence during an open speech stream")
        print(f"Native PCM passed: {'discard' if discard else 'short producer gap'}, "
              f"{written.value - start} frames observed", flush=True)


def exercise_event_playback(device, directory, audio_mode, navigate, capture):
    """Drive a READY, Notice and expired peer lease through the real display worker."""
    from cody_native_snapshot import checked
    from cody_studio_audio import AudioProbe

    if device.audio_status() != {"mode": audio_mode, "attempted": True, "backend_result": 0}:
        raise AssertionError(f"Cannot open the native audio backend: {device.audio_status()}")
    prepare = device.api.cody_host_studio_prepare_notice_audio
    prepare.argtypes, prepare.restype = [ctypes.c_uint32], ctypes.c_int
    checked("event audio policy", prepare(0))
    playback = device.api.cody_host_audio_test_playback
    playback.argtypes, playback.restype = [ctypes.POINTER(PlaybackProbe), ctypes.c_size_t], ctypes.c_int

    def read_receipt(structure, function):
        receipt = structure()
        checked("native audio observation", function(ctypes.byref(receipt), ctypes.sizeof(receipt)))
        if receipt.abi != 1 or receipt.size != ctypes.sizeof(receipt):
            raise AssertionError("Native audio observation ABI mismatch")
        return receipt

    def current_playback():
        receipt = read_receipt(PlaybackProbe, playback)
        if receipt.state == 3:
            raise AssertionError(f"Native playback failed: {receipt.last_error:#x}")
        return receipt

    pcm = None
    cue_formats = {}
    if audio_mode == "test-probe":
        pcm = device.api.cody_host_audio_test_snapshot
        pcm.argtypes, pcm.restype = [ctypes.POINTER(AudioProbe), ctypes.c_size_t], ctypes.c_int
        catalog = ROOT / "cody-device/assets/cody/audio/codex-actions/generated/manifest.json"
        cue_formats = {cue["id"]: (cue["sample_count"], cue["sample_rate_hz"])
                       for cue in json.loads(catalog.read_text(encoding="utf-8"))["cues"]}

    def verify_event(name, cue_id, trigger, timeout=4):
        previous = current_playback()
        before = read_receipt(AudioProbe, pcm) if pcm is not None else None
        trigger()
        started_at = 0
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            # The interactive simulator continues refreshing its local clock and
            # sensors while only the simulated PC stops sending observations.
            device.refresh_simulated_sensors()
            receipt = current_playback()
            if (receipt.data_valid and not receipt.data_stale and receipt.state == 2 and
                    receipt.observed_at_us > previous.observed_at_us and receipt.cue_id == cue_id and
                    receipt.volume > 0):
                started_at = receipt.observed_at_us
            elif started_at and receipt.state == 1 and receipt.observed_at_us >= started_at:
                break
            elif started_at and receipt.state == 2:
                raise AssertionError(f"{name}: another source entered the mixer before playback completed")
            time.sleep(0.012)
        else:
            raise AssertionError(f"{name} did not complete on {audio_mode} (cue {cue_id:#x})")
        if pcm is not None:
            after = read_receipt(AudioProbe, pcm)
            source_frames, source_rate = cue_formats[cue_id]
            frames = (source_frames * after.last_rate + source_rate - 1) // source_rate
            save_native_pcm(device, directory / f"{name}.wav", before, after, after.frames - frames)
        print(f"{name}: native playback completed on {audio_mode} (cue {cue_id:#x})", flush=True)

    navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
    navigate((233, 407), "companion-idle")
    snapshot = device.read_snapshot()
    snapshot["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
    device.apply_snapshot(snapshot)
    time.sleep(1.6)  # Retire the separate Wi-Fi edge before delivering PC READY.

    verify_event("01-pc-connected", PC_CONNECTED_CUE_ID, device.prepare_notice_source)
    capture("01-pc-connected")
    verify_event("03-notice-arrived", NOTICE_CUE_ID, device.publish_notice)
    capture("03-notice-arrived")
    # Leave Wi-Fi up and withhold READY refreshes to exercise the real peer-loss dwell.
    verify_event("02-pc-disconnected", PC_LOST_CUE_ID, lambda: None, timeout=14)
    if not device.read_snapshot()["network"]["connected"]:
        raise AssertionError("The PC loss check also lost Wi-Fi")
    capture("02-pc-disconnected")
    print(f"Native event playback evidence: {directory}", flush=True)


def password_field_matcher():
    """Compare the password in a retired frame with the actual Telex glyphs bundled in the firmware."""
    assets = ROOT / "cody-device/assets/cody/home-dashboard-fonts/generated"
    font = json.loads((assets / "manifest.json").read_text(encoding="utf-8"))["fonts"]["heading_font"]
    source = (assets / "home_dashboard_fonts.cpp").read_text(encoding="utf-8")
    array = source.split("heading_font_coverage[] = {", 1)[1].split("};", 1)[0]
    coverage = bytes.fromhex(" ".join(re.findall(r"0x([0-9a-fA-F]{2})\b", array)))
    width, height, stride = font["width"], font["height"], font["row_bytes"]
    if font["coverage_bits"] != 4 or len(coverage) != font["coverage_bytes"]:
        raise ValueError("Unexpected native heading glyph table")

    # The native system face trims each cell, adds side bearings and uses tabular digits.
    glyphs, advances, widths = {}, {}, {}
    for code in range(32, 127):
        char = chr(code)
        offset = (code - 32) * height * stride
        samples = {(x, y): (coverage[offset + y * stride + x // 2] >> (4 - 4 * (x % 2))) & 15
                   for y in range(height) for x in range(width)}
        columns = [x for (x, y), level in samples.items() if level]
        left = min(columns, default=0)
        widths[char] = max(columns, default=-1) - left + 1
        advances[char] = max(6, widths[char] + 2) if columns else 8
        glyphs[char] = {(x - left, y) for (x, y), level in samples.items() if level == 15}
    digit_advance = max(advances[char] for char in "0123456789")
    advances.update(dict.fromkeys("0123456789", digit_advance))

    def matches(image, text):
        # Verify every fully opaque glyph pixel and the adjacent cursor. A trailing space must
        # advance the cursor too. The unused field must stay clear after deletion and after Back.
        left, top, slot = 96, 107, 270
        remaining = sum(advances[char] for char in text)
        for index, char in enumerate(text):
            if remaining <= slot:
                text = text[index:]
                break
            remaining -= advances[char]
        cursor = 0
        expected = set()
        for char in text:
            bearing = (advances[char] - widths[char]) // 2
            expected.update((cursor + bearing + x, y) for x, y in glyphs[char])
            cursor += advances[char]
        caret = cursor + 2
        expected.update((x, y) for x in (caret, caret + 1) for y in range(height))
        ink = image.getpixel((left + caret, top - 1))
        background = image.getpixel((377, 119))
        if sum(background[:3]) - sum(ink[:3]) < 400:
            return False
        pixels = image.load()
        observed = {(x, y) for y in range(height) for x in range(slot + 5)
                    if pixels[left + x, top + y] == ink}
        return observed == expected

    return matches


# directory: New isolated worker directory for simulated NVS, the firmware log and native frames.
# mode: Select a first-run, menu, WPA2, Notifications, battery or connection journey.
# Raises on a missing touch transition, stale route, missing Back control or non-retired frame.
def exercise(directory, mode):
    from cody_native_device import NativeDevice

    standalone = mode in ("--standalone-boot", "--standalone-restart")
    if standalone:
        os.environ["CODY_SIMULATOR_PROFILE"] = "standalone"
    log = directory / ("restart.log" if mode == "--standalone-restart" else "native.log")
    notice_audio = mode in NOTICE_AUDIO_CASES
    event_audio = mode in EVENT_AUDIO_CASES
    test_voice = mode in VOICE_CASES
    touch_voice = mode == "--voice-tools-touch"
    voice_probe = mode == VOICE_CASES[0]
    audio_mode = ("test-probe" if standalone or notice_audio or voice_probe or touch_voice or mode == EVENT_AUDIO_CASES[0]
                  else "host-output" if test_voice or event_audio else "silent")
    device = NativeDevice({"reason": "SIMULATED-NAV"},
                          directory / "session.nvs", 80, True, 1,
                          simulated_wifi_scenario="secured",
                          simulated_pairing=None if standalone else "ready",
                          simulated_codex=None if standalone else "pairing",
                          audio_mode=audio_mode)
    if mode == "--standalone-boot":
        seed = device.api.cody_host_seed_previous_companion
        seed.argtypes, seed.restype = [], ctypes.c_int
        error = seed()
        if error:
            raise RuntimeError(f"Could not seed the previous Companion installation: {error:#x}")
    elif not standalone and mode != "--welcome":
        seed = device.api.cody_host_seed_codex_choice
        seed.argtypes, seed.restype = [], ctypes.c_int
        error = seed()
        if error:
            raise RuntimeError(f"Could not resume the simulated tour: {error:#x}")
    device.apply_snapshot({"network": {"connected": False, "ssid": "", "rssi": None},
                           "battery": {"level_percent": 75},
                           "clock": {"epoch_seconds": AUDIO_TEST_NOON if standalone or test_voice or touch_voice or event_audio else None,
                                     "utc_offset_minutes": 0 if standalone or test_voice or touch_voice or event_audio else None}})
    device.start()
    if mode == "--standalone-boot":
        # Hold through the birth. Only a fresh touch on the visible portrait may open the name editor.
        device.touch(True, 233, 200)
        with ThreadPoolExecutor(max_workers=1) as workers:
            ready = workers.submit(device.boot_completed)
            playback = device.api.cody_host_audio_test_playback
            playback.argtypes, playback.restype = [ctypes.POINTER(PlaybackProbe), ctypes.c_size_t], ctypes.c_int
            heard_melody = False
            deadline = time.monotonic() + 50
            while not ready.done() and time.monotonic() < deadline:
                cue = PlaybackProbe()
                error = playback(ctypes.byref(cue), ctypes.sizeof(cue))
                if error:
                    raise RuntimeError(f"Cannot observe startup playback: {error:#x}")
                if cue.state == 2 and cue.cue_id == 0x50450007 and cue.data_valid and not cue.last_error:
                    heard_melody = True
                time.sleep(0.05)
            ready.result(timeout=5)
        if not heard_melody:
            raise AssertionError("The first-boot melody did not play through the native test sink")
    else:
        device.boot_completed()

    # point: Actual logical display coordinates while down. The BSP supplies no valid release coordinates.
    # Raises the native admission error or a stalled framebuffer assertion.
    def tap(point):
        device.touch(True, *point)
        time.sleep(0.22)
        device.touch(False, 0, 0)

    # name: Exact production scene name expected after the preceding user gesture.
    # offset: End of the firmware log before dispatch; previous entries cannot satisfy the wait.
    # timeout: First-boot animation and storage may require a longer deadline than ordinary touch.
    # Raises AssertionError if the expected route does not appear within the bounded deadline.
    def wait_route(name, offset=0, timeout=15):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            with log.open("rb") as stream:
                stream.seek(offset)
                lines = stream.read().decode("utf-8", errors="replace")
            if f"Atlas route entered: {name}\n" in lines.replace("\r\n", "\n"):
                return
            time.sleep(0.1)
        transitions = [line for line in lines.splitlines() if "CODY_onboarding:" in line]
        raise AssertionError(f"Touch did not enter {name}. Controller messages: {transitions[-8:]}")

    # point: Pixel within the visible button or lateral Back control.
    # name: Exact scene that must appear after this touch.
    # Raises when the firmware failed to enter the requested route.
    def navigate(point, name):
        offset = log.stat().st_size
        tap(point)
        wait_route(name, offset)
        time.sleep(1.4)  # Allow the visible controls on the new page to finish appearing.
        print(f"Tap at {point} entered {name}", flush=True)

    # name: Basename of the framebuffer captured from the running display worker.
    # Raises if the framebuffer has not retired at the native panel geometry.
    def capture(name):
        image, revision = device.frame()
        if revision <= 0 or image.size != (466, 466):
            raise AssertionError(f"Incomplete native framebuffer: {name}")
        image.save(directory / f"{name}.png")
        return image

    # name: Basename for the retired native frame with both controls at full contrast.
    # Raises if the chevrons lack contrast or differ after horizontal reflection.
    def capture_mirrored_arrows(name):
        from PIL import Image, ImageChops

        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            image, revision = device.frame()
            if revision <= 0 or image.size != (466, 466):
                time.sleep(0.08)
                continue
            back_face = image.crop((28, 218, 53, 248)).convert("L")
            # Native samples are centered at x + 0.5. Mirror x to 465 - x on the 466-pixel panel.
            next_face = image.crop((413, 218, 438, 248)).convert("L").transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            contrast = [light - dark for dark, light in (back_face.getextrema(), next_face.getextrema())]
            if min(contrast) >= 48 and ImageChops.difference(back_face, next_face).getextrema()[1] <= 16:
                image.save(directory / f"{name}.png")
                return image
            time.sleep(0.08)
        capture(f"{name}-unexpected-arrows")
        raise AssertionError("Back and Next did not retire with the same mirrored face and chevron")

    # image: Retired native frame. The title region excludes the animated artwork, status and arcs.
    def heading(image):
        return image.crop((85, 86, 381, 116)).tobytes()

    # image: Completed native frame. Caption regions exclude the artwork and changing perimeter ring.
    # Returns the five caption masks separately, retaining native geometry and text placement.
    def menu_labels(image):
        regions = ((170, 175, 297, 200), (82, 271, 216, 297),
                   (255, 271, 378, 297), (103, 368, 202, 394), (267, 368, 366, 394))
        return tuple(image.crop(region).convert("L").point(lambda luma: 255 if luma > 110 else 0).tobytes()
                     for region in regions)

    # start: Logical beginning of a real simulated horizontal drag.
    # end: Last valid pressed sample before the BSP reports a coordinate-free release.
    # Raises the original native input admission error.
    def swipe(start, end):
        device.touch(True, *start)
        time.sleep(0.18)
        device.touch(True, *end)
        time.sleep(0.18)
        device.touch(False, 0, 0)

    # point: Logical contact outside every currently visible navigation control.
    # Raises if the native owner emits a routing transition in response.
    def assert_inert(point):
        offset = log.stat().st_size
        tap(point)
        time.sleep(0.6)
        with log.open("rb") as stream:
            stream.seek(offset)
            if b"Atlas route entered:" in stream.read():
                raise AssertionError(f"Invisible navigation accepted a touch at {point}")

    if standalone:
        from cody_native_display import completed_rgb565_frame
        from cody_native_rgb565 import LOGICAL_FRAME_SIZE, native_rgb565_to_rgb

        def capture_standalone(name):
            pixels, revision = completed_rgb565_frame(device.api)
            if revision == 0:
                raise AssertionError(f"Incomplete standalone framebuffer: {name}")
            rgb = native_rgb565_to_rgb(pixels)
            width, height = LOGICAL_FRAME_SIZE
            subprocess.run(["magick", "-size", f"{width}x{height}", "-depth", "8", "RGB:-",
                            str(directory / f"{name}.png")], input=rgb, check=True, timeout=15)
            return pixels

        if device.read_snapshot()["network"]["connected"] is not False:
            raise AssertionError("The standalone journey requires an explicitly disconnected Wi-Fi radio")
        lines = log.read_text(encoding="utf-8", errors="replace")
        if "Boot disk animation completed:" not in lines:
            raise AssertionError("No retired floppy animation")
        if mode == "--standalone-boot":
            # Each wizard page reuses the greeting scene. Wait for the specific step produced by this tap.
            def advance_setup(point, step):
                offset = log.stat().st_size
                tap(point)
                deadline = time.monotonic() + 12
                while time.monotonic() < deadline:
                    with log.open("rb") as stream:
                        stream.seek(offset)
                        if f"Muse setup step: {step}".encode() in stream.read():
                            time.sleep(0.7)
                            return
                    time.sleep(0.1)
                raise AssertionError(f"Muse did not enter the {step} step")

            device.touch(False, 0, 0)
            wait_route("make-it-yours")
            time.sleep(1.4)
            cue = PlaybackProbe()
            deadline = time.monotonic() + 4
            while time.monotonic() < deadline:
                error = playback(ctypes.byref(cue), ctypes.sizeof(cue))
                if not error and cue.data_valid and not cue.last_error and cue.cue_id == 0x4f4f4245:
                    break
                time.sleep(0.05)
            else:
                raise AssertionError("The illustrated tutorial did not play the lounge cue")
            def tutorial_art(pixels):
                return tuple(pixels[y * 466 + x] for y in range(142, 301, 8) for x in range(110, 356, 8))

            advance_slide = (None, lambda: tap((233, 58)),
                             lambda: swipe((340, 220), (113, 220)), lambda: tap((233, 220)))
            artwork = []
            for index, page in enumerate(("controls", "personalize", "wifi", "codex")):
                if advance_slide[index]:
                    advance_slide[index]()
                    time.sleep(1.45)
                pixels = capture_standalone(f"oobe-{index + 1}-{page}")
                art = tutorial_art(pixels)
                page_marks = [pixels[372 * 466 + x] for x in (192, 219, 246, 273)]
                if (page_marks.count(page_marks[index]) != 1 or page_marks[index] != max(page_marks) or
                        art in artwork or len(set(art)) < 32):
                    raise AssertionError(f"The {page} tutorial artwork was not presented")
                artwork.append(art)
                for left in (21, 408):
                    side = [pixels[y * 466 + x] for y in range(216, 251) for x in range(left, left + 35)]
                    if sum((pixel >> 11) >= 23 and (pixel >> 5) & 63 >= 48 and pixel & 31 >= 23
                           for pixel in side) > 8:
                        raise AssertionError(f"The {page} tutorial displayed a lateral arrow")
                if index == 2:
                    swipe((113, 220), (340, 220))
                    time.sleep(1.25)
                    if tutorial_art(completed_rgb565_frame(device.api)[0]) != artwork[1]:
                        raise AssertionError("Swiping right did not return to the previous tutorial slide")
                    advance_slide[2]()
                    time.sleep(1.25)
                    if tutorial_art(completed_rgb565_frame(device.api)[0]) != artwork[2]:
                        raise AssertionError("Swiping left did not restore the next tutorial slide")
            navigate((233, 220), "greeting")
            assert_inert((233, 420))
            first_log = log.read_text(encoding="utf-8", errors="replace")
            if "Muse setup step: name" in first_log or "Atlas route entered: companion-idle" in first_log:
                raise AssertionError("A held or outside touch acknowledged the first greeting")
            capture_standalone("standalone-greeting")
            advance_setup((233, 200), "name")
            # Append the native keyboard's first letter to the prefilled nickname.
            tap((66, 174))
            time.sleep(0.45)
            capture_standalone("standalone-name")
            advance_setup((233, 405), "color")
            tap((326, 312))
            time.sleep(0.45)
            color = capture_standalone("standalone-preset")
            tap((326, 355))
            time.sleep(0.45)
            monochrome = capture_standalone("standalone-monochrome")
            selected_color = 294 * 466 + 300
            selected_mono = 337 * 466 + 300
            if not (color[selected_color] == monochrome[selected_mono] and
                    color[selected_color] != monochrome[selected_color] and
                    color[selected_mono] != monochrome[selected_mono]):
                raise AssertionError("The selection outline did not move to the black-and-white preset")
            if all(color[y * 466 + x] == monochrome[y * 466 + x]
                   for y in range(92, 244) for x in range(152, 314)):
                raise AssertionError("The presets did not update Muse's preview")
            advance_setup((233, 412), "pairing")
            capture_standalone("standalone-pairing")
            navigate((233, 391), "companion-idle")
        else:
            wait_route("companion-idle")
            if any(marker in lines for marker in ("Muse introduction completed", "Standalone first meeting:", "Muse setup step: name")):
                raise AssertionError("Restart repeated a completed standalone birth or first meeting")
        home = capture_standalone("standalone-home" if mode == "--standalone-boot" else "standalone-restart")
        if not any((home[y * 466 + x] >> 5) & 63 >= 20
                   for y in range(140, 280) for x in range(150, 316)):
            raise AssertionError("The mascot viewport on the retired offline Home frame is blank")
        offset = log.stat().st_size
        device.boot()
        time.sleep(1.35)
        classic_menu = capture_standalone("standalone-main-menu" if mode == "--standalone-boot" else
                                          "standalone-menu-after-restart")
        if mode == "--standalone-boot":
            faces = {classic_menu[y * 466 + x] for x in (96, 261) for y in (156, 253, 350)}
            if len(faces) != 6:
                raise AssertionError("The six main menu tiles did not have distinct colors")

            def status_band(pixels):
                return tuple(pixels[y * 466 + x] for y in range(38, 61) for x in range(171, 295))

            device.refresh_simulated_sensors()
            time.sleep(0.65)
            hidden = status_band(completed_rgb565_frame(device.api)[0])
            tap((233, 88))
            time.sleep(0.15)
            fading_in = status_band(completed_rgb565_frame(device.api)[0])
            time.sleep(0.5)
            visible = capture_standalone("standalone-menu-status")
            full = status_band(visible)
            if fading_in == hidden or fading_in == full or full == hidden:
                raise AssertionError("A tap did not fade in the battery and Wi-Fi indicators")
            if all(visible[y * 466 + x] == hidden[(y - 38) * 124 + x - 171]
                   for y in range(42, 56) for x in range(205, 252)):
                raise AssertionError("The visible battery indicator was missing its percentage")
            time.sleep(2.03)
            fading_out = status_band(completed_rgb565_frame(device.api)[0])
            if fading_out == full or fading_out == hidden:
                raise AssertionError("The indicators did not fade out near the end of three seconds")
            time.sleep(0.64)
            if status_band(completed_rgb565_frame(device.api)[0]) != hidden:
                raise AssertionError("The indicators remained visible after three seconds")
            motion = device.api.cody_host_simulated_imu_sample
            motion.argtypes, motion.restype = [ctypes.c_int64, ctypes.c_float], ctypes.c_int
            if motion(device.monotonic_us(), 48):
                raise AssertionError("Could not publish the simulated marked motion")
            time.sleep(0.63)
            if status_band(completed_rgb565_frame(device.api)[0]) == hidden:
                raise AssertionError("A marked motion did not reveal the indicators")
        tap((150, 152))
        wait_route("make-it-yours", offset)
        time.sleep(1.2)
        capture_standalone("standalone-settings")
        if mode == "--standalone-boot":
            tap((233, 154))  # Personalization
            time.sleep(1.1)
            tap((233, 216))  # Themes
            time.sleep(1.1)
            classic = capture_standalone("standalone-themes-classic")
            if any(classic[170 * 466 + inner] == classic[170 * 466 + shadow]
                   for inner, shadow in ((67, 66), (398, 399))):
                raise AssertionError("A side navigation control lacked its vertical divider")
            tap((233, 216))  # Lavender
            time.sleep(1.25)
            lavender = capture_standalone("standalone-themes-lavender")
            if classic[186 * 466 + 27] == lavender[186 * 466 + 27]:
                raise AssertionError("The lateral wing kept its old color after a theme change")
            device.boot()
            time.sleep(1.15)
            themed_menu = capture_standalone("standalone-menu-lavender")
            if all(themed_menu[108 * 466 + x] == classic_menu[108 * 466 + x]
                   for x in range(92, 208)):
                raise AssertionError("The Settings tile border did not change tint with the theme")
            navigate((316, 150), "pair-invitation")
            tap((233, 359))
            time.sleep(1.4)
            tap((233, 170))
            time.sleep(0.55)
            tap((233, 346))
            time.sleep(0.8)
            keyboard = capture_standalone("standalone-wifi-keyboard")
            if keyboard[112 * 466 + 80] == keyboard[112 * 466 + 75]:
                raise AssertionError("The password field did not expose its focus border")
            device.boot()
            time.sleep(0.95)
            networks = capture_standalone("standalone-wifi-boot-back")
            if keyboard[110 * 466 + 100] == networks[110 * 466 + 100]:
                raise AssertionError("BOOT did not close the Standalone password keyboard")
        print(f"Standalone {mode} reached Home and local Settings with Wi-Fi disconnected", flush=True)
        return

    retry, back = (233, 388), (40, 233)
    back_edge, next_edge = (14, 233), (452, 233)

    # enable_screensaver: Turn on the optional globe through the same visible Settings route.
    # Raises if the selected settings do not change or the mascot Home is not reached.
    def open_mascot_home(enable_screensaver=False):
        """Turn off the default Counter preference through Settings and return to Home."""
        counter_frame = device.frame()[0]
        device.boot()
        time.sleep(1.5)
        navigate((233, 138), "make-it-yours")
        for step, point in enumerate(((233, 274), next_edge, next_edge)):
            prior = heading(device.frame()[0])
            tap(point)
            time.sleep(1.2)
            if heading(device.frame()[0]) == prior:
                raise AssertionError(f"Settings did not open the next behavior page at {point}")
            if enable_screensaver and step == 1:
                saver_row = (99, 188, 367, 235)
                before = device.frame()[0].crop(saver_row).tobytes()
                tap((233, 217))
                time.sleep(1.2)
                if device.frame()[0].crop(saver_row).tobytes() == before:
                    raise AssertionError("Screensaver did not change on the Wake & idle page")
        counter_row = (99, 137, 367, 179)
        before = device.frame()[0].crop(counter_row).tobytes()
        tap((233, 158))
        time.sleep(1.2)
        if device.frame()[0].crop(counter_row).tobytes() == before:
            raise AssertionError("Counter mode did not change on the Alerts & voice page")
        swipe((233, 40), (233, 167))
        time.sleep(2.0)
        portrait = (152, 128, 313, 286)
        if device.frame()[0].crop(portrait).tobytes() == counter_frame.crop(portrait).tobytes():
            raise AssertionError("The top-edge gesture did not open mascot Home")

    if mode == "--welcome":
        wait_route("greeting", timeout=55)
        time.sleep(1.4)
        welcome = heading(capture("01-welcome"))
        navigate((233, 388), "greeting")
        connect = heading(capture("02-connect-or-later"))
        if connect == welcome:
            raise AssertionError("Welcome Next did not show the connection choices")
        navigate(back_edge, "greeting")
        if heading(capture("03-back-to-welcome")) != welcome:
            raise AssertionError("Back from the connection choices did not restore Welcome")

        navigate((233, 388), "greeting")
        navigate((233, 343), "pair-invitation")
        capture("04-wifi-options")
        navigate(back_edge, "greeting")
        if heading(capture("05-back-to-connection-choices")) != connect:
            raise AssertionError("Back from Wi-Fi options did not restore the initial connection choices")

        navigate((233, 407), "make-it-yours")
        buttons = heading(capture("06-guide-buttons-after-later"))
        tap(next_edge)
        time.sleep(1.4)
        if heading(capture("07-guide-touch")) == buttons:
            raise AssertionError("Guide Buttons Next did not reach the next guide page")
        tap(back_edge)
        time.sleep(1.4)
        if heading(device.frame()[0]) != buttons:
            raise AssertionError("Guide Back did not restore the initial Buttons page")
        navigate((233, 407), "codex-choice")
        capture("08-optional-codex-connection")
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        capture("09-guide-thanks")
        navigate((233, 407), "companion-idle")
        capture("10-finished-offline")
        print(f"Fresh Welcome, Wi-Fi Back, Later and guide completion passed. Native screenshots: {directory}",
              flush=True)
        return
    wait_route("codex-choice")
    time.sleep(1.4)
    # S23 has a lower title to leave room for Cody. Never compare pixels in the animated viewport.
    def codex_choice_title(image):
        return image.crop((100, 224, 366, 264)).tobytes()

    if mode == "--codex-choice":
        choice = capture("01-codex-choice")
        for label, (_, y) in (("Connect", CODEX_CHOICE_CONNECT), ("Not now", CODEX_CHOICE_NOT_NOW)):
            dark, light = choice.crop((147, y - 11, 319, y + 12)).convert("L").getextrema()
            if light - dark < 64:
                raise AssertionError(f"{label} is missing from its visible S23 control")
        navigate(CODEX_CHOICE_CONNECT, "connect-codex")
        failed = capture("02-connect-without-wifi")
        if codex_choice_title(failed) == codex_choice_title(choice):
            raise AssertionError("Connect did not leave S23 to show connection recovery")
        navigate(back, "codex-choice")
        if codex_choice_title(capture("03-back-to-codex-choice")) != codex_choice_title(choice):
            raise AssertionError("Back from connection recovery did not restore S23")
        navigate(back, "make-it-yours")
        capture("04-back-to-guide")
        navigate(next_edge, "codex-choice")
        if codex_choice_title(capture("05-guide-next-to-codex-choice")) != codex_choice_title(choice):
            raise AssertionError("Next from the guide did not return to S23")
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        if codex_choice_title(capture("06-thanks-after-not-now")) == codex_choice_title(choice):
            raise AssertionError("Not now did not advance to Thanks")
        navigate((233, 407), "companion-idle")
        capture("07-home-after-not-now")
        print(f"S23 Connect, Back, Not now and first-run finish passed. Native screenshots: {directory}",
              flush=True)
        return
    if mode == "--codex-choice-ready":
        choice = capture("01-codex-choice-before-ready")
        snapshot = device.read_snapshot()
        snapshot["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        device.apply_snapshot(snapshot)
        offset = log.stat().st_size
        device.prepare_notice_source()
        wait_route("make-it-yours", offset)
        time.sleep(1.4)
        if codex_choice_title(capture("02-thanks-after-ready")) == codex_choice_title(choice):
            raise AssertionError("A retained READY left the first-run choice on screen")
        with log.open("rb") as stream:
            stream.seek(offset)
            if b"Atlas route entered: connect-codex" in stream.read():
                raise AssertionError("A retained READY entered pairing again")
        navigate((233, 407), "companion-idle")
        capture("03-home-after-ready")
        print(f"S23 continued automatically after retained READY. Native screenshots: {directory}", flush=True)
        return
    if mode == "--status-icons-idle":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        snapshot = device.read_snapshot()
        snapshot["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        device.apply_snapshot(snapshot)
        device.boot()
        time.sleep(1.5)
        navigate((233, 138), "make-it-yours")

        # Each band contains one complete production icon and excludes the perimeter.
        icon_regions = ((171, 38, 200, 61), (221, 38, 246, 61), (267, 38, 295, 61))
        back_region = (28, 218, 53, 248)
        ring_region = (209, 0, 257, 6)

        # frame: Retired native screenshot; bounds: one overlay or permanent control.
        # Returns the contrast between the darkest and brightest luma in that region.
        def contrast(frame, bounds):
            dark, light = frame.crop(bounds).convert("L").getextrema()
            return light - dark

        tap((233, 105))  # Inert Preferences heading. The route must stay open.
        touched_at = time.monotonic()
        time.sleep(0.55)
        active = capture("01-status-after-touch")
        if min(contrast(active, region) for region in icon_regions) < 48:
            raise AssertionError("Touch did not make the battery, Wi-Fi and Codex glyphs visible")
        if contrast(active, back_region) < 48 or contrast(active, ring_region) < 20:
            raise AssertionError("The Preferences Back control or perimeter was missing before the timeout")

        time.sleep(max(0, touched_at + 8.2 - time.monotonic()))
        before_expiry = capture("02-status-at-eight-seconds")
        if min(contrast(before_expiry, region) for region in icon_regions) < 48:
            raise AssertionError("The status strip disappeared before ten seconds")
        reference = tuple(contrast(active, region) for region in icon_regions)

        # name: Native framebuffer evidence name.
        # timeout: Maximum wall time in which at least one intermediate opacity must retire.
        # Raises when the strip jumps directly between its two endpoints.
        def capture_fade(name, timeout):
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                frame, revision = device.frame()
                if revision > 0 and all(0.10 < contrast(frame, region) / full < 0.90
                                        for region, full in zip(icon_regions, reference)):
                    frame.save(directory / f"{name}.png")
                    return
                time.sleep(0.015)
            raise AssertionError(f"No intermediate brightness in native {name} frames")

        time.sleep(max(0, touched_at + 9.75 - time.monotonic()))
        capture_fade("02b-status-fading-out", 1.2)
        time.sleep(max(0, touched_at + 10.9 - time.monotonic()))
        expired = capture("03-status-hidden-after-ten-seconds")
        if max(contrast(expired, region) for region in icon_regions) > 12:
            raise AssertionError("The whole status strip stayed visible after ten seconds")
        if heading(expired) != heading(active):
            raise AssertionError("Status inactivity navigated away from Preferences")
        if contrast(expired, back_region) < 48 or contrast(expired, ring_region) < 20:
            raise AssertionError("The status timeout hid Back or the perimeter")

        from cody_native_snapshot import checked

        imu = device.api.cody_host_simulated_imu_sample
        imu.argtypes, imu.restype = [ctypes.c_int64, ctypes.c_float], ctypes.c_int
        checked("old rotation", imu(device.monotonic_us() - 1_000_000, 7.0))
        time.sleep(0.55)
        if max(contrast(device.frame()[0], region) for region in icon_regions) > 12:
            raise AssertionError("An old rotation sample woke the icons")
        checked("stationary gyro noise", imu(device.monotonic_us(), 0.3))
        time.sleep(0.55)
        if max(contrast(device.frame()[0], region) for region in icon_regions) > 12:
            raise AssertionError("Stationary IMU noise woke the icons")

        rotated_at = device.monotonic_us()
        checked("modest fresh rotation", imu(rotated_at, 7.0))
        capture_fade("03b-status-fading-in-on-motion", 1.1)
        time.sleep(0.55)
        rotated = capture("03c-status-restored-on-motion")
        if heading(rotated) != heading(active) or min(contrast(rotated, region) for region in icon_regions) < 48:
            raise AssertionError("Modest fresh rotation did not restore icons on the same page")
        # Republishing the same measurement cannot restart the ten-second clock.
        time.sleep(max(0, (rotated_at + 9_500_000 - device.monotonic_us()) / 1_000_000))
        checked("repeated rotation", imu(rotated_at, 7.0))
        time.sleep(max(0, (rotated_at + 10_900_000 - device.monotonic_us()) / 1_000_000))
        if max(contrast(device.frame()[0], region) for region in icon_regions) > 12:
            raise AssertionError("A repeated motion sample extended the inactivity timeout")

        device.touch(True, 233, 105)
        try:
            capture_fade("03d-status-fading-in-on-touch", 1.1)
        finally:
            device.touch(False, 0, 0)
        time.sleep(0.55)
        restored = capture("04-status-restored-on-touch")
        if heading(restored) != heading(active) or min(contrast(restored, region) for region in icon_regions) < 48:
            raise AssertionError("A new touch did not restore the status icons in Preferences")
        print(f"Status icons faded after ten idle seconds, returned on fresh motion and touch, and ignored "
              f"old readings and sensor noise. Native screenshots: {directory}", flush=True)
        return
    if mode == "--live-counters":
        from cody_live_counter_flow import exercise_live_counters
        exercise_live_counters(device, directory, navigate, capture, heading, tap, swipe, CODEX_CHOICE_NOT_NOW)
        return
    if event_audio:
        exercise_event_playback(device, directory, audio_mode, navigate, capture)
        return
    if notice_audio:
        from cody_native_snapshot import checked
        from cody_studio_audio import AudioProbe

        quiet = mode == NOTICE_AUDIO_CASES[0]
        sample = device.read_snapshot()
        # Both cases keep the same enabled 22:00–07:00 schedule and Sounds.
        sample["clock"] = {"epoch_seconds": int(datetime(2026, 11, 15, 23 if quiet else 12,
                                                          tzinfo=timezone.utc).timestamp()),
                           "utc_offset_minutes": 0}
        device.apply_snapshot(sample)
        configure = device.api.cody_host_studio_prepare_notice_audio
        configure.argtypes, configure.restype = [ctypes.c_uint32], ctypes.c_int
        checked("notice audio policy", configure(int(quiet)))
        if device.audio_status() != {"mode": "test-probe", "attempted": True, "backend_result": 0}:
            raise AssertionError("The native PCM sink did not initialize")

        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        sample = device.read_snapshot()
        sample["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        device.apply_snapshot(sample)
        device.prepare_notice_source()

        query_pcm, query_playback = device.api.cody_host_audio_test_snapshot, device.api.cody_host_audio_test_playback
        query_pcm.argtypes, query_pcm.restype = [ctypes.POINTER(AudioProbe), ctypes.c_size_t], ctypes.c_int
        query_playback.argtypes, query_playback.restype = [ctypes.POINTER(PlaybackProbe), ctypes.c_size_t], ctypes.c_int

        # No parameters: observe the cumulative effective PCM accepted by the native sink.
        # Raises the original driver error or a probe ABI mismatch.
        def pcm():
            receipt = AudioProbe()
            checked("notification PCM observation", query_pcm(ctypes.byref(receipt), ctypes.sizeof(receipt)))
            if receipt.abi != 1 or receipt.size != ctypes.sizeof(receipt):
                raise AssertionError("Native notification PCM probe ABI mismatch")
            return receipt

        time.sleep(1.3)  # Let initial networking sounds finish before observing the notice.
        home = capture("01-home-before-notice")
        first_probe = pcm()
        time.sleep(0.35)
        baseline = pcm()
        if baseline.frames != first_probe.frames:
            raise AssertionError("The PCM sink was still receiving setup audio before the notice")
        request_id = device.publish_notice()
        unread = {"request_id": request_id, "unread": True, "selected": False}
        if not request_id or device.notice_state() != unread:
            raise AssertionError("The simulated PC did not publish the original unread notice")

        played_notice = False
        deadline = time.monotonic() + 1.45
        while time.monotonic() < deadline:
            receipt = PlaybackProbe()
            checked("notification playback observation",
                    query_playback(ctypes.byref(receipt), ctypes.sizeof(receipt)))
            if receipt.abi != 1 or receipt.size != ctypes.sizeof(receipt) or receipt.state == 3:
                raise AssertionError(f"Unexpected native playback observation: {receipt.last_error:#x}")
            if receipt.data_valid and not receipt.data_stale and receipt.cue_id == NOTICE_CUE_ID:
                played_notice = True
            time.sleep(0.025)
        after_notice = pcm()
        reaction = capture("02-cody-reacts")
        caption = (74, 327, 393, 374)
        if reaction.crop(caption).tobytes() == home.crop(caption).tobytes():
            raise AssertionError("The original notice did not produce a visible Cody reaction")
        if not quiet and (not played_notice or after_notice.nonzero_frames <= baseline.nonzero_frames):
            raise AssertionError("The positive control did not produce the authored Notice sound")

        navigate((233, 245), "codex-notice")
        if device.notice_state() != {**unread, "selected": True}:
            raise AssertionError("Cody did not open the same unread notification")
        detail = capture("03-same-notice-detail")
        if heading(detail) == heading(reaction):
            raise AssertionError("The notice tap did not render a detail heading")
        tap(back_edge)
        time.sleep(1.4)
        returned = capture("04-back-to-home")
        # Home animates stars through the usual title crop. Identify its full-size
        # portrait using the bright central silhouette instead of matching a static frame.
        portrait = (120, 128, 346, 335)
        home_pixels, returned_pixels = (
            {index for index, luma in enumerate(frame.crop(portrait).convert("L").tobytes()) if luma >= 96}
            for frame in (home, returned)
        )
        left_chord = (15, 199, 63, 269)
        if (len(home_pixels & returned_pixels) * 4 < len(home_pixels | returned_pixels) * 3
                or len(home_pixels) < 10000 or returned.crop(left_chord).tobytes() != home.crop(left_chord).tobytes()
                or device.notice_state() != {**unread, "selected": True}):
            raise AssertionError("Back did not restore the full-size Home and retain the same unread notice")
        final_probe = pcm()
        if quiet and (played_notice or final_probe.frames != baseline.frames
                      or final_probe.nonzero_frames != baseline.nonzero_frames):
            raise AssertionError(f"Quiet Hours emitted {final_probe.frames - baseline.frames} PCM frames")
        print(f"Native Notice at {'23:00' if quiet else '12:00'} passed: "
              f"{after_notice.nonzero_frames - baseline.nonzero_frames} nonzero PCM frames on arrival, "
              f"{final_probe.frames - baseline.frames} PCM frames through Back. "
              f"Native screenshots: {directory}", flush=True)
        return
    if touch_voice:
        from cody_native_voice import NativeVoiceFixture
        from verify_cody_studio_conversation import wait_for

        navigate((316, 311), "make-it-yours")
        navigate((233, 407), "companion-idle")

        # Every page transition is driven by a real BSP touch. The comparison uses the
        # retired heading, excluding the animated ribbon, status ring and clock.
        def open_page(point, label):
            old = heading(device.frame()[0])
            tap(point)
            time.sleep(1.3)
            if heading(device.frame()[0]) == old:
                raise AssertionError(f"{label} did not open from the touch at {point}")

        def open_behavior():
            device.boot()
            time.sleep(1.3)
            navigate((233, 138), "make-it-yours")
            open_page((233, 274), "Behavior")

        def change_sounds(enabled):
            offset = log.stat().st_size
            tap((233, 274))  # Dictation, Shake, Sounds on the first Behavior page.
            message = b"User sounds admission " + (b"enabled" if enabled else b"disabled")
            deadline = time.monotonic() + 4
            while time.monotonic() < deadline:
                with log.open("rb") as stream:
                    stream.seek(offset)
                    if message in stream.read():
                        return
                time.sleep(.08)
            raise AssertionError(f"Behavior did not set Sounds to {enabled}")

        open_behavior()
        change_sounds(False)
        before_enable = log.stat().st_size
        fixture = NativeVoiceFixture(device)
        try:
            with log.open("rb") as stream:
                stream.seek(before_enable)
                if b"User sounds admission enabled" in stream.read():
                    raise AssertionError("Enabling the simulated microphone changed Sounds")
            time.sleep(.3)
            change_sounds(True)

            # Probe the opaque caption pixels inside the actual retired button slots.
            # The ribbon ends above these regions. A single Stop replaces both Send and Cancel.
            def actions_visible(two):
                image = device.frame()[0].convert("L")
                lit = lambda y: image.crop((109, y - 10, 357, y + 11)).getextrema()[1] > 128
                return lit(280) and lit(347) if two else lit(294) and not lit(347)

            for mode, choice in (("ask", 280), ("live", 347)):
                if mode == "live":
                    time.sleep(3.3)  # Let the firmware retire its terminal result and show the dashboard.
                    open_behavior()
                open_page(next_edge, "Wake & idle")
                open_page((233, 274), "Audio")
                open_page((291, 350), "Voice tools")
                capture(mode + "-voice-tools")
                tap((233, choice))
                wait_for(fixture, mode + " admitted from the display",
                         lambda: fixture.state()[0] == 1 and fixture.receiver.latest.mode == mode
                         and actions_visible(True), 12)
                capture(mode + "-listening")
                if mode == "ask":
                    wait_for(fixture, "Ask captured enough input to expose Stop",
                             lambda: len(fixture.receiver.latest.phrase) >= 64000)
                    tap((233, 280))  # Send.
                    wait_for(fixture, "Ask single Stop control",
                             lambda: fixture.state()[0] in (2, 4) and actions_visible(False))
                    capture("ask-stop")
                    tap((233, 294))
                    terminal = 6  # Cancelled.
                else:
                    tap((233, 280))  # Finish.
                    terminal = 5  # Delivered.
                wait_for(fixture, mode + " terminal state after touch",
                         lambda: fixture.state() == (terminal, False))
            print(f"Retired touch controls passed for Ask -> Send -> Stop and Live -> Finish. Frames: {directory}",
                  flush=True)
        finally:
            fixture.close()
        return

    if test_voice:
        from cody_native_snapshot import checked
        from cody_studio_audio import AudioProbe

        query = device.api.cody_host_audio_speech_status
        query.argtypes = [ctypes.POINTER(ctypes.c_uint32)] * 4 + [ctypes.POINTER(ctypes.c_int32)]
        query.restype = ctypes.c_int

        def speech():
            fields = [ctypes.c_uint32() for _ in range(4)] + [ctypes.c_int32()]
            checked("Firmware speech observation", query(*(ctypes.byref(field) for field in fields)))
            return tuple(field.value for field in fields)

        def pcm():
            receipt = AudioProbe()
            native_pcm = device.api.cody_host_audio_test_snapshot
            native_pcm.argtypes, native_pcm.restype = [ctypes.POINTER(AudioProbe), ctypes.c_size_t], ctypes.c_int
            checked("Test voice PCM observation", native_pcm(ctypes.byref(receipt), ctypes.sizeof(receipt)))
            if receipt.abi != 1 or receipt.size != ctypes.sizeof(receipt):
                raise AssertionError("Native Test voice audio probe ABI mismatch")
            return receipt

        if device.audio_status() != {"mode": audio_mode, "attempted": True, "backend_result": 0}:
            raise AssertionError(f"The native audio backend did not initialize: {device.audio_status()}")
        if speech()[1] != 1:  # SpeechState::Idle
            raise AssertionError("The firmware synthesis worker did not initialize")
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        device.boot()
        time.sleep(1.3)
        navigate((233, 138), "make-it-yours")
        for point in ((233, 274), next_edge, next_edge):
            previous = heading(device.frame()[0])
            tap(point)
            time.sleep(1.3)
            if heading(device.frame()[0]) == previous:
                raise AssertionError(f"Settings did not open the next Behavior page at {point}")
        alerts = device.frame()[0]
        tap((233, 274))  # Counter mode, Quiet hours, then Read aloud.
        time.sleep(1.3)
        initial = device.frame()[0]
        if heading(initial) == heading(alerts):
            raise AssertionError("Read aloud did not open from Alerts & voice")

        # enabled: Requested state of the same user Sounds setting used by the native mixer.
        # Raises if the change did not reach that owner or the visible switch value did not change.
        def set_sounds(enabled):
            offset = log.stat().st_size
            tap((233, 216))
            token = b"User sounds admission " + (b"enabled" if enabled else b"disabled")
            deadline = time.monotonic() + 4
            while time.monotonic() < deadline:
                with log.open("rb") as stream:
                    stream.seek(offset)
                    if token in stream.read():
                        return
                time.sleep(0.08)
            raise AssertionError(f"The Read aloud Sounds row did not set Sounds to {enabled}")

        set_sounds(False)
        time.sleep(1.3)
        off = capture("01-test-voice-sounds-off")
        value_area = (132, 219, 374, 241)
        if off.crop(value_area).tobytes() == initial.crop(value_area).tobytes():
            raise AssertionError("Sounds off was not reflected in the visible value")
        disabled_speech = speech()
        disabled_frames = pcm().frames if voice_probe else None
        tap((233, 273))
        time.sleep(1.25)
        disabled_touch = capture("02-disabled-test-voice-touch")
        if (speech() != disabled_speech or (voice_probe and pcm().frames != disabled_frames) or
                disabled_touch.crop((90, 241, 376, 363)).tobytes() != off.crop((90, 241, 376, 363)).tobytes()):
            raise AssertionError("Test voice changed the disabled state or submitted audio with Sounds off")

        set_sounds(True)
        time.sleep(1.3)  # Discard feedback from the setting change before measuring the tap.
        on = capture("03-test-voice-sounds-on")
        if on.crop(value_area).tobytes() == off.crop(value_area).tobytes():
            raise AssertionError("Sounds on was not reflected in the visible value")
        if on.crop((91, 300, 375, 372)).tobytes() == off.crop((91, 300, 375, 372)).tobytes():
            raise AssertionError("Read aloud did not replace the Sounds-off guidance")
        before = pcm() if voice_probe else None
        tap((233, 273))
        deadline = time.monotonic() + 10
        captured_playing = False
        while time.monotonic() < deadline:
            request, state, samples, sample_rate, error = speech()
            if request > disabled_speech[0]:
                if state == 5 and not captured_playing:  # SpeechState::Playing
                    capture("04-test-voice-playing")
                    captured_playing = True
                if state >= 6:
                    break
            time.sleep(0.03)
        if request <= disabled_speech[0] or state != 6 or error != 0 or samples == 0 or sample_rate != 22050:
            raise AssertionError(f"Firmware Test voice did not complete: {speech()}")
        if not captured_playing:
            raise AssertionError("The native Playing state did not reach the simulator")
        if voice_probe:
            after = pcm()
            if after.nonzero_frames <= before.nonzero_frames or after.frames <= before.frames:
                raise AssertionError("Synthesized speech never produced nonzero PCM at the codec boundary")
            if not after.truncated:
                save_native_pcm(device, directory / "test-voice.wav", before, after)
        time.sleep(0.25)
        capture("05-test-voice-completed")
        if voice_probe:
            exercise_stream_gap_and_discard(device, pcm)

        tap(back_edge)
        time.sleep(1.25)
        if heading(capture("06-back-to-alerts-and-voice")) != heading(alerts):
            raise AssertionError("Read aloud Back did not restore the same Alerts & voice menu")
        print(f"Native Test voice passed via {audio_mode}: {samples} synthesized samples at {sample_rate} Hz. "
              f"Sounds off produced no speech request{' or PCM' if voice_probe else ''}. "
              f"Native screenshots: {directory}", flush=True)
        return
    if mode == "--counter-pin":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")

        def double_tap_counter():
            """Deliver two stationary touches inside the Counter content, in one gesture window."""
            for _ in range(2):
                device.touch(True, 233, 255)
                time.sleep(0.12)
                device.touch(False, 0, 0)
                time.sleep(0.10)
            time.sleep(0.55)

        swipe((330, 233), (130, 233))
        time.sleep(1.25)
        context = capture("01-context-before-pin")
        double_tap_counter()
        pinned = capture("02-counter-pin-confirmation")
        confirmation = (90, 61, 376, 82)
        if pinned.crop(confirmation).tobytes() == context.crop(confirmation).tobytes():
            raise AssertionError("Pin did not show an on-screen confirmation")
        swipe((325, 235), (140, 235))
        time.sleep(1.1)
        if heading(capture("03-swipe-keeps-pinned-context")) != heading(context):
            raise AssertionError("A casual swipe moved the pinned Counter page")
        device.boot()
        time.sleep(1.25)
        tap((316, 236))
        time.sleep(1.25)
        if heading(capture("04-boot-menu-opens-pinned-counter")) != heading(context):
            raise AssertionError("BOOT Counters did not open the pinned page")

        device.boot()
        time.sleep(1.3)
        pinned_menu = capture("04a-boot-from-pinned-counter")
        labels = menu_labels(pinned_menu)
        if not all(any(label) for label in labels):
            raise AssertionError("Pin blocked the BOOT menu")
        tap(BOOT_CODEX)
        time.sleep(1.4)
        codex = capture("04b-codex-from-pinned-counter")
        if menu_labels(codex) == labels or heading(codex) in (heading(context), heading(pinned_menu)):
            raise AssertionError("Pin blocked opening the Codex hub from BOOT")
        tap(back_edge)
        time.sleep(1.4)
        if menu_labels(capture("04c-back-from-codex-to-boot")) != labels:
            raise AssertionError("Codex Back did not restore BOOT over the pinned Counter")
        tap(back_edge)
        time.sleep(1.4)
        if heading(capture("04d-back-to-pinned-context")) != heading(context):
            raise AssertionError("Returning from Codex did not restore the pinned Counter page")
        swipe((325, 235), (140, 235))
        time.sleep(1.1)
        if heading(capture("04e-pin-still-active-after-codex")) != heading(context):
            raise AssertionError("The Codex visit cleared the Counter pin")

        double_tap_counter()
        capture("05-counter-unpin-confirmation")
        swipe((325, 235), (140, 235))
        time.sleep(1.25)
        if heading(capture("06-swipe-after-unpin")) == heading(context):
            raise AssertionError("The second double tap did not unlock Counter navigation")
        print(f"Counter pin survived BOOT, the Codex hub and Back. Double-tap Unpin restored navigation. "
              f"Native screenshots: {directory}",
              flush=True)
        return
    if mode == "--battery-events":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        power = device.api.cody_host_simulated_battery_set_charging
        power.argtypes, power.restype = [ctypes.c_int], ctypes.c_int
        if power(0):
            raise AssertionError("Could not start the native battery fixture on battery power")
        snapshot = device.read_snapshot()
        snapshot["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        device.apply_snapshot(snapshot)
        device.prepare_notice_source()

        # The first Counter page has no readable battery notice at 75%.
        counter = capture("01-counter-before-event")
        page_marks = (215, 430, 252, 444)
        counter_page = counter.crop(page_marks).tobytes()
        request_id = device.publish_notice()
        time.sleep(0.7)
        before = capture("02-cody-presents-notice")
        event_caption = (74, 327, 393, 374)
        if before.crop(event_caption).tobytes() == counter.crop(event_caption).tobytes():
            raise AssertionError("The new notice did not show Cody's tappable reaction")

        snapshot["battery"]["level_percent"] = 50
        device.apply_snapshot(snapshot)
        time.sleep(0.65)
        half = capture("03-50-percent-keeps-cody-notice")
        if half.crop(event_caption).tobytes() != before.crop(event_caption).tobytes():
            raise AssertionError("A 50% reading replaced the Codex notice before its dwell ended")
        navigate((233, 245), "codex-notice")
        if device.notice_state() != {"request_id": request_id, "unread": True, "selected": True}:
            raise AssertionError("Tapping Cody after the battery change did not open the same notice")
        capture("04-same-codex-notice")
        tap(back_edge)
        time.sleep(1.4)
        returned = device.frame()[0]
        if returned.crop(page_marks).tobytes() != counter_page:
            raise AssertionError("Back from the event did not restore the Counter page")

        snapshot["battery"]["level_percent"] = 20
        device.apply_snapshot(snapshot)
        time.sleep(0.85)
        low = capture("05-cody-low-battery")
        notice_bounds = (122, 317, 344, 418)
        if low.crop(page_marks).tobytes() != counter_page or low.crop(notice_bounds).tobytes() == returned.crop(notice_bounds).tobytes():
            raise AssertionError("Cody did not show the low battery notice on the retained Counter page")
        if power(1):
            raise AssertionError("Could not publish the measured charging edge in the native simulator")
        time.sleep(0.7)
        charging = capture("06-cody-recharging")
        if (charging.crop(page_marks).tobytes() != counter_page or
                charging.crop(notice_bounds).tobytes() in
                (returned.crop(notice_bounds).tobytes(), low.crop(notice_bounds).tobytes())):
            raise AssertionError("Charging did not replace the low battery notice with its own reaction")
        time.sleep(5.5)
        resumed = capture("07-counter-after-recharge-reaction")
        if (resumed.crop(page_marks).tobytes() != counter_page or
                resumed.crop(notice_bounds).tobytes() != returned.crop(notice_bounds).tobytes()):
            raise AssertionError("The charging reaction outlived its dwell or changed the Counter page")

        print(f"50% preserves the same notice; 20% and charging retain the Counter page. Native screenshots: {directory}",
              flush=True)
        return
    if mode == "--battery-home":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        open_mascot_home()
        mascot_home = capture("01-mascot-home")
        snapshot = device.read_snapshot()
        snapshot["battery"]["level_percent"] = 10
        device.apply_snapshot(snapshot)
        time.sleep(1)
        low_home = capture("02-large-cody-low-battery")
        caption = (122, 325, 344, 389)
        if low_home.crop(caption).tobytes() == mascot_home.crop(caption).tobytes():
            raise AssertionError("Mascot Home did not show its own battery caption")
        print(f"Low battery shows a caption with the full-size Cody on Home. Native screenshots: {directory}", flush=True)
        return
    if mode == "--screensaver-loss":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        open_mascot_home(enable_screensaver=True)
        online = {"network": {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48},
                  "battery": {"level_percent": 75},
                  "clock": {"epoch_seconds": 1793792520, "utc_offset_minutes": 420}}
        device.apply_snapshot(online)
        deadline = time.monotonic() + 22
        while time.monotonic() < deadline:
            frame, _ = device.frame()
            date_edges = ((105, 305, 127, 343), (339, 305, 364, 343))
            if all(frame.crop(box).convert("L").getextrema()[1] > 160 for box in date_edges):
                break
            time.sleep(0.2)
        else:
            capture("01-expected-screensaver")
            raise AssertionError("The enabled globe and long local date did not appear after inactivity")
        saver = capture("01-idle-screensaver")

        offset = log.stat().st_size
        device.prepare_notice_source()
        wait_route("connected", offset)
        offset = log.stat().st_size
        device.apply_snapshot({**online, "network": {"connected": False, "ssid": "", "rssi": None}})
        wait_route("connection-lost", offset)
        time.sleep(1.4)
        recovered = capture("02-connection-loss-replaces-globe")
        dark, light = recovered.crop((28, 218, 53, 248)).convert("L").getextrema()
        if light - dark < 48 or heading(recovered) == heading(saver):
            raise AssertionError("The globe hid the lost connection and its Back control")
        navigate(retry, "pair-invitation")
        capture("03-network-list-from-screensaver-loss")
        navigate(back, "connection-lost")
        navigate(back, "companion-idle")
        capture("04-back-home")
        print(f"Wi-Fi loss replaces the active globe with Cody and working recovery controls. "
              f"Native screenshots: {directory}", flush=True)
        return
    if mode in ("--codex-loss", "--codex-loss-back", "--wifi-loss"):
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        open_mascot_home()
        device.apply_snapshot({"network": {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48},
                               "battery": {"level_percent": 75}, "clock": {"epoch_seconds": None,
                                                                            "utc_offset_minutes": None}})
        device.prepare_notice_source()
        time.sleep(1.0)
        ready_home = capture("01-ready-home")
        offset = log.stat().st_size
        if mode == "--wifi-loss":
            disconnected = device.read_snapshot()
            disconnected["network"] = {"connected": False, "ssid": "", "rssi": None}
            device.apply_snapshot(disconnected)
        # With Wi-Fi up, the one-shot READY ages in the real device worker.
        wait_route("connection-lost", offset)
        time.sleep(1.4)
        lost = capture("02-connection-lost")
        dark, light = lost.crop((28, 218, 53, 248)).convert("L").getextrema()
        if light - dark < 48 or len(lost.crop((162, 145, 304, 280)).getcolors(4096) or []) < 6:
            raise AssertionError("Lost connection did not render both its Back control and Cody portrait")
        if mode == "--wifi-loss":
            codex_icon = (266, 37, 297, 62)
            if lost.crop(codex_icon).tobytes() == ready_home.crop(codex_icon).tobytes():
                raise AssertionError("The Codex icon stayed connected after confirmed Wi-Fi loss")
            offset = log.stat().st_size
            navigate(retry, "pair-invitation")
            network_list = capture("03-first-tap-wifi-networks")
            if heading(network_list) == heading(lost):
                raise AssertionError("Choose a network did not replace the Wi-Fi loss screen")
            tap((233, 170))
            time.sleep(1.2)
            selected = capture("04-selected-wifi-network")
            if selected.crop((105, 308, 360, 356)).tobytes() == network_list.crop((105, 308, 360, 356)).tobytes():
                raise AssertionError("The first tap did not open the selectable network list")
            with log.open("rb") as stream:
                stream.seek(offset)
                if b"Atlas route entered: codex-code" in stream.read():
                    raise AssertionError("Wi-Fi recovery opened a Codex setup error before scanning")
            navigate(back, "connection-lost")
            if heading(capture("05-back-to-wifi-loss")) != heading(lost):
                raise AssertionError("Back from Wi-Fi did not return to the correct recovery screen")
            navigate(back, "companion-idle")
            capture("06-back-to-home")
            print(f"Wi-Fi loss opens the network list in one tap and Back restores Home. Native screenshots: {directory}",
                  flush=True)
            return
        if mode == "--codex-loss-back":
            navigate(back, "companion-idle")
            home = capture("03-offline-home")
            if home.crop((28, 218, 53, 248)).tobytes() == lost.crop((28, 218, 53, 248)).tobytes():
                raise AssertionError("Back did not remove the disconnect scene")
        else:
            navigate(retry, "looking-for-pc")
            capture("03-waiting-for-pc")
            confirm = device.api.cody_host_studio_confirm_pc
            confirm.argtypes, confirm.restype = [ctypes.c_uint32], ctypes.c_int
            offset = log.stat().st_size
            error = confirm(1)  # The existing fixture requires the original retained discovery attempt.
            if error:
                raise AssertionError(f"Retry did not resume the original retained pairing: {error:#x}")
            wait_route("connected", offset)
            time.sleep(1.0)
            capture("04-pc-reconnected")
        print(f"Expired READY and {mode} passed. Native screenshots: {directory}", flush=True)
        return
    if mode == "--wifi-password":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        device.boot()
        time.sleep(1.5)
        navigate((233, 138), "make-it-yours")
        navigate((233, 156), "setup-menu")
        navigate((318, 219), "pair-invitation")
        capture("00-wifi-setup-from-settings")
        tap((233, 359))
        time.sleep(1.4)
        wifi_row = (233, 170)
        enter_password = (233, 346)
        confirm = (233, 404)
        letter_keys = ([(x, 174) for x in (66, 149, 232, 315, 398)] +
                       [(x, 226) for x in (95, 187, 279, 371)] +
                       [(x, 278) for x in (76, 155, 234, 313)])
        number_keys = [(x, y) for y in (170, 213, 256) for x in (115, 232, 349)] + [(233, 299)]
        symbol_keys = [(x, y) for y in (174, 226) for x in (95, 187, 279, 371)] + letter_keys[9:]
        next_page, shift, numbers, symbols = (394, 278), (166, 347), (231, 347), (297, 347)

        def key(point):
            """Give the firmware time to retire the previous contact before the next press."""
            tap(point)
            time.sleep(0.17)

        field_matches = password_field_matcher()

        # first_visit: Capture the original list, selected row and new keyboard for the user.
        # Raises if selection admits another row tap instead of the explicit password action.
        def selected_keyboard(first_visit=False):
            icon = (103, 153, 136, 188)
            action = (109, 326, 357, 366)
            before = capture("00a-wifi-networks") if first_visit else device.frame()[0]
            key(wifi_row)
            time.sleep(0.3)
            selected = capture("00b-enter-password-available") if first_visit else device.frame()[0]
            if selected.crop(icon).tobytes() == before.crop(icon).tobytes():
                raise AssertionError("First tap did not select the scanned WPA2 network")
            if selected.crop(action).tobytes() == before.crop(action).tobytes():
                raise AssertionError("Selecting a network did not offer Enter password")
            if first_visit:
                key(wifi_row)
                if device.frame()[0].crop(action).tobytes() != selected.crop(action).tobytes():
                    raise AssertionError("Tapping the selected row replaced its Enter password action")
            key(enter_password)
            time.sleep(0.45)
            if first_visit:
                return capture("00c-keyboard-after-enter-password")
            return device.frame()[0]

        if not field_matches(selected_keyboard(first_visit=True), ""):
            raise AssertionError("Enter password did not open an empty native field with a visible cursor")
        draft = ""
        verify_short_submissions = False

        def check_draft():
            """Wait for the native scanout to contain the exact expected plaintext glyphs."""
            deadline = time.monotonic() + 2.5
            while time.monotonic() < deadline:
                if field_matches(device.frame()[0], draft):
                    return
                time.sleep(0.08)
            raise AssertionError(f"Native password field does not show the expected {len(draft)}-character input")

        def enter(character, point):
            nonlocal draft
            key(point)
            draft += character
            check_draft()
            if verify_short_submissions and len(draft) < 8:
                key(confirm)
                check_draft()
                if device.read_snapshot()["network"]["connected"]:
                    raise AssertionError("Connect admitted a short WPA2 password")

        def letters(text, group):
            for character in text:
                enter(character, letter_keys[group.index(character)])

        def digits(text):
            for character in text:
                enter(character, number_keys["1234567890".index(character)])

        lower_first, lower_last = "abcdefghijklm", "nopqrstuvwxyz"
        letters("calm", lower_first)
        capture("01-letters-a-m")
        key(next_page)
        letters("sun", lower_last)
        capture("02-letters-n-z")
        key(shift)
        letters("SUN", lower_last.upper())
        capture("03-capitals")
        key(numbers)
        digits("4242")
        capture("04-numbers")
        key(shift)
        letters("blackbeachcafebell", lower_first)
        key(symbols)
        enter("!", symbol_keys[0])
        key(next_page)
        enter("/", symbol_keys[2])
        key(next_page)
        enter(" ", symbol_keys[8])
        enter("^", symbol_keys[4])
        key((376, 347))
        draft = draft[:-1]
        check_draft()
        enter("~", symbol_keys[6])
        capture("05-symbols-long-password")

        # Back discards the long draft. Read the cleared field before any new key is pressed.
        key((84, 347))
        time.sleep(0.35)
        capture("06-back-to-networks")
        if not field_matches(selected_keyboard(), ""):
            raise AssertionError("Back retained the previous password after reopening this network")
        draft = ""
        verify_short_submissions = True

        # Only this public simulator fixture can be admitted by the seeded WPA2 access point.
        key(shift)
        letters("C", lower_first.upper())
        key(shift)
        key(next_page)
        letters("o", lower_last)
        key(next_page)
        letters("d", lower_first)
        key(next_page)
        letters("y", lower_last)
        key(next_page)
        key(shift)
        letters("D", lower_first.upper())
        key(shift)
        letters("em", lower_first)
        key(next_page)
        letters("o", lower_last)
        key(numbers)
        digits("42")
        if device.read_snapshot()["network"]["connected"]:
            raise AssertionError("Wi-Fi connected before the completed password was submitted")
        before_connect = log.stat().st_size
        key(confirm)
        deadline = time.monotonic() + 12
        while time.monotonic() < deadline:
            network = device.read_snapshot()["network"]
            if network["connected"] and network["ssid"] == "SIM-CODY":
                break
            time.sleep(0.15)
        else:
            raise AssertionError("Connect did not authenticate with the synthetic WPA2 station")
        wait_route("companion-idle", before_connect)
        time.sleep(1.0)
        capture("07-connected-and-returned")
        print(f"BOOT Settings Wi-Fi, explicit Enter password, plaintext typing, Back, short-password recovery "
              f"and return to Home passed. Native screenshots: {directory}", flush=True)
        return
    if mode == "--notifications":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        device.apply_snapshot({"network": {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48},
                               "battery": {"level_percent": 75}, "clock": {"epoch_seconds": None,
                                                                           "utc_offset_minutes": None}})
        device.boot()
        time.sleep(1.5)
        menu = capture("01-boot-menu")
        device.prepare_notice_source()
        tap((151, 236))
        time.sleep(1.3)
        empty = capture("02-notifications-empty")
        if menu_labels(empty) == menu_labels(menu):
            raise AssertionError("BOOT Notifications did not open the native inbox")

        notice_id = device.publish_notice()
        if device.notice_state() != {"request_id": notice_id, "unread": True, "selected": False}:
            raise AssertionError("The seeded PC did not publish one unread notice")
        matching_id = device.publish_notice(matching_title=True)
        if not matching_id or matching_id == notice_id:
            raise AssertionError("The same-title fixture did not assign a distinct request ID")
        time.sleep(1.2)
        listed = capture("03-same-title-notices")
        caption_masks = []
        for y in (163, 241):  # Bold text lanes in the first and second 78-pixel rows.
            caption = listed.crop((121, y, 376, y + 25)).convert("L")
            caption_masks.append(caption.point(lambda luma: 255 if luma >= 120 else 0).tobytes())
        if not all(any(mask) for mask in caption_masks) or caption_masks[0] == caption_masks[1]:
            raise AssertionError("The two same-title notices do not show distinct readable captions")

        detail_bodies = []
        for row, expected_id in enumerate((notice_id, matching_id)):
            tap((233, 183 + row * 78))
            time.sleep(1.4)
            detail = capture(f"04-notice-{row + 1}-detail")
            expected_state = {"request_id": expected_id, "unread": True, "selected": True}
            if heading(detail) == heading(listed) or device.notice_state() != expected_state:
                raise AssertionError(f"Row {row + 1} did not open its exact unread detail")
            detail_bodies.append(detail.crop((102, 195, 364, 337)).tobytes())
            tap(back_edge)
            time.sleep(1.2)
            listed_again = capture(f"05-notice-{row + 1}-back-to-list")
            if heading(listed_again) != heading(listed) or device.notice_state() != expected_state:
                raise AssertionError(f"Back from row {row + 1} failed to return with the same notice unread")
        if detail_bodies[0] == detail_bodies[1]:
            raise AssertionError("The two exact notice IDs did not show different detail bodies")
        swipe((184, 260), (298, 260))
        time.sleep(1.3)
        returned_menu = capture("06-notifications-swipe-back-to-menu")
        if menu_labels(returned_menu) != menu_labels(menu):
            raise AssertionError("Notifications did not return to the same BOOT menu")

        tap(BOOT_ABOUT)
        time.sleep(1.3)
        widget = capture("07-about-dashboard-origin")
        if menu_labels(widget) == menu_labels(menu) or heading(widget) == heading(listed):
            raise AssertionError("BOOT About did not open its native dashboard widget")
        tap(next_edge)
        time.sleep(1.3)
        memory = capture("08-about-memory")
        if heading(memory) == heading(widget):
            raise AssertionError("About Next did not open the next page")
        # An ambiguous short About swipe may stay in place, but cannot open the inbox.
        swipe((210, 300), (256, 300))
        time.sleep(1.3)
        after_swipe = capture("09-about-after-short-swipe")
        if heading(after_swipe) != heading(memory):
            raise AssertionError("A short swipe unexpectedly left About")
        swipe((210, 300), (275, 300))
        time.sleep(1.3)
        if heading(capture("10-about-after-previous-swipe")) != heading(widget):
            raise AssertionError("An admitted right swipe did not return to About System")
        tap(back_edge)
        time.sleep(1.3)
        returned_menu = capture("11-about-back-to-menu")
        if menu_labels(returned_menu) != menu_labels(menu):
            raise AssertionError("About Back did not restore the BOOT menu")
        print(f"Both same-title notices opened their exact unread details; Back, BOOT return and About checks passed. "
              f"Native screenshots: {directory}", flush=True)
        return
    if mode == "--boot-menu":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")  # The Thanks page finishes through its footer.
        device.boot()
        time.sleep(1.5)
        initial_menu = capture("01-boot-menu")

        expected = menu_labels(initial_menu)
        if not all(any(label) for label in expected):
            raise AssertionError("BOOT did not present five enabled menu captions")
        for title, point in (("notifications", (151, 236)), ("counters", (316, 236)),
                             ("settings", (233, 138)), ("about", BOOT_ABOUT)):
            tap(point)
            time.sleep(1.6)
            child = (capture_mirrored_arrows(f"{title}-open") if title in ("settings", "counters")
                     else capture(f"{title}-open"))
            if menu_labels(child) == expected:
                raise AssertionError(f"The {title} button left the BOOT menu unchanged")
            if title == "counters":
                device.touch(True, *next_edge)
                time.sleep(0.6)
                if heading(device.frame()[0]) != heading(child):
                    raise AssertionError("Counters Next activated before touch release")
                device.touch(False, 0, 0)
                time.sleep(1.2)
                context = capture_mirrored_arrows("counters-context")
                tap(next_edge)
                time.sleep(1.2)
                model = capture("counters-model")
                headings = tuple(map(heading, (child, context, model)))
                if len(set(headings)) != 3:
                    raise AssertionError("Next did not traverse Weekly limit reset, Context and Model in offline Counters")
                if model.crop((413, 218, 438, 248)).convert("L").getextrema()[1] > 64:
                    raise AssertionError("Last Counters page still drew a right arrow in its side slot")
                assert_inert(next_edge)
                if heading(device.frame()[0]) != headings[2]:
                    raise AssertionError("A right-edge touch wrapped the last Counters page")
                device.touch(True, 164, 299)
                time.sleep(0.16)
                device.touch(True, 274, 299)
                time.sleep(0.16)
                device.touch(False, 0, 0)
                time.sleep(1.2)
                if heading(device.frame()[0]) != headings[1]:
                    raise AssertionError("Counters no longer accepts the existing right swipe to Context")
                tap(next_edge)
                time.sleep(1.2)
                if heading(device.frame()[0]) != headings[2]:
                    raise AssertionError("Counters Next did not reappear on Context after a swipe")
            if title == "settings":
                tap((356, 217))  # The label is on the left. The whole Display row must accept the tap.
                time.sleep(1.2)
                display = capture("settings-display-values")
                if heading(display) == heading(child):
                    raise AssertionError("The right side of the Display row did not open its settings")
                tap(back_edge)
                time.sleep(1.2)
                if heading(device.frame()[0]) != heading(child):
                    raise AssertionError("Back from Display did not return to Preferences")
                tap(next_edge)
                time.sleep(1.2)
                device_help = capture_mirrored_arrows("settings-device-help")
                tap(next_edge)
                time.sleep(1.2)
                extras = capture("settings-extras")
                headings = tuple(map(heading, (child, device_help, extras)))
                if len(set(headings)) != 3:
                    raise AssertionError("Next did not traverse all three Settings pages")
                assert_inert(next_edge)
                if heading(device.frame()[0]) != headings[2]:
                    raise AssertionError("A right-edge touch on Extras left the last Settings page")
                for previous in (headings[1], headings[0]):
                    tap(back_edge)
                    time.sleep(1.2)
                    if heading(device.frame()[0]) != previous:
                        raise AssertionError("Back did not restore the preceding Settings page")
            tap(back)
            time.sleep(1.3)
            returned = capture(f"{title}-back")
            if menu_labels(returned) != expected:
                raise AssertionError(f"Back from {title} did not restore all five BOOT menu labels")
            print(f"BOOT menu -> {title} -> BOOT menu via touch passed", flush=True)
        print(f"Menu navigation passed. Native screenshots: {directory}", flush=True)
        return
    if mode == "--settings-extras":
        from cody_native_snapshot import checked

        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        device.boot()
        time.sleep(1.5)

        # point: Exact released touch target in the current frame.
        # name: Evidence basename for the completed destination.
        # Raises the original touch or native capture error.
        def tap_frame(point, name):
            tap(point)
            time.sleep(1.25)
            return capture(name)

        preferences = tap_frame((233, 138), "01-preferences")
        device_help = tap_frame(next_edge, "02-device-and-help")
        extras = tap_frame(next_edge, "03-extras")
        if len({heading(preferences), heading(device_help), heading(extras)}) != 3:
            raise AssertionError("Settings Next did not traverse three distinct menu pages")
        if heading(tap_frame((233, 158), "04-third-party")) == heading(extras):
            raise AssertionError("Extras Third party did not open its own page")
        if heading(tap_frame(back_edge, "05-third-party-back-to-extras")) != heading(extras):
            raise AssertionError("Third party Back did not restore Extras")

        def has_next(image):
            dark, light = image.crop((413, 218, 438, 248)).convert("L").getextrema()
            return light - dark >= 48

        prices_row = (233, 216)
        unavailable = tap_frame(prices_row, "06-prices-unavailable")
        if heading(unavailable) == heading(extras) or has_next(unavailable):
            raise AssertionError("Unavailable prices did not open a terminal page")
        if heading(tap_frame(back_edge, "07-unavailable-back-to-extras")) != heading(extras):
            raise AssertionError("Unavailable prices Back did not restore Extras")

        publish = device.api.cody_host_studio_prepare_price_catalog
        publish.argtypes, publish.restype = [], ctypes.c_int
        checked("publish simulated model prices", publish())
        first = tap_frame(prices_row, "08-prices-first-page")
        prices_body = (93, 125, 374, 397)
        first_body = first.crop(prices_body).tobytes()
        if not has_next(first) or first_body == unavailable.crop(prices_body).tobytes():
            raise AssertionError("The first catalog page did not admit its visible Next")
        device.touch(True, *next_edge)
        time.sleep(0.45)
        if device.frame()[0].crop(prices_body).tobytes() != first_body:
            raise AssertionError("Prices advanced before Next was released")
        device.touch(False, 0, 0)
        time.sleep(1.25)
        terminal = capture("09-prices-last-page")
        terminal_body = terminal.crop(prices_body).tobytes()
        if has_next(terminal) or terminal_body == first_body:
            raise AssertionError("Next did not reach the last price list page")
        if tap_frame(next_edge, "10-terminal-next-is-inert").crop(prices_body).tobytes() != terminal_body:
            raise AssertionError("A hidden Next moved past the catalog boundary")
        detail = tap_frame((233, 211), "11-price-detail")
        if has_next(detail) or detail.crop(prices_body).tobytes() == terminal_body:
            raise AssertionError("The last model did not open its own detail")
        if tap_frame(back_edge, "12-detail-back-to-same-list").crop(prices_body).tobytes() != terminal_body:
            raise AssertionError("Price detail Back did not restore the exact page")
        swipe((130, 233), (330, 233))
        time.sleep(1.25)
        if capture("13-prices-previous-with-swipe").crop(prices_body).tobytes() != first_body:
            raise AssertionError("Prices previous swipe did not restore the exact first page")
        if heading(tap_frame(back_edge, "14-prices-back-to-extras")) != heading(extras):
            raise AssertionError("Prices list Back did not restore Extras")
        print(f"Settings Extras, Third party, prices Next, detail, swipe and Back passed. "
              f"Native screenshots: {directory}", flush=True)
        return
    if mode == "--settings-maintenance":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")
        device.boot()
        time.sleep(1.5)
        menu = capture("01-boot-menu")

        def tap_and_capture(point, name):
            tap(point)
            time.sleep(1.4)
            return capture(name)

        boot_about = tap_and_capture(BOOT_ABOUT, "02-boot-about")
        returned = tap_and_capture(back, "03-about-back-to-boot-menu")
        if heading(boot_about) == heading(menu) or menu_labels(returned) != menu_labels(menu):
            raise AssertionError("BOOT About did not open and return to the BOOT menu")

        preferences = tap_and_capture((233, 138), "04-preferences")
        device_help = tap_and_capture(next_edge, "05-device-and-help")
        if heading(preferences) == heading(device_help):
            raise AssertionError("Next did not open Device & help")

        settings_about = tap_and_capture((233, 332), "06-about-from-settings")
        if heading(settings_about) != heading(boot_about):
            raise AssertionError("Settings About did not open the same System page as BOOT About")
        returned = tap_and_capture(back_edge, "07-about-back-to-device-and-help")
        if heading(returned) != heading(device_help):
            raise AssertionError("About Back did not restore Device & help")

        # Stay on the safe side of each confirmation. The second row would change device state.
        cancel = (233, 278)
        factory_reset = (233, 216)
        reset = tap_and_capture(factory_reset, "08-factory-reset-confirmation")
        if heading(reset) == heading(device_help):
            raise AssertionError("Factory reset did not open its confirmation")
        assert_inert(next_edge)
        if heading(device.frame()[0]) != heading(reset):
            raise AssertionError("The right edge left the factory reset confirmation")
        returned = tap_and_capture(cancel, "09-reset-cancel-to-device-and-help")
        if heading(returned) != heading(device_help):
            raise AssertionError("Factory reset Cancel did not restore Device & help")

        tap_and_capture(factory_reset, "10-factory-reset-reopened")
        returned = tap_and_capture(back_edge, "11-reset-back-to-device-and-help")
        if heading(returned) != heading(device_help):
            raise AssertionError("Factory reset Back did not restore Device & help")

        restart = tap_and_capture((233, 158), "12-restart-confirmation")
        if heading(restart) in (heading(device_help), heading(reset)):
            raise AssertionError("Restart did not open its own confirmation")
        returned = tap_and_capture(cancel, "13-restart-cancel-to-device-and-help")
        if heading(returned) != heading(device_help):
            raise AssertionError("Restart Cancel did not restore Device & help")

        guide = tap_and_capture((233, 274), "14-replayed-guide")
        if heading(guide) == heading(device_help):
            raise AssertionError("Replay tutorial did not open the guide from Device & help")
        for _ in range(4):
            tap(next_edge)
            time.sleep(1.4)
            qr = device.frame()[0].crop((125, 125, 341, 341)).convert("L")
            if sum(qr.histogram()[240:]) > 14000:
                break
        else:
            raise AssertionError("Replay tutorial did not reach the project QR")
        tap((233, 233))
        time.sleep(0.8)
        thanks = tap_and_capture(next_edge, "15-replayed-guide-finish")
        if sum(thanks.crop((125, 125, 341, 341)).convert("L").histogram()[240:]) > 14000:
            raise AssertionError("The revealed QR arrow did not finish the tutorial")
        returned = tap_and_capture((233, 407), "16-replayed-guide-back-to-settings")
        if heading(returned) != heading(device_help):
            raise AssertionError("Replay tutorial did not finish in Device & help")
        print(f"Settings About, reset/restart confirmations and manual tutorial return passed. "
              f"Native screenshots: {directory}", flush=True)
        return
    if mode == "--codex-about":
        navigate(CODEX_CHOICE_NOT_NOW, "make-it-yours")
        navigate((233, 407), "companion-idle")

        # The clean fixture defaults to Counter mode. Choose a later page to catch a reset to page one.
        first_counter = heading(device.frame()[0])
        swipe((330, 233), (130, 233))
        time.sleep(1.4)
        counter_page = heading(capture("01-counter-origin"))
        if counter_page == first_counter:
            raise AssertionError("The default Counter home did not advance")

        device.boot()
        time.sleep(1.5)
        menu = capture("02-boot-menu")
        labels = menu_labels(menu)
        if not all(any(label) for label in labels):
            raise AssertionError("The BOOT menu did not show all five labels")

        device.touch(True, *BOOT_CODEX)
        time.sleep(0.5)
        if menu_labels(device.frame()[0]) != labels:
            raise AssertionError("Codex opened before the BOOT menu touch was released")
        device.touch(False, 0, 0)
        time.sleep(1.4)
        hub = capture("03-offline-codex-hub")
        hub_heading = heading(hub)
        if hub.crop((161, 85, 184, 116)).getbbox():
            raise AssertionError("The Codex menu painted artwork beside the centered heading")
        if menu_labels(hub) == labels or hub_heading in (heading(menu), counter_page):
            raise AssertionError("Codex did not open its hub in Counter mode")

        seen_headings = {hub_heading}
        for name, point in (("cody-now", (233, 179)), ("chats", (233, 229)),
                            ("active-tools", (233, 279)), ("notifications", (233, 329))):
            tap(point)
            time.sleep(1.4)
            child = capture(f"codex-{name}")
            child_heading = heading(child)
            if child_heading in seen_headings:
                raise AssertionError(f"Codex {name} did not open a distinct child page")
            seen_headings.add(child_heading)
            if name == "cody-now":
                portrait = child.crop((154, 148, 313, 291))
                if portrait.getcolors(5) is not None:
                    raise AssertionError("Cody now did not draw a recognizable native portrait")
            tap(back_edge)
            time.sleep(1.4)
            if heading(capture(f"codex-{name}-back")) != hub_heading:
                raise AssertionError(f"Back from Codex {name} did not return to the exact hub")

        snapshot = device.read_snapshot()
        snapshot["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        device.apply_snapshot(snapshot)
        device.prepare_notice_source()
        publish_build = device.api.cody_host_studio_publish_running_build
        publish_build.argtypes, publish_build.restype = [], ctypes.c_int
        if publish_build():
            raise AssertionError("Could not publish the isolated running build")
        tap((233, 179))
        time.sleep(1.4)
        now = capture("codex-cody-now-running-build")
        time.sleep(1.0)
        scrolling = capture("codex-cody-now-build-arguments")
        action_box = (116, 356, 375, 378)
        first_window = now.crop(action_box)
        next_window = scrolling.crop(action_box)
        if not first_window.getbbox() or not next_window.getbbox() or first_window.tobytes() == next_window.tobytes():
            raise AssertionError("The long build command did not scroll beneath Cody")
        tap((233, 396))
        time.sleep(1.4)
        detail = capture("codex-cody-now-command-details")
        if heading(detail) == heading(now) or detail.crop((90, 180, 375, 320)).getbbox() is None:
            raise AssertionError("Cody now Details did not open the running build")
        tap(back_edge)
        time.sleep(1.4)
        if heading(capture("codex-cody-now-back-from-details")) != heading(now):
            raise AssertionError("Back from activity did not restore Cody now")
        tap(back_edge)
        time.sleep(1.4)
        if heading(capture("codex-cody-now-back-to-hub")) != hub_heading:
            raise AssertionError("Back from live Cody now did not restore the Codex hub")

        tap(back_edge)
        time.sleep(1.4)
        if menu_labels(capture("04-codex-back-to-boot")) != labels:
            raise AssertionError("Back from the Codex hub did not return to the original BOOT menu")
        tap(back_edge)
        time.sleep(1.4)
        if heading(capture("05-boot-back-to-counter-origin")) != counter_page:
            raise AssertionError("Leaving BOOT after Codex did not restore the same Counter page")

        device.boot()
        time.sleep(1.5)
        tap(BOOT_ABOUT)
        time.sleep(1.4)
        about = {"system": heading(capture_mirrored_arrows("06-about-system"))}
        device.touch(True, *next_edge)
        time.sleep(0.5)
        if heading(device.frame()[0]) != about["system"]:
            raise AssertionError("About Next advanced before release")
        device.touch(False, 0, 0)
        time.sleep(1.4)
        about["memory"] = heading(capture_mirrored_arrows("07-about-memory"))
        for index, name in enumerate(("firmware", "vibeware"), start=8):
            tap(next_edge)
            time.sleep(1.4)
            about[name] = heading(capture_mirrored_arrows(f"{index:02}-about-{name}"))
        if len(set(about.values())) != len(about):
            raise AssertionError("About Next did not traverse all four pages with visible arrows")

        tap(next_edge)
        time.sleep(1.4)
        project = capture("10-about-project-qr")
        project_region = (114, 114, 352, 352)
        qr = project.crop(project_region)
        dark, light = qr.convert("L").getextrema()
        if dark > 40 or light < 210:
            raise AssertionError("About Next did not reach the high-contrast project QR")
        left = project.crop((28, 218, 53, 248)).convert("L").getextrema()
        right = project.crop((413, 218, 438, 248)).convert("L").getextrema()
        if left[1] - left[0] < 48 or right[1] - right[0] >= 48:
            raise AssertionError("The terminal About QR did not show only Back")
        assert_inert(next_edge)
        if device.frame()[0].crop(project_region).tobytes() != qr.tobytes():
            raise AssertionError("The disabled About edge changed the QR page")

        for name in reversed(about):
            tap(back_edge)
            time.sleep(1.4)
            if heading(capture(f"about-back-to-{name}")) != about[name]:
                raise AssertionError(f"About Back did not restore {name}")
        tap(back_edge)
        time.sleep(1.4)
        if menu_labels(capture("11-about-back-to-boot")) != labels:
            raise AssertionError("Leaving About did not restore the original BOOT menu")
        print(f"Counter-mode Codex, exact child and Counter Back, and About arrows passed. "
              f"Native screenshots: {directory}", flush=True)
        return
    if mode == "--bluetooth-start":
        def capture_qr(name):
            deadline = time.monotonic() + 12
            while time.monotonic() < deadline:
                image, revision = device.frame()
                tile = image.crop((89, 128, 377, 416)).convert("L")
                tones = tile.histogram()
                pixels = tile.width * tile.height
                # Both dark modules and the paper area must occupy much of the native tile.
                if (revision > 0 and image.size == (466, 466) and
                        sum(tones[:24]) >= pixels // 8 and sum(tones[232:]) >= pixels // 4):
                    image.save(directory / f"{name}.png")
                    return tile.tobytes()
                time.sleep(0.1)
            capture(f"{name}-missing")
            raise AssertionError(f"No native QR retired in the pairing tile for {name}")

        navigate(CODEX_CHOICE_CONNECT, "connect-codex")
        navigate(retry, "pair-invitation")
        capture("01-wifi-options")
        navigate((233, 304), "pair-invitation")
        bluetooth = heading(capture_mirrored_arrows("02-bluetooth-setup"))
        navigate((298, 337), "install-app")
        download = capture_qr("03-app-download-qr")
        assert_inert(next_edge)
        navigate(back_edge, "pair-invitation")
        if heading(capture_mirrored_arrows("04-back-to-bluetooth")) != bluetooth:
            raise AssertionError("Back from the download QR did not restore Bluetooth setup")
        navigate(next_edge, "pairing")
        pairing = capture_qr("05-bluetooth-session-qr")
        if pairing == download:
            raise AssertionError("Bluetooth Next kept the download QR instead of the session QR")
        navigate(back_edge, "pair-invitation")
        if heading(capture_mirrored_arrows("06-cancelled-back-to-bluetooth")) != bluetooth:
            raise AssertionError("Cancelling the pairing session did not restore Bluetooth setup")
        print(f"Bluetooth download, native Next, session QR and cancellation passed. Native screenshots: {directory}",
              flush=True)
        return
    capture("01-codex-choice")
    navigate(CODEX_CHOICE_CONNECT, "connect-codex")
    capture("02-connection-failed")
    time.sleep(12)
    idle = capture("03-connection-failed-after-inactivity")
    # The left chevron must remain visible even after transient status has faded.
    dark, light = idle.crop((28, 218, 53, 248)).convert("L").getextrema()
    if light - dark < 48:
        raise AssertionError("Back disappeared while the connection error was waiting")
    navigate(back, "codex-choice")
    capture("04-back-to-choice")
    navigate(CODEX_CHOICE_CONNECT, "connect-codex")
    navigate(retry, "pair-invitation")
    capture("05-wifi-setup")
    navigate((233, 304), "pair-invitation")  # Bluetooth instructions share the Wi-Fi menu's outer route.
    capture("06-bluetooth-setup")
    assert_inert((85, 232))  # Outside Back and both platform choices.
    navigate((298, 337), "install-app")  # Select Android in the instructions to open the download QR.
    capture("06b-download-qr")
    assert_inert(next_edge)  # This download QR has no forward navigation.
    tap((233, 233))  # QR initially hides its controls. A center tap reveals them.
    time.sleep(0.5)
    assert_inert(next_edge)
    navigate(back_edge, "pair-invitation")
    navigate(back_edge, "pair-invitation")
    tap((233, 359))
    time.sleep(1.4)
    networks = capture("07-wifi-networks")
    assert_inert((356, 170))  # A first tap at the far side of the Wi-Fi row only selects it.
    selected = capture("07b-wifi-network-selected")
    icon = (103, 153, 136, 188)
    if selected.crop(icon).tobytes() == networks.crop(icon).tobytes():
        raise AssertionError("The Wi-Fi row did not show its selected state")
    # The local list shares its outer route with setup. Only leaving the list re-enters Invitation05.
    navigate(back_edge, "pair-invitation")
    navigate(back, "connect-codex")
    # Check a second recovery from the same failure, away from the center of the button.
    navigate((125, 388), "pair-invitation")
    navigate(back, "connect-codex")
    # Restore the network while the failure stays on screen. The same retry must reach the PC service.
    device.apply_snapshot({"network": {"connected": True, "ssid": "CODY-TEST", "rssi": -46},
                           "battery": {"level_percent": 75}, "clock": {"epoch_seconds": None,
                                                                       "utc_offset_minutes": None}})
    navigate(retry, "connect-codex")
    capture("08-wifi-restored-pair-codex")
    before_cancel = log.stat().st_size
    navigate(back, "codex-choice")
    # Cancelling an active code enters the native cleanup scene before the parent becomes available.
    wait_route("connect-codex", before_cancel)
    navigate(back, "make-it-yours")
    guide = capture_mirrored_arrows("09-return-to-tour")
    tap(back_edge)
    time.sleep(1.4)
    previous_guide = capture("10-tour-previous")
    if heading(previous_guide) == heading(guide):
        raise AssertionError("Guide Back did not reach the preceding page")
    tap(next_edge)
    time.sleep(1.4)
    if heading(device.frame()[0]) != heading(guide):
        raise AssertionError("Guide Next did not return to the original page")
    # Only the Offline step's Next reaches the optional PC decision on this resumed first-run tour.
    navigate(next_edge, "codex-choice")
    print(f"Connection navigation passed. Native screenshots: {directory}", flush=True)


# No parameters. Runs in its own native process so logs and simulator settings belong to this check.
# Raises the original worker failure, time limit or unsafe worker directory error.
def main():
    if len(sys.argv) in (3, 4) and sys.argv[1] == "--worker":
        directory = Path(sys.argv[2]).resolve(strict=True)
        if directory.parent != OUTPUT.resolve():
            raise ValueError("Worker directory outside simulator evidence")
        exercise(directory, sys.argv[3] if len(sys.argv) == 4 else "")
        return
    arguments = sys.argv[1:]
    if arguments not in ([], ["--standalone-boot"], ["--boot-menu"], ["--wifi-password"], ["--notifications"], ["--codex-loss"],
                         ["--settings-maintenance"], ["--settings-extras"], ["--codex-about"], ["--welcome"], ["--bluetooth-start"],
                         ["--battery-events"], ["--wifi-loss"], ["--screensaver-loss"], ["--counter-pin"],
                         ["--live-counters"], ["--codex-choice"], ["--status-icons-idle"], ["--voice-tools-touch"],
                         *([case] for case in (*VOICE_CASES, *EVENT_AUDIO_CASES)), [NOTICE_AUDIO_CASES[0]]):
        raise ValueError("Run without arguments for recovery, or choose --standalone-boot, --boot-menu, --wifi-password, "
                         "--notifications, --codex-loss, --settings-maintenance, --settings-extras, --codex-about, --welcome, "
                         "--bluetooth-start, --battery-events, --wifi-loss, --screensaver-loss, --counter-pin, --live-counters, "
                         "--codex-choice, --status-icons-idle, --voice-tools-touch, --test-voice, "
                         "--test-voice-host-output, --event-playback, "
                         "--event-playback-host-output, or --notification-quiet-audio")
    # Repeat in isolated native workers when two paths need independent owner state.
    cases = (arguments,)
    if arguments == ["--codex-loss"]:
        cases += (["--codex-loss-back"],)
    elif arguments == ["--codex-choice"]:
        cases += (["--codex-choice-ready"],)
    elif arguments == ["--battery-events"]:
        cases += (["--battery-home"],)
    elif arguments == [NOTICE_AUDIO_CASES[0]]:
        cases += ([NOTICE_AUDIO_CASES[1]],)
    elif arguments == [EVENT_AUDIO_CASES[0]]:
        cases += ([EVENT_AUDIO_CASES[1]],)
    for case in cases:
        directory = OUTPUT / uuid4().hex
        directory.mkdir(parents=True)
        boots = [("native.log", case)]
        if case == ["--standalone-boot"]:
            boots.append(("restart.log", ["--standalone-restart"]))
        for filename, worker_case in boots:
            path = directory / filename
            with path.open("wb") as stream:
                worker = subprocess.run([sys.executable, "-B", __file__, "--worker", str(directory), *worker_case],
                                        cwd=ROOT, stderr=stream, timeout=120, check=False)
            if worker.returncode:
                log = path.read_text(encoding="utf-8", errors="replace")
                raise RuntimeError(f"Native navigation failed in {directory}\n{log[-3000:]}")


if __name__ == "__main__":
    main()
