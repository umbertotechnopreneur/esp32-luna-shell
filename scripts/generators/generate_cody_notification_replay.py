"""Film the native notification reaction, detail and Back to Home.

Run with scripts/device.ps1 generate -Generator cody-notification-replay.
Raw PNGs retain the original device pixels. Only the video adds a touch marker.
"""

import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))

from cody_native_device import NativeDevice
from cody_studio_runner import StudioRunner, verify_current_build
from cody_studio_scenario import default_scenario

HOME = "cody.home.muse"
REACTION = "cody.notifications.reaction"
DETAIL = "cody.notifications.detail"
FPS = 25
STEP_MS = 1000 // FPS
ARRIVAL_MS = 1400
REACTION_HOLD_MS = 2000
CONTACT_MS = 160
DETAIL_HOLD_MS = 1800
HOME_HOLD_MS = 800
OPEN_TOUCH = (233, 250)
BACK_TOUCH = (40, 233)
PORTRAIT = (137, 160, 329, 366)


# ffmpeg: Path to the installed encoder.
# directory: Current run containing consecutive unaltered native frame images.
# frame_count: Exact number of display retirements in the recording.
# pressed_ms: Display time when the single contact was submitted.
# released_ms: Display time when that contact was released.
# back_ms: Display time when the Back contact was submitted.
# Raises the original encoder or filesystem error if the video cannot be completed.
def encode_video(ffmpeg, directory, frame_count, pressed_ms, released_ms, back_ms):
    video = directory / "cody-notification-replay.mp4"
    # Keep the indicator on the actual touch coordinates, from press through the
    # short release tail. A dark outer edge stays visible on Cody's light fur.
    distance = "hypot(X-24,Y-24)"
    marker = (f"format=rgba,geq=r='if(lt({distance},20),255,29)':"
              f"g='if(lt({distance},20),255,23)':b='if(lt({distance},20),255,41)':"
              f"a='if(between({distance},17,21),240,0)'")
    effect = (f"[1:v]{marker},split[open][back];"
              f"[0:v][open]overlay=x={OPEN_TOUCH[0] - 24}:y={OPEN_TOUCH[1] - 24}:"
              f"enable='between(t,{pressed_ms / 1000},{(released_ms + 160) / 1000})':format=rgb[opened];"
              f"[opened][back]overlay=x={BACK_TOUCH[0] - 24}:y={BACK_TOUCH[1] - 24}:"
              f"enable='between(t,{back_ms / 1000},{(back_ms + CONTACT_MS + 160) / 1000})':format=rgb,"
              "scale=932:932:flags=neighbor,format=yuv420p[v]")
    subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-n", "-framerate", str(FPS),
                    "-i", str(directory / "frame-%04d.png"), "-f", "lavfi", "-i",
                    f"nullsrc=size=48x48:rate={FPS}", "-filter_complex", effect, "-map", "[v]",
                    "-frames:v", str(frame_count), "-an", "-c:v", "libx264", "-crf", "15",
                    "-movflags", "+faststart", str(video)], check=True, timeout=120)
    return video


