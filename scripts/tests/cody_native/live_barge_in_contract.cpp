/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_live_barge_in.hpp"
#include <cassert>
#include <cstdio>

using CODY::LiveBargeIn;

int main()
{
    LiveBargeIn cody;
    assert(cody.sendable(4000) == 4000);
    assert(!cody.request());
    // Speech already active as the reply begins cannot trigger an immediate cut.
    assert(!cody.observe(true, 320));
    cody.set_output(true);
    assert(!cody.observe(true, 960));
    assert(cody.sendable(4000) == 800);

    // A short noise, then silence, then three consecutive AFE speech blocks.
    assert(!cody.observe(false, 1600));
    assert(!cody.observe(true, 640));
    assert(!cody.observe(false, 320));
    assert(!cody.observe(true, 320));
    cody.set_output(true);
    assert(!cody.observe(true, 320));
    assert(cody.observe(true, 320));
    assert(cody.pending());
    assert(cody.keep_after_cut(4000) == 1920);
    assert(cody.keep_after_cut(800) == 800);
    assert(cody.sendable(4000) == 0);
    assert(!cody.request());
    assert(!cody.observe(true, 960));
    // The retired socket stays closed to microphone uploads even if playout has drained.
    cody.set_output(false);
    assert(cody.sendable(6900) == 0);

    cody = {};
    assert(cody.sendable(1920) == 1920);
    assert(!cody.observe(false, 1600));
    cody.set_output(true);
    assert(cody.request());
    assert(cody.keep_after_cut(6400) == 960);
    assert(!cody.request());
    std::puts("Live barge-in admission, retained PCM and socket handoff passed");
}
