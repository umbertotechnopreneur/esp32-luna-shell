// Keep this fixture outside cody_native/, whose raster fixtures supply their own ESP clock.
#include "LUNASHELL_audio_mixer.hpp"
#include "LUNASHELL_audio_stream.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace {

using namespace LUNASHELL;

// condition: Observed result of a production admission or sample render.
// message: Identifies the contract failure on stderr, including in optimized builds.
// Exception: None. A mismatch terminates this isolated check with a failing exit code.
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "Audio mixer: %s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

// No parameters. Exercise reservations while the outgoing voices still occupy physical slots.
// Exception: None. Any mismatch terminates the native check.
void check_admission()
{
    std::array<AudioMixSlotUsage, kAudioMixerMaxVoices> slots{};
    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        const auto plan = plan_audio_mix_admission(slots, false, AudioMixHandoff::Free, AudioMixAdmission::Effect);
        require(plan.accepted && plan.direct_slot == index && plan.yield_slot == -1,
            "four effects must be able to use all physical slots");
        slots[index] = {true, false, true, true, static_cast<uint32_t>(index + 1)};
    }
    slots[0].interruptible = false;
    const auto speaking = plan_audio_mix_admission(slots, false, AudioMixHandoff::Free, AudioMixAdmission::Speech);
    require(speaking.accepted && speaking.direct_slot == -1 && speaking.yield_slot == 1,
        "speech arriving behind four rendering cues must displace the oldest interruptible cue");
    slots[2].rendering = false;
    slots[3].rendering = false;
    require(!plan_audio_mix_admission(slots, false, AudioMixHandoff::Free, AudioMixAdmission::Effect).accepted,
        "a fifth ordinary effect must leave the existing voices intact");

    const auto notice = plan_audio_mix_admission(slots, false, AudioMixHandoff::Free, AudioMixAdmission::Notice);
    require(notice.accepted && notice.direct_slot == -1 && notice.yield_slot == 2,
        "the fifth notice must retire the oldest eligible pending effect before an audible one");
    slots[notice.yield_slot].yielding = true;
    require(!plan_audio_mix_admission(slots, false, AudioMixHandoff::Waiting, AudioMixAdmission::Notice).accepted,
        "a second deferred notice must not overwrite the first");
    require(!plan_audio_mix_admission(slots, false, AudioMixHandoff::Waiting, AudioMixAdmission::Effect).accepted,
        "a fresh effect must not overtake the deferred notice");

    const auto speech = plan_audio_mix_admission(slots, false, AudioMixHandoff::Waiting, AudioMixAdmission::Speech);
    require(speech.accepted && speech.direct_slot == -1 && speech.yield_slot == 3,
        "speech must claim a separate victim while the notice waits for its own slot");
    slots[speech.yield_slot].yielding = true;
    require(!plan_audio_mix_admission(slots, true, AudioMixHandoff::Waiting, AudioMixAdmission::Speech).accepted,
        "an existing speech reservation must survive a second stream request");
    slots[notice.yield_slot] = {true, false, false, true, 5};
    slots[speech.yield_slot] = {};
    require(!plan_audio_mix_admission(slots, true, AudioMixHandoff::Free, AudioMixAdmission::Effect).accepted,
        "three cues and one speech reservation must consume the entire output budget");
    auto released = plan_audio_mix_admission(slots, false, AudioMixHandoff::Free, AudioMixAdmission::Effect);
    require(released.accepted && released.direct_slot == 3 && released.yield_slot == -1,
        "releasing speech must make its capacity available again");
    slots[3] = {true, false, false, true, 6};
    slots[1].interruptible = false;
    require(!plan_audio_mix_admission(slots, false, AudioMixHandoff::Free, AudioMixAdmission::Speech).accepted,
        "speech must not silently evict a protected voice");

    slots[2].interruptible = true;
    constexpr auto awaiting_ack = AudioMixHandoff::AwaitingAck;
    require(!plan_audio_mix_admission(slots, false, awaiting_ack, AudioMixAdmission::Notice).accepted,
        "a new deferred notice must not overwrite the unacknowledged terminal record");
    const auto speech_while_pinned = plan_audio_mix_admission(slots, false, awaiting_ack, AudioMixAdmission::Speech);
    require(speech_while_pinned.accepted && speech_while_pinned.yield_slot == 2,
        "the speech pipe can preempt decoration without replacing the terminal notice record");
    slots[3] = {};
    for (const auto incoming : {AudioMixAdmission::Effect, AudioMixAdmission::Notice}) {
        const auto direct = plan_audio_mix_admission(slots, false, awaiting_ack, incoming);
        require(direct.accepted && direct.direct_slot == 3 && direct.yield_slot == -1,
            "a terminal handoff record awaiting ACK must leave physical slots available");
    }
    const auto speech_with_room = plan_audio_mix_admission(slots, false, awaiting_ack, AudioMixAdmission::Speech);
    require(speech_with_room.accepted && speech_with_room.yield_slot == -1,
        "a terminal record must not cause speech to evict an effect when capacity is free");
}

