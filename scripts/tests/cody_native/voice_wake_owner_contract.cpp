// Extracted power-owner routes operating only on deterministic host observations.
#include "LUNASHELL_voice_input.hpp"
#include <cassert>
#include <cstdio>

#define ESP_LOGW(...) ((void)0)
enum class ButtonEvent { None, Pressed, Released, ShortPress, LongPress };
namespace LUNASHELL {
enum class DeviceOperatingState { Active, Standby };
enum class DeviceStateReason { PowerButton, Touch };
struct VoiceSnapshot {
    bool data_valid = true, data_stale = false;
    esp_err_t last_error = ESP_OK;
    VoiceInputObservation input{};
};
VoiceSnapshot fixture_voice;
esp_err_t read_error = ESP_OK;
unsigned sent = 0;

struct DeviceSnapshotService {
    // No parameters: deterministic owner for the extracted physical-button handler.
    static DeviceSnapshotService &instance() { static DeviceSnapshotService owner; return owner; }
    // voice: Canonical synthetic state from the current recording.
    esp_err_t readVoiceObservation(VoiceSnapshot &voice) { voice = fixture_voice; return read_error; }
};
// session: Identity frozen on the press edge; production ignores stale session IDs.
// accepted: True only when the corresponding current recording can be committed.
esp_err_t finishVoiceInput(int64_t session, bool &accepted) {
    accepted = session == fixture_voice.input.started_at_us && fixture_voice.input.phase == VoiceInputPhase::Listening;
    if (accepted) ++sent;
    return ESP_OK;
}
}
bool s_boot_armed = true;
auto s_state = LUNASHELL::DeviceOperatingState::Active;
bool requested_standby = false;
auto requested_reason = LUNASHELL::DeviceStateReason::Touch;
esp_err_t transition_result = ESP_OK;

// standby: Requested power target.
// reason: Physical origin preserved across the wake wrapper.
// Exception: Returns the fixture's original transition result.
esp_err_t set_standby(bool standby, LUNASHELL::DeviceStateReason reason) {
    requested_standby = standby;
    requested_reason = reason;
    return transition_result;
}
#include "voice_wake_under_test.inc"

// No parameters: exercise wake routing and the power owner's complete BOOT press/release ownership.
int main() {
    using namespace LUNASHELL;
    assert(wake_from_user_input(true, DeviceStateReason::PowerButton) == ESP_OK);
    assert(requested_standby && requested_reason == DeviceStateReason::PowerButton);
    transition_result = ESP_FAIL;
    assert(wake_from_user_input(false, DeviceStateReason::Touch) == ESP_FAIL);
    assert(!requested_standby && requested_reason == DeviceStateReason::Touch);
    int64_t session = 0;
    auto &input = fixture_voice.input;
    input.started_at_us = 101;
    input.phase = VoiceInputPhase::Listening;
    assert(!consume_ask_boot(ButtonEvent::Pressed, session)); // Native dictation retains BOOT.
    input.mode = VoiceInputMode::Ask;
    input.phase = VoiceInputPhase::Preparing;
    assert(consume_ask_boot(ButtonEvent::Pressed, session));
    input.phase = VoiceInputPhase::Listening;
    assert(consume_ask_boot(ButtonEvent::ShortPress, session) && !sent);
    assert(consume_ask_boot(ButtonEvent::Pressed, session));
    assert(consume_ask_boot(ButtonEvent::LongPress, session) && !sent);
    assert(consume_ask_boot(ButtonEvent::Released, session) && sent == 1);
    assert(!consume_ask_boot(ButtonEvent::Released, session) && sent == 1);
    assert(consume_ask_boot(ButtonEvent::Pressed, session));
    ++input.started_at_us;
    assert(consume_ask_boot(ButtonEvent::ShortPress, session) && sent == 1);
    input.mode = VoiceInputMode::Live;
    assert(!consume_ask_boot(ButtonEvent::Pressed, session));
    input.mode = VoiceInputMode::Ask;
    fixture_voice.data_stale = true;
    assert(!consume_ask_boot(ButtonEvent::Pressed, session));
    fixture_voice.data_stale = false;
    s_boot_armed = false;
    assert(!consume_ask_boot(ButtonEvent::Pressed, session));
    std::puts("PASS wake target and errors, guarded Ask hold/release, stale sessions and other voice modes");
}
