// Exercise production device event selection and the actual authored bank with a recording output boundary.
#include "CODY_device_effects.hpp"
#include "CODY_muse_presentation_audio.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using Cue = CODY::CodexAudioCue;
using Phase = LUNASHELL::VoiceInputPhase;
using Pairing = LUNASHELL::ProvisioningState;
using Symbol = CODY::MuseSymbol;
using Emotion = CODY::MuseEmotion;

int64_t clock_us;
LUNASHELL::PairingObservation pairing{};
lunashell_audio_request_t recorded{};
unsigned submissions;
uint32_t sequence;
bool suppress;
bool suspended;
bool busy;

// condition: Required producer, policy or submission outcome.
// message: Text that identifies the failing contract.
// Exception: None. A mismatch terminates this executable.
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "Device sound at %lld us: %s\n", static_cast<long long>(clock_us), message);
        std::exit(EXIT_FAILURE);
    }
}

struct Fixture {
    CODY::DeviceEffectsModel effects{};
    LUNASHELL::HardwareStatus hardware{};
    LUNASHELL::CodexPresenceStatus peer{};
    LUNASHELL::VoiceSnapshot voice{};
    CODY::BatteryAlertNotice battery{};

    // No parameters. Keep each scenario independent of any previously admitted device event.
    // Exception: None.
    Fixture()
    {
        clock_us = 0;
        pairing = {};
        suppress = false;
        suspended = false;
        busy = false;
        auto &power = hardware.battery;
        power.health = LUNASHELL::DeviceHealth::Ready;
        power.last_error = ESP_OK;
        power.data_valid = power.battery_present = true;
        std::strcpy(power.power_state, "discharging");
        hardware.wifi.connection_state_valid = true;
        hardware.wifi.started = true;
        peer.codex_link.data_valid = true;
        peer.codex_link.last_error = ESP_OK;
        voice.data_valid = true;
        voice.last_error = ESP_OK;
        require(CODY::prepare_device_effects(effects) == ESP_OK, "effect owner preparation");
    }

    // ready: Whether association and a real local IP have both been published.
    // Exception: None.
    void wifi(bool ready)
    {
        hardware.wifi.connected = hardware.wifi.ip_acquired = ready;
        std::strcpy(hardware.wifi.ip_address, ready ? "192.0.2.1" : "");
    }

    // online: Published authenticated app and bridge presence.
    // sample_us: Original timestamp of the canonical observation.
    // Exception: None.
    void pc(bool online, int64_t sample_us)
    {
        peer.codex_app_open = online;
        peer.codex_link_state = online ? LUNASHELL::CodexLinkState::Connected : LUNASHELL::CodexLinkState::Idle;
        peer.codex_link.last_success_at_us = sample_us;
    }

    // now: Monotonic source and display tick.
    // expected: One selected cue, or None for a silent tick.
    // repetitions: Exact cadence to submit with the single selected identity.
    // Exception: None. A mismatch terminates the check.
    void tick(int64_t now, Cue expected = Cue::None, unsigned repetitions = 1)
    {
        clock_us = now;
        hardware.battery.last_success_at_us = now;
        submissions = 0;
        require(CODY::update_device_effects(effects, peer, true, hardware, true, battery, &voice, now) == ESP_OK,
            "production effect tick");
        require(submissions == (expected == Cue::None ? 0U : 1U), "unexpected submission count");
        if (submissions > 0) {
            require(recorded.cue_id == static_cast<uint32_t>(expected) && recorded.repetitions == repetitions,
                "incorrect cue identity or cadence");
            require(recorded.mix_role == LUNASHELL_AUDIO_MIX_NOTICE, "functional notice classified as an effect");
            require(recorded.samples && recorded.sample_count > 0, "missing samples from the authored bank");
        }
    }