// No parameters. Four interleaved probe samples isolate each voice in the actual mono output.
// Exception: None. Any incorrect level, discontinuity, or rejected render terminates the check.
void check_rendered_levels()
{
    constexpr uint32_t rate = 16000;
    constexpr size_t source_frames = 640;
    constexpr uint16_t ramp_ms = 8;
    std::array<std::array<int16_t, source_frames>, 4> pcm{};
    std::array<AudioMixerVoice, 4> voices{};
    constexpr std::array<int16_t, 4> peaks{8000, 5000, 6000, -9000};
    constexpr std::array<uint16_t, 4> authored_gains{500, 1000, 1000, 500};
    for (size_t index = 0; index < voices.size(); ++index) {
        for (size_t frame = index; frame < source_frames; frame += voices.size()) {
            pcm[index][frame] = peaks[index];
        }
        AudioVoiceSource source{};
        source.pcm = pcm[index].data();
        source.pcm_frames = source_frames;
        source.duration_frames = source_frames;
        source.source_rate_hz = rate;
        source.gain = authored_gains[index];
        require(initialize_audio_voice(voices[index], source, rate) == ESP_OK, "initialize PCM probe");
    }
    std::array<int16_t, 128> block{};
    auto render = [&](size_t frames) {
        require(render_audio_mix(voices.data(), voices.size(), rate, block.data(), frames) == ESP_OK,
            "render the four source voices");
    };
    auto set_levels = [&](bool speech, bool notice) {
        for (const size_t index : {0U, 1U, 3U}) {
            set_audio_mix_gain(voices[index], audio_mix_target(index != 1, speech, notice), ramp_ms);
        }
    };
    auto expect_levels = [&](std::array<int16_t, 4> expected) {
        render(expected.size());
        require(std::equal(expected.begin(), expected.end(), block.begin()),
            "per-voice PCM level differs from the expected foreground/background balance");
    };
    expect_levels({4000, 5000, 6000, -4500});
    set_levels(true, true);
    render(48);
    require(block[0] > 3900 && block[44] < block[0] && block[44] > 1200,
        "ducking must start smoothly and advance inside the first block");
    const int16_t previous = block[44];
    set_levels(true, true);
    render(80);
    require(block[0] < previous && previous - block[0] < 125,
        "reapplying the target across blocks must preserve a continuous ramp");
    expect_levels({1200, 3500, 6000, -1350});
    voices[2].active = false;
    set_levels(false, true);
    render(128);
    expect_levels({2400, 5000, 0, -2700});
    voices[1].active = false;
    set_levels(false, false);
    render(128);
    expect_levels({4000, 0, 0, -4500});

    set_audio_mix_gain(voices[0], 0, ramp_ms);
    render(128);
    require(block[0] > 3900 && block[124] < 125, "preempted audio must fade before handoff");
    expect_levels({0, 0, 0, -4500});
}

