"""Exercise weekly reset tiles and independent allowance windows in native Studio."""

from pathlib import Path
import subprocess
import sys
from uuid import uuid4


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "artifacts/simulator/quota-expiry"
CASES = ("weekly-countdown", "short-first", "weekly-first", "renewed")
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))


# directory: Existing isolated run directory owned by simulator artifacts.
# case: Exact quota journey; each requires a fresh native display worker.
# Exception: Returns original native or image errors and rejects unexpected visible states.
def check_case(directory, case):
    from cody_native_device import NativeDevice
    from cody_studio_catalog import entry_for
    from cody_studio_runner import StudioRunner
    from cody_studio_scenario import default_scenario

    directory = directory.resolve(strict=True)
    if not directory.is_relative_to(OUTPUT.resolve(strict=True)) or case not in CASES:
        raise ValueError("Quota worker requires an isolated output directory and declared case")
    countdown = case == "weekly-countdown"
    scenario = default_scenario("W02" if countdown else "W04")
    target = entry_for(scenario["context"]["target"])["native_target"]
    epoch = scenario["common"]["observations"]["clock"]["epoch_seconds"]
    weekly = scenario["page"]["weekly"]
    weekly["reset_unix_seconds"] = epoch + (1 if countdown or case == "weekly-first" else 3)
    if not countdown:
        short = scenario["page"]["account"]
        short["short_reset_unix_seconds"] = epoch + (1 if case == "short-first" else 3)
    if case == "renewed":
        # An explicit fresh account response at the time both original windows have passed.
        scenario["common"]["observations"]["clock"]["epoch_seconds"] = epoch + 3
        weekly.update(reset_unix_seconds=epoch + 604803, remaining_basis_points=10000)
        short.update(short_reset_unix_seconds=epoch + 18003, short_remaining_basis_points=10000)

    device = NativeDevice({"reason": "SIMULATED-CODY-QUOTA-EXPIRY"}, directory / "session.nvs",
                          80, True, 1, deterministic_clock=True, audio_mode="silent")
    device.start()
    runner = StudioRunner(device)
    revision = runner.prepare(scenario)

    # elapsed_ms: Next deterministic timestamp using the same native display owner.
    # name: Artifact basename for the frame retired at that timestamp.
    # Exception: Rejects mismatched identity or frame receipt before saving.
    def sample(elapsed_ms, name):
        image, identity, receipt = device.replay_studio_worker(revision, elapsed_ms)
        if (identity["target"] != target or identity["rendering_mode"] != "runtime-full" or
                identity["at_ms"] != elapsed_ms or receipt["frame_revision"] != identity["revision"]):
            raise AssertionError("Quota check did not retire the expected native dashboard frame")
        image.save(directory / name)
        return image

    if countdown:
        before = sample(0, "01-one-second.png")
        boundary = sample(1000, "02-reset-reached.png")
        flip = sample(1050, "03-final-flip.png")
        settled = sample(1200, "04-waiting-for-renewal.png")
        seconds_tile = (319, 172, 393, 246)
        still_tiles = (73, 172, 311, 246)
        faces = {frame.crop(seconds_tile).tobytes() for frame in (before, flip, settled)}
        if len(faces) != 3:
            raise AssertionError("Final seconds tile did not visibly flip from 01 to 00")
        if any(frame.crop(still_tiles).tobytes() != before.crop(still_tiles).tobytes()
               for frame in (boundary, flip, settled)):
            raise AssertionError("The final seconds flip moved an unchanged tile")
        if before.crop((90, 285, 376, 311)).tobytes() == settled.crop((90, 285, 376, 311)).tobytes():
            raise AssertionError("Weekly reset did not show its waiting state at zero")
        return

    before = sample(0, "01-both-windows.png")
    short_bar = (93, 234, 373, 241)
    weekly_bar = (93, 354, 373, 361)
    if case == "renewed":
        for x, y in ((360, 237), (360, 357)):
            fill = before.getpixel((100, y))
            if not any(fill) or before.getpixel((x, y)) != fill:
                raise AssertionError("The explicitly renewed 100% window did not restore the full bar")
        return
    one_remaining = sample(1000, "02-one-window-expired.png")
    both_expired = sample(3000, "03-waiting-for-both-windows.png")
    moved_bar = (93, 281, 373, 288)
    retained_bar = weekly_bar if case == "short-first" else short_bar
    if one_remaining.crop(moved_bar).tobytes() != before.crop(retained_bar).tobytes():
        raise AssertionError("The independent current allowance changed when its sibling expired")
    pending_caption = (100, 315, 366, 343)
    if one_remaining.crop(pending_caption).tobytes() == both_expired.crop(pending_caption).tobytes():
        raise AssertionError("Partial expiry did not identify the window waiting for a new observation")
    if both_expired.crop(moved_bar).tobytes() == one_remaining.crop(moved_bar).tobytes():
        raise AssertionError("Both expired windows left a live allowance bar visible")


# argv: Empty public command arguments or an internal isolated worker invocation.
# Exception: Propagates original worker failure and deadline diagnostics.
def main(argv):
    if len(argv) == 3 and argv[0] == "--worker":
        check_case(Path(argv[1]), argv[2])
        return
    if argv:
        raise SystemExit("Use device.ps1 check -Check cody-quota-expiry")
    run = OUTPUT / uuid4().hex
    for case in CASES:
        directory = run / case
        directory.mkdir(parents=True, exist_ok=False)
        subprocess.run([sys.executable, "-B", str(Path(__file__).resolve()), "--worker", str(directory), case],
                       cwd=ROOT, check=True, timeout=60)
    print(f"Native W02 final flip and W04 independent quota expiry passed. SIMULATED captures: {run}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1:])