    // symbol: Manga symbol visible with this reaction, or None.
    // emotion: Visible facial expression, or None.
    // expected: One exact authored request, or None if the producer should make no request.
    // state: Expected mixer disposition, or producer suppression when there is no request.
    // voice_snapshot: Optional canonical microphone state.
    // Exception: None. A mismatch terminates the check.
    void muse(Symbol symbol, Emotion emotion, Cue expected, lunashell_audio_cue_state_t state = LUNASHELL_CUE_DISPATCHED,
        const LUNASHELL::VoiceSnapshot *voice_snapshot = nullptr)
    {
        submissions = 0;
        const auto result = CODY::play_device_muse_cue(effects, symbol, emotion, voice_snapshot);
        require(result.state == state && result.last_error == ESP_OK, "unexpected Muse sound disposition");
        require(submissions == (expected == Cue::None ? 0U : 1U), "Muse should submit exactly one selected sound");
        if (expected != Cue::None) {
            require(recorded.cue_id == static_cast<uint32_t>(expected), "wrong Muse sound variant");
            require(recorded.channel == LUNASHELL_AUDIO_PET && recorded.mix_role == LUNASHELL_AUDIO_MIX_EFFECT,
                "Muse sounds should use the pet application policy and yield to notices and speech");
            require(recorded.samples && recorded.sample_count > 0 && recorded.sample_rate_hz == 16000,
                "Muse variant is missing its authored PCM");
        }
    }
};

// No parameters. Local IP recovery consumes the prior peer recovery, even when its authenticated lease arrives later.
// Exception: None. A mismatch terminates the check.
void network_edges()
{
    Fixture f;
    f.wifi(true);
    f.pc(true, 1000000);
    f.tick(1000000);
    f.tick(1500000, Cue::WifiConnected);
    f.wifi(false);
    f.tick(2000000);
    f.tick(5000000, Cue::WifiLost);
    f.wifi(true);
    f.pc(false, 5000000);
    f.tick(5100000);
    f.tick(5600000, Cue::WifiConnected);
    f.pc(true, 1500000); // Old retained discovery result.
    f.tick(5700000);
    f.pc(true, 6000000);
    f.tick(6000000);
    f.pc(false, 6100000);
    f.tick(6100000);
    f.tick(9100000, Cue::PcLost);
    f.pc(true, 9200000);
    f.tick(9200000, Cue::PcConnected);
    f.tick(9300000);
}

// No parameters. A provisioning result and the underlying LAN edge yield exactly one notice.
// Exception: None. A mismatch terminates the check.
void provisioning_edges()
{
    Fixture f;
    f.wifi(true);
    f.tick(1000000);
    f.tick(1500000, Cue::WifiConnected);
    auto &session = pairing.provisioning;
    session.data_valid = true;
    session.session_id = 1;
    session.state = Pairing::Connecting;
    f.wifi(false);
    f.tick(2000000);
    session.state = Pairing::Failed;
    f.tick(2100000, Cue::ProvisioningFailed);
    f.tick(5200000);
    session.session_id = 2;
    session.state = Pairing::Connecting;
    f.wifi(true);
    f.tick(5300000);
    f.tick(5800000);
    session.state = Pairing::Success;
    session.last_error = ESP_OK;
    pairing.wifi_online = true;
    f.tick(5900000, Cue::WifiConnected);
    f.tick(6600000);
}

// No parameters. USB presence, redraws, missed cues and the microphone cannot manufacture fresh battery events.
// Exception: None. A mismatch terminates the check.
void battery_edges()
{
    Fixture f;
    f.tick(1000000);
    auto &power = f.hardware.battery;
    power.usb_present = true;
    f.tick(1100000);
    std::strcpy(power.power_state, "charging");
    f.tick(1200000, Cue::Charging);
    f.tick(1300000);
    power.data_stale = true;
    f.tick(1400000);
    power.data_stale = false;
    f.tick(1500000);
    power.usb_present = false;
    std::strcpy(power.power_state, "discharging");
    using Kind = CODY::BatteryAlertKind;
    f.battery = {1, Kind::Level50, 50, 50};
    f.tick(1600000, Cue::BatteryHalf);
    f.battery = {2, Kind::Level20, 20, 20};
    f.tick(1700000, Cue::BatteryLow);
    f.battery = {3, Kind::Level10, 10, 10};
    f.tick(1800000, Cue::BatteryCritical);
    f.battery = {4, Kind::Level5, 5, 5};
    f.voice.input.started_at_us = 1900000;
    f.voice.input.phase = Phase::Listening;
    f.tick(1900000);
    require(suspended, "active microphone must suppress output");
    f.voice.input.phase = Phase::Cancelled;
    f.voice.input.changed_at_us = 2000000;
    f.tick(2000000, Cue::BatteryCritical, 2);
    f.tick(2100000);
    f.voice.input.phase = Phase::Idle;
    f.battery = {5, Kind::Empty, 0, 0};
    suppress = true;
    f.tick(2200000, Cue::BatteryCritical, 3); // The owner suppresses the single attempt.
    suppress = false;
    f.tick(2300000);
}

