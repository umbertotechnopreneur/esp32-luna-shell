/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_choreography.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_motion_gestures.hpp"
#include "LUNASHELL_posture.hpp"

#include <cstdio>
#include <cstdlib>

namespace {
namespace Gesture = CODY::MotionGestureService;

// condition: Expected behavior of a simulated measurement sequence.
// message: Specific scenario that failed.
// Exception: Terminates this host contract on the first failure.
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "SIMULATED standalone gesture failure: %s\n", message);
        std::exit(1);
    }
}

// No parameters. Sensor coordinates in m/s^2 at the software standby cadence.
// Exception: Reports a violated posture contract through require.
void posture_contract()
{
    Gesture::Posture sensor{};
    const float up[]{0, 0, 9.81f}, down[]{0, 0, -9.81f}, view[]{0, 6, 7.75f};
    const float impulse[]{0, 0, 12}, drop[]{0, 0, 7};
    int64_t time = 1000000;
    const auto read = [&](const float (&sample)[3], bool wake = true) {
        time += 100000;
        return sensor.observe(sample, time, time, wake);
    };
    for (int i = 0; i < 6; ++i) require(!read(down) && !sensor.quiet(), "premature quiet");
    require(!read(down) && sensor.quiet(), "stable face down did not silence output");
    require(!read(up) && !sensor.quiet(), "turning over must release quiet before lift");
    require(!sensor.observe(up, time, time + 50000, true), "reused observation confirmed lift");
    require(read(up) && !read(up), "a single lift must wake only once");
    sensor = {};
    for (int i = 0; i < 5; ++i) require(!read(up), "placing a device woke it");
    require(!read(view) && !read(up), "reversed tilt woke the device");
    require(!read(impulse) && !read(up), "single knock became a lift");
    require(!read(drop) && !read(impulse) && !read(impulse), "landing woke the device");
    for (int i = 0; i < 8; ++i) require(!read(up), "rearming after landing woke the device");
    require(!read(impulse) && read(impulse), "upward pickup failed");
    for (int i = 0; i < 8; ++i) require(!read(down, false), "inhibited wake");
    require(sensor.quiet(), "quiet must work with lift disabled");
    require(!sensor.observe(down, time, time + 400000, false) && !sensor.quiet(), "stale quiet");
    sensor = {};
    for (int i = 0; i < 5; ++i) require(!read(up), "initial rest");
    require(!read(view) && read(view), "tilt toward reading position");
}

// No parameters. Verify both directions, rotation, one-shot behavior and unavailable edges.
// Exception: Reports a violated page contract through require.
void paging_contract()
{
    const float flat[]{0, 0, 9.81f}, right[]{0, 4, 8.95f}, rotated[]{4, 0, 8.95f};
    for (uint16_t angle : {0, 90, 180, 270}) {
        Gesture::TiltPaging tilt{};
        Gesture::PageRoute route{1, 1, true, true, true};
        int64_t at = 1000000;
        const auto turn = [&](const float (&sample)[3]) {
            at += 100000;
            return Gesture::turn_page(tilt, sample, at, at, angle, route);
        };
        const auto &side = angle % 180 == 0 ? right : rotated;
        require(!turn(flat), "neutral grip");
        for (int i = 0; i < 7; ++i) require(!turn(side), "short tilt");
        require(turn(side) == (angle < 180 ? 1 : -1), "rotated page direction");
        for (int i = 0; i < 10; ++i) require(!turn(side), "repeated page without release");
        route.previous = route.next = false;
        require(!turn(flat), "rearm navigated");
        for (int i = 0; i < 10; ++i) require(!turn(side), "disabled destination");
        require(tilt.progress == (angle < 180 ? 4 : -4), "edge feedback");
    }
}

// No parameters. Inputs are SIMULATED and never published into a firmware snapshot.
// Exception: Reports a violated choreography contract through require.
void choreography_contract()
{
    using Phase = CODY::RecordedVoicePhase;
    using Pose = CODY::PixelAvatarPose;
    CODY::ChoreographyService director{};
    CODY::RecordedVoiceState voice{};
    LUNASHELL::AudioSnapshot audio{};
    auto &out = audio.playback;
    out.health = LUNASHELL::DeviceHealth::Ready;
    out.data_valid = out.level_valid = true;
    out.last_error = ESP_OK;
    out.state = LUNASHELL::PlaybackState::Playing;
    out.last_success_at_us = 1000000;
    out.mean_level = 800;
    audio.microphone = out;
    audio.channel_count = 1;
    audio.channel_mean_level[0] = 2400;
    require(director.home({}, 1000000).pose.pose == Pose::Idle, "resting portrait");
    voice.phase = Phase::Live;
    const auto listening = director.voice(voice, ESP_OK, audio, ESP_OK, 1000000);
    require(listening.art.pose.pose == Pose::Listening && listening.level == .75f, "listening source");
    voice.announcing = true;
    const auto reply = director.voice(voice, ESP_OK, audio, ESP_OK, 1040000);
    require(reply.art.pose.pose == Pose::Reply && reply.level == .5f && !reply.art.pose.pose_ms, "reply source");
    require(director.voice(voice, ESP_OK, audio, ESP_OK, 1300000).level == 0, "stale playback");
    voice.phase = Phase::Sending;
    require(director.voice(voice, ESP_OK, audio, ESP_OK, 1400000).art.pose.pose == Pose::Thinking, "thinking");
    require(director.voice(voice, ESP_FAIL, audio, ESP_OK, 1500000).art.pose.pose == Pose::Error, "local error");
}
} // namespace

// No parameters. Exercise the existing shared native code without hardware or threads.
// Exception: Terminates the host contract if any expectation fails.
void check_standalone_gestures()
{
    posture_contract();
    paging_contract();
    choreography_contract();
}