# No parameters. One isolated display owner renders every frame and consumes both touch edges.
# Raises the original owner error or rejects any mismatch in frame timing, route or notice identity.
def main():
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise FileNotFoundError("The notification video requires FFmpeg with libx264 on PATH")
    directory = ROOT / "artifacts/simulator/notification-replay" / uuid4().hex
    directory.mkdir(parents=True)
    device = NativeDevice({"reason": "SIMULATED-STUDIO-NOTIFICATION"}, directory / "session.nvs",
                          80, True, 1, deterministic_clock=True, audio_mode="silent")
    device.start()
    runner = StudioRunner(device)
    origin = default_scenario("H01")
    origin["common"]["observations"]["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
    revision = runner.prepare(origin)

    frames = []
    reaction_poses = set()
    notice_id = ""
    reaction_ms = detail_ms = pressed_ms = released_ms = None
    back_ms = returned_ms = None
    selected = None
    previous = HOME
    for moment in range(0, 7000, STEP_MS):
        image, identity, receipt = device.replay_studio_worker(revision, moment)
        target = identity["target"]
        if moment == 0 and device.notice_state() != {"request_id": "", "unread": False, "selected": False}:
            raise RuntimeError("The simulated inbox already contained a notice")
        if target != previous:
            if previous == HOME and target == REACTION and notice_id:
                reaction_ms = moment
            elif previous == REACTION and target == DETAIL and pressed_ms is not None:
                detail_ms = moment
                selected = device.notice_state()
                if selected != {"request_id": notice_id, "unread": True, "selected": True}:
                    raise RuntimeError("Cody did not open the same unread notification")
            elif previous == DETAIL and target == HOME and back_ms is not None:
                returned_ms = moment
            else:
                raise RuntimeError(f"Unexpected native transition {previous} -> {target} at {moment} ms")
        previous = target
        if receipt.get("notification_id", "") != ("" if target == HOME else notice_id):
            raise RuntimeError(f"Wrong native page or notification at {moment} ms: {receipt}")
        if ((target == HOME and returned_ms is None and moment > ARRIVAL_MS + 1000) or
                (target == REACTION and pressed_ms is not None and moment > pressed_ms + 600)):
            raise RuntimeError(f"Native display still on {target} at {moment} ms")
        if (receipt["tick_count"] != len(frames) + 1 or receipt["frame_at_ms"] != moment
                or (frames and receipt["frame_revision"] <= frames[-1]["receipt"]["frame_revision"])
                or image.mode != "RGB" or image.size != (466, 466)):
            raise RuntimeError(f"Incomplete native display retirement at {moment} ms: {receipt}")
        if target == REACTION:
            reaction_poses.add(hashlib.sha256(image.crop(PORTRAIT).tobytes()).digest())
        name = f"frame-{len(frames):04d}.png"
        image.save(directory / name)
        frames.append({"file": name, "at_ms": moment, "pixel_sha256": hashlib.sha256(image.tobytes()).hexdigest(),
                       "receipt": receipt})
        # Inputs arrive after the named frame was shown. The next worker tick
        # consumes them using the same input path as a touch on the simulator.
        if moment == ARRIVAL_MS:
            notice_id = device.publish_notice()
            if not notice_id or device.notice_state() != {"request_id": notice_id, "unread": True, "selected": False}:
                raise RuntimeError("The simulated PC did not publish a retained notification")
        elif reaction_ms is not None and moment == reaction_ms + REACTION_HOLD_MS:
            device.touch(True, *OPEN_TOUCH)
            pressed_ms = moment
        elif pressed_ms is not None and moment == pressed_ms + CONTACT_MS:
            device.touch(False, 0, 0)
            released_ms = moment
        elif detail_ms is not None and moment == detail_ms + DETAIL_HOLD_MS:
            device.touch(True, *BACK_TOUCH)
            back_ms = moment
        elif back_ms is not None and moment == back_ms + CONTACT_MS:
            device.touch(False, 0, 0)
        if returned_ms is not None and moment >= returned_ms + HOME_HOLD_MS:
            break
    if detail_ms is None or released_ms is None or back_ms is None or returned_ms is None:
        raise RuntimeError("The native touch sequence did not open the notice and return to Home")
    if len(reaction_poses) < 2:
        raise RuntimeError("The notification arrived but Cody's native portrait did not move")
    returned = device.notice_state()
    if returned["request_id"] != notice_id or not returned["unread"]:
        raise RuntimeError("Back did not preserve the original unread notification")
    if verify_current_build() != runner.build:
        raise RuntimeError("The native renderer changed during recording")
    video = encode_video(ffmpeg, directory, len(frames), pressed_ms, released_ms, back_ms)
    result = {"schema": "cody.native.notification-replay.v1", "origin": origin, "origin_revision": revision,
              "library_sha256": runner.build["library_sha256"], "notification_id": notice_id,
              "selected_notice": selected, "notice_published_after_ms": ARRIVAL_MS,
              "reaction_at_ms": reaction_ms, "detail_at_ms": detail_ms,
              "touch": {"x": OPEN_TOUCH[0], "y": OPEN_TOUCH[1], "pressed_after_ms": pressed_ms,
                        "released_after_ms": released_ms},
              "back": {"x": BACK_TOUCH[0], "y": BACK_TOUCH[1], "pressed_after_ms": back_ms,
                       "released_after_ms": back_ms + CONTACT_MS, "home_at_ms": returned_ms}, "fps": FPS,
              "video": video.name, "frames": frames}
    (directory / "manifest.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(video, flush=True)


if __name__ == "__main__":
    main()