// No parameters. Transmitting END, receiving bytes on the PC and native queue acceptance are different milestones.
// Exception: None. A mismatch terminates the check.
void voice_edges()
{
    Fixture f;
    auto &input = f.voice.input;
    input.phase = Phase::StartCountdown;
    input.started_at_us = input.changed_at_us = 1000000;
    input.countdown_seconds = 3;
    f.tick(1000000, Cue::VoiceStart);
    f.tick(1100000);
    input.phase = Phase::Listening;
    f.tick(2000000);
    input.phase = Phase::Sending;
    f.tick(3000000);
    input.end_sent = true;
    input.changed_at_us = 3100000;
    f.tick(3100000, Cue::VoiceSend);
    input.phase = Phase::Received;
    input.changed_at_us = 3200000;
    f.tick(3200000);
    f.tick(6200000);
    input.phase = Phase::Delivered;
    input.changed_at_us = 6300000;
    f.tick(6300000);
    f.tick(9300000, Cue::VoiceQueued);
    f.tick(9400000);
    input.started_at_us = input.changed_at_us = 10000000;
    f.tick(14000000); // A first observation after the terminal freshness window stays silent.
    input.phase = Phase::Cancelled;
    input.end_sent = false;
    input.started_at_us = input.changed_at_us = 15000000;
    f.tick(15000000);
    f.tick(18000000, Cue::VoiceCancelled);
    input.phase = Phase::Failed;
    input.failure = LUNASHELL::VoiceInputFailure::Destination;
    input.started_at_us = input.changed_at_us = 19000000;
    f.tick(19000000, Cue::VoiceFailure, 2);
    f.tick(19100000);
    input.phase = Phase::Unconfirmed;
    input.end_sent = true;
    input.started_at_us = input.changed_at_us = 20000000;
    f.tick(20000000, Cue::VoiceUnconfirmed);
    f.tick(20100000);
}

// No parameters. Every family rotates through its authored samples without immediate repeats.
// Exception: None. A mismatch terminates the check.
void muse_variant_rotation()
{
    Fixture f;
    struct SymbolFamily {
        Symbol symbol;
        std::array<Cue, 3> variants;
    };
    constexpr SymbolFamily symbols[] = {
        {Symbol::Question, {Cue::MuseQuestionA, Cue::MuseQuestionB, Cue::MuseQuestionC}},
        {Symbol::Exclamation, {Cue::MuseExclamationA, Cue::MuseExclamationB, Cue::MuseExclamationC}},
        {Symbol::Idea, {Cue::MuseIdeaA, Cue::MuseIdeaB, Cue::MuseIdeaC}},
        {Symbol::Thinking, {Cue::MuseThinkingA, Cue::MuseThinkingB, Cue::MuseThinkingC}},
        {Symbol::Heart, {Cue::MuseHeartA, Cue::MuseHeartB, Cue::MuseHeartC}},
        {Symbol::Sweat, {Cue::MuseSweatA, Cue::MuseSweatB, Cue::MuseSweatC}},
        {Symbol::Tension, {Cue::MuseTensionA, Cue::MuseTensionB, Cue::MuseTensionC}},
        {Symbol::Sleep, {Cue::MuseSleepA, Cue::MuseSleepB, Cue::MuseSleepC}},
    };
    for (std::size_t turn = 0; turn < 4; ++turn) {
        for (const auto &family : symbols) {
            f.muse(family.symbol, Emotion::None, family.variants[turn % family.variants.size()]);
        }
    }
    struct EmotionFamily {
        Emotion emotion;
        std::array<Cue, 2> variants;
    };
    constexpr EmotionFamily emotions[] = {
        {Emotion::Joy, {Cue::MuseJoyA, Cue::MuseJoyB}},
        {Emotion::Fear, {Cue::MuseFearA, Cue::MuseFearB}},
        {Emotion::Sadness, {Cue::MuseSadnessA, Cue::MuseSadnessB}},
        {Emotion::Crying, {Cue::MuseCryingA, Cue::MuseCryingB}},
    };
    for (std::size_t turn = 0; turn < 3; ++turn) {
        for (const auto &family : emotions) {
            f.muse(Symbol::None, family.emotion, family.variants[turn % family.variants.size()]);
        }
    }
    f.muse(Symbol::None, Emotion::None, Cue::None, LUNASHELL_CUE_SUPPRESSED);
    f.voice.input.phase = Phase::Listening;
    f.muse(Symbol::Heart, Emotion::Joy, Cue::None, LUNASHELL_CUE_SUPPRESSED, &f.voice);
    suppress = true;
    f.muse(Symbol::Heart, Emotion::Joy, Cue::MuseJoyB, LUNASHELL_CUE_SUPPRESSED);
    suppress = false;
    f.muse(Symbol::Heart, Emotion::Joy, Cue::MuseJoyB);
    f.muse(Symbol::Heart, Emotion::None, Cue::MuseHeartB);
}

