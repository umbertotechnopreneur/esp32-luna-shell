// Exercise production device event selection and the actual authored bank with a recording output boundary.
#include "CODY_device_effects.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using Cue = CODY::CodexAudioCue;
using Phase = LUNASHELL::VoiceInputPhase;
using Pairing = LUNASHELL::ProvisioningState;

int64_t clock_us;
LUNASHELL::PairingObservation pairing{};
lunashell_audio_request_t recorded{};
unsigned submissions;
uint32_t sequence;
bool suppress;
bool suspended;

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
    *status = {suppress || suspended ? LUNASHELL_CUE_SUPPRESSED : LUNASHELL_CUE_DISPATCHED,
        ESP_OK, ++sequence, request->cue_id};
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
    std::puts("Device sound contracts passed.");
}