// No parameters. Use the production stream with the simulator's host semaphores and clock.
// Exception: None. Failed ownership, buffering, cancellation, or EOF contracts terminate the check.
void check_stream_lifecycle()
{
    AudioStreamPipe pipe{};
    require(initialize_audio_stream(pipe) == ESP_OK, "initialize speech pipe");
    uint32_t session = 0;
    require(begin_audio_stream(pipe, 41, &session) == ESP_OK, "open speech stream");
    for (size_t index = 0; index < kAudioStreamBlockCount; ++index) {
        const int16_t sample = static_cast<int16_t>(100 + index);
        require(enqueue_audio_stream(pipe, session, &sample, 1, 0) == ESP_OK,
            "the speech FIFO must accept four distinct blocks");
    }
    const int16_t extra = 900;
    require(enqueue_audio_stream(pipe, session, &extra, 1, 0) == ESP_ERR_TIMEOUT,
        "a fifth speech block must report backpressure without overwriting a queued block");
    require(end_audio_stream_input(pipe, session) == ESP_OK, "mark EOF with all speech blocks queued");
    require(acknowledge_audio_stream_terminal(pipe, session, ESP_OK) == ESP_ERR_INVALID_STATE,
        "draining cannot retire while there are queued blocks");
    AudioStreamBlock next{};
    for (size_t index = 0; index < kAudioStreamBlockCount; ++index) {
        require(dequeue_audio_stream(pipe, session, next) == ESP_OK && next.frames == 1 &&
            next.pcm[0] == static_cast<int16_t>(100 + index), "speech FIFO must retain the original PCM order");
        require(complete_audio_stream_block(pipe, session, ESP_OK) == ESP_OK, "complete in-flight speech block");
    }
    require(acknowledge_audio_stream_terminal(pipe, session, ESP_OK) == ESP_OK &&
        wait_audio_stream_terminal(pipe, session, 0) == ESP_OK, "acknowledge clean EOF after drain");

    const uint32_t previous = session;
    require(begin_audio_stream(pipe, 42, &session) == ESP_OK && session != previous, "reopen after clean EOF");
    require(cancel_audio_stream(pipe, previous, ESP_FAIL) == ESP_ERR_INVALID_STATE,
        "stale cancellation must not cancel the replacement session");
    require(enqueue_audio_stream(pipe, session, &extra, 1, 0) == ESP_OK &&
        dequeue_audio_stream(pipe, session, next) == ESP_OK &&
        enqueue_audio_stream(pipe, session, &extra, 1, 0) == ESP_OK, "stage queued and in-flight speech");
    require(cancel_audio_stream(pipe, session, ESP_FAIL) == ESP_OK, "cancel the active stream");
    AudioStreamStatus status{};
    require(observe_audio_stream(pipe, session, &status) == ESP_OK && status.cancelled &&
        status.in_flight && status.active && status.queued_blocks == 0 && status.error == ESP_FAIL,
        "cancel must discard queued speech but retain the in-flight block and original cause");
    require(acknowledge_audio_stream_terminal(pipe, session, ESP_OK) == ESP_ERR_INVALID_STATE,
        "cancellation cannot retire before the in-flight block returns");
    require(complete_audio_stream_block(pipe, session, ESP_OK) == ESP_OK &&
        acknowledge_audio_stream_terminal(pipe, session, ESP_OK) == ESP_OK &&
        wait_audio_stream_terminal(pipe, session, 0) == ESP_FAIL, "retire cancellation with the original cause");

    require(begin_audio_stream(pipe, 43, &session) == ESP_OK &&
        enqueue_audio_stream(pipe, session, &extra, 1, 0) == ESP_OK &&
        dequeue_audio_stream(pipe, session, next) == ESP_OK &&
        enqueue_audio_stream(pipe, session, &extra, 1, 0) == ESP_OK, "queue two blocks before a user Stop");
    require(cancel_audio_stream(pipe, session, ESP_OK) == ESP_OK &&
        complete_audio_stream_block(pipe, session, ESP_OK) == ESP_OK &&
        dequeue_audio_stream(pipe, session, next) == ESP_ERR_NOT_FINISHED &&
        observe_audio_stream(pipe, session, &status) == ESP_OK && status.cancelled && status.queued_blocks == 0,
        "a user Stop discards queued PCM without returning an empty block as playable");
    require(acknowledge_audio_stream_terminal(pipe, session, ESP_OK) == ESP_OK &&
        wait_audio_stream_terminal(pipe, session, 0) == ESP_OK, "user Stop must complete successfully");
}
} // namespace

// No parameters. Drives the firmware's portable admission, gain and render functions.
// Exception: None. A failed contract writes its reason and returns a failing process exit code.
int main()
{
    check_admission();
    check_rendered_levels();
    check_stream_lifecycle();
    std::puts("Audio mixer passed: four voices, priority handoff, rendered PCM levels, speech FIFO, EOF and cancel.");
    return EXIT_SUCCESS;
}