// No parameters. Codex effects follow recent visible edges and never replay retained poses.
// Exception: None. A mismatch terminates the check.
void cody_now_sound_edges()
{
    using Activity = LUNASHELL::CodexActivityState;
    using Compaction = LUNASHELL::CodexCompactionState;
    using Pose = CODY::CodyNowSoundPhase;
    Fixture f;
    LUNASHELL::CodexTechnicalObservation observed{};
    auto &activity = observed.link.activity;
    auto &technical = observed.technical;
    std::strcpy(activity.chat_id, "chat-a");
    std::strcpy(technical.chat_id, "chat-a");
    std::strcpy(technical.turn_id, "turn-a");
    std::strcpy(activity.description, "Build project");
    technical.data_valid = true;
    technical.last_error = ESP_OK;
    technical.activity_age_valid = true;
    technical.compaction_valid = true;
    technical.compaction_age_valid = true;
    // now: Receiver time; pose: Actual retired pose; expected: At most one dispatch attempt.
    // visible: False when navigating away or losing live data.
    // Exception: None. A mismatch terminates the check.
    const auto retire = [&](int64_t now, Pose pose, Cue expected = Cue::None, bool visible = true) {
        clock_us = now;
        submissions = 0;
        CODY::update_cody_now_sound(f.effects, visible ? &observed : nullptr, pose, nullptr, now);
        require(submissions == (expected == Cue::None ? 0U : 1U), "unexpected Cody Now sound");
        if (expected != Cue::None) {
            require(recorded.cue_id == static_cast<uint32_t>(expected) &&
                recorded.channel == LUNASHELL_AUDIO_PET && recorded.mix_role == LUNASHELL_AUDIO_MIX_EFFECT &&
                recorded.samples && recorded.sample_count > 0, "incorrect Cody Now effect or playback priority");
        }
    };
    technical.received_at_us = 1000000;
    activity.state = Activity::Working;
    retire(1000000, Pose::Quiet);
    activity.state = Activity::Running;
    retire(1100000, Pose::Typing, Cue::Editing);
    ++activity.revision;
    ++technical.revision;
    retire(1200000, Pose::Typing); // A newer publication of the same visible action.
    retire(1300000, Pose::Quiet, Cue::None, false);
    retire(1400000, Pose::Typing); // Reopening on a retained command is quiet.

    technical.compaction = Compaction::Active;
    technical.compaction_sequence = 1;
    busy = true;
    retire(1500000, Pose::Compacting, Cue::MuseTensionA);
    busy = false;
    retire(1600000, Pose::Compacting, Cue::MuseTensionA);
    retire(1700000, Pose::Compacting);
    technical.compaction = Compaction::Refreshed;
    retire(1800000, Pose::Quiet);
    retire(1900000, Pose::Typing); // Resuming the interrupted animation must not repeat typing.

    activity.state = Activity::Working;
    retire(2000000, Pose::Quiet);
    activity.state = Activity::Running;
    technical.received_at_us = 2000000;
    technical.activity_age_at_receive_us = 3900000;
    busy = true;
    retire(2050000, Pose::Typing, Cue::Editing);
    retire(2100000, Pose::Typing); // The busy deadline comes from the original event age.
    technical.received_at_us = 2110000;
    technical.activity_age_at_receive_us = 0;
    busy = false;
    retire(2110000, Pose::Typing);

    std::strcpy(activity.chat_id, "chat-b");
    retire(2200000, Pose::Typing); // A late sample from the old chat does not correlate.
    std::strcpy(technical.chat_id, "chat-b");
    std::strcpy(technical.turn_id, "turn-b");
    retire(2300000, Pose::Typing); // An already-running action in the newly followed chat is quiet.
    activity.state = Activity::Working;
    retire(2400000, Pose::Quiet);
    activity.state = Activity::Running;
    suppress = true;
    retire(2500000, Pose::Typing, Cue::Editing);
    suppress = false;
    retire(2600000, Pose::Typing); // Turning sound on does not replay a suppressed effect.
    activity.state = Activity::Working;
    retire(2700000, Pose::Quiet);
    activity.state = Activity::Running;
    technical.activity_age_at_receive_us = 4000000;
    retire(2800000, Pose::Typing);
}

