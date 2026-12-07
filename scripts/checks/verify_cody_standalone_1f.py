"""Check Sofi handoff and post-AFE interruption policy in the native simulator."""
from ctypes import POINTER, c_bool, c_int16, c_size_t, c_uint32
import time
from uuid import uuid4

from verify_cody_standalone_live import CONNECTING, IDLE, LIVE, ROOT, Scenario

OUTPUT = ROOT / "artifacts" / "simulator" / "standalone-1f"
BLOCK = 320


def feed(sim, sample, speech, blocks, *, paced=False):
    for _ in range(blocks):
        sim.invoke("feed", (c_int16, c_bool, c_uint32), (sample, speech, BLOCK))
        if paced:
            time.sleep(.02)


def assert_idle(sim, description):
    time.sleep(.25)
    state = sim.state()
    if state["phase"] != IDLE or state["opened"] != 0:
        raise AssertionError(f"{description}: {state}")


def count_wake_pcm(sim):
    counts = (c_uint32 * 3)()
    sim.invoke("wake_pcm", (POINTER(c_uint32), c_size_t), (counts, len(counts)))
    return tuple(counts)


def wake_and_overlap(sim):
    sim.invoke("sofia", (c_bool,), (False,))
    time.sleep(.2)
    sim.invoke("wake", (c_uint32,), (0,))
    assert_idle(sim, "Sofia Off admitted a detector event")

    sim.invoke("sofia", (c_bool,), (True,))
    assert_idle(sim, "Enabling Sofia replayed a previously ignored detection")
    # Make the aged sample newer than the previous event, yet outside the handoff window.
    time.sleep(.9)
    sim.invoke("wake", (c_uint32,), (1000,))
    assert_idle(sim, "A stale detector event opened Live")

    # The rolling 320 ms overlap retains the newest 16 blocks, not the older four.
    feed(sim, 1487, False, 4)
    feed(sim, 1879, False, 16)
    sim.invoke("wake", (c_uint32,), (0,))
    sim.wait("fresh detection opens exactly one socket",
             lambda s: s["phase"] == CONNECTING and s["opened"] == 1)
    feed(sim, 2301, True, 3)
    sim.release_socket(1)
    # Supply enough quiet frames for the real up-to-200-ms playout holdback to drain the markers.
    feed(sim, 700, False, 12, paced=True)
    expected = (0, 16 * BLOCK, 3 * BLOCK)
    observed = count_wake_pcm(sim)
    if observed != expected:
        raise AssertionError(f"Wake input receipt: expected {expected}, received {observed}")
    print(f"Sofi handoff passed: old, retained and post-wake PCM frames = {observed}.", flush=True)
    sim.capture("01-live-after-wake", LIVE, speaking=True)


def echo_policy(sim):
    # Samples at this boundary are already classified. The test cannot infer what AEC would classify.
    feed(sim, 900, False, 7, paced=True)
    feed(sim, 1200, True, 2, paced=True)
    feed(sim, 900, False, 5, paced=True)
    state = sim.state()
    if state["opened"] != 1 or state["interruptions"] != 0 or not state["speaking"]:
        raise AssertionError(f"Silence or short classified noise interrupted the reply: {state}")

    sim.invoke("wake", (c_uint32,), (0,))
    time.sleep(.2)
    if sim.state()["opened"] != 1:
        raise AssertionError("A second detector event opened a socket during a call")
    sim.cut(1)
    sim.release_socket(2)
    sim.assert_correction(1)
    sim.capture("03-reply-after-correction", LIVE, speaking=True)
    sim.end(2, 2)
    print("Post-AFE policy passed: short noise ignored, real-sized correction retained, call closed.", flush=True)


def main():
    directory = OUTPUT / uuid4().hex
    directory.mkdir(parents=True)
    sim = Scenario(directory)
    wake_and_overlap(sim)
    echo_policy(sim)
    print(f"Standalone 1F native simulator checks passed: {directory}.")


if __name__ == "__main__":
    main()
