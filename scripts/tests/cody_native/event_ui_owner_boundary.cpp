/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 *
 * VBWR E */

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "CODY_whatsapp_service.hpp"
#include "CODY_settings.hpp"
#include "CODY_settings_service.hpp"
#include "CODY_codex_audio.hpp"
#include "CODY_dirty_plan.hpp"
#include "CODY_muse_frame.hpp"
#include "CODY_notifications.hpp"
#include "CODY_personality.hpp"
#include "CODY_pixel_avatar.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "esp_timer.h"
#include "qrcode.h"
#include "freertos/task.h"

#if CODY_TEST_VOICE_ADMISSION
#include "LUNASHELL_tts.hpp"

namespace VoiceFixture {
bool sounds_enabled = false;
unsigned request_count = 0;
char text[32]{};
LUNASHELL::SpeechLanguage language = LUNASHELL::SpeechLanguage::English;
}

extern "C" bool LUNASHELL_audio_user_sounds_enabled()
{
    return VoiceFixture::sounds_enabled;
}

// The speech fixture never enters the buttons guide. These placeholders cannot
// satisfy the native indexed-image header or geometry validation.
extern "C" {
extern const uint8_t cody_onboarding_button_start[] = {0};
extern const uint8_t cody_onboarding_button_end[] = {0};
}
#endif

namespace HomeFixture {
const LUNASHELL::CodexTechnicalObservation *observation = nullptr;
int64_t now_us = 0;
esp_err_t read_error = ESP_OK;
}

namespace {
// owner: Exact service unexpectedly reached by the event layout fixture.
// Exception: Aborts instead of fabricating success, observations or task execution.
[[noreturn]] void unexpected_owner(const char *owner)
{
    std::fprintf(stderr, "Event UI fixture crossed an excluded owner: %s\n", owner);
    std::abort();
}
}