// No parameters. The display's retired presentation yields one opportunity per independent reaction.
// Exception: None. A mismatch terminates the check.
void muse_presentation_edges()
{
    Fixture f;
    CODY::MusePresentationAudio audio{};
    CODY::observe_muse_presentation_audio(audio, Symbol::Heart, Emotion::Joy, 1, 110);
    auto cue = CODY::next_muse_presentation_cue(audio, 100);
    require(cue.symbol == Symbol::None && cue.emotion == Emotion::Joy, "face and matching overlay share the original sound");
    busy = true;
    f.muse(cue.symbol, cue.emotion, Cue::MuseJoyA, LUNASHELL_CUE_DROPPED_BUSY);
    CODY::observe_muse_presentation_audio(audio, Symbol::Heart, Emotion::Joy, 1, 200);
    cue = CODY::next_muse_presentation_cue(audio, 109);
    require(cue.emotion == Emotion::Joy, "busy admission can retry the visible reaction");
    require(audio.emotion_due_us == 110, "redraw must not refresh a busy reaction's deadline");
    busy = false;
    f.muse(cue.symbol, cue.emotion, Cue::MuseJoyA);
    CODY::consume_muse_presentation_cue(audio, cue);
    CODY::observe_muse_presentation_audio(audio, Symbol::Heart, Emotion::Joy, 1, 220);
    cue = CODY::next_muse_presentation_cue(audio, 120);
    require(cue.symbol == Symbol::None && cue.emotion == Emotion::None, "redraw replays neither sound");
    CODY::observe_muse_presentation_audio(audio, Symbol::Heart, Emotion::Joy, 2, 230);
    cue = CODY::next_muse_presentation_cue(audio, 130);
    f.muse(cue.symbol, cue.emotion, Cue::MuseJoyB);
    CODY::consume_muse_presentation_cue(audio, cue);
    CODY::observe_muse_presentation_audio(audio, Symbol::None, Emotion::Joy, 3, 240);
    cue = CODY::next_muse_presentation_cue(audio, 140);
    f.muse(cue.symbol, cue.emotion, Cue::MuseJoyA);
    CODY::consume_muse_presentation_cue(audio, cue);
    CODY::observe_muse_presentation_audio(audio, Symbol::Heart, Emotion::Joy, 3, 250);
    cue = CODY::next_muse_presentation_cue(audio, 150);
    require(cue.symbol == Symbol::None && cue.emotion == Emotion::None,
        "a matching overlay arriving after the expression must stay silent");
    CODY::observe_muse_presentation_audio(audio, Symbol::Heart, Emotion::None, 0, 260);
    cue = CODY::next_muse_presentation_cue(audio, 160);
    require(cue.symbol == Symbol::None && cue.emotion == Emotion::None,
        "a matched overlay does not replay when the expression disappears");
    CODY::observe_muse_presentation_audio(audio, Symbol::None, Emotion::Fear, 4, 270);
    CODY::observe_muse_presentation_audio(audio, Symbol::None, Emotion::None, 0, 280);
    require(CODY::next_muse_presentation_cue(audio, 180).emotion == Emotion::None,
        "an expression that disappears while waiting cannot play later");
    CODY::observe_muse_presentation_audio(audio, Symbol::Question, Emotion::Crying, 5, 290);
    cue = CODY::next_muse_presentation_cue(audio, 190);
    f.muse(cue.symbol, cue.emotion, Cue::MuseCryingA);
    CODY::consume_muse_presentation_cue(audio, cue);
    cue = CODY::next_muse_presentation_cue(audio, 190);
    f.muse(cue.symbol, cue.emotion, Cue::MuseQuestionA);
    CODY::consume_muse_presentation_cue(audio, cue);
    CODY::observe_muse_presentation_audio(audio, Symbol::None, Emotion::Fear, 6, 300);
    require(CODY::next_muse_presentation_cue(audio, 300).emotion == Emotion::None,
        "a visible expression expires at its admission deadline");

    require(CODY::muse_face_shares_symbol(Symbol::Exclamation, Emotion::Fear) &&
        CODY::muse_face_shares_symbol(Symbol::Tension, Emotion::Sadness) &&
        CODY::muse_face_shares_symbol(Symbol::Sweat, Emotion::Crying),
        "each combined expression must identify its own matching overlay");
}
} // namespace

