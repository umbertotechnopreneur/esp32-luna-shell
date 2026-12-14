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

#pragma once

#include <cstdint>
#include <cstddef>
#include "CODY_scene.hpp"
#include "CODY_device_capabilities.hpp"
#include "LUNASHELL_codex_events.hpp"
#include "LUNASHELL_speech_state.hpp"
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
struct CodyHostStudioCase;
#endif

namespace LUNASHELL {
enum class CodyCounterPin : uint8_t;
}

namespace CODY {

enum class PreferenceId : uint8_t;
enum class MuseSymbol : uint8_t;

// No parameters: create one bounded action worker before the renderer starts.
esp_err_t onboarding_service_init();

// text: Complete bounded speech text, copied before this call returns.
// text_bytes: Exact nonzero UTF-8 byte length, at most kSpeechMaximumTextBytes.
// event_id: Exact authenticated event identity, at most 32 bytes.
// event_revision: Canonical event revision that produced the text.
// kind: Question event kind.
// state: Pending question or Delivered answer represented by the text.
// selected_id: Exact selected answer identity, empty when none.
// Exception: Returns busy, unavailable or invalid input without starting speech.
esp_err_t request_event_speech(const char *text, size_t text_bytes, const char *event_id,
    uint64_t event_revision, LUNASHELL::CodexEventKind kind, LUNASHELL::CodexEventState state,
    const char *selected_id);

struct EventSpeechResult {
    char event_id[33]{};
    char selected_id[13]{};
    uint64_t revision = 0;
    LUNASHELL::CodexEventKind kind = LUNASHELL::CodexEventKind::None;
    LUNASHELL::CodexEventState state = LUNASHELL::CodexEventState::None;
    esp_err_t error = ESP_OK;
    uint32_t speech_request_id = 0;
};

// result: Receives one exact completed worker admission receipt.
// Returns true once per receipt; worker errors are preserved in result.error.
bool take_event_speech_result(EventSpeechResult &result);

#if defined(CODY_DEVICE_UI_ONLY)
// content: Receives the About link's immutable heading and project QR.
// Exception: Returns the original optional QR preparation error.
esp_err_t prepare_about_project_link(SceneContent &content);
#endif

// No parameters: bind the existing Hello scene to the first-setup journey.
void begin_onboarding();

// No parameters: evaluate saved setup after the existing startup sequence completes.
void request_saved_setup_startup();

// No parameters: true only while the bounded boot connection scene is currently presented.
bool onboarding_startup_active();

// bounds: Receives the exact avatar rectangle only when the last update changed animation alone.
// The renderer compares the current and retired content revisions before consuming this damage.
bool onboarding_startup_animation_damage(DamageRect &bounds);

// completed_scene: Successfully retired display frame, matched against the current startup revision.
// Returns None for hidden, superseded or non-startup content; this query never emits audio or events.
MuseSymbol onboarding_startup_retired_symbol(const SceneFrame &completed_scene);

// scene: Display-owned startup frame, admitted after Wi-Fi and pairing services start.
// first_boot: Effective local setup setting from the existing persistence owner.
// tour_step: Persisted first-run tour page or completion, independent of connectivity setup.
esp_err_t start_device_setup(SceneFrame &scene, bool first_boot, uint8_t tour_step);

// The rendered character and the first-touch target share one native viewport.
inline constexpr LogicalRect kMuseGreetingBounds{89, 74, 288, 288};

// No parameters. Reports whether the first meeting owns the display.
// Exception: None.
bool onboarding_muse_greeting_active();

// No parameters. First-run, personalization and the temporary HTTP setup own BOOT and Home until they exit.
bool onboarding_muse_setup_active();
uint16_t standalone_ui_accent();
// scene: Restored parent of the active name or network editor.
// closed: True when the editor consumed BOOT.
// Exception: Returns the native error when rebuilding the parent.
esp_err_t close_onboarding_keyboard(SceneFrame &scene, bool &closed);
namespace UI { struct WingPalette; }
// No parameters. Exception: Returns the startup QR generation result.
esp_err_t codex_pairing_qr_status();
// bounds: QR viewport. strip, row and column identify a native display tile.
esp_err_t draw_codex_pairing_qr(CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column);

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
struct MuseAppearance;
// scene: Retired display frame. Only controls on this exact content revision accept a new contact.
void onboarding_muse_frame_presented(const SceneFrame &scene);
// appearance: Receives the current preview without publishing any persistent edit.
// Returns false for surfaces that do not present a portrait.
bool onboarding_muse_appearance_preview(MuseAppearance &appearance);
#endif

enum class OnboardingArtwork : uint8_t {
    None = 0, Sofia = 2, OobeControls, OobePersonalize, OobeWifi, OobeCodex, OobeTilt
};
// No parameters. True only while the illustrated Standalone first-run tutorial owns the visible scene.
bool onboarding_standalone_tutorial_active();
// No parameters: current guide background, independent of sensor state.
OnboardingArtwork onboarding_artwork();

// No parameters: true when the ordinary connection or activity route can show the dashboard.
bool onboarding_dashboard_active();

// No parameters: true while the companion presents recovery for a lost PC link.
bool onboarding_connection_lost_active();

// No parameters: true only while displaying the selected PC alert detail.
bool onboarding_pc_alert_detail_active();

// No parameters: the first-run journey remains active through Wi-Fi, tutorial,
// and optional Codex setup until the completion choice is durably saved.
bool onboarding_first_run_active();

// No parameters: decorative tutorial pose, or zero outside a mascot guide page.
uint8_t onboarding_guide_visual();

// No parameters: a local Wi-Fi operation is actually awaiting its result.
bool onboarding_wifi_wait_mascot();

// No parameters: 1 for a pending connection, 2 for a visible failure, 3 for idle guidance.
uint8_t onboarding_connection_mascot();

// No parameters: true only on a top-level Settings menu, not a subpage.
bool onboarding_main_menu_active();

// No parameters. True while a Standalone audio settings page owns the display.
bool onboarding_standalone_audio_active();

// No parameters: display-owner-only guard for the terminal local restart farewell.
bool onboarding_restart_pending();

// x, y: Decorative pixel offsets; text and original touch controls remain fixed.
void set_onboarding_menu_parallax(int8_t x, int8_t y);

// No parameters: true when the native Tools menu may host a Codex child.
bool onboarding_codex_tools_active();

// No parameters: the short guide keeps both available navigation arrows visible.
bool onboarding_quick_guide_active();

// Bounded repaint for the saved Wi-Fi and Codex waiting glyphs.
inline constexpr DamageRect kConnectionActivityBounds{197, 116, 269, 204};

// now_us: Current monotonic time. Zero phase means no connection animation.
uint8_t onboarding_connection_activity_phase(int64_t now_us);

// now_us: Monotonic time used to recognize a settled saved-network startup failure.
bool onboarding_saved_wifi_startup_offline(int64_t now_us);

// phase: Active connection animation step, or zero when the glyph is absent.
// strip: Borrowed RGB565 tile, including its actual stride and byte order.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns the original raster or tile validation failure.
esp_err_t draw_connection_activity_rows(uint8_t phase, CODY2D::Surface strip,
                                       uint16_t first_row, uint16_t first_column);

// No parameters: only stable routes without pending work admit the setup gesture.
bool can_open_setup_menu();

// No parameters: the Home entry is admitted only when its existing worker is free.
bool can_open_wifi_setup_from_home();

// scene: Display-owned scene receiving the explicitly requested Wi-Fi journey.
// Exception: Returns the original admission or route preparation failure.
esp_err_t open_wifi_setup_from_home(SceneFrame &scene);

// scene: Home-owned frame receiving the Bluetooth setup introduction.
// Exception: Returns the original admission or presentation error.
esp_err_t open_wifi_pairing_from_home(SceneFrame &scene);

// No parameters: true only while the Home-launched Wi-Fi journey owns the scene.
bool home_wifi_setup_active();

// No parameters. True while the name or network editor owns the display.
// Exception: None.
bool onboarding_keyboard_active();

// No parameters: true while the current setup scene displays a QR code.
bool onboarding_qr_visible();

// scene: Display-worker-owned frame receiving the reversible setup menu.
// Exception: Returns the original scene/content preparation error.
esp_err_t open_setup_menu(SceneFrame &scene);

// scene: Stable route receiving Options after a two-second physical BOOT hold.
// Exception: Returns NOT_FINISHED while a device route is busy, or the original preparation error.
esp_err_t open_companion_options(SceneFrame &scene);

// scene: Return to the Tools section while preserving the route that opened Options.
// Exception: Returns the original route or content preparation error.
esp_err_t return_to_options_tools(SceneFrame &scene);

// No parameters: opaque current options page identity for a temporary overlay.
uint8_t onboarding_options_page_token();

// scene: Restored settings route; token is a previously captured page identity.
// Exception: Returns invalid tokens or the original route/presentation error.
esp_err_t return_to_options_page(SceneFrame &scene, uint8_t token);

// scene: Return to the Device section after opening About from Options.
// Exception: Returns the original route or content preparation error.
esp_err_t return_to_options_device(SceneFrame &scene);

#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
// target: Semantic host destination, never a numeric firmware route.
// Exception: No exceptions; false rejects unsupported or profile-excluded preparation.
bool studio_scene_supported(const char *target);

// scene: Display-worker-owned frame receiving the complete local destination context.
// request: Validated semantic target and bounded page input; never a firmware enum ordinal.
// Exception: Preserves source route, service observation, settings and preparation errors.
esp_err_t prepare_studio_scene(SceneFrame &scene, const CodyHostStudioCase &request);

// scene: Destination established by an actual owner-dispatched touch.
// Exception: Preserves animation/content preparation errors; does not select a route.
esp_err_t settle_studio_scene(SceneFrame &scene);

// target: Semantic Studio identity to verify against the actual owner route/page.
// Exception: No exceptions; false rejects any unsupported or different effective destination.
bool studio_scene_active(const char *target);

// No parameters. Reads the request actually selected and presented in the native detail.
// Exception: None. Returns null outside a current, unread PC notice detail.
const char *studio_open_notice_id();
#endif

// scene: Options frame to return to ordinary dashboard and authenticated event routing.
esp_err_t open_device_dashboard(SceneFrame &scene);

// scene: Display-owned route retained until pairing cleanup has completed.
// Exception: Returns NOT_FINISHED while an owned operation closes or the original error.
esp_err_t open_device_home(SceneFrame &scene);

enum class WidgetOpenRequest : uint8_t {
    None, Home, Statistics, CodexBrowser, Audio, About, ThirdParty, Prices, ReturnFromOptions
};

// available: True after this device has received the broker's authenticated Events projection.
void set_onboarding_inbox_available(bool available);

// request_id: Exact event selected from the retired Notifications list.
// Exception: Returns the original signed selection admission error.
esp_err_t open_onboarding_notification(const char *request_id);

// id: Exact retained local notification to present independently of the PC link.
// Exception: Returns invalid zero IDs or busy-route admission errors; lookup
// failures remain visible in the detail with Back and never select another row.
esp_err_t open_onboarding_local_notification(uint32_t id);

// No parameters: consumes one released Options selection owned by the display task.
WidgetOpenRequest take_widget_open_request();

// No parameters: consume one successfully changed local preference.
bool take_preference_confirmation();

// No parameters: queue a worker-owned read and apply of both persisted audio preferences.
// Exception: Returns NOT_FINISHED when the shared settings worker is busy, or its admission failure.
esp_err_t request_audio_preferences_refresh();

// preference: PlaybackVolume or MicrophoneGain identity.
// value: Explicit user selection, 0..100 percent or 0..30 dB in steps of three.
// Exception: Returns original validation or mailbox admission failure before persistence begins.
esp_err_t request_audio_preference(PreferenceId preference, uint32_t value);

// refresh: Receives true for a refresh; false identifies a saved preference.
// preference: Receives the saved identity when refresh is false.
// error: Receives the actual worker result, including partial independent failures.
// Call even after closing Audio so the shared worker's result cannot remain occupied.
bool take_audio_preference_result(bool &refresh, PreferenceId &preference, esp_err_t &error);

// page: Stable preference selected by a completed Counter double tap.
// Exception: Returns the original argument or worker admission error.
esp_err_t request_counter_pin(LUNASHELL::CodyCounterPin page);

// error: Actual persistence result, consumed even after the user leaves Counters.
bool take_counter_pin_result(esp_err_t &error);

enum class LateralNavigation : uint8_t { None, Previous, Next };

// Horizontal sensor paging uses only explicit page routes, never confirmation actions.
bool onboarding_uses_tilt_paging();
bool onboarding_tilt_available(LateralNavigation direction);
esp_err_t handle_onboarding_tilt(SceneFrame &scene, LateralNavigation direction);
bool onboarding_theme_grid_active();

// point: Acquired logical position on the existing circular lateral targets.
LateralNavigation lateral_navigation_at(CODY2D::Point point);

// point: Acquired logical position; true only for a lateral control present on this route.
bool onboarding_lateral_control_at(CODY2D::Point point);

// No parameters: retire route identities and wipe the displayed session QR.
void reset_onboarding();

// No parameters: display-owner-only evidence of successful first-boot persistence in this journey.
bool onboarding_first_boot_completed();

// No parameters: cancel gesture recognition after an invalid acquired report.
void cancel_onboarding_touch();

// No parameters: preserve Home marquee position while its route is visually preempted.
void suspend_onboarding_command_hints();

// bounds: Receives the selected network label's clipped damage rectangle.
// offset: Receives its current pixel offset within the same retained frame.
// Returns false when no selected network label is visible.
bool onboarding_selected_label_damage(DamageRect &bounds, uint16_t &offset);

// scene: Current worker-owned scene, replaced only by a validated route.
// completed_scene: Last fully retired scene; typewriter evaluation alone is not completion.
// active_time_us: Existing animation clock, excluding pause and standby.
// inactivity_active_time_us: Awake route clock, including animation pause and excluding standby.
// changed: Receives whether a new scene/content revision requires a frame.
// scene_presented: Whether this scene was the last fully visible frame.
esp_err_t update_onboarding(SceneFrame &scene, const SceneFrame &completed_scene,
                            int64_t active_time_us, int64_t inactivity_active_time_us, bool &changed,
                            bool scene_presented = true);

// point: Acquired logical sample, including contacts owned by Debug controls.
// pressed: Current hardware contact state.
// pressed_edge: True only for the first pressed sample of this contact.
// inactivity_active_time_us: Awake route clock, including animation pause and excluding standby.
// Exception: Returns the original screen-activity clock error.
esp_err_t observe_onboarding_touch_activity(CODY2D::Point point, bool pressed,
                                            bool pressed_edge, int64_t inactivity_active_time_us);

// scene: Worker-owned route to update after an admitted action.
// point: Acquired logical sample, already mapped by the shared rotation owner.
// pressed: Current hardware contact state.
// pressed_edge: True only for the first pressed sample of this contact.
// rotation_degrees: Evaluated logical orientation; a change cancels in-flight gestures.
// consumed: True while an enabled OOBE control owns this contact.
// Exception: Returns the real route, persistence, snapshot or content error.
esp_err_t handle_onboarding_touch(SceneFrame &scene, CODY2D::Point point,
                                  bool pressed, bool pressed_edge,
                                  uint16_t rotation_degrees, bool &consumed);

// strip: Borrowed RGB565 tile; no display writes or allocations occur here.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// opacity: Arrow visibility against the scene background.
// background: Native RGB565 color of the currently rendered scene.
esp_err_t draw_onboarding_navigation(CODY2D::Surface strip, uint16_t first_row,
                                    uint16_t first_column, uint8_t opacity = 255, uint16_t background = 0,
                                    const UI::WingPalette *wings = nullptr);

} // namespace CODY