namespace CODY {

// frame: No Muse pixels are authored by this isolated event fixture.
// theme_id: No character theme is selected here.
// Aborts on access outside the event presenter's boundary.
void apply_muse_character_theme(PixelAvatarFrame &, uint8_t)
{
    unexpected_owner(__func__);
}

// result: No WhatsApp account observation belongs to the event fixture.
// Aborts if a layout attempts to access the real service.
esp_err_t read_whatsapp(WhatsAppObservation &)
{
    unexpected_owner(__func__);
}

// No parameters. Aborts if the event presenter attempts to start a WhatsApp session.
esp_err_t start_whatsapp()
{
    unexpected_owner(__func__);
}

// No parameters. Aborts if the event presenter attempts to stop a WhatsApp session.
esp_err_t stop_whatsapp()
{
    unexpected_owner(__func__);
}

// Unnamed id: The layout fixture never looks up a live local notification.
// Unnamed result: No source record is fabricated by a presentation scenario.
// Exception: Aborts if the real local notification owner is reached.
esp_err_t read_notification(uint32_t, Notification &)
{
    unexpected_owner(__func__);
}

// Unnamed id: No local record may be marked read by this layout fixture.
// Exception: Aborts instead of changing or inventing owner read state.
esp_err_t mark_notification_read(uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed frame: No mascot frame is composed for event layout.
// Unnamed input: No mascot pose is synthesized.
// Exception: Aborts if the setup mascot route is reached.
PixelAvatarComposeStatus compose_muse_frame(PixelAvatarFrame &, PixelAvatarInput)
{
    unexpected_owner(__func__);
}

// Unnamed seed: No mascot animation sequence is restarted.
// Exception: Aborts if the setup mascot route is reached.
void reset_muse_animation(uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed frame: No mascot artwork is provided.
// Unnamed viewport: No mascot geometry is synthesized.
// Unnamed strip: No mascot pixels are written.
// Unnamed first_row: No mascot row is drawn.
// Unnamed first_column: No mascot column is drawn.
// Exception: Aborts if the setup mascot route is reached.
esp_err_t draw_pixel_avatar_rows(const PixelAvatarFrame &, CODY2D::Rect,
    CODY2D::Surface, uint16_t, uint16_t)
{
    unexpected_owner(__func__);
}

// Unnamed preference: No preferences are written in this layout fixture.
// Unnamed value: No persisted value is fabricated.
// Exception: Aborts instead of claiming a settings write.
esp_err_t persist_companion_preference(PreferenceId, uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed first_boot: No first-boot preference is saved.
// Exception: Aborts instead of claiming a settings write.
esp_err_t persist_first_boot(bool)
{
    unexpected_owner(__func__);
}

// These settings owners are outside the event presentation fixture.
esp_err_t persist_birth_intro_pending(bool)
{
    unexpected_owner(__func__);
}

esp_err_t reconcile_audio_preferences()
{
    unexpected_owner(__func__);
}

// Unnamed step: Tour persistence is outside event presentation coverage.
// Exception: Aborts instead of fabricating a successful settings write.
esp_err_t persist_onboarding_tour_step(uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed wake: The layout fixture must not register or notify a settings worker.
// Exception: Aborts instead of claiming ownership of asynchronous persistence.
esp_err_t register_settings_lifecycle_worker(void (*)())
{
    unexpected_owner(__func__);
}

// No parameters: Lifecycle persistence belongs to its separate settings contract.
// Exception: Aborts instead of draining or fabricating a settings command result.
bool process_settings_lifecycle_command()
{
    unexpected_owner(__func__);
}

// Unnamed cue: Playback remains outside layout coverage, including explicit Home scenarios.
// Unnamed status: No successful audio-owner result is synthesized.
// Exception: Home receives an explicit optional failure; other scenarios abort.
esp_err_t notify_codex_audio(CodexAudioCue, CodexAudioStatus &, lunashell_audio_mix_role_t)
{
    if (HomeFixture::observation != nullptr) { return ESP_FAIL; }
    unexpected_owner(__func__);
}

// Unnamed alert: Question playback remains outside this layout fixture.
// Unnamed status: No successful playback is synthesized.
// Exception: Aborts if a layout scenario unexpectedly reaches the audio owner.
esp_err_t notify_question_audio(QuestionAudioAlert, CodexAudioStatus &)
{
    unexpected_owner(__func__);
}

// Unnamed suspended: No shared audio lifecycle is changed.
// Exception: Home receives an explicit optional failure; other scenarios abort.
esp_err_t set_codex_audio_suspended(bool)
{
    if (HomeFixture::observation != nullptr) { return ESP_FAIL; }
    unexpected_owner(__func__);
}

// Unnamed frame: Personality rendering is covered by its separate native fixture.
// Unnamed strip: No untested sprite pixels are manufactured here.
// Unnamed first_row: No sprite coordinate is synthesized.
// Unnamed first_column: No sprite coordinate is synthesized.
// Exception: Aborts outside the event text/card renderer.
esp_err_t draw_personality_rows(const PersonalityFrame &, CODY2D::Surface, uint16_t, uint16_t)
{
    unexpected_owner(__func__);
}

// Unnamed plan: DMA/damage retirement is covered separately from event layout.
// Unnamed damage: No synthetic retirement outcome is admitted.
// Exception: Aborts outside the event text/card renderer.
esp_err_t include_damage(DirtyPlan &, const DamageRect &)
{
    unexpected_owner(__func__);
}
} // namespace CODY

namespace LUNASHELL {
#if CODY_TEST_VOICE_ADMISSION
// request: The real action worker's input, captured without synthesizing or playing it.
// request_id: Stand-in identity returned only after the complete bounded request is captured.
// Exception: Returns invalid input or the explicit test admission.
esp_err_t request_speech(const SpeechRequest &request, uint32_t &request_id)
{
    if (request.text == nullptr || request.text_bytes >= sizeof(VoiceFixture::text)) return ESP_ERR_INVALID_ARG;
    ++VoiceFixture::request_count;
    std::memcpy(VoiceFixture::text, request.text, request.text_bytes);
    VoiceFixture::text[request.text_bytes] = '\0';
    VoiceFixture::language = request.language;
    request_id = VoiceFixture::request_count;
    return ESP_OK;
}

// Unnamed parameters: Codex message synthesis is outside this explicit test request.
// Exception: Aborts on an unexpected owner call.
esp_err_t request_codex_speech(const SpeechRequest &, const SpeechEventIdentity &, uint32_t &)
{
    unexpected_owner(__func__);
}

// Unnamed observation: No speech playback or completion is fabricated.
// Exception: Aborts on an unexpected owner call.
esp_err_t DeviceSnapshotService::readSpeechObservation(SpeechObservation &) const
{
    unexpected_owner(__func__);
}
#endif

// No parameters: only explicit Home fixtures admit a host-only service boundary.
// Exception: Aborts unless a synthetic observation was deliberately installed.
DeviceSnapshotService &DeviceSnapshotService::instance()
{
    if (HomeFixture::observation != nullptr) {
        static DeviceSnapshotService fixture_service;
        return fixture_service;
    }
    unexpected_owner(__func__);
}

// Unnamed observation: The event fixture cannot read hardware state.
// Exception: Aborts instead of fabricating a snapshot.
esp_err_t DeviceSnapshotService::readHardwareStatus(HardwareStatus &) const
{
    unexpected_owner(__func__);
}

// Unnamed observation: The event fixture cannot read a Wi-Fi scan.
// Exception: Aborts instead of fabricating scan results.
esp_err_t DeviceSnapshotService::readWifiScanObservation(WifiScanSnapshot &) const
{
    unexpected_owner(__func__);
}

// Unnamed observation: No radio or battery state is fabricated.
// Exception: Aborts instead of reading or replacing the canonical snapshot.
esp_err_t DeviceSnapshotService::readConnectivityObservation(ConnectivityObservation &) const
{
    unexpected_owner(__func__);
}

// Unnamed observation: No options value is fabricated.
// Exception: Aborts instead of reading or replacing the canonical snapshot.
esp_err_t DeviceSnapshotService::readCodyOptionsObservation(CodyOptionsObservation &) const
{
    unexpected_owner(__func__);
}

// These observations belong to device settings and clock flows, which this
// event layout fixture deliberately does not emulate.
esp_err_t DeviceSnapshotService::readCodexPresenceStatus(CodexPresenceStatus &) const
{
    unexpected_owner(__func__);
}

esp_err_t DeviceSnapshotService::readCodyIdleObservation(CodyIdleObservation &) const
{
    unexpected_owner(__func__);
}

esp_err_t DeviceSnapshotService::readCodyEventVisualObservation(CodyEventVisualObservation &) const
{
    unexpected_owner(__func__);
}

esp_err_t DeviceSnapshotService::readCodyParallaxObservation(CodyParallaxObservation &) const
{
    unexpected_owner(__func__);
}

esp_err_t DeviceSnapshotService::readCodyCharacterThemeObservation(CodyCharacterThemeObservation &) const
{
    unexpected_owner(__func__);
}

esp_err_t DeviceSnapshotService::readClockObservation(ClockSnapshot &) const
{
    unexpected_owner(__func__);
}

// Unnamed observation: Saved-network identity belongs to setup, outside this fixture.
// Exception: Aborts instead of manufacturing device or Wi-Fi observations.
esp_err_t DeviceSnapshotService::readDeviceStatusObservation(DeviceStatusObservation &) const
{
    unexpected_owner(__func__);
}

// Unnamed power: The event fixture cannot observe a physical reset.
// Exception: Aborts on a cross-feature read.
esp_err_t DeviceSnapshotService::readPowerState(PowerManagementSnapshot &) const
{
    unexpected_owner(__func__);
}

// Unnamed observation: Questions are supplied explicitly to the presenter under test.
// Exception: Aborts instead of reading or replacing the canonical snapshot.
esp_err_t DeviceSnapshotService::readCodexEventObservation(CodexEventSnapshot &) const
{
    unexpected_owner(__func__);
}

// observation: Receives only the explicitly installed host fixture; never firmware data.
// Exception: Returns injected read failure; aborts when no Home fixture is active.
esp_err_t DeviceSnapshotService::readCodexTechnicalObservation(CodexTechnicalObservation &observation) const
{
    if (HomeFixture::observation != nullptr) {
        if (HomeFixture::read_error != ESP_OK) { return HomeFixture::read_error; }
        observation = *HomeFixture::observation;
        return ESP_OK;
    }
    unexpected_owner(__func__);
}

} // namespace LUNASHELL

// No parameters: the fixture cannot request clock synchronization from a PC.
extern "C" esp_err_t LUNASHELL_codex_request_pc_time(void)
{
    unexpected_owner(__func__);
}

// No parameters: the event fixture cannot request network synchronization.
// Exception: Aborts instead of starting the physical time owner.
extern "C" esp_err_t LUNASHELL_time_request_network_sync(void)
{
    unexpected_owner(__func__);
}

// No parameters: Restart is outside event layout coverage.
// Exception: Aborts instead of invoking the physical power owner.
extern "C" esp_err_t LUNASHELL_power_manager_request_restart()
{
    unexpected_owner(__func__);
}

// Unnamed ssid: No wireless network is selected by this fixture.
// Unnamed password: No credentials are admitted.
// Unnamed persist: No network configuration is saved.
// Unnamed selection: No network scan identity is used.
// Exception: Aborts instead of connecting to a network.
extern "C" esp_err_t LUNASHELL_wifi_connect_selected(const char *, const char *,
    bool, const LUNASHELL_wifi_selection_t *)
{
    unexpected_owner(__func__);
}

// No parameters: Wi-Fi scanning is outside event layout coverage.
// Exception: Aborts instead of initiating a physical scan.
extern "C" esp_err_t LUNASHELL_wifi_start_scan()
{
    unexpected_owner(__func__);
}

// Unnamed seconds: No physical device standby policy is changed.
// Exception: Aborts instead of reporting hardware success.
extern "C" esp_err_t LUNASHELL_power_manager_set_scene_standby_override(uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed request ID: The event fixture cannot admit a factory reset.
// Exception: Aborts on a cross-feature action.
extern "C" esp_err_t LUNASHELL_power_manager_request_factory_reset(uint32_t *)
{
    unexpected_owner(__func__);
}

// Unnamed buffer: No network QR payload is produced.
// Unnamed buffer_size: No buffer content is fabricated.
// Unnamed session_id: No session owner is invoked.
// Exception: Aborts instead of reporting provisioning success.
extern "C" esp_err_t LUNASHELL_provisioning_copy_qr(char *, size_t, uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed action: No provisioning action is admitted.
// Unnamed expected_attempt_id: No physical attempt identity is fabricated.
// Exception: Aborts instead of invoking device provisioning.
extern "C" esp_err_t LUNASHELL_pairing_request(LUNASHELL_pairing_action_t, uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed action: No pairing or discovery action is admitted.
// Unnamed expected_attempt_id: No physical attempt identity is fabricated.
// Exception: Aborts instead of invoking a transport owner.
extern "C" esp_err_t LUNASHELL_codex_link_request(LUNASHELL_codex_link_action_t, uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed buffer: No pairing code is generated or copied.
// Unnamed buffer_size: No buffer content is fabricated.
// Unnamed expected_attempt_id: No pairing attempt is admitted.
// Exception: Aborts instead of invoking a transport owner.
extern "C" esp_err_t LUNASHELL_codex_link_copy_pairing_code(char *, size_t, uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed expected_request_id: No reply is admitted by a layout-only check.
// Unnamed choice_id: No automatic selection or network message is created.
// Exception: Aborts instead of fabricating reply delivery.
extern "C" esp_err_t LUNASHELL_codex_event_reply(const char *, const char *)
{
    unexpected_owner(__func__);
}

// Unnamed expected_request_id: No event is dismissed by a layout-only check.
// Exception: Aborts instead of changing a controller event.
extern "C" esp_err_t LUNASHELL_codex_event_dismiss(const char *)
{
    unexpected_owner(__func__);
}

// No parameters: explicit Home fixtures supply their deterministic receipt clock.
// Exception: Aborts when no Home fixture is active; never accesses physical time.
extern "C" int64_t esp_timer_get_time()
{
    if (HomeFixture::observation != nullptr) { return HomeFixture::now_us; }
    unexpected_owner(__func__);
}

// Unnamed handle: QR encoding is outside event layout coverage.
// Exception: Aborts instead of fabricating QR geometry.
int esp_qrcode_get_size(esp_qrcode_handle_t)
{
    unexpected_owner(__func__);
}

// Unnamed handle: QR encoding is outside event layout coverage.
// Unnamed column: No QR module is read.
// Unnamed row: No QR module is read.
// Exception: Aborts instead of fabricating QR pixels.
bool esp_qrcode_get_module(esp_qrcode_handle_t, int, int)
{
    unexpected_owner(__func__);
}

// Unnamed configuration: No QR codec is invoked.
// Unnamed payload: No credential or network payload is encoded.
// Exception: Aborts instead of fabricating QR generation.
esp_err_t esp_qrcode_generate(const esp_qrcode_config_t *, const char *)
{
    unexpected_owner(__func__);
}

// Unnamed clear_on_exit: No production worker is executed in this layout check.
// Unnamed timeout: No RTOS timing is emulated.
// Exception: Aborts if a hardware work loop is entered.
uint32_t ulTaskNotifyTake(bool, uint32_t)
{
    unexpected_owner(__func__);
}

// Unnamed task: No production worker is notified in this layout check.
// Exception: Aborts if an asynchronous owner operation is admitted.
BaseType_t xTaskNotifyGive(TaskHandle_t)
{
    unexpected_owner(__func__);
}

// Unnamed worker: No production worker is started in this layout check.
// Unnamed name: No fake worker identity is created.
// Unnamed stack_bytes: No device stack is allocated.
// Unnamed argument: No task context is admitted.
// Unnamed priority: No task scheduling is emulated.
// Unnamed stack: No static task storage is consumed.
// Unnamed storage: No task control block is initialized.
// Exception: Aborts if an asynchronous owner is created.
TaskHandle_t xTaskCreateStatic(void (*)(void *), const char *, uint32_t, void *, uint32_t,
                              StackType_t *, StaticTask_t *)
{
    unexpected_owner(__func__);
}

// Unnamed request_id: Question selection is outside the layout-only fixture.
// Exception: Aborts if a read-only gesture reaches a transport owner.
extern "C" esp_err_t LUNASHELL_codex_event_select(const char *)
{
    unexpected_owner(__func__);
}