// The fixture supplies canonical observations and records requests made by the real product wrappers.
namespace LUNASHELL {
// No parameters. Supply the single observation service expected by the product.
// Exception: None.
DeviceSnapshotService &DeviceSnapshotService::instance()
{
    static DeviceSnapshotService service;
    return service;
}

// out: Receives an empty event inbox, independent of the peer's connectivity.
// Exception: None.
esp_err_t DeviceSnapshotService::readCodexEventObservation(CodexEventSnapshot &out) const
{
    out = {};
    return ESP_OK;
}

// out: Receives the current synthetic provisioning observation.
// Exception: None.
esp_err_t DeviceSnapshotService::readPairingObservation(PairingObservation &out) const
{
    out = pairing;
    return ESP_OK;
}

// Unused observation: No remote inbox event exists in these scenarios.
// Exception: Reaching this owner fails the check.
esp_err_t DeviceSnapshotService::readCodyEventVisualObservation(CodyEventVisualObservation &) const
{
    std::abort();
}

// Unused active flag: No invalid cue is expected.
// Unused mean level: No device measurement is fabricated.
// Unused sample rate: Valid playback is captured at submission.
// Unused volume: No physical gain is measured.
// Unused error: Any invalid cue fails the check.
// Unused cue identity: The valid catalog is linked from the real source.
// Exception: Reaching this error reporter fails the check.
esp_err_t DeviceSnapshotService::reportPlayback(bool, uint32_t, uint32_t, int, esp_err_t, uint32_t)
{
    std::abort();
}
} // namespace LUNASHELL
namespace CODY {
// Unused cue: No pet audition occurs in a functional device event.
// Unused clip: No mock pet samples are provided.
// Exception: Reaching this unrelated owner fails the check.
esp_err_t pet_audio_clip(PetCue, PetAudioClip &)
{
    std::abort();
}
} // namespace CODY

// No parameters. Return the deterministic time of the current fixture tick.
// Exception: None.
extern "C" int64_t esp_timer_get_time() { return clock_us; }

// Unused policy: Preparation enables capture of requests at the output boundary.
// Exception: None.
extern "C" esp_err_t LUNASHELL_audio_prepare_personality(const lunashell_personality_audio_policy_t *)
{
    return ESP_OK;
}

// value: Actual caller decision to protect the microphone.
// Exception: None.
extern "C" esp_err_t LUNASHELL_audio_set_codex_suspended(bool value)
{
    suspended = value;
    return ESP_OK;
}

// Unused enabled flag: These scenarios change policy only at the output boundary.
// Exception: Reaching a UI settings setter fails the check.
extern "C" esp_err_t LUNASHELL_audio_set_codex_enabled(bool)
{
    std::abort();
}

// request: Actual immutable PCM descriptor emitted by the application.
// status: Receives deterministic owner admission, including explicit policy suppression.
// Exception: None.
extern "C" esp_err_t LUNASHELL_audio_submit(const lunashell_audio_request_t *request, lunashell_audio_cue_status_t *status)
{
    ++submissions;
    recorded = *request;
    auto state = LUNASHELL_CUE_DISPATCHED;
    if (suppress || suspended) state = LUNASHELL_CUE_SUPPRESSED;
    else if (busy) state = LUNASHELL_CUE_DROPPED_BUSY;
    *status = {state, ESP_OK, ++sequence, request->cue_id};
    return ESP_OK;
}

// request_sequence: Last admission sequence queried by the warning owner.
// cue_id: Exact cue associated with that admission.
// status: Receives completion for that request alone.
// Exception: None. A mismatched query fails the fixture.
extern "C" esp_err_t LUNASHELL_audio_get_cue_status(uint32_t request_sequence, uint32_t cue_id, lunashell_audio_cue_status_t *status)
{
    require(request_sequence == sequence && cue_id == recorded.cue_id, "uncorrelated completion query");
    *status = {LUNASHELL_CUE_COMPLETED, ESP_OK, request_sequence, cue_id};
    return ESP_OK;
}

// No parameters. Run the real producer and asset resolver in each isolated scenario.
// Exception: None. A mismatch terminates the check.
int main()
{
    network_edges();
    provisioning_edges();
    battery_edges();
    voice_edges();
    muse_variant_rotation();
    cody_now_sound_edges();
    muse_presentation_edges();
    std::puts("Device sound contracts passed.");
}
