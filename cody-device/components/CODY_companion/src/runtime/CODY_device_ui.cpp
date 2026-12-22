#include "CODY_companion.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <new>
#include <span>

#include "CODY_boot_branding.hpp"
#include "CODY_boot_menu.hpp"
#include "CODY_codex_audio.hpp"
#include "CODY_notifications.hpp"
#include "CODY_cost_badge.hpp"
#include "CODY_device_view.hpp"
#include "CODY_screen_resources.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_ui_model.hpp"
#include "CODY_device_effects.hpp"
#include "CODY_indexed_image.hpp"
#include "CODY_codex_panels.hpp"
#include "CODY_menu_portrait.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_button_group.hpp"
#include "CODY_vertical_scroll.hpp"
#include "CODY_perimeter_rings.hpp"
#include "CODY_codex_browser.hpp"
#include "CODY_audio_view.hpp"
#include "CODY_audio_mix.hpp"
#include "CODY_pixel_demo.hpp"
#include "CODY_muse_presentation_audio.hpp"
#include "CODY_pet_service.hpp"
#include "CODY_standalone_pet.hpp"
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include "CODY_standalone_profile.hpp"
#include "CODY_home_clock.hpp"
#include "CODY_mascot_page.hpp"
#include "CODY_recorded_voice.hpp"
#include "CODY_text_entry.hpp"
#endif
#include "CODY_screensaver.hpp"
#include "CODY_status_overlay.hpp"
#include "LUNASHELL_audio_controls.h"
#include "CODY_onboarding.hpp"
#include "CODY_codex_pairing.hpp"
#include "CODY_page_marks.hpp"
#include "CODY_settings.hpp"
#include "CODY_settings_service.hpp"
#include "CODY_third_party_view.hpp"
#include "CODY_prices_view.hpp"
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include "CODY_model_costs.hpp"
#endif
#include "CODY_parallax.hpp"
#include "CODY_usage_alarm.hpp"
#include "CODY_model_background.hpp"
#include "CODY_setup_progress.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_navigation.hpp"
#include "CODY_standalone_skin.hpp"
#include "CODY_technical_panels.hpp"
#include "CODY_voice_waveform.hpp"
#include "CODY_waveshare_device.hpp"
#include "LUNASHELL_codex_debug.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "LUNASHELL_task_affinity.hpp"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#if CONFIG_LUNA_SHELL_CODY_STANDALONE && defined(ESP_PLATFORM)
#include "esp_random.h"
#endif
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "scene_data.hpp"
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
#include "cody_host_studio.h"
#include "CODY_host_voice_port.hpp"
#include "cody_host_studio_events.hpp"
#include "CODY_debug_views.hpp"
#include "../../../../simulator/native/CODY_host_studio_statistics.hpp"
#include "../../../../simulator/native/CODY_host_audio_codec.hpp"
#include "../../../../simulator/native/CODY_host_onboarding_snapshot.hpp"
#include "LUNASHELL_clock.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
// pressed: Contact state, x/y: Logical native hit coordinates.
// Exception: Returns busy, conflicting-contact or coordinate errors.
extern "C" esp_err_t cody_host_studio_touch_event(uint8_t pressed, uint16_t x, uint16_t y);
// No parameters: reserve an empty touch owner for the deterministic gesture.
extern "C" esp_err_t cody_host_studio_touch_begin();
// abort: Retire only the reserved gesture's pending contact after a failure.
extern "C" esp_err_t cody_host_studio_touch_end(bool abort);
#endif

extern "C" {
extern const uint8_t cody_surprise_portrait_start[], cody_surprise_portrait_end[];
extern const uint8_t cody_surprise_vietnam_start[], cody_surprise_vietnam_end[];
extern const uint8_t cody_surprise_italy_start[], cody_surprise_italy_end[];
extern const uint8_t cody_onboarding_sofia_start[], cody_onboarding_sofia_end[];
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
extern const uint8_t _binary_cody_oobe_controls_start[], _binary_cody_oobe_controls_end[];
extern const uint8_t _binary_cody_oobe_tilt_start[], _binary_cody_oobe_tilt_end[];
extern const uint8_t _binary_cody_oobe_personalize_start[], _binary_cody_oobe_personalize_end[];
extern const uint8_t _binary_cody_oobe_wifi_start[], _binary_cody_oobe_wifi_end[];
extern const uint8_t _binary_cody_oobe_codex_start[], _binary_cody_oobe_codex_end[];
extern const int16_t _binary_cody_oobe_lounge_start[], _binary_cody_oobe_lounge_end[];
#endif
}

namespace {
using CODY::WidgetScreen;
using CODY::WidgetStep;
using LUNASHELL::DeviceSnapshotService;
constexpr char kTag[] = "LUNA_device_ui";
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr bool kStandalonePet = true;
#else
constexpr bool kStandalonePet = false;
#endif
constexpr auto kGeometry = CODY::Waveshare::kDevice.geometry;
// The original round 1.75C layout uses a 64-cell Muse grid at five pixels per cell.
constexpr auto kMuseViewport = kGeometry.centered_grid(CODY::kPixelAvatarGridSize, 5);
constexpr int64_t kMuseFramePeriodUs = CODY::kPixelAvatarFrameMs * 1000LL;
constexpr int64_t kBatteryWarningDwellUs = 5000000;
constexpr int64_t kChargingThanksDwellUs = 2500000;
static_assert(kMuseViewport.width != 0, "The Cody display must admit a full Muse grid");
constexpr uint32_t kFrameBudgetMs = 500;
constexpr uint32_t kPollMs = 100;
constexpr uint32_t kPowerTimeoutMs = 2500;
constexpr uint32_t kBirthFrameCount = 140;
constexpr uint32_t kBirthFrameMs = 50;
constexpr int64_t kStartupCueWaitUs = 3000000;
constexpr int64_t kMuseCueWaitUs = 4000000;
constexpr uint32_t kBirthWhiteHoldFrames = 17;
constexpr uint32_t kBirthMuseStartFrame = 56;
constexpr uint32_t kBirthMuseFadeFrames = 44;
constexpr uint32_t kBirthWelcomeFrame = 101;
// Ready includes one complete branding cycle after the radio owners release the display.
constexpr uint32_t kReadyTimeoutMs = kPowerTimeoutMs + VIBEWARE_BOOT_DURATION_MS +
    VIBEWARE_BOOT_FRAME_COUNT * (kFrameBudgetMs + kPollMs) +
    kBirthFrameCount * (kFrameBudgetMs + kBirthFrameMs);
// The onboarding and CCP projections still use the existing display task stack budget.
constexpr uint32_t kWorkerStackBytes = 12288;

enum class Layer : uint8_t {
    Branding, Birth, Mascot, Animation, Message, Scene, Dashboard, AboutLink, Voice, Diagnostics,
    VoucherWarning, Events, CurrentTurn, CodexBrowser, Screensaver, Blank, Audio, Surprise, Counter, UsageAlarm, BootMenu, EventCody, ThirdParty, Prices,
    CodyNow, VoiceTools, RecordedVoice, CodexPairing, CodexPairingQr, HomeModePicker, HomeClock, ModelCosts
};
enum class Command : uint8_t { Ready = 1, Sleep, Wake, Shutdown, ShutdownFailed };
enum class ActivityPage : uint8_t { Events, CurrentTurn, Statistics };
enum class BootSection : uint8_t { Default, Events, Counters };
enum class BrandingPhase : uint8_t { Inactive, AwaitingReady, Playing };
enum class Target : uint8_t {
    None, Previous, Next,
    Interval, FirstAction, SecondAction, VoiceGesture, VoucherScroll, VoucherDismiss,
    EventsGesture, ActivityBack, CodexBrowserControl, CodexBrowserBack, AudioClose, CodyNowDetails,
    AudioVolumeDown, AudioVolumeUp, AudioGainDown, AudioGainUp, ThirdPartyBack, ReturnToBootMenu,
    CounterNextPage, NotificationsBackToStatistics, VoiceTools,
    AudioVolumeMax, AudioGainMax, AudioSpeakerPage, AudioMicrophonePage,
    AudioTestSound, AudioRecord, AudioTestStop, AudioPlay
};

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
using RecordedMode = CODY::RecordedVoiceMode;
using RecordedPhase = CODY::RecordedVoicePhase;
enum class PairingOrigin : uint8_t { Menu, Setup, Meter };
enum class PairingStep : uint8_t { OfferMeter, ConfirmReplace, NeedWifi, Intro, Qr, Code, Waiting };
enum class CodexPairingTap : uint8_t {
    None, ShowQr, ShowCode, Done, Menu, Later, Start, Replace, Wifi, OpenMeter, MeterWifi, CheckMeter
};
enum class ModelCostsContact : uint8_t { None, Pending, Scroll, Back };
enum class WifiReturn : uint8_t { None, Menu, Pairing, Meter };
constexpr int64_t kPairingQrUs = 30'000'000;

enum class RecordedAction : uint8_t { None, Back, Stop, Listen, Transcribe, Send, Edit, Previous, Next, Interrupt, EndLive, CancelReply };

using RecordedVoiceButton = CODY::UI::ActionButton<RecordedAction>;

struct RecordedVoiceUi {
    CODY::RecordedVoiceView view{};
    std::array<CODY2D::TextLine, 8> lines{};
    CODY::UI::ButtonGroup<RecordedAction, 6> buttons{};
    uint8_t line_count = 0;
    char status[37]{}, page_caption[16]{}, text_rows[6][37]{};
    uint16_t page_offset = 0;
    uint16_t next_offset = 0;
    std::array<uint16_t, 128> page_starts{};
    uint8_t page = 0;
    uint32_t revision = 1;
    uint32_t observed_generation = 0;
    RecordedPhase observed_phase = RecordedPhase::Idle;
    esp_err_t observed_error = ESP_OK;
    uint64_t wrapped_text_revision = UINT64_MAX;
    uint16_t wrapped_offset = UINT16_MAX;
    uint16_t second = UINT16_MAX;
    int64_t keep_awake_us = 0;
    CODY::TextEntry entry{};
    CODY::TextEntryView entry_view{};
    CODY::TextEntryTouch entry_touch{};
    bool editing = false;
    bool append_note = false;
    bool entry_problem = false;
    bool announcing = false;
    uint32_t contact_revision = 0;
    uint32_t contact_generation = 0;
    uint16_t contact_rotation = 0;
    RecordedAction contact = RecordedAction::None;
    esp_err_t local_error = ESP_OK;
    bool home_action_pressed = false;
    bool home_live_pressed = false;
    uint64_t live_wake_sequence = 0;
};
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
enum class MascotSpeech : uint8_t { None, Connect, ShakeHint };
#endif

struct FrameView {
    CODY::DeviceFrameContent presentation{};
    int64_t voice_ribbon_at_us = 0;
    Layer layer = Layer::Blank;
    uint8_t navigation_opacity = 0;
    uint8_t connection_activity_phase = 0;
    Target back = Target::None;
    Target next = Target::None;
    bool statistics_unavailable = false;
    bool pc_alert_detail = false;
    bool guide_mascot = false;
    bool waiting_mascot = false;
    bool message_mascot = false;
    bool cody_now_live = false;
    CODY::SceneContent message_mascot_content{};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    CODY::UsageAlarmNotice meter_alarm{};
    CodexPairingTap meter_entry_action = CodexPairingTap::None;
    CODY::MascotFooter mascot_footer{};
    uint32_t recorded_generation = 0;
    int8_t tilt_progress = 0;
    uint8_t mascot_chrome_opacity = 0;
    MascotSpeech mascot_speech = MascotSpeech::None;
    bool codex_connected = false;
#endif
};

struct TiltPaging {
    int64_t sampled_at_us = 0;
    int64_t started_at_us = 0;
    float neutral_horizontal = 0.f;
    float neutral_vertical = 0.f;
    uint32_t route_revision = 0;
    uint16_t rotation = 0;
    Layer layer = Layer::Blank;
    int8_t progress = 0;
    bool level = false;
};

struct RetiredFrame {
    Layer layer = Layer::Blank;
    WidgetScreen screen = WidgetScreen::Device;
    uint32_t display_revision = 0;
    uint32_t content_revision = 0;
    uint32_t battery_sequence = 0;
    uint32_t connection_revision = 0;
    uint16_t allowance = 0;
    int8_t battery_percent = -1;
    uint8_t navigation_opacity = 0;
    uint8_t connection_activity_phase = 0;
    bool statistics_unavailable = false;
    Target back = Target::None;
    Target next = Target::None;
    bool valid = false;
    CODY2D::Rect voucher_bounds{};
    int64_t voice_ribbon_at_us = 0;
    CODY::DamageRect content_bounds{};
    CODY::DamageRect bottom_action_bounds{};
    uint16_t selected_label_offset = UINT16_MAX;
    uint16_t page_mark_mask = 0;
    uint8_t settings_notice = 0;
    uint8_t setup_phase = 0;
    uint8_t setup_opacity = 0;
    uint8_t qr_opacity = 0;
    CODY::DamageRect heading_bounds{};
    uint64_t heading_key = 0;
    int64_t heading_started_us = 0;
    uint16_t heading_offset = 0;
    bool heading_scrolls = false;
    bool empty_quota_visible = false;
    CODY::ModelBackground model_background = CODY::ModelBackground::None;
    CODY::MuseSymbol message_symbol = CODY::MuseSymbol::None;
    bool onboarding_chrome = false;
    uint16_t ui_accent = 0;
    bool battery_charging = false;
    bool counter_pin_visible = false;
    uint32_t screensaver_readout_revision = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    CodexPairingTap meter_entry_action = CodexPairingTap::None;
    CODY::MascotFooter mascot_footer{};
    uint32_t recorded_generation = 0;
    int8_t tilt_progress = 0;
    uint8_t mascot_chrome_opacity = 0;
#endif
};

// heading: Current borrowed title; hash the bytes because view owners can reuse their buffers.
uint64_t heading_key(const CODY::StyledTitle &heading)
{
    if (heading.scale == 0) return 0;
    uint64_t key = 14695981039346656037ULL ^ heading.scale;
    for (uint16_t index = 0; index < heading.text.length; ++index) {
        key ^= static_cast<uint8_t>(heading.text.characters[index]);
        key *= 1099511628211ULL;
    }
    return key;
}

// Observed preference projections, refreshed from their service owners. These
// are read-only inputs to presentation, never an independently persisted UI store.
struct RuntimeSettingsProjection {
    LUNASHELL::CodyOptionsObservation audio_options{};
    esp_err_t audio_options_error = ESP_ERR_NOT_FINISHED;
    bool counter_mode_enabled = false;
    bool clock_mode_enabled = false;
    bool counter_mode_valid = false;
    esp_err_t counter_mode_error = ESP_ERR_NOT_FINISHED;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    bool weekly_alarm_enabled = false;
#endif
    esp_err_t idle_error = ESP_ERR_NOT_FINISHED;
    LUNASHELL::CodyIdleObservation idle_policy{};
};

// Character presentation and cue identities are independent of navigation and
// persisted settings. Pet facts remain owned by the domain pet service.
struct CharacterModel {
    CODY::DeviceEffectsModel effects{};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    CODY::StandalonePet pet{};
    RecordedVoiceUi recorded_voice{};
    CODY::MascotPage mascot_page{};
    MascotSpeech mascot_cached_speech = MascotSpeech::None;
    CODY2D::Point stroke_origin{};
    int64_t stroke_started_us = 0;
    int64_t stroke_sample_us = 0;
    uint32_t stroke_revision = 0;
    uint16_t stroke_rotation = 0;
#endif
    CODY::ParallaxState parallax{};
    bool appearance_preview = false;
    uint8_t applied_character_theme = UINT8_MAX;
    esp_err_t theme_error = ESP_ERR_NOT_FINISHED;
    CODY::PixelAvatarFrame birth_avatar{};
    CODY::PixelDemoView pixel_demo{kMuseViewport};
    CODY::MusePresentationAudio presentation_audio{};
    Layer announced_cue_layer = Layer::Blank;
    bool announced_working = false;
    bool working_cue_pending = false;
    int64_t working_cue_deadline_us = 0;
    CODY::PixelDemoView animation_preview{kMuseViewport};
#if CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
    LUNASHELL::CodexAnimationScene animation_scene = LUNASHELL::CodexAnimationScene::Idle;
#endif
    int64_t animation_deadline_us = 0;
    bool animation_active = false;
    CODY::UsageAlarmState usage_alarm_state{};
    CODY::UsageAlarmNotice usage_alarm_notice{};
    uint32_t event_visual_seen = 0;
    int64_t event_cody_started_us = 0;
    LUNASHELL::CodexEventKind event_cody_kind = LUNASHELL::CodexEventKind::None;
    LUNASHELL::CodexEventSeverity event_cody_severity = LUNASHELL::CodexEventSeverity::None;
    char event_cody_request[33]{};
    char event_cody_title[25]{};
    char event_cody_origin[64]{};
    CODY2D::TextLine event_cody_origin_line{};
    CODY2D::TextLine event_cody_tap_hint{};
    CODY::SceneContent event_cody_avatar{};
    bool event_cody_active = false;
    bool usage_alarm_active = false;
    bool usage_alarm_presented = false;
    int64_t usage_alarm_started_us = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    int64_t meter_quota_blink_started_us = -1;
#endif
    char usage_alarm_title[24]{};
    char usage_alarm_peer[33]{};
    int64_t muse_frame_due_us = 0;
};

// Display-owned command identity, not a second copy of persisted settings.
struct LifecycleRequest {
    uint32_t sequence = 0;
    uint32_t expected_revision = 0;
    int64_t retry_at_us = 0;
    esp_err_t error = ESP_OK;
    bool requested = false;
};

// Display navigation, interaction drafts and retired raster state only.
struct UiState : CODY::DeviceUiModel {
    CODY::IndexedImage artwork{};
    CODY::SceneFrame scene{};
    CODY::SceneFrame completed_scene{};
    CODY::AudioView audio_view{};
    CODY::AudioPage audio_page = kStandalonePet ? CODY::AudioPage::Speaker : CODY::AudioPage::Combined;
    esp_err_t audio_setting_error = ESP_OK;
    bool audio_setting_pending = false;
    bool audio_refresh_needed = false;
    BootSection boot_section = BootSection::Default;
    CODY::BootMenuView boot_menu{};
    CODY::ThirdPartyView third_party{};
    bool third_party_open = false;
    CODY::PricesView prices{};
    bool prices_open = false;
    CODY2D::Point prices_start{};
    CODY2D::Point prices_last{};
    uint32_t prices_touch_revision = 0;
    int8_t prices_touch_row = -1;
    bool boot_menu_open = false;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    int64_t voice_boot_error_until_us = 0;
    bool voice_boot_route_hold = false;
    bool voice_boot_phase_seen = false;
#endif
    CODY::BootMenuAction boot_menu_contact = CODY::BootMenuAction::None;
    CODY2D::Point boot_menu_start{};
    CODY2D::Point boot_menu_last{};
    uint32_t boot_menu_revision = 0;
    int64_t boot_menu_animation_tick = -1;
    uint8_t counter_page = 0;
    uint8_t counter_mask = 0;
    LUNASHELL::CodyCounterPin counter_pin = LUNASHELL::CodyCounterPin::None;
    CODY2D::Point counter_tap_point{};
    int64_t counter_pressed_at_us = 0;
    int64_t counter_tapped_at_us = 0;
    int64_t counter_pin_notice_until_us = 0;
    bool counter_pin_pending = false;
    uint8_t counter_pin_notice = 0;
    CODY::StatusCaption counter_pinned_notice{};
    CODY::StatusCaption counter_unpinned_notice{};
    CODY::StatusCaption counter_pin_failed_notice{};
    char counter_model_name[129]{};
    CODY::StyledTitle counter_model_title{};
    CODY::ModelBackground counter_model_background = CODY::ModelBackground::None;
    int64_t audio_refresh_retry_us = 0;
    CODY::StatusCaption settings_retry_notice{};
    CODY::StatusCaption settings_music_notice{};
    CODY::StatusOverlay status{};
    CODY::StatusOverlay retired_status{};
    uint8_t retired_status_opacity = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    TiltPaging tilt{};
    CODY::HomeModePicker home_modes{};
    CODY::HomeClockView home_clock{};
    CODY::CompanionTapState home_control_tap{};
    bool home_mode_open = false;
    bool home_mode_failed = false;
    bool home_meter_notice = false;
#endif
    int64_t idle_eligible_since_us = -1;
    bool idle_applied = false;
    int64_t chrome_imu_at_us = 0;
    int64_t screensaver_last_touch_us = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    int64_t screensaver_motion_until_us = 0;
#endif
    float chrome_acceleration[3]{};
    CODY::BootBranding::Presentation branding{};
    CODY::BootBranding::Scratch branding_scratch{};
    int64_t branding_due_us = 0;
    int64_t muse_greeting_visible_since_us = -1;
    int64_t tutorial_visible_since_us = -1;
    int64_t boot_ding_deadline_us = 0;
    int64_t first_boot_melody_deadline_us = 0;
    int64_t first_boot_storage_deadline_us = 0;
    uint32_t first_boot_melody_sequence = 0;
    uint16_t branding_frame = 0;
    BrandingPhase branding_phase = BrandingPhase::Inactive;
    CODY::StyledTitle birth_welcome{};
    int64_t birth_due_us = 0;
    int64_t birth_rise_deadline_us = 0;
    uint32_t birth_frame = 0;
    uint16_t birth_background = 0;
    bool birth_requested = false;
    bool birth_active = false;
    bool first_boot_melody = false;
    bool boot_ding_pending = false;
    bool birth_rise_pending = false;

    CODY::DeviceView view{};
    CODY::CodexPanelView codex_panel{};
    CODY::CodyNowView cody_now{};
    CODY::CodexBrowser codex_browser{};
    CODY::CodexBrowserDestination browser_destination = CODY::CodexBrowserDestination::None;
    CODY::WidgetVisibility available_statistics{};
    CODY::NotificationKey touched_event{};
    CODY::NotificationsPage local_notifications{};
    CODY::NotificationListPage notifications{};
    uint16_t notification_offset = 0;
    uint16_t notification_pc_requested = UINT16_MAX;
    esp_err_t local_notifications_error = ESP_OK;
    esp_err_t notification_action_error = ESP_OK;
    ActivityPage activity_page = ActivityPage::Events;
    bool notifications_return_to_statistics = false;
    bool questions_navigation_sound_pending = false;
    bool activity_navigation_sound_pending = false;
    bool statistics_entry = false;
    bool current_turn_available = false;
    RetiredFrame retired{};
    CODY2D::Point activity_touch_start{};
    CODY2D::Point activity_touch_last{};
    CODY2D::Point voucher_touch_start{};
    CODY2D::Point voucher_touch_last{};
    CODY2D::Point home_swipe_start{};
    CODY2D::Point home_swipe_last{};
    uint32_t home_swipe_revision = 0;
    uint16_t home_swipe_rotation = 0;
    bool home_swipe_active = false;
    bool home_swipe_valid = false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    bool codex_pairing_open = false;
    bool codex_pairing_offer = false;
    uint32_t oobe_music_sequence = 0;
    int64_t oobe_music_retry_us = 0;
    CODY::UI::WingPalette wing_palette{};
    CODY::UI::CornerLightPalette corner_light{};
    int64_t status_trigger_at_us = -1;
    int64_t status_press_at_us = -1;
    int64_t mascot_tap_at_us = -1;
    int64_t mascot_status_at_us = -1;
    int64_t mascot_shake_hint_at_us = -1;
    int64_t mascot_shake_hint_again_us = 0;
    CODY2D::Point status_press_start{};
    uint8_t status_start_opacity = 0;
    uint8_t mascot_status_start_opacity = 0;
    bool status_motion_marked = false;
    bool status_press_mascot = false;
    bool shake_home_requested = false;
    PairingOrigin pairing_origin = PairingOrigin::Menu;
    bool replace_approved = false;
    CODY::ModelCostsView model_costs{};
    CODY2D::Point model_costs_start{};
    uint32_t model_costs_touch_revision = 0;
    uint16_t model_costs_scroll = 0;
    uint16_t model_costs_start_scroll = 0;
    ModelCostsContact model_costs_contact = ModelCostsContact::None;
    PairingStep codex_pairing_step = PairingStep::Intro;
    int64_t codex_qr_deadline_us = 0;
    bool codex_pairing_begin = false;
    bool codex_pairing_result_pending = false;
    WifiReturn wifi_return = WifiReturn::None;
    CodexPairingTap codex_pairing_contact = CodexPairingTap::None;
    CODY2D::Point codex_pairing_start{};
    uint32_t codex_pairing_revision = 0;
    esp_err_t codex_pairing_error = ESP_OK;
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    int64_t presented_voice_session = 0;
    decltype(CODY::PlainView::text)::value_type pressed_voice_action{};
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT || CONFIG_LUNA_SHELL_CODY_STANDALONE
    CODY::VoiceRibbonFrame voice_ribbon{};
    uint16_t voice_ribbon_energy = 0;
#endif
    int64_t last_active_us = 0;
    int64_t awake_us = 0;
    uint32_t standby_override = 0;
    Target contact = Target::None;
    bool pressed = false;
    CODY2D::Point last_pressed_point{};
    bool scene_dirty = true;
    bool asleep = false;
    bool diagnostics = false;
    bool audio_open = false;
    bool voice_tools_open = false;
    bool audio_demand_requested = false;
    bool audio_worker_started = false;
    int64_t audio_demand_started_us = 0;
    int64_t audio_worker_retry_at_us = 0;
    LifecycleRequest music_request{};
    LifecycleRequest birth_request{};
    LifecycleRequest setup_request{};
    int64_t qr_reveal_at_us = 0;
    const CODY::SceneDefinition *qr_scene_identity = nullptr;
    Layer qr_layer = Layer::Blank;
    bool qr_touch_active = false;
    CODY2D::Point qr_touch_start{};
    CODY2D::Point qr_touch_last{};
    uint32_t qr_touch_revision = 0;
    uint16_t qr_touch_rotation = 0;
    const CODY::SceneDefinition *qr_touch_scene = nullptr;
    uint8_t surprise_page = 0;
    bool mascot_home = false;
    bool about_from_options = false;
    CODY::BootMenuAction menu_child = CODY::BootMenuAction::None;
    struct MenuOrigin {
        bool settings = false;
        uint8_t settings_page = 0;
        bool third_party = false;
        bool prices = false;
        bool audio = false;
        bool diagnostics = false;
        bool home = false;
        bool about_from_options = false;
        bool statistics_entry = false;
        bool notifications_return_to_statistics = false;
        BootSection section = BootSection::Default;
        ActivityPage activity = ActivityPage::Events;
        WidgetScreen screen = WidgetScreen::Device;
        CODY::InfoPage info = CODY::InfoPage::System;
        CODY::CodexBrowserRoute browser = CODY::CodexBrowserRoute::Closed;
        CODY::CodexBrowserDestination destination = CODY::CodexBrowserDestination::None;
        uint8_t counter_page = 0;
    };
    MenuOrigin menu_origin;
    MenuOrigin codex_menu_origin;
    CODY::BootMenuAction codex_previous_menu_child = CODY::BootMenuAction::None;
    bool options_return_valid = false;
    bool options_return_home = false;
    ActivityPage options_return_activity = ActivityPage::Events;
    WidgetScreen options_return_screen = WidgetScreen::Device;
    CODY::InfoPage options_return_info = CODY::InfoPage::System;
};

// The display controller composes distinct owners; scenes borrow projections.
struct DeviceRuntime {
    CODY::DeviceModel model{};
    UiState state{};
    CharacterModel character{};
    RuntimeSettingsProjection settings{};
};

// Data is owned by the display worker and stays off its stack and the DMA heap.
alignas(DeviceRuntime) EXT_RAM_BSS_ATTR uint8_t s_ui_storage[sizeof(DeviceRuntime)]{};
DeviceRuntime *s_ui = nullptr;
std::atomic<bool> s_ready{false};
std::atomic<bool> s_options_requested{false};
std::atomic<bool> s_home_requested{false};
std::atomic<bool> s_boot_menu_requested{false};
std::atomic<bool> s_boot_activity{false};
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
std::atomic<bool> s_boot_voice_requested{false};
std::atomic<LUNASHELL::VoiceInputMode> s_requested_voice_mode{LUNASHELL::VoiceInputMode::Dictation};
std::atomic<int64_t> s_boot_voice_requested_at_us{0};
#endif
std::atomic<bool> s_surprise_requested{false};
std::atomic<uint32_t> s_ticket{0};
std::atomic<uint32_t> s_command{0};
std::atomic<uint32_t> s_ack{0};
std::atomic<esp_err_t> s_command_result{ESP_OK};
std::atomic<esp_err_t> s_terminal_error{ESP_OK};
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
struct StudioMailbox {
    std::mutex mutex;
    std::condition_variable changed;
    CodyHostStudioCase request{};
    CodyHostStudioRouteRequest route_request{};
    CodyHostStudioWorkerRequest worker_request{};
    bool replay = false;
    bool worker = false;
    bool live = false;
    uint32_t live_sounds = 0;
    uint32_t live_volume = 90;
    bool pending = false;
    bool running = false;
    bool complete = false;
    esp_err_t error = ESP_ERR_NOT_FINISHED;
};
// The host display worker is detached and has process lifetime. Intentionally
// retain its mailbox: static destruction must never destroy a condition variable
// while that worker is waiting or about to wait. The library must stay loaded.
StudioMailbox *const s_studio = new (std::nothrow) StudioMailbox{};
CodyHostStudioFrameIdentity s_studio_identity{};
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
// phase: Receives the exact static voice case selected by the host identity.
// Returns false without mutation for nonvoice destinations.
bool studio_voice_phase(LUNASHELL::VoiceInputPhase &phase)
{
    struct Entry { const char *target; LUNASHELL::VoiceInputPhase phase; };
    static constexpr Entry entries[]{
        {"cody.voice.preparing", LUNASHELL::VoiceInputPhase::Preparing},
        {"cody.voice.listening", LUNASHELL::VoiceInputPhase::Listening},
        {"cody.voice.sending", LUNASHELL::VoiceInputPhase::Sending},
        {"cody.voice.delivered", LUNASHELL::VoiceInputPhase::Delivered},
        {"cody.voice.failed", LUNASHELL::VoiceInputPhase::Failed}};
    for (const auto &entry : entries) {
        if (std::strcmp(s_studio_identity.target, entry.target) == 0) {
            phase = entry.phase;
            return true;
        }
    }
    return false;
}
#endif
// Only the display owner mutates this session. It can never be reset within a
// running process: callers must start a fresh process to seek backwards.
struct StudioWorkerSession {
    bool active = false;
    bool birth = false;
    bool pc_connection = false;
    bool notice = false;
    bool quota = false;
    uint32_t requested_ms = 0;
    uint32_t ticks = 0;
    char scenario_revision[65]{};
};
StudioWorkerSession s_studio_worker{};
std::atomic<bool> s_studio_worker_active{false};
// Startup cue list is written only by the display owner. A release on complete
// publishes it to the host observer; no cue list is read before completion.
std::atomic<bool> s_studio_live_active{false};
std::atomic<bool> s_studio_live_complete{false};
lunashell_audio_cue_status_t s_studio_live_cues[8]{};
size_t s_studio_live_cue_count = 0;
std::atomic<esp_err_t> s_studio_live_record_error{ESP_OK};
// frame: Actual display-owner layer/page/query selected before a transaction starts.
// Exception: No exceptions; mismatched effective destinations have no Studio identity.
bool studio_frame_matches(const FrameView &frame);
#endif
// The asynchronous selector is independent of the display worker lifetime.
std::atomic<bool> s_audio_demand_desired{false};
std::atomic<bool> s_audio_demand_confirmed{false};
std::atomic<bool> s_audio_demand_may_own{false};
std::atomic<bool> s_audio_demand_inflight{false};
std::atomic<bool> s_audio_demand_stop{false};
std::atomic<esp_err_t> s_audio_demand_error{ESP_OK};
std::atomic<int64_t> s_audio_demand_confirmed_at_us{0};

// No parameters: retire old touch ownership before changing the visible route.
void invalidate()
{
    s_ui->state.retired.valid = false;
    s_ui->state.contact = Target::None;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    s_ui->character.stroke_started_us = 0;
#endif
    s_ui->state.counter_tapped_at_us = 0;
    s_ui->state.counter_pressed_at_us = 0;
    CODY::hide_pixel_demo(s_ui->character.pixel_demo);
    CODY::hide_pixel_demo(s_ui->character.animation_preview);
    s_ui->state.view.account.chat_title.line.valid = false;
    s_ui->state.codex_panel.chat_title.line.valid = false;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    s_ui->state.voice_tapped_us = 0;
#endif
    s_ui->state.scene_dirty = true;
    s_ui->state.view.countdown.reset_animation();
    CODY::cancel_onboarding_touch();
}

// ui: Display owner, with confirmed Home colors and an optional live editor draft.
// Exception: A failed profile read retains the last confirmed selection.
void synchronize_character_theme(DeviceRuntime &ui)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    CODY::StandaloneProfile profile{};
    ui.character.theme_error = CODY::read_standalone_profile(profile);
    CODY::MuseAppearance draft{};
    ui.character.appearance_preview = CODY::onboarding_muse_appearance_preview(draft);
    auto &home = ui.character.pixel_demo;
    auto &preview = ui.character.animation_preview;
    if (ui.character.theme_error == ESP_OK && !(preview.visual_style.appearance == profile.appearance)) {
        preview.visual_style.appearance = profile.appearance;
        preview.manual_needs_compose = true;
    }
    const auto &visible = ui.character.appearance_preview ? draft : preview.visual_style.appearance;
    if (!(home.visual_style.appearance == visible)) {
        home.visual_style.appearance = visible;
        home.manual_needs_compose = true;
        // Preserve the in-flight slider contact while presenting its next color.
        ui.state.scene_dirty = true;
    }
    ui.character.applied_character_theme = 0;
#else
    LUNASHELL::CodyCharacterThemeObservation theme{};
    const auto error = DeviceSnapshotService::instance().readCodyCharacterThemeObservation(theme);
    ui.character.theme_error = error != ESP_OK ? error : theme.last_error != ESP_OK ? theme.last_error :
        !theme.valid ? ESP_ERR_INVALID_STATE : theme.theme >= 8 ? ESP_ERR_INVALID_RESPONSE : ESP_OK;
    if (ui.character.theme_error != ESP_OK || ui.character.applied_character_theme == theme.theme) return;
    ui.character.applied_character_theme = theme.theme;
    ui.character.pixel_demo.visual_style.character_theme = theme.theme;
    ui.character.animation_preview.visual_style.character_theme = theme.theme;
    ui.character.pixel_demo.manual_needs_compose = true;
    ui.character.animation_preview.manual_needs_compose = true;
    invalidate();
#endif
}

// ui: Display owner of an optional usage alert; preserve the underlying route.
// Exception: None; the fixed default viewport is known valid.
void close_usage_alarm(DeviceRuntime &ui)
{
    ui.character.usage_alarm_active = false;
    ui.character.usage_alarm_presented = false;
    CODY::hide_pixel_demo(ui.character.animation_preview);
    ui.character.animation_preview.manual = false;
    ui.character.animation_preview.manual_playing = false;
    ui.character.animation_preview.manual_needs_compose = false;
    (void)CODY::set_pixel_demo_viewport(ui.character.animation_preview, kMuseViewport);
    invalidate();
}

// ui: Display owner of the optional event overlay; underlying navigation is retained.
// Exception: None; the fixed default viewport is known valid.
void close_event_cody(DeviceRuntime &ui)
{
    ui.character.event_cody_active = false;
    CODY::hide_pixel_demo(ui.character.animation_preview);
    ui.character.animation_preview.manual = false;
    ui.character.animation_preview.manual_playing = false;
    ui.character.animation_preview.manual_needs_compose = false;
    (void)CODY::set_pixel_demo_viewport(ui.character.animation_preview, kMuseViewport);
    invalidate();
}

// character: Display-owned event cue, including the exact originating request.
// origin: Complete admitted origin title; only this transient preview is shortened.
// Exception: Preserves the native text-measurement or preparation error.
esp_err_t prepare_event_cue_origin(CharacterModel &character, const char *origin)
{
    auto &text = character.event_cody_origin;
    const auto &font = CODY::SceneData::body_font;
    const size_t length = std::strlen(origin);
    size_t count = std::min(length, sizeof(text) - 1U);
    std::memcpy(text, origin, count);
    text[count] = '\0';
    uint32_t width = 0;
    auto error = CODY2D::measure_text_width(font, {text, static_cast<uint16_t>(count)}, width);
    if (error != ESP_OK) return error;
    if (count < length || width > 320) {
        count = std::min(count, sizeof(text) - 4U);
        do {
            std::memcpy(text + count, "...", 4);
            error = CODY2D::measure_text_width(font, {text, static_cast<uint16_t>(count + 3U)}, width);
            if (error != ESP_OK) return error;
            if (width <= 320) break;
        } while (count-- > 0);
    }
    if (width > 320) return ESP_ERR_INVALID_SIZE;
    error = CODY2D::prepare_text_line(font, {text, static_cast<uint16_t>(std::strlen(text))},
        {static_cast<int16_t>(73U + (320U - width) / 2U), 337}, CODY::Theme::text_bright,
        character.event_cody_origin_line);
    if (error != ESP_OK) return error;
    return CODY::UI::prepare_text(CODY::Typography::secondary(), "Tap Cody to read",
        {133, 375, 200, 22}, CODY::Theme::text_secondary, character.event_cody_tap_hint, 16);
}

// strip: Borrowed native raster tile.
// row: First logical row represented by the tile.
// column: First logical column represented by the tile.
// Exception: Preserves the native fill error when the notice intersects this tile.
esp_err_t draw_event_cue_card(CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    constexpr CODY2D::Rect card{73, 326, 320, 48};
    const int left = std::max<int>(column, card.x);
    const int right = std::min<int>(column + strip.width, card.x + card.width);
    const int top = std::max<int>(row, card.y);
    const int bottom = std::min<int>(row + strip.height, card.y + card.height);
    if (left >= right || top >= bottom) return ESP_OK;
    return CODY2D::fill_rect(strip, {static_cast<uint16_t>(left - column), static_cast<uint16_t>(top - row),
        static_cast<uint16_t>(right - left), static_cast<uint16_t>(bottom - top)}, CODY::Theme::surface_review_bottom);
}

// state: Retained event cue and avatar projection owned by the display worker.
// strip: Borrowed native raster tile.
// row: Logical tile row.
// column: Logical tile column.
// Exception: Preserves the first original avatar or text raster error.
esp_err_t draw_event_cue_rows(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &character = *static_cast<const CharacterModel *>(state);
    const auto &avatar = character.event_cody_avatar;
    auto error = avatar.draw_rows(avatar.state, strip, row, column);
    if (error == ESP_OK) error = draw_event_cue_card(strip, row, column);
    if (error == ESP_OK) error = CODY2D::draw_text_rows(character.event_cody_origin_line,
        character.event_cody_origin_line.text.length, strip, row, column);
    if (error == ESP_OK) error = CODY2D::draw_text_rows(character.event_cody_tap_hint,
        character.event_cody_tap_hint.text.length, strip, row, column);
    return error;
}

// No parameters: choose the first enabled statistics page, with Device always available.
void select_statistics()
{
    s_ui->state.activity_page = ActivityPage::Statistics;
    s_ui->state.notifications_return_to_statistics = false;
    s_ui->model.vouchers.warning_expiry = 0;
    s_ui->state.voucher_first_row = 0;
    s_ui->state.info_page = CODY::InfoPage::System;
    s_ui->state.statistics_entry = true;
    invalidate();
}

// state: The current Notifications page and its retained parent.
// Exception: None. The default inbox has no Back destination.
Target notifications_back_target(const UiState &state)
{
    if (state.notifications_return_to_statistics) return Target::NotificationsBackToStatistics;
    if (state.browser_destination == CODY::CodexBrowserDestination::Events) return Target::CodexBrowserBack;
    return state.menu_child == CODY::BootMenuAction::Events ? Target::ReturnToBootMenu : Target::None;
}

// ui: Display owner of the dashboard widget under the inbox.
// Exception: None. The widget, its subpage, and its browser context remain retained.
void open_notifications_from_statistics(DeviceRuntime &ui)
{
    ui.state.notifications_return_to_statistics = true;
    ui.state.activity_page = ActivityPage::Events;
    invalidate();
}

#if !CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
// No parameters: physical BOOT posts an intent for the display owner.
void queue_options()
{
    s_boot_activity.store(true, std::memory_order_release);
    s_options_requested.store(true, std::memory_order_release);
}
#endif

#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
// No parameters: the power owner posts a BOOT long-hold intent to the display owner.
void queue_boot_voice()
{
    s_boot_activity.store(true, std::memory_order_release);
    s_requested_voice_mode.store(LUNASHELL::VoiceInputMode::Dictation, std::memory_order_release);
    s_boot_voice_requested_at_us.store(esp_timer_get_time(), std::memory_order_release);
    s_boot_voice_requested.store(true, std::memory_order_release);
}
#endif

// No parameters: post a Home intent for the display owner.
void queue_home()
{
    s_boot_activity.store(true, std::memory_order_release);
    s_home_requested.store(true, std::memory_order_release);
}

// No parameters: count physical short presses in the power owner's callback.
void queue_boot_home()
{
    if constexpr (kStandalonePet) {
        s_boot_activity.store(true, std::memory_order_release);
        s_boot_menu_requested.store(true, std::memory_order_release);
        return;
    }
    static int64_t first_press_us = 0;
    static uint8_t presses = 0;
    const int64_t now_us = esp_timer_get_time();
    if (presses == 0 || now_us < first_press_us || now_us - first_press_us > 1000000) {
        first_press_us = now_us;
        presses = 1;
    } else if (++presses == 3) {
        presses = 0;
        s_boot_menu_requested.store(false, std::memory_order_release);
        s_boot_activity.store(true, std::memory_order_release);
        s_surprise_requested.store(true, std::memory_order_release);
        return;
    }
    s_boot_activity.store(true, std::memory_order_release);
    s_boot_menu_requested.store(true, std::memory_order_release);
}

// page: One-based display image selection.
// strip: Validated DMA strip owned by the display transaction.
// row: Logical top row of the strip.
// left: Logical left column of the strip.
// Exception: Returns an invalid asset or raster surface error.
esp_err_t draw_surprise_rows(uint8_t page, CODY2D::Surface strip, uint16_t row, uint16_t left)
{
    const uint8_t *start = nullptr;
    const uint8_t *end = nullptr;
    switch (page) {
    case 1: start = cody_surprise_portrait_start; end = cody_surprise_portrait_end; break;
    case 2: start = cody_surprise_vietnam_start; end = cody_surprise_vietnam_end; break;
    case 3: start = cody_surprise_italy_start; end = cody_surprise_italy_end; break;
    default: return ESP_ERR_INVALID_ARG;
    }
    auto &image = s_ui->state.artwork;
    const auto error = CODY::prepare_indexed_image(image, start, end, 466, 466, strip.byte_order);
    return error != ESP_OK ? error : CODY::draw_indexed_image_rows(image, {0, 0, 466, 466}, strip, row, left);
}

// art: Explicit current guide artwork; never used for QR or connection pages.
// strip: Display-owner tile receiving immutable palette-indexed RGB565 pixels.
// row: Logical top row of the tile.
// left: Logical left column of the tile.
// Exception: Returns the original surface error or rejects mismatched asset geometry.
esp_err_t draw_onboarding_art_rows(CODY::OnboardingArtwork art, CODY2D::Surface strip,
                                   uint16_t row, uint16_t left)
{
    const uint8_t *start = cody_onboarding_sofia_start;
    const uint8_t *end = cody_onboarding_sofia_end;
    const bool doubled = art != CODY::OnboardingArtwork::Sofia;
    if (doubled) {
        switch (art) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        case CODY::OnboardingArtwork::OobeControls:
            start = _binary_cody_oobe_controls_start; end = _binary_cody_oobe_controls_end; break;
        case CODY::OnboardingArtwork::OobeTilt:
            start = _binary_cody_oobe_tilt_start; end = _binary_cody_oobe_tilt_end; break;
        case CODY::OnboardingArtwork::OobePersonalize:
            start = _binary_cody_oobe_personalize_start; end = _binary_cody_oobe_personalize_end; break;
        case CODY::OnboardingArtwork::OobeWifi:
            start = _binary_cody_oobe_wifi_start; end = _binary_cody_oobe_wifi_end; break;
        case CODY::OnboardingArtwork::OobeCodex:
            start = _binary_cody_oobe_codex_start; end = _binary_cody_oobe_codex_end; break;
#endif
        default: return ESP_ERR_INVALID_ARG;
        }
    }
    auto &image = s_ui->state.artwork;
    const uint16_t size = doubled ? 233 : 466;
    const auto error = CODY::prepare_indexed_image(image, start, end, size, size, strip.byte_order);
    return error != ESP_OK ? error : CODY::draw_indexed_image_rows(image, {0, 0, 466, 466}, strip, row, left, doubled);
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
esp_err_t prepare_standalone_theme_rasters(DeviceRuntime &ui, uint16_t accent)
{
    CODY::UI::prepare_corner_light(ui.state.corner_light, accent);
    const auto error = CODY::UI::prepare_wing_palette(ui.state.wing_palette, accent);
    return error == ESP_OK ? CODY::prepare_boot_theme(ui.state.boot_menu.theme, accent) : error;
}

// ui: Display owner retaining the current loop identity.
// visible: True while the full-screen tutorial is active.
// now_us: Monotonic clock for bounded retries.
// Exception: Optional music failures leave the tutorial usable.
void update_oobe_music(DeviceRuntime &ui, bool visible, int64_t now_us)
{
    constexpr uint32_t cue = 0x4f4f4245;
    auto &sequence = ui.state.oobe_music_sequence;
    auto &retry_at = ui.state.oobe_music_retry_us;
    const auto sounds = LUNASHELL_audio_user_sounds_revision();
    if (!visible || (sounds & 1U) == 0) {
        if (sequence) (void)LUNASHELL_audio_cancel_cue(sequence, cue);
        sequence = 0;
        retry_at = 0;
        return;
    }
    lunashell_audio_cue_status_t status{};
    if (sequence) {
        const auto error = LUNASHELL_audio_get_cue_status(sequence, cue, &status);
        if (error == ESP_OK && (status.state == LUNASHELL_CUE_PLAYING || status.state == LUNASHELL_CUE_DISPATCHED))
            return;
        sequence = 0;
        if (error != ESP_OK || status.state != LUNASHELL_CUE_COMPLETED) retry_at = now_us + 500000;
    }
    if (now_us < retry_at) return;
    lunashell_audio_request_t request{};
    request.samples = _binary_cody_oobe_lounge_start;
    request.sample_count = (reinterpret_cast<uintptr_t>(_binary_cody_oobe_lounge_end) -
        reinterpret_cast<uintptr_t>(_binary_cody_oobe_lounge_start)) / sizeof(int16_t);
    request.sample_rate_hz = 16000;
    request.cue_id = cue;
    request.channel = LUNASHELL_AUDIO_USER_PCM;
    request.repetitions = 1;
    request.wave = LUNASHELL_AUDIO_WAVE_PCM;
    request.gain = 300;
    request.user_sounds_revision = sounds;
    request.mix_role = LUNASHELL_AUDIO_MIX_EFFECT;
    const auto error = CODY::submit_audio_cue(request, status, CODY::PreferenceId::TourLevel);
    if (error == ESP_OK) sequence = status.request_sequence;
    if (!sequence) retry_at = now_us + 1000000;
}
#endif

#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
using VoicePhase = LUNASHELL::VoiceInputPhase;

// ui: Current route and its display-owned overlays. The same route is retained through standby.
// Exception: None.
bool voice_route_available(const DeviceRuntime &ui)
{
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    const bool microphone_available = voice_port::open(); // Only while the operator enables the simulated microphone.
#else
    constexpr bool microphone_available = CODY::Waveshare::kDevice.voice_recording;
#endif
    return microphone_available && ui.state.surprise_page == 0 &&
        !ui.state.mascot_home && CODY::onboarding_dashboard_active() &&
        !ui.state.audio_open && !ui.state.diagnostics &&
        ui.state.screensaver.phase != CODY::ScreensaverPhase::Visible &&
        !(ui.state.widgets.selected_screen == WidgetScreen::About && ui.state.info_page == CODY::InfoPage::ProjectLink) &&
        !s_options_requested.load(std::memory_order_acquire);
}

// now_us: Monotonic time for the bounded terminal audio-delivery caption.
bool voice_visible(int64_t now_us)
{
    const auto &input = s_ui->model.voice.input;
    switch (input.phase) {
    case VoicePhase::Idle: return false;
    case VoicePhase::Delivered:
    case VoicePhase::Cancelled:
    case VoicePhase::Unconfirmed:
    case VoicePhase::Failed: return voice_route_available(*s_ui) &&
        now_us - input.changed_at_us < CODY::kVoiceResultDwellUs;
    default: return true;
    }
}

#endif

#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT || CONFIG_LUNA_SHELL_CODY_STANDALONE
// ui: Display-owned artwork and the latest canonical motion and voice projections.
// frame: Receives the ribbon timestamp used by the damage renderer.
// motion_error: Result of this tick's snapshot read. Failed reads never supply microphone gain.
// listening: Whether this phase accepts live microphone gain.
// capture_start_us: Earliest microphone observation belonging to this recording.
void prepare_device_voice_ribbon(DeviceRuntime &ui, FrameView &frame, esp_err_t motion_error,
    bool listening, int64_t capture_start_us)
{
    const int64_t now_us = esp_timer_get_time();
    const auto &retired = ui.state.retired;
    const int64_t previous_us = retired.valid && retired.layer == frame.layer ? retired.voice_ribbon_at_us : 0;
    if (previous_us == 0) ui.state.voice_ribbon_energy = 0;
    const int64_t elapsed_us = previous_us == 0 ? CODY::kVoiceRibbonFrameUs : now_us - previous_us;
    if (elapsed_us < CODY::kVoiceRibbonFrameUs && retired.content_revision == frame.presentation.content.revision) {
        frame.voice_ribbon_at_us = previous_us;
        return;
    }

    if (listening) {
        const auto &audio = ui.model.motion.audio;
        const auto &microphone = audio.microphone;
        const bool current = motion_error == ESP_OK && microphone.health == LUNASHELL::DeviceHealth::Ready &&
            microphone.last_error == ESP_OK && microphone.data_valid && !microphone.data_stale &&
            microphone.last_success_at_us >= capture_start_us &&
            now_us >= microphone.last_success_at_us && now_us - microphone.last_success_at_us <= 250000 &&
            audio.channel_count > 0 && audio.channel_count <= 2;
        uint32_t mean = 0;
        if (current) {
            for (uint8_t channel = 0; channel < audio.channel_count; ++channel) {
                mean = std::max(mean, audio.channel_mean_level[channel]);
            }
        }
        const int target = static_cast<int>(static_cast<uint64_t>(mean) * 255U / (uint64_t(mean) + 800U));
        const int energy = ui.state.voice_ribbon_energy;
        const int64_t response_us = target > energy ? 60000 : 220000;
        // Smoothing changes artwork gain only. Unavailable input is never published as a sample.
        const auto weight = static_cast<int>(std::clamp(elapsed_us, int64_t{0}, response_us) * 256 / response_us);
        ui.state.voice_ribbon_energy = static_cast<uint16_t>(energy + (target - energy) * weight / 256);
    } else {
        ui.state.voice_ribbon_energy = 0;
    }

    CODY::prepare_voice_ribbon(now_us, static_cast<uint8_t>(ui.state.voice_ribbon_energy), ui.state.voice_ribbon);
    frame.voice_ribbon_at_us = now_us;
}
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr int64_t kStatusVisibleUs = 3000000;
constexpr int64_t kStatusFadeUs = 550000;
constexpr int64_t kMascotStatusFadeUs = 500000;
constexpr int64_t kMascotStatusHoldUs = 5000000;
constexpr int64_t kMascotStatusDurationUs = kMascotStatusHoldUs + 2 * kMascotStatusFadeUs;
constexpr int64_t kMascotStatusRestUs = 20000000;

// elapsed_us: Time since the tap that revealed Home status, or a negative value before a tap.
// start_opacity: Last visible Home status opacity when another tap restarts its display interval.
// Exception: None.
uint8_t mascot_status_opacity(int64_t elapsed_us, uint8_t start_opacity)
{
    if (elapsed_us < 0 || elapsed_us >= kMascotStatusDurationUs) return 0;
    if (elapsed_us < kMascotStatusFadeUs)
        return static_cast<uint8_t>(start_opacity + (255 - start_opacity) * elapsed_us / kMascotStatusFadeUs);
    if (elapsed_us >= kMascotStatusFadeUs + kMascotStatusHoldUs)
        return static_cast<uint8_t>((kMascotStatusDurationUs - elapsed_us) * 255 / kMascotStatusFadeUs);
    return 255;
}

uint8_t standalone_status_opacity(const DeviceRuntime &ui, int64_t now_us)
{
    if (ui.state.status_trigger_at_us < 0) return 0;
    const int64_t age = now_us - ui.state.status_trigger_at_us;
    if (age < 0 || age >= kStatusVisibleUs) return 0;
    if (age < kStatusFadeUs)
        return static_cast<uint8_t>(ui.state.status_start_opacity +
            (255 - ui.state.status_start_opacity) * age / kStatusFadeUs);
    if (age >= kStatusVisibleUs - kStatusFadeUs)
        return static_cast<uint8_t>((kStatusVisibleUs - age) * 255 / kStatusFadeUs);
    return 255;
}

void reveal_standalone_status(DeviceRuntime &ui, int64_t now_us)
{
    ui.state.status_start_opacity = standalone_status_opacity(ui, now_us);
    ui.state.status_trigger_at_us = now_us;
}
#endif

// ui: Display-owned presentation state and canonical motion projection.
// now_us: Current monotonic time for age admission and chrome visibility.
// motion_error: Original snapshot read result.
// Exception: None. Unavailable and repeated measurements do not extend visual motion handling.
void observe_chrome_motion(DeviceRuntime &ui, int64_t now_us, esp_err_t motion_error)
{
    const auto &imu = ui.model.motion.imu;
    if (motion_error != ESP_OK || imu.health != LUNASHELL::DeviceHealth::Ready ||
        !imu.data_valid || imu.data_stale || imu.last_error != ESP_OK ||
        imu.last_success_at_us <= 0 || now_us < imu.last_success_at_us ||
        now_us - imu.last_success_at_us > 500000 ||
        imu.last_success_at_us <= ui.state.chrome_imu_at_us) return;
    for (int index = 0; index < 3; ++index) {
        if (!std::isfinite(imu.acceleration_mps2[index]) || !std::isfinite(imu.angular_velocity_dps[index])) {
            return;
        }
    }
    const bool consecutive = ui.state.chrome_imu_at_us > 0 && imu.last_success_at_us > ui.state.chrome_imu_at_us &&
        imu.last_success_at_us - ui.state.chrome_imu_at_us <= 500000;
    float acceleration_change_squared = 0.0f;
    float angular_speed_squared = 0.0f;
    for (int index = 0; index < 3; ++index) {
        const float angular_velocity = imu.angular_velocity_dps[index];
        angular_speed_squared += angular_velocity * angular_velocity;
        if (consecutive) {
            const float change = imu.acceleration_mps2[index] - ui.state.chrome_acceleration[index];
            acceleration_change_squared += change * change;
        }
        ui.state.chrome_acceleration[index] = imu.acceleration_mps2[index];
    }
    ui.state.chrome_imu_at_us = imu.last_success_at_us;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    // Measured motion has to cross the higher threshold before it can block the saver.
    // Lower continuation thresholds absorb the end of the movement without treating a resting tremor as activity.
    const bool settling = imu.last_success_at_us < ui.state.screensaver_motion_until_us;
    const float acceleration_threshold = settling ? .4f : .75f;
    const float angular_threshold = settling ? 5.f : 8.f;
    if (acceleration_change_squared >= acceleration_threshold * acceleration_threshold ||
        angular_speed_squared >= angular_threshold * angular_threshold) {
        constexpr int64_t kScreensaverMotionSettleUs = 900000;
        ui.state.screensaver_motion_until_us = imu.last_success_at_us + kScreensaverMotionSettleUs;
    }
    const bool marked = acceleration_change_squared >= 1.7f * 1.7f || angular_speed_squared >= 28.0f * 28.0f;
    if (marked && !ui.state.status_motion_marked) reveal_standalone_status(ui, now_us);
    ui.state.status_motion_marked = marked || (ui.state.status_motion_marked &&
        (acceleration_change_squared >= 0.9f * 0.9f || angular_speed_squared >= 15.0f * 15.0f));
#endif
    if ((acceleration_change_squared >= 0.35f * 0.35f || angular_speed_squared >= 5.0f * 5.0f) &&
        imu.last_success_at_us > ui.state.navigation.last_touch_us) {
        ui.state.navigation.interact(imu.last_success_at_us);
    }
}

// context: Unused. The hardware selector can wait five seconds, so its retries
// must never run on the display owner. A failed call can have changed hardware
// before reporting an error; ownership is retained until release succeeds.
void audio_demand_worker(void *context)
{
    (void)context;
    bool previous_desired = false;
    int64_t retry_at_us = 0;
    esp_err_t logged_error = ESP_OK;
    while (true) {
        const bool desired = s_audio_demand_desired.load(std::memory_order_acquire);
        if (desired != previous_desired) {
            retry_at_us = 0;
            previous_desired = desired;
        }
        const bool confirmed = s_audio_demand_confirmed.load(std::memory_order_acquire);
        const bool may_own = s_audio_demand_may_own.load(std::memory_order_acquire);
        const auto previous_error = s_audio_demand_error.load(std::memory_order_acquire);
        const bool needs_change = desired ? (!confirmed || previous_error != ESP_OK) : may_own;
        const int64_t now_us = esp_timer_get_time();
        if (needs_change && now_us >= retry_at_us) {
            if (desired) s_audio_demand_may_own.store(true, std::memory_order_release);
            s_audio_demand_inflight.store(true, std::memory_order_release);
            const auto error = LUNASHELL_hardware_set_diagnostic_streams(false, desired, false);
            if (error == ESP_OK) {
                if (desired) {
                    s_audio_demand_confirmed_at_us.store(esp_timer_get_time(), std::memory_order_release);
                    s_audio_demand_confirmed.store(true, std::memory_order_release);
                } else {
                    s_audio_demand_confirmed.store(false, std::memory_order_release);
                    s_audio_demand_may_own.store(false, std::memory_order_release);
                }
                logged_error = ESP_OK;
            } else {
                if (desired) s_audio_demand_confirmed.store(false, std::memory_order_release);
                if (error != logged_error) {
                    ESP_LOGW(kTag, "Audio levels %s failed (%s); retrying",
                        desired ? "request" : "release", esp_err_to_name(error));
                    logged_error = error;
                }
            }
            s_audio_demand_error.store(error, std::memory_order_release);
            s_audio_demand_inflight.store(false, std::memory_order_release);
            retry_at_us = esp_timer_get_time() + 1000000;
        }
        if (s_audio_demand_stop.load(std::memory_order_acquire) &&
            !s_audio_demand_desired.load(std::memory_order_acquire) &&
            !s_audio_demand_may_own.load(std::memory_order_acquire)) break;
        vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(100)));
    }
    vTaskDeleteWithCaps(nullptr);
}

// enabled: Display intent only; confirmed ownership and failures belong to the worker.
void set_audio_demand(bool enabled)
{
    auto &ui = *s_ui;
#if CONFIG_LUNASHELL_BUILD_AUDIO_INPUT_DRIVER_NONE
    (void)enabled;
    ui.state.audio_demand_requested = false;
    return;
#endif
    const int64_t now_us = esp_timer_get_time();
    if (enabled != ui.state.audio_demand_requested) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (!enabled) CODY::stop_audio_test();
#endif
        ui.state.audio_demand_requested = enabled;
        if (enabled) ui.state.audio_demand_started_us = now_us;
        s_audio_demand_desired.store(enabled, std::memory_order_release);
    }
    if (enabled && !ui.state.audio_worker_started && now_us >= ui.state.audio_worker_retry_at_us) {
        s_audio_demand_error.store(ESP_OK, std::memory_order_release);
        if (xTaskCreatePinnedToCoreWithCaps(audio_demand_worker, "CODY_audio_demand", 4096,
            nullptr, 2, nullptr, LUNASHELL::task_affinity::kCodyRenderCoreId,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) {
            ui.state.audio_worker_started = true;
        } else {
            s_audio_demand_error.store(ESP_ERR_NO_MEM, std::memory_order_release);
            ui.state.audio_worker_retry_at_us = now_us + 1000000;
        }
    }
}

constexpr uint8_t kCounterPageCount = 3;
constexpr std::array<LUNASHELL::CodyCounterPin, kCounterPageCount> kCounterPins{
    LUNASHELL::CodyCounterPin::WeeklyReset, LUNASHELL::CodyCounterPin::Context, LUNASHELL::CodyCounterPin::Model};
constexpr int64_t kCounterDoubleTapUs = 450000;
constexpr int64_t kCounterPressUs = 240000;
constexpr int64_t kCounterPinNoticeUs = 2300000;

// pin: Persistent semantic page identity. None falls back to the standard entry.
uint8_t counter_start_page(LUNASHELL::CodyCounterPin pin)
{
    const auto match = std::find(kCounterPins.begin(), kCounterPins.end(), pin);
    return match == kCounterPins.end() ? 0 : static_cast<uint8_t>(match - kCounterPins.begin());
}

// ui: Display owner retaining the currently selected Counter page.
bool counter_page_pinned(const DeviceRuntime &ui)
{
    return !kStandalonePet && kCounterPins[ui.state.counter_page] == ui.state.counter_pin;
}

// strip: Native RGB565 tile.
// first_row: Logical top of the tile.
// first_column: Logical left of the tile.
void draw_counter_pin(CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    constexpr auto bounds = CODY::ScreenLayout::kCounterPinIcon;
    constexpr uint16_t rows[]{0x0fcu, 0x0fcu, 0x078u, 0x078u, 0x078u, 0x0fcu,
        0x1feu, 0x1feu, 0x030u, 0x030u, 0x030u, 0x010u};
    const int first_x = std::max<int>(bounds.x, first_column);
    const int last_x = std::min<int>(bounds.x + bounds.width, first_column + strip.width);
    const int first_y = std::max<int>(bounds.y, first_row);
    const int last_y = std::min<int>(bounds.y + bounds.height, first_row + strip.height);
    const auto ink = CODY2D::rgb565_native_to_stored(CODY::Theme::primary_muted, strip.byte_order);
    for (int y = first_y; y < last_y; ++y) {
        const auto row = rows[(y - bounds.y) / 2];
        for (int x = first_x; x < last_x; ++x) {
            if ((row & (1U << ((x - bounds.x) / 2))) != 0)
                strip.pixels[(y - first_row) * strip.stride + x - first_column] = ink;
        }
    }
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
void open_codex_pairing(DeviceRuntime &ui, PairingOrigin origin);
void start_wifi_setup(DeviceRuntime &ui, WifiReturn destination);

// ui: Current dashboard observation, shared with pairing and Meter.
// Exception: None. A remembered network alone cannot establish connectivity.
bool standalone_wifi_ready(const DeviceRuntime &ui)
{
    const auto &data = ui.model.dashboard;
    const auto &wifi = data.hardware.wifi;
    return data.hardware_error == ESP_OK && wifi.connection_state_valid &&
        wifi.connected && wifi.ip_acquired && !wifi.data_stale;
}

// ui: Display owner of the current hardware observation.
// login: Authenticated status reported by the direct Codex worker.
// now_us: Monotonic time after acquiring both observations.
// Exception: None. An unavailable observation cannot admit Codex features.
bool standalone_codex_available(const DeviceRuntime &ui, const CODY::CodexPairingView &login, int64_t now_us)
{
    const auto &dashboard = ui.model.dashboard;
    return dashboard.hardware_error == ESP_OK && login.has_verified_connection(dashboard.hardware.wifi, now_us);
}

// No parameters. Recheck the current device and Codex observations before acting on a touch.
// Exception: None. A previously visible control cannot authorize a new action after disconnect.
bool standalone_codex_available_now()
{
    LUNASHELL::HardwareStatus hardware{};
    if (DeviceSnapshotService::instance().readHardwareStatus(hardware) != ESP_OK) return false;
    const auto login = CODY::read_codex_pairing();
    return login.has_verified_connection(hardware.wifi, esp_timer_get_time());
}

constexpr int64_t kMeterQuotaBlinkDurationUs = 60000000;
constexpr int64_t kMeterQuotaBlinkHalfPeriodUs = 500000;

// data: Canonical weekly limit and device clock for the current verified Meter connection.
// Exception: None. An elapsed or invalid observation cannot supply the quota ring.
bool meter_quota_current(const CODY::DeviceDashboardData &data)
{
    const auto &weekly = data.weekly;
    if (!weekly.data_valid || weekly.data_stale || weekly.health != LUNASHELL::DeviceHealth::Ready ||
        weekly.last_error != ESP_OK || weekly.reset_unix_seconds <= 0 || weekly.remaining_basis_points > 10000)
        return false;
    const auto &clock = data.clock;
    return !clock.data_valid || clock.data_stale || clock.health != LUNASHELL::DeviceHealth::Ready ||
        clock.last_error != ESP_OK || clock.utc_epoch_seconds < weekly.reset_unix_seconds;
}

// ui: Display owner retaining the catalog offset and its current touch.
// point: Current display coordinate or the final acquired position on release.
// pressed: Whether the contact is still down.
// pressed_edge: True for the first sample of this contact.
// Exception: None. A retired route or display transform cancels the gesture.
void observe_model_costs_touch(DeviceRuntime &ui, CODY2D::Point point, bool pressed, bool pressed_edge)
{
    auto &state = ui.state;
    const auto &retired = state.retired;
    const auto revision = LUNASHELL_display_runtime_content_revision();
    if (!retired.valid || retired.layer != Layer::ModelCosts || retired.display_revision != revision) {
        state.model_costs_contact = ModelCostsContact::None;
        return;
    }
    const bool back = CODY::lateral_navigation_at(point) == CODY::LateralNavigation::Previous;
    if (pressed_edge) {
        const auto &bounds = CODY::kModelCostsViewport;
        const bool inside = point.x >= bounds.x && point.x < bounds.x + bounds.width &&
            point.y >= bounds.y && point.y < bounds.y + bounds.height;
        state.model_costs_start = point;
        state.model_costs_start_scroll = state.model_costs_scroll;
        state.model_costs_touch_revision = revision;
        state.model_costs_contact = back ? ModelCostsContact::Back :
            inside ? ModelCostsContact::Pending : ModelCostsContact::None;
        LUNASHELL_power_manager_note_activity();
        return;
    }
    if (state.model_costs_contact == ModelCostsContact::None ||
        state.model_costs_touch_revision != revision) return;
    const int dx = point.x - state.model_costs_start.x;
    const int dy = point.y - state.model_costs_start.y;
    if (state.model_costs_contact == ModelCostsContact::Pending && CODY::UI::VerticalScroll::is_vertical(dx, dy, 8))
        state.model_costs_contact = ModelCostsContact::Scroll;
    if (state.model_costs_contact == ModelCostsContact::Scroll) {
        state.model_costs_scroll = CODY::UI::VerticalScroll::drag(
            state.model_costs_start_scroll, dy, state.model_costs.max_scroll);
    }
    if (pressed) return;
    const bool back_tap = state.model_costs_contact == ModelCostsContact::Back && back &&
        dx * dx + dy * dy < 12 * 12;
    const bool back_swipe = state.model_costs_contact == ModelCostsContact::Pending &&
        dx >= 48 && dx * 2 > std::abs(dy) * 3;
    state.model_costs_contact = ModelCostsContact::None;
    if (back_tap || back_swipe) {
        state.counter_page = 0;
        invalidate();
    }
}
#endif

// ui: Owns the contact, current Counter page and worker result.
// now_us: Monotonic release timestamp.
// point: Last measured position associated with this contact.
// Exception: Failed manual refresh requests leave the current display available.
void observe_counter_tap(DeviceRuntime &ui, int64_t now_us, CODY2D::Point point)
{
    const auto pressed_at = ui.state.counter_pressed_at_us;
    ui.state.counter_pressed_at_us = 0;
    const auto start = ui.state.activity_touch_start;
    const int dx = point.x - start.x;
    const int dy = point.y - start.y;
    const bool outside_companion_counter = !kStandalonePet &&
        (point.x < 73 || point.x >= 393 || point.y < 73 || point.y >= 393);
    if (pressed_at <= 0 || now_us < pressed_at || now_us - pressed_at > kCounterPressUs ||
        outside_companion_counter || dx * dx + dy * dy > 12 * 12) {
        ui.state.counter_tapped_at_us = 0;
        return;
    }
    const auto prior_tap = ui.state.counter_tapped_at_us;
    const int gap_x = point.x - ui.state.counter_tap_point.x;
    const int gap_y = point.y - ui.state.counter_tap_point.y;
    if (prior_tap <= 0 || now_us < prior_tap || now_us - prior_tap > kCounterDoubleTapUs ||
        gap_x * gap_x + gap_y * gap_y > 28 * 28) {
        ui.state.counter_tapped_at_us = now_us;
        ui.state.counter_tap_point = point;
        return;
    }
    ui.state.counter_tapped_at_us = 0;
    if (ui.state.counter_pin_pending) return;
    const auto page = counter_page_pinned(ui) ? LUNASHELL::CodyCounterPin::None :
        kCounterPins[ui.state.counter_page];
    const auto error = CODY::request_counter_pin(page);
    if (error == ESP_OK) {
        ui.state.counter_pin_pending = true;
    } else {
        ESP_LOGW(kTag, "Counter pin request failed (%s)", esp_err_to_name(error));
        ui.state.counter_pin_notice = 6;
        ui.state.counter_pin_notice_until_us = now_us + kCounterPinNoticeUs;
    }
}

// page: Page currently selected by the display task.
// available: Bit mask of the counter pages the route admits, including offline states.
// step: Direction of the tap or swipe.
// wrap: Whether a swipe may cycle through either end of the sequence.
// Exception: None. Returns the current page when no destination is available.
uint8_t adjacent_counter_page(uint8_t page, uint8_t available, WidgetStep step, bool wrap)
{
    const int direction = step == WidgetStep::Next ? 1 : -1;
    for (int distance = 1; distance < kCounterPageCount; ++distance) {
        const int candidate = page + distance * direction;
        if (!wrap && (candidate < 0 || candidate >= kCounterPageCount)) break;
        const uint8_t index = static_cast<uint8_t>((candidate + kCounterPageCount) % kCounterPageCount);
        if ((available & (1U << index)) != 0) return index;
    }
    return page;
}

// ui: Retains the selected counter page and its canonical dashboard projections.
// frame: Receives the selected Standalone meter or Companion counter.
// now_us: Current monotonic time for freshness and countdown.
// Exception: Returns the original projection or rendering failure.
esp_err_t prepare_counter_view(DeviceRuntime &ui, FrameView &frame, int64_t now_us)
{
    CODY::update_device_statistics(ui.model.dashboard);
    const auto &data = ui.model.dashboard;
    frame.layer = Layer::Counter;
    frame.back = ui.state.menu_child == CODY::BootMenuAction::Counters ? Target::ReturnToBootMenu : Target::None;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    ui.state.counter_mask = 3U;
    auto &character = ui.character;
    auto &alarm = character.usage_alarm_state;
    const auto previous_reset = alarm.weekly.weekly_reset;
    CODY::UsageAlarmOptions options{};
    options.enabled = ui.settings.weekly_alarm_enabled;
    options.announce_initial = false;
    CODY::UsageAlarmNotice notice{};
    const auto alarm_error = CODY::observe_usage_alarms(alarm, options, data.weekly, data.clock, notice);
    if (alarm_error != ESP_OK) ESP_LOGW(kTag, "Meter alarm observation failed (%s)", esp_err_to_name(alarm_error));
    if (previous_reset != alarm.weekly.weekly_reset || !options.enabled || !meter_quota_current(data))
        character.meter_quota_blink_started_us = -1;
    if (alarm_error == ESP_OK && notice.sequence != 0 && !ui.state.pressed && ui.state.battery_banner.sequence == 0) {
        ui.state.counter_page = 0;
        frame.meter_alarm = notice;
    }
    if (ui.state.counter_page == 1) {
        frame.layer = Layer::ModelCosts;
        frame.back = Target::Previous;
        if (ui.state.retired.layer != Layer::ModelCosts) ui.state.model_costs_scroll = 0;
        LUNASHELL::CodexVoucherSnapshot vouchers{};
        if (DeviceSnapshotService::instance().readCodexVouchers(vouchers) != ESP_OK) vouchers = {};
        const auto account = CODY::MeterCredits::project(data.details, vouchers);
        return CODY::prepare_model_costs(ui.state.model_costs, ui.state.model_costs_scroll, account, data.clock,
            frame.presentation.content);
    }
    frame.next = Target::CounterNextPage;
    const bool weekly = data.weekly.data_valid && !data.weekly.data_stale &&
        data.weekly.health == LUNASHELL::DeviceHealth::Ready && data.weekly.last_error == ESP_OK;
    if (!weekly) {
        return CODY::prepare_device_message(ui.state.view, frame.presentation, "Meter", "No weekly limit",
            "No reset time from Codex.", nullptr, nullptr, nullptr, CODY::DeviceMessageLayout::MeterStatus);
    }
    CODY::project_device_statistics_calendar(ui.model.dashboard, WidgetScreen::Reset, ui.state.interval);
    const auto blink_started = character.meter_quota_blink_started_us;
    const auto blink_elapsed = now_us - blink_started;
    const bool quota_hidden = frame.meter_alarm.sequence == 0 && blink_started >= 0 && blink_elapsed >= 0 &&
        blink_elapsed < kMeterQuotaBlinkDurationUs && (blink_elapsed / kMeterQuotaBlinkHalfPeriodUs) % 2 != 0;
    return CODY::prepare_device_dashboard(ui.state.view, frame.presentation, WidgetScreen::Reset,
        ui.state.interval, data, now_us, CODY::VoucherList{}, quota_hidden);
#else
    CODY::PanelInputs inputs{};
    const auto error = CODY::project_companion_panel_inputs(data.context.link, data.context.technical,
        now_us, data.context.firmware_version, inputs);
    if (error != ESP_OK) return error;
    const bool active = inputs.activity == CODY::PanelValueState::Current && inputs.chat_id[0] != '\0';
    const bool model_current = active && inputs.model_state == CODY::PanelValueState::Current &&
        inputs.model[0] != '\0' && std::strlen(inputs.model) < sizeof(ui.state.counter_model_name);
    // Keep the three destinations stable as observations arrive or expire.
    // Each destination renders its own unavailable or stale state.
    ui.state.counter_mask = (1U << kCounterPageCount) - 1U;
    if (frame.back == Target::ReturnToBootMenu &&
        adjacent_counter_page(ui.state.counter_page, ui.state.counter_mask, WidgetStep::Next, false) != ui.state.counter_page) {
        frame.next = Target::CounterNextPage;
    }
    ui.state.counter_model_background = CODY::ModelBackground::None;
    if (ui.state.counter_page == 0) {
        CODY::project_device_statistics_calendar(ui.model.dashboard, WidgetScreen::Reset, ui.state.interval);
        return CODY::prepare_device_dashboard(ui.state.view, frame.presentation, WidgetScreen::Reset,
            ui.state.interval, data, now_us, CODY::VoucherList{});
    }
    if (ui.state.counter_page == 1) {
        return CODY::prepare_device_dashboard(ui.state.view, frame.presentation, WidgetScreen::Context,
            ui.state.interval, data, now_us, CODY::VoucherList{});
    }
    const char *band = active && inputs.cost_state == CODY::PanelValueState::Current
        ? CODY::cost_band_text(inputs.cost_band) : "Rate unavailable";
    auto result = CODY::prepare_device_message(ui.state.view, frame.presentation, "Model",
        model_current ? "Current model" : "Model unavailable", band, nullptr, nullptr, "Standard credit rate");
    if (result != ESP_OK || !model_current) return result;
    std::snprintf(ui.state.counter_model_name, sizeof(ui.state.counter_model_name), "%s", inputs.model);
    const auto length = static_cast<uint16_t>(std::strlen(ui.state.counter_model_name));
    ui.state.counter_model_background = CODY::model_background_for({ui.state.counter_model_name, length}, true);
    result = CODY::prepare_styled_title({ui.state.counter_model_name, length},
        frame.presentation.content.heading.bounds, ui.state.counter_model_title, 3, true);
    if (result == ESP_OK) frame.presentation.content.heading = ui.state.counter_model_title;
    return result;
#endif
}

// kind: Authenticated remote event category projected only for shared presentation.
CODY::NotificationType notification_type(LUNASHELL::CodexEventKind kind)
{
    using Kind = LUNASHELL::CodexEventKind;
    using Type = CODY::NotificationType;
    switch (kind) {
    case Kind::Question: return Type::Question;
    case Kind::ApprovalOnPc: return Type::Warning;
    case Kind::ChecksFailed: return Type::Error;
    case Kind::ChecksPassed: return Type::Success;
    case Kind::ReplyReady: return Type::Message;
    case Kind::None:
    case Kind::Notice:
    case Kind::PrPending:
    case Kind::ChecksRunning: return Type::Information;
    }
    return Type::Information;
}

// ui: Display-owned scratch pages and independent cursor for the merged list.
// Exception: Logs optional remote paging errors without hiding retained local rows.
void prepare_notification_list(DeviceRuntime &ui)
{
    auto &local = ui.state.local_notifications;
    const auto &remote = ui.model.inbox;
    auto &page = ui.state.notifications;
    page = {};
    page.remote_retained = remote.data_valid || remote.last_success_at_us > 0;
    page.remote_current = remote.data_valid && !remote.data_stale && remote.last_error == ESP_OK;
    page.remote_error = remote.last_error;
    page.local_error = ui.state.local_notifications_error;
    page.action_error = ui.state.notification_action_error;
    const uint16_t remote_total = page.remote_retained ? remote.total : 0;
    page.total = local.total + remote_total;
    page.unread = local.unread + remote_total;
    const uint16_t maximum = page.total > CODY::kNotificationPageSize ?
        static_cast<uint16_t>(page.total - CODY::kNotificationPageSize) : 0;
    ui.state.notification_offset = std::min(ui.state.notification_offset, maximum);
    page.offset = ui.state.notification_offset;
    if (page.offset < local.total && page.offset != local.offset) {
        const auto error = CODY::read_notifications(page.offset, local);
        ui.state.local_notifications_error = page.local_error = error;
        if (error != ESP_OK) {
            ESP_LOGW(kTag, "Local notification page failed (%s)", esp_err_to_name(error));
            return;
        }
    }
    page.revision = local.revision;
    page.dropped = local.dropped;
    const bool needs_remote = page.offset + CODY::kNotificationPageSize > local.total && remote_total != 0;
    const uint16_t remote_offset = page.offset > local.total ? page.offset - local.total : 0;
    page.remote_pending = needs_remote && page.remote_current && remote.offset != remote_offset;
    // Local records remain immediately reachable without a PC. Remote ordering
    // and acknowledgements continue to belong to the authenticated broker.
    for (uint16_t index = page.offset; index < page.total &&
            index < page.offset + CODY::kNotificationPageSize; ++index) {
        if (index < local.total) {
            const auto row_index = index - local.offset;
            if (index < local.offset || row_index >= local.count) continue;
            const auto &entry = local.rows[row_index];
            auto &row = page.rows[page.count++];
            row.key.origin = CODY::NotificationOrigin::Local;
            row.key.local_id = entry.id;
            row.type = entry.type;
            row.read = entry.read;
            row.current = true;
            // Both projections are bounded, terminated owner fields. memmove
            // also admits conservative alias analysis within the runtime aggregate.
            std::memmove(row.source, entry.source, sizeof(entry.source));
            std::memmove(row.title, entry.title, sizeof(entry.title));
        } else {
            if (remote.offset != remote_offset) continue;
            const auto remote_index = index - local.total;
            if (remote_index < remote.offset || remote_index >= remote.offset + remote.count) continue;
            const auto &entry = remote.rows[remote_index - remote.offset];
            auto &row = page.rows[page.count++];
            row.key.origin = CODY::NotificationOrigin::Remote;
            std::memcpy(row.key.remote_id, entry.request_id, sizeof(row.key.remote_id));
            row.type = notification_type(entry.kind);
            row.current = page.remote_current;
            std::memmove(row.source, entry.title, sizeof(entry.title));
            // Keep notice bodies inside their details. Disambiguate matching
            // captions with their position in the inbox.
            const bool same_caption = std::any_of(remote.rows, remote.rows + remote.count, [&entry](const auto &other) {
                return &other != &entry && other.kind == entry.kind &&
                    std::strcmp(other.title, entry.title) == 0 && std::strcmp(other.label, entry.label) == 0;
            });
            if (same_caption) {
                // Keep the input to snprintf independent of the destination in the runtime snapshot.
                char label[sizeof(entry.label)];
                std::memcpy(label, entry.label, sizeof(label));
                std::snprintf(row.title, sizeof(row.title), "%u. %s", unsigned(index) + 1U, label);
            } else {
                std::memmove(row.title, entry.label, sizeof(entry.label));
            }
        }
    }
    if (remote.offset == remote_offset) ui.state.notification_pc_requested = UINT16_MAX;
    if (needs_remote && page.remote_current && remote.offset != remote_offset &&
        ui.state.notification_pc_requested != remote_offset) {
        const auto error = LUNASHELL_codex_inbox_page(static_cast<uint8_t>(remote_offset));
        if (error == ESP_OK) ui.state.notification_pc_requested = remote_offset;
        else {
            ui.state.notification_action_error = error;
            page.action_error = error;
            ESP_LOGW(kTag, "Notification page request failed (%s)", esp_err_to_name(error));
        }
    }
}

// ui: Display owner of the existing Muse renderer; no additional avatar allocation.
// frame: Retains the original message and a separate native character layer.
// now_us: Monotonic animation scheduling timestamp.
// delivered: Selects the confirmation pose for a successful voice delivery.
// Exception: Returns the original viewport or composition failure.
esp_err_t prepare_message_mascot(DeviceRuntime &ui, FrameView &frame, int64_t now_us, bool delivered = false)
{
    auto &mascot = ui.character.pixel_demo;
    mascot.override_background = true;
    mascot.background_color = CODY::Theme::surface_pairing;
    mascot.suppress_particles = true;
    const auto pose = delivered ? CODY::PixelAvatarPose::Reply : CODY::PixelAvatarPose::Error;
    const auto symbol = delivered ? CODY::MuseSymbol::Heart : CODY::MuseSymbol::Sweat;
    if (!mascot.manual || mascot.manual_pose != pose || mascot.manual_symbol != symbol) {
        mascot.manual = true;
        mascot.manual_playing = true;
        mascot.manual_pose = pose;
        mascot.manual_symbol = symbol;
        mascot.manual_working = false;
        mascot.manual_elapsed_us = 0;
        mascot.manual_needs_compose = true;
    }
    auto error = CODY::set_pixel_demo_viewport(mascot, {181, 134, 104, 104});
    if (error == ESP_OK) error = CODY::prepare_pixel_demo(mascot, ui.state.awake_us, frame.message_mascot_content);
    if (error == ESP_OK) {
        frame.message_mascot = true;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
    }
    return error;
}

#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
// ui: Display owner holding the selected, current voice observation.
// frame: Receives the production text, character or ribbon for this phase.
// now_us: Current monotonic time used by the character animation.
// motion_error: Source status of the microphone/motion observation.
// Exception: Preserves the presenter's original layout and composition errors.
esp_err_t prepare_voice_frame(DeviceRuntime &ui, FrameView &frame, int64_t now_us, esp_err_t motion_error)
{
    frame.layer = Layer::Voice;
    const auto &input = ui.model.voice.input;
    const auto error = CODY::prepare_device_voice(ui.state.view, frame.presentation, input);
    if (error != ESP_OK) return error;
    if (input.phase == VoicePhase::Delivered || input.phase == VoicePhase::Failed)
        return prepare_message_mascot(ui, frame, now_us, input.phase == VoicePhase::Delivered);
    const bool listening = input.phase == VoicePhase::Listening;
    if (listening || input.phase == VoicePhase::Preparing || input.phase == VoicePhase::Sending)
        prepare_device_voice_ribbon(ui, frame, motion_error, listening, input.capturing_started_at_us);
    return ESP_OK;
}
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr int64_t kMascotPromptDurationUs = 4'000'000;
constexpr int64_t kMascotShakeSettleUs = 350'000;
constexpr int64_t kMascotShakeHintUs = 5'000'000;
constexpr CODY::DamageRect kTiltVectorBounds{182, 400, 284, 426};
constexpr CODY::DamageRect kTutorialTiltBounds{182, 119, 284, 145};
static_assert(CODY::ScreenLayout::BatteryNotice::kHomeArea.y +
    CODY::ScreenLayout::BatteryNotice::kHomeArea.height <= CODY::kMascotVoiceBounds.top);

// retired_at_us: Monotonic time of the first visible frame of the hint.
// Exception: None. The one-to-two-day cooldown belongs to this device session.
int64_t next_mascot_shake_hint_us(int64_t retired_at_us)
{
    constexpr int64_t day_seconds = 24 * 60 * 60;
#if defined(ESP_PLATFORM)
    const uint32_t sample = esp_random();
#else
    const auto sample = static_cast<uint32_t>((static_cast<uint64_t>(retired_at_us) * 0x9e3779b97f4a7c15ULL) >> 32U);
#endif
    const auto offset = static_cast<int64_t>((static_cast<uint64_t>(sample) * (day_seconds + 1U)) >> 32U);
    return retired_at_us + (day_seconds + offset) * 1'000'000LL;
}

// character: Display owner of the single retained, reusable speech bubble.
// speech: Current caption distinct from the last prepared speech.
// accent: Current UI accent in native RGB565.
// footer: Receives the same prepared artwork used by the retirement pass.
// Exception: Returns the original layout or text error.
esp_err_t prepare_mascot_speech(CharacterModel &character, MascotSpeech speech, uint16_t accent,
    CODY::MascotFooter &footer)
{
    auto &bubble = character.mascot_page.speech;
    if (character.mascot_cached_speech != speech || bubble.accent != accent) {
        static constexpr const char *connect[]{"Would you like to", "connect to Codex?", "I can help you", "get set up."};
        static constexpr const char *shake_hint[]{"You shook Cody", "to return Home.", "I'll remind you", "every so often."};
        const auto captions = speech == MascotSpeech::ShakeHint ? std::span{shake_hint} : std::span{connect};
        const auto error = CODY::prepare_speech_bubble(bubble, CODY::kMascotSpeechSlot,
            captions, accent);
        if (error != ESP_OK) return error;
        character.mascot_cached_speech = speech;
    }
    footer = {CODY::MascotFooterKind::Speech, bubble.bounds, bubble.revision};
    return ESP_OK;
}

// strip: Current display tile.
// row: Logical top of the tile.
// column: Logical left of the tile.
// progress: Signed charge.
// accent: Active theme ink.
// bounds: Reserved vector slot.
// Exception: Propagates the native stroke error.
esp_err_t draw_tilt_vector(CODY2D::Surface strip, uint16_t row, uint16_t column, int8_t progress, uint16_t accent,
                           CODY::DamageRect bounds)
{
    if (progress == 0 || row >= bounds.bottom || row + strip.height <= bounds.top ||
        column >= bounds.right || column + strip.width <= bounds.left) return ESP_OK;
    constexpr float center_x = 233.f;
    const float center_y = (bounds.top + bounds.bottom) * 0.5f;
    constexpr float max_length = 45.f;
    const float direction = progress < 0 ? -1.f : 1.f;
    const auto charge = std::abs(progress);
    const float fraction = charge / 16.f;
    const float length = 9.f + (max_length - 9.f) * fraction;
    const float head = 4.f + 5.f * fraction;
    const float tip = center_x + direction * length;
    const CODY2D::Vec2 start{center_x, center_y}, end{tip, center_y};
    const CODY2D::Vec2 upper{tip - direction * head, center_y - head};
    const CODY2D::Vec2 lower{tip - direction * head, center_y + head};
    const auto ink = CODY2D::blend_rgb565(CODY::UI::ElectricBlue::ink, accent,
        static_cast<uint8_t>(45 + charge * 9));
    const CODY2D::Vec2 limit{center_x + direction * max_length, center_y};
    const auto track = CODY2D::blend_rgb565(accent, 0, 54);
    const float width = 2.4f + 1.5f * fraction;
    auto error = CODY2D::stroke_rows(strip, row, start, limit, 2.f, track, column);
    if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, start, end, width + 2.f, track, column);
    if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, start, end, width, ink, column);
    if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, upper, end, width, ink, column);
    if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, end, lower, width, ink, column);
    return error;
}
constexpr auto kRecordVoiceBounds = CODY::DamageRect{65, 54, 401, 422};

// phase: Current recorded-voice phase. Both Live phases expose the same End target.
bool recorded_voice_live(RecordedPhase phase)
{
    return phase == RecordedPhase::LiveConnecting || phase == RecordedPhase::Live;
}

// action: Already admitted stop action whose bounds persist through a content update.
// phase: Current phase of that same voice operation.
// Exception: None.
bool recorded_stop_persists(RecordedAction action, RecordedPhase phase)
{
    if (action == RecordedAction::EndLive) return recorded_voice_live(phase);
    return action == RecordedAction::CancelReply &&
        (phase == RecordedPhase::Sending || phase == RecordedPhase::Speaking);
}

bool recorded_voice_text(RecordedPhase phase)
{
    return phase == RecordedPhase::Transcript || phase == RecordedPhase::Answer;
}

bool recorded_editable_text(const char *text)
{
    const size_t size = std::strlen(text);
    if (size > CODY::kTextEntryCapacity) return false;
    for (size_t i = 0; i < size; ++i) {
        const unsigned char byte = text[i];
        if (byte < 32 || byte > 126) return false;
    }
    return true;
}

void recorded_ui_changed(RecordedVoiceUi &ui)
{
    if (++ui.revision == 0) ++ui.revision;
}

// ui: Local transcript editor. Discarding its draft never discards the recorded audio.
// Exception: None.
void close_recorded_editor(RecordedVoiceUi &ui)
{
    ui.editing = false;
    ui.entry_touch = {};
    CODY::clear_text_entry(ui.entry);
    CODY::clear_text_entry_view(ui.entry_view);
}

// ui: Display-owned observation and any contact admitted against its last retired frame.
// Exception: None. A stable stop contact is retained only within the same foreground operation.
void capture_recorded_voice(RecordedVoiceUi &ui)
{
    const auto previous_text_revision = ui.view.text_revision;
    CODY::read_recorded_voice(ui.view);
    const bool text_changed = previous_text_revision != ui.view.text_revision;
    const bool new_generation = ui.observed_generation != ui.view.generation;
    const bool new_view = new_generation || ui.observed_phase != ui.view.phase;
    const bool preview_transition = !new_generation &&
        ((ui.observed_phase == RecordedPhase::Transcript && ui.view.phase == RecordedPhase::Previewing) ||
         (ui.observed_phase == RecordedPhase::Previewing && ui.view.phase == RecordedPhase::Transcript));
    const auto seconds = static_cast<uint16_t>(ui.view.elapsed_ms / 1000U);
    const bool keep_stop = !new_generation && recorded_stop_persists(ui.contact, ui.view.phase);
    if (new_view && !keep_stop) ui.contact = RecordedAction::None;
    if ((new_view && !preview_transition) || text_changed) {
        ui.wrapped_offset = UINT16_MAX;
        ui.page = 0;
        ui.page_offset = 0;
        ui.next_offset = 0;
        ui.page_starts[0] = 0;
    }
    if (new_view && ui.editing) close_recorded_editor(ui);
    if (new_view || ui.observed_error != ui.view.error || text_changed || ui.second != seconds ||
        ui.announcing != ui.view.announcing) recorded_ui_changed(ui);
    ui.announcing = ui.view.announcing;
    ui.observed_generation = ui.view.generation;
    ui.observed_phase = ui.view.phase;
    ui.observed_error = ui.view.error;
    ui.second = seconds;
}

// text: Retained UTF-8 message. Only this local projection falls back for glyphs missing from the screen font.
// offset: Byte boundary of the next displayed glyph, never the editor's or transport's source data.
char recorded_preview_glyph(const char *text, uint16_t &offset)
{
    const auto head = static_cast<unsigned char>(text[offset++]);
    if (head < 128) return head == '\t' || head == '\r' ? ' ' : head < 32 && head != '\n' ? '?' : head;
    unsigned index = head >= 0xf0 ? 3 : head >= 0xe0 ? 2 : head >= 0xc2 ? 1 : 0;
    uint32_t codepoint = head & ((1U << (6 - index)) - 1U);
    while (index-- > 0 && (static_cast<unsigned char>(text[offset]) & 0xc0U) == 0x80U)
        codepoint = (codepoint << 6U) | (static_cast<unsigned char>(text[offset++]) & 0x3fU);
    if (codepoint >= 0x00c0 && codepoint <= 0x00ff) {
        constexpr char latin[] = "AAAAAA?CEEEEIIIIDNOOOOO?OUUUUYTsaaaaaa?ceeeeiiiidnooooo?ouuuuyty";
        return latin[codepoint - 0x00c0];
    }
    if (codepoint == 0x00a0) return ' ';
    if (codepoint >= 0x2010 && codepoint <= 0x2015) return '-';
    if (codepoint == 0x2018 || codepoint == 0x2019) return '\'';
    if (codepoint == 0x201c || codepoint == 0x201d) return '"';
    return '?';
}

// ui: Display-owned current text and the previous wrapping result.
// Exception: None.
void wrap_recorded_preview(RecordedVoiceUi &ui)
{
    if (ui.wrapped_text_revision == ui.view.text_revision && ui.wrapped_offset == ui.page_offset) return;
    ui.wrapped_text_revision = ui.view.text_revision;
    ui.wrapped_offset = ui.page_offset;
    const char *text = ui.view.text;
    uint16_t offset = ui.page_offset;
    const auto &font = CODY::Typography::secondary();
    for (auto &row : ui.text_rows) {
        size_t count = 0;
        size_t soft_break = 0;
        uint16_t soft_offset = 0;
        while (text[offset] == ' ') ++offset;
        while (text[offset] != '\0' && count + 1 < sizeof(row)) {
            const auto before = offset;
            const char glyph = recorded_preview_glyph(text, offset);
            if (glyph == '\n') break;
            row[count] = glyph;
            row[count + 1] = '\0';
            CODY2D::TextLine scratch{};
            if (CODY::UI::prepare_text(font, row, {77, 0, 312, 24},
                CODY::Theme::text_bright, scratch, sizeof(row) - 1, CODY::UI::TextAlignment::Left) != ESP_OK) {
                offset = before;
                break;
            }
            ++count;
            if (glyph == ' ') {
                soft_break = count;
                soft_offset = offset;
            }
        }
        if (soft_break > 10 && text[offset] != '\0' && text[offset - 1] != '\n' && text[offset] != ' ') {
            count = soft_break;
            offset = soft_offset;
        }
        while (count > 0 && row[count - 1] == ' ') --count;
        row[count] = '\0';
    }
    ui.next_offset = text[offset] != '\0' ? offset : 0;
}

using RecordedButtons = std::array<RecordedVoiceButton, 6>;

// ui: Current phase and page state for visible voice actions.
// Exception: None. End keeps the same bounds while Live connects or resumes.
RecordedButtons recorded_voice_buttons(const RecordedVoiceUi &ui)
{
    constexpr CODY2D::Rect left{101, 369, 129, 50};
    constexpr CODY2D::Rect right{236, 369, 129, 50};
    constexpr CODY2D::Rect center{133, 369, 200, 50};
    constexpr CODY2D::Rect review_left{101, 319, 129, 46};
    constexpr CODY2D::Rect review_right{236, 319, 129, 46};
    constexpr CODY2D::Rect edit{82, 92, 110, 44};
    constexpr CODY2D::Rect listen{274, 92, 110, 44};
    constexpr CODY2D::Rect previous{76, 323, 92, 42};
    constexpr CODY2D::Rect next{298, 323, 92, 42};
    const RecordedVoiceButton discard{RecordedAction::Back, "Discard", left};
    const RecordedVoiceButton send{RecordedAction::Send, "Send", right};
    const RecordedVoiceButton prev = ui.page == 0 ? RecordedVoiceButton{} :
        RecordedVoiceButton{RecordedAction::Previous, "Prev", previous};
    const RecordedVoiceButton more = ui.next_offset == 0 ? RecordedVoiceButton{} :
        RecordedVoiceButton{RecordedAction::Next, "Next", next};
    switch (ui.view.phase) {
    case RecordedPhase::Recording:
        return {{discard, {RecordedAction::Stop, "Stop", right}}};
    case RecordedPhase::Draft:
        return {{discard, send, {RecordedAction::Listen, "Listen", review_left},
            {RecordedAction::Transcribe, "Transcribe", review_right}}};
    case RecordedPhase::Transcript: {
        const bool short_text = recorded_editable_text(ui.view.text);
        const bool can_edit = short_text || std::strlen(ui.view.text) + 2U < sizeof(ui.view.text);
        return {{discard, send, can_edit ? RecordedVoiceButton{RecordedAction::Edit,
            short_text ? "Edit" : "Add note", edit} : RecordedVoiceButton{}, prev, more,
            {RecordedAction::Listen, "Listen", listen}}};
    }
    case RecordedPhase::LiveConnecting:
    case RecordedPhase::Live:
        return {{{RecordedAction::EndLive, "End", left},
            ui.view.phase == RecordedPhase::Live && ui.view.announcing ?
                RecordedVoiceButton{RecordedAction::Interrupt, "Interrupt", right} : RecordedVoiceButton{}}};
    case RecordedPhase::Introducing:
    case RecordedPhase::Transcribing:
        return {{{RecordedAction::Back, "Cancel", center}}};
    case RecordedPhase::Sending:
    case RecordedPhase::Speaking:
        return {{{RecordedAction::CancelReply, ui.view.phase == RecordedPhase::Sending ? "Cancel" : "Stop", center}}};
    case RecordedPhase::Previewing:
        return {{{RecordedAction::Stop, "Stop", center}}};
    case RecordedPhase::Answer:
        return {{{RecordedAction::Back, "Done", center}, prev, more}};
    default:
        return {{{RecordedAction::Back, "Back", center}}};
    }
}

const char *recorded_voice_error(esp_err_t error)
{
    switch (error) {
    case ESP_ERR_NOT_FOUND: return "Add an OpenAI key in Web setup";
    case ESP_ERR_INVALID_STATE: return "Check Wi-Fi and try again";
    case ESP_ERR_TIMEOUT: return "Connection timed out";
    case ESP_ERR_INVALID_SIZE: return "Recording or reply is too long";
    case ESP_ERR_NO_MEM: return "Not enough memory for recording";
    case ESP_ERR_NOT_SUPPORTED: return "Voice unavailable here";
    case CODY::kRecordedVoicePlaybackMuted: return "Playback blocked by audio settings";
    case ESP_ERR_NOT_ALLOWED: return "Check the OpenAI key in Web setup";
    case ESP_ERR_NOT_FINISHED: return "Speak before sending";
    default: return "Could not complete the request";
    }
}

esp_err_t add_recorded_line(RecordedVoiceUi &view, const char *text, CODY2D::Rect bounds,
    uint16_t color = CODY::Theme::text_bright,
    CODY::UI::TextAlignment alignment = CODY::UI::TextAlignment::Center)
{
    if (text[0] == 0) return ESP_OK;
    if (view.line_count >= view.lines.size()) return ESP_ERR_INVALID_SIZE;
    auto error = CODY::UI::prepare_text(CODY::Typography::secondary(), text, bounds, color,
        view.lines[view.line_count], 37, alignment);
    if (error == ESP_OK) ++view.line_count;
    return error;
}

// owner: Voice captions and choices prepared by the display owner.
// strip: Borrowed native tile.
// top: Logical row of the tile.
// left: Logical column of the tile.
// Exception: Propagates the first native text or key face drawing error.
esp_err_t draw_recorded_voice(const void *owner, CODY2D::Surface strip, uint16_t top, uint16_t left)
{
    const auto &view = *static_cast<const RecordedVoiceUi *>(owner);
    const auto error = CODY::ScreenContent::draw_lines({view.lines.data(), view.line_count}, strip, top, left);
    return error == ESP_OK ? view.buttons.draw(strip, top, left) : error;
}

// ui: Display-owned recorded voice view and mascot.
// frame: Receives the content and the disjoint portrait viewport.
// now_us: Monotonic display time.
// motion_error: Result of the current device audio and motion snapshot read.
// Exception: Returns the original text, control or portrait preparation error.
esp_err_t prepare_recorded_voice(DeviceRuntime &ui, FrameView &frame, int64_t now_us, esp_err_t motion_error)
{
    auto &record = ui.character.recorded_voice;
    frame.layer = Layer::RecordedVoice;
    frame.recorded_generation = record.view.generation;
    if (record.editing) {
        frame.navigation_opacity = 0;
        auto &content = frame.presentation.content;
        const char *title = record.entry_problem ? "Type a note first" : record.append_note ? "Add a note" : "Edit transcript";
        const auto error = CODY::prepare_text_entry_view(record.entry, title, record.append_note ? "Add" : "Save",
            record.entry_view, content, CODY::standalone_ui_accent());
        content.revision = record.revision;
        return error;
    }

    record.line_count = 0;
    record.buttons.clear();
    const auto phase = record.view.phase;
    const auto visible_error = record.local_error != ESP_OK ? record.local_error : record.view.error;
    const bool text_mode = recorded_voice_text(phase);
    const bool draft = phase == RecordedPhase::Draft;
    const auto detail_top = static_cast<uint16_t>(draft ? 292 : 329);
    const char *heading = "Voice";
    const char *detail = "";
    auto pose = CODY::PixelAvatarPose::Idle;
    auto symbol = CODY::MuseSymbol::None;
    using Pose = CODY::PixelAvatarPose;
    using Symbol = CODY::MuseSymbol;

    switch (phase) {
    case RecordedPhase::LiveConnecting:
        heading = "Live";
        detail = record.view.resuming_live ? "Keep speaking" : "Connecting";
        pose = record.view.resuming_live ? Pose::Listening : Pose::Thinking;
        symbol = record.view.resuming_live ? Symbol::None : Symbol::Thinking;
        break;
    case RecordedPhase::Live:
        heading = "Live";
        detail = record.view.announcing ? "Speaking" : "Listening";
        pose = record.view.announcing ? Pose::Reply : Pose::Listening;
        break;
    case RecordedPhase::Introducing:
        heading = "Cody";
        detail = record.view.announcing ? "Listen, then speak" : "Get ready";
        pose = record.view.announcing ? Pose::Reply : Pose::Idle;
        break;
    case RecordedPhase::Previewing:
        heading = "Playing recording";
        pose = record.view.announcing ? Pose::Reply : Pose::Idle;
        break;
    case RecordedPhase::Recording:
        heading = "Listening";
        pose = Pose::Listening;
        std::snprintf(record.status, sizeof(record.status), "Recording locally  %u:%02u",
            static_cast<unsigned>(record.second / 60), static_cast<unsigned>(record.second % 60));
        detail = record.status;
        break;
    case RecordedPhase::Draft:
        heading = "Recording ready";
        detail = "Send audio or transcribe first";
        symbol = Symbol::Question;
        break;
    case RecordedPhase::Transcript: heading = "Review transcript"; break;
    case RecordedPhase::Transcribing:
        heading = "Transcribing";
        detail = "Preparing text for review";
        pose = Pose::Thinking;
        symbol = Symbol::Thinking;
        break;
    case RecordedPhase::Sending:
        heading = "Thinking";
        detail = "Waiting for a reply";
        pose = Pose::Thinking;
        symbol = Symbol::Thinking;
        break;
    case RecordedPhase::Speaking: heading = "Speaking"; pose = Pose::Reply; break;
    case RecordedPhase::Answer: heading = "Cody's reply"; break;
    default: heading = "Voice unavailable"; pose = Pose::Error; symbol = Symbol::Sweat; break;
    }

    auto error = add_recorded_line(record, heading, {78, 54, 310, 29}, CODY::Theme::accent_cyan);
    if (text_mode) {
        wrap_recorded_preview(record);
        if (visible_error == ESP_OK && (record.page != 0 || record.next_offset != 0)) {
            std::snprintf(record.page_caption, sizeof(record.page_caption), "Page %u",
                static_cast<unsigned>(record.page) + 1U);
            if (error == ESP_OK) error = add_recorded_line(record, record.page_caption,
                {110, 296, 246, 23}, CODY::Theme::primary_muted);
        }
        for (size_t i = 0; i < std::size(record.text_rows) && error == ESP_OK; ++i)
            error = add_recorded_line(record, record.text_rows[i], {77, static_cast<uint16_t>(152 + i * 24), 312, 24},
                CODY::Theme::text_bright, CODY::UI::TextAlignment::Left);
    } else if (error == ESP_OK && visible_error == ESP_OK) {
        error = add_recorded_line(record, detail, {70, detail_top, 326, 22}, CODY::Theme::primary_muted);
    }
    if (visible_error != ESP_OK && error == ESP_OK)
        error = add_recorded_line(record, recorded_voice_error(visible_error),
            {69, static_cast<uint16_t>(text_mode ? 296 : detail_top), 328, 24}, CODY::Theme::chrome_status_warning);
    const auto accent = CODY::standalone_ui_accent();
    for (auto button : recorded_voice_buttons(record)) {
        if (error != ESP_OK || !button.label) continue;
        const bool primary = button.action == RecordedAction::Send || button.action == RecordedAction::Stop ||
            button.action == RecordedAction::Interrupt || button.action == RecordedAction::CancelReply ||
            (button.action == RecordedAction::Back && phase == RecordedPhase::Answer);
        if (primary) button.tone = CODY::UI::ButtonTone::Primary;
        error = record.buttons.add(button, CODY::Typography::system(), accent);
    }
    if (error != ESP_OK) return error;

    auto &content = frame.presentation.content;
    CODY::ScreenContent::bind(content, kRecordVoiceBounds, &record, record.revision, draw_recorded_voice);

    if (phase == RecordedPhase::Recording && visible_error == ESP_OK) {
        const int64_t capture_start_us = now_us - static_cast<int64_t>(record.view.elapsed_ms) * 1000;
        prepare_device_voice_ribbon(ui, frame, motion_error, true, capture_start_us);
        return ESP_OK;
    }

    auto &muse = ui.character.pixel_demo;
    const bool work = phase == RecordedPhase::Transcribing || phase == RecordedPhase::Sending;
    if (!muse.manual || muse.manual_pose != pose || muse.manual_symbol != symbol ||
        muse.manual_working != work) {
        muse.manual = true;
        muse.manual_playing = true;
        muse.manual_pose = pose;
        muse.manual_symbol = symbol;
        muse.manual_working = work;
        muse.manual_elapsed_us = 0;
        muse.manual_needs_compose = true;
    }
    muse.override_background = true;
    muse.background_color = CODY::Theme::surface_pairing;
    muse.suppress_particles = text_mode;
    // Reserve a separate caption row even when the pose or manga effects change.
    const CODY::LogicalRect portrait = text_mode ? CODY::LogicalRect{197, 80, 72, 72} :
        draft ? CODY::LogicalRect{133, 88, 200, 200} : CODY::LogicalRect{115, 88, 236, 236};
    const bool audio_driven = pose == Pose::Reply && visible_error == ESP_OK;
    const auto &audio = ui.model.motion.audio;
    const auto &playback = audio.playback;
    const int64_t playback_now_us = esp_timer_get_time();
    const bool playback_current = audio_driven && motion_error == ESP_OK &&
        playback.health == LUNASHELL::DeviceHealth::Ready && playback.data_valid && !playback.data_stale &&
        playback.last_error == ESP_OK && playback.state == LUNASHELL::PlaybackState::Playing &&
        playback.level_valid && playback.mean_level <= 32768U && playback.last_success_at_us > 0 &&
        playback.last_success_at_us <= playback_now_us && playback_now_us - playback.last_success_at_us <= 250000;
    uint32_t mean_level = playback_current ? playback.mean_level : 0;
    const auto &microphone = audio.microphone;
    const bool microphone_current = pose == Pose::Listening && phase == RecordedPhase::Live &&
        visible_error == ESP_OK && motion_error == ESP_OK &&
        microphone.health == LUNASHELL::DeviceHealth::Ready && microphone.data_valid && !microphone.data_stale &&
        microphone.last_error == ESP_OK && microphone.last_success_at_us > 0 &&
        microphone.last_success_at_us <= playback_now_us && playback_now_us - microphone.last_success_at_us <= 250000 &&
        audio.channel_count > 0 && audio.channel_count <= 2;
    if (microphone_current) {
        for (uint8_t channel = 0; channel < audio.channel_count; ++channel) {
            mean_level = std::max(mean_level, audio.channel_mean_level[channel]);
        }
    }
    const float audio_level = static_cast<float>(mean_level) / (static_cast<float>(mean_level) + 800.0f);
    error = CODY::set_pixel_demo_viewport(muse, portrait);
    if (error == ESP_OK) {
        error = CODY::prepare_pixel_demo(muse, ui.state.awake_us, frame.message_mascot_content,
            CODY::PixelDemoActivity::Showcase, nullptr, audio_level, audio_driven);
    }
    if (error == ESP_OK) {
        frame.message_mascot = true;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
    }
    return error;
}
#endif

// ui: Owner of message glyph buffers and the shared animated Cody.
// frame: Receives a factual failure without inventing recovery actions.
// now_us: Monotonic animation timestamp.
// title: Bounded heading identifying the failed operation.
// status: Factual outcome from the operation owner.
// detail: Optional instruction or original error detail.
// Exception: Preserves text layout and character preparation errors.
esp_err_t prepare_failure_message(DeviceRuntime &ui, FrameView &frame, int64_t now_us,
    const char *title, const char *status, const char *detail = "")
{
    const auto error = CODY::prepare_device_message(ui.state.view, frame.presentation,
        title, status, detail, nullptr, nullptr, "", CODY::DeviceMessageLayout::VoiceFailure);
    return error == ESP_OK ? prepare_message_mascot(ui, frame, now_us) : error;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// ui: Owns the current display route and its touch generation.
// origin: Determines whether a completed login should continue to Meter.
// Exception: None. Meter requires confirmation before opening a pending login.
void open_codex_pairing(DeviceRuntime &ui, PairingOrigin origin)
{
    ui.state.boot_menu_open = false;
    ui.state.home_mode_open = false;
    ui.state.codex_pairing_open = true;
    ui.state.pairing_origin = origin;
    ui.state.replace_approved = false;
    const auto pairing = CODY::read_codex_pairing();
    ui.state.codex_pairing_step = origin == PairingOrigin::Meter ? PairingStep::OfferMeter :
        pairing.pairing_pending() ? PairingStep::Code : PairingStep::Intro;
    ui.state.codex_qr_deadline_us = 0;
    ui.state.codex_pairing_begin = true;
    ui.state.codex_pairing_result_pending = false;
    ui.state.codex_pairing_error = ESP_OK;
    ui.state.codex_pairing_contact = CodexPairingTap::None;
}

// ui: Display owner. Keep the previous home mode until preference storage accepts the change.
// mode: Requested Standalone home.
// Exception: Meter requires a verified connection. A failed write leaves the former mode selected.
void select_home_mode(DeviceRuntime &ui, CODY::HomeMode mode)
{
    if (mode == CODY::HomeMode::Meter && !standalone_codex_available_now()) {
        if (ui.state.home_mode_open) ui.state.home_meter_notice = true;
        else open_codex_pairing(ui, PairingOrigin::Meter);
        invalidate();
        return;
    }
    ui.state.home_meter_notice = false;
    ui.state.codex_pairing_open = false;
    const auto error = CODY::persist_companion_preference(CODY::PreferenceId::CounterMode, static_cast<uint32_t>(mode));
    ui.state.home_mode_failed = error != ESP_OK;
    ui.state.home_mode_open = ui.state.home_mode_failed;
    if (error != ESP_OK) {
        ESP_LOGW(kTag, "Home mode save failed (%s)", esp_err_to_name(error));
        return;
    }
    ui.settings.counter_mode_enabled = mode == CODY::HomeMode::Meter;
    ui.settings.clock_mode_enabled = mode == CODY::HomeMode::Clock;
    ui.state.counter_page = 0;
    ui.state.view.countdown.reset_animation();
    s_home_requested.store(true, std::memory_order_release);
}

// ui: Reuses the display-owned Muse frames.
// frame: Receives the native mascot layer below the title.
// phase: Verified connection state from the pairing worker.
// now_us: Monotonic renderer clock for the dance.
// Exception: Returns the original viewport or composition failure.
esp_err_t prepare_pairing_muse(DeviceRuntime &ui, FrameView &frame, CODY::CodexPairingPhase phase, int64_t now_us)
{
    using CODY::CodexPairingPhase;
    using CODY::MuseEmotion;
    using CODY::MuseSymbol;
    using Pose = CODY::PixelAvatarPose;
    CODY::PixelDemoActing acting{};
    const auto animation_ms = static_cast<uint32_t>((now_us / 1000) % 2400);
    if (phase == CodexPairingPhase::Linked) {
        const float beat = static_cast<float>(animation_ms) * 0.010471976f;
        const auto sway = std::sin(beat);
        acting.pose = {Pose::Reply, animation_ms, false, MuseSymbol::Heart, MuseEmotion::Joy};
        acting.body.body_x = 5.f * sway;
        acting.body.body_y = -4.f * std::abs(sway);
        acting.body.left_hand_y = -2.f - 4.f * sway;
        acting.body.right_hand_y = -2.f + 4.f * sway;
    } else if (phase == CodexPairingPhase::Error) {
        acting.pose = {Pose::Error, animation_ms, false, MuseSymbol::Tension, MuseEmotion::Sadness};
        acting.face.mouth = CODY::MuseMouthStyle::Frown;
    } else {
        acting.pose = {Pose::Thinking, animation_ms, false, MuseSymbol::Thinking};
    }
    auto &muse = ui.character.pixel_demo;
    muse.manual = false;
    muse.manual_symbol = acting.pose.symbol;
    muse.override_background = true;
    muse.background_color = CODY::Theme::surface_pairing;
    muse.suppress_particles = true;
    auto error = CODY::set_pixel_demo_viewport(muse, {137, 130, 192, 192});
    if (error == ESP_OK) error = CODY::prepare_pixel_demo(muse, ui.state.awake_us, frame.message_mascot_content,
        CODY::PixelDemoActivity::Showcase, &acting);
    if (error == ESP_OK) {
        frame.message_mascot = true;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
    }
    return error;
}

// ui: Display owner of the pairing screen and connection status.
// frame: Receives the current content, including the QR only for a real pending code.
// now_us: Monotonic display clock for the pairing reactions.
// Exception: Returns the original layout error.
esp_err_t prepare_codex_pairing(DeviceRuntime &ui, FrameView &frame, int64_t now_us)
{
    using CODY::CodexPairingPhase;
    using CODY::DeviceMessageLayout;
    auto pairing = CODY::read_codex_pairing();
    const bool online = standalone_wifi_ready(ui);
    auto &step = ui.state.codex_pairing_step;
    const bool meter = ui.state.pairing_origin == PairingOrigin::Meter;
    frame.layer = Layer::CodexPairing;
    if (step == PairingStep::OfferMeter) {
        const bool entering = ui.state.codex_pairing_begin;
        ui.state.codex_pairing_begin = false;
        const char *leave = ui.settings.counter_mode_enabled ? "Change mode" : "Later";
        using Phase = CODY::CodexMeterPhase;
        const char *action = nullptr;
        const char *status = "Meter unavailable";
        const char *message = "Pair Codex to use Meter.";
        const char *detail = "Approve on your phone.";
        if (pairing.meter == Phase::Restoring) {
            status = "Checking account";
            message = "Restoring your login.";
            detail = nullptr;
        } else if (!pairing.has_login() || pairing.pairing_pending()) {
            action = pairing.pairing_pending() ? "Resume pairing" : "Pair now";
            frame.meter_entry_action = CodexPairingTap::Start;
        } else if (!online) {
            message = "Codex is linked.";
            detail = "Connect Cody to Wi-Fi.";
            action = "Set up Wi-Fi";
            frame.meter_entry_action = CodexPairingTap::MeterWifi;
        } else {
            if (entering && CODY::refresh_codex_meter() == ESP_OK) pairing = CODY::read_codex_pairing();
            const bool reading = pairing.meter == Phase::Loading || pairing.meter == Phase::Refreshing;
            status = reading ? "Checking Meter" : "Meter unavailable";
            message = "Codex is linked.";
            detail = reading ? "Reading usage from Codex." : "Could not read usage.";
            action = "Check again";
            frame.meter_entry_action = CodexPairingTap::CheckMeter;
        }
        return CODY::prepare_device_message(ui.state.view, frame.presentation, "Meter", status,
            message, action, leave, detail, DeviceMessageLayout::CodexChoice);
    }
    if (pairing.meter == CODY::CodexMeterPhase::Restoring && ui.state.codex_pairing_begin)
        return CODY::prepare_device_message(ui.state.view, frame.presentation, "Codex", "Checking account",
            nullptr, nullptr, nullptr, nullptr, DeviceMessageLayout::CodexChoice);
    if (ui.state.codex_pairing_begin) {
        ui.state.codex_pairing_begin = false;
        if (pairing.pairing_pending()) {
            step = PairingStep::Code;
        } else if (pairing.has_login() && !ui.state.replace_approved) {
            step = PairingStep::ConfirmReplace;
        } else {
            step = online ? PairingStep::Intro : PairingStep::NeedWifi;
            if (online) {
                ui.state.codex_pairing_error = CODY::codex_pairing_qr_status();
                if (ui.state.codex_pairing_error == ESP_OK)
                    ui.state.codex_pairing_error = CODY::start_codex_pairing(ui.state.replace_approved);
                ui.state.replace_approved = false;
                pairing = CODY::read_codex_pairing();
            }
        }
    }
    if (step == PairingStep::ConfirmReplace)
        return CODY::prepare_device_message(ui.state.view, frame.presentation, "Pair Codex", "Already linked",
            "A new login will replace", "Keep current", "Pair again",
            "the current one on Cody.", DeviceMessageLayout::CodexChoice);
    if (step == PairingStep::NeedWifi)
        return CODY::prepare_device_message(ui.state.view, frame.presentation, "Pair Codex",
            online ? "Wi-Fi connected" : "Wi-Fi required", online ? "Ready to pair." : "Connect Cody to Wi-Fi first.",
            online ? "Continue" : "Set up Wi-Fi", "Later", nullptr, DeviceMessageLayout::CodexChoice);
    if (pairing.phase == CodexPairingPhase::AwaitingPhone && !pairing.code[0])
        ui.state.codex_pairing_error = ESP_ERR_INVALID_RESPONSE;
    if (pairing.phase == CodexPairingPhase::AwaitingPhone && ui.state.codex_pairing_error == ESP_OK) {
        const auto deadline = ui.state.codex_qr_deadline_us;
        if (step == PairingStep::Qr && deadline && now_us >= deadline) step = PairingStep::Code;
        if (step == PairingStep::Qr) {
            // Count actual display time. The first successful panel transfer arms the deadline.
            const auto remaining = deadline ? deadline - now_us : kPairingQrUs;
            const auto seconds = static_cast<unsigned>((remaining + 999999) / 1000000);
            char timer[20]{};
            std::snprintf(timer, sizeof(timer), "Code in %us", seconds);
            frame.layer = Layer::CodexPairingQr;
            return CODY::prepare_device_message(ui.state.view, frame.presentation, nullptr, timer,
                nullptr, nullptr, nullptr, nullptr, DeviceMessageLayout::CodexPairingQr);
        }
        if (step == PairingStep::Code)
            return CODY::prepare_device_message(ui.state.view, frame.presentation, "2. Device code",
                pairing.code, "Enter this code on your phone.", "Done", "Show QR again",
                "Then approve access for Cody.", DeviceMessageLayout::CodexPairingCode);
        if (step == PairingStep::Waiting) {
            const auto error = CODY::prepare_device_message(ui.state.view, frame.presentation, "Pair Codex",
                "Waiting for Codex", "Tap to see code", nullptr, nullptr, nullptr,
                DeviceMessageLayout::CodexPairingStatus);
            return error == ESP_OK ? prepare_pairing_muse(ui, frame, pairing.phase, now_us) : error;
        }
        return CODY::prepare_device_message(ui.state.view, frame.presentation, "1. Link Codex",
            "Open your phone camera", "Scan the QR, then tap Cody",
            "Show QR", ui.state.pairing_origin == PairingOrigin::Setup ? "Later" : nullptr,
            "or wait 30s for your code.", DeviceMessageLayout::CodexPairingIntro);
    }
    const auto phase = ui.state.codex_pairing_error != ESP_OK ? CodexPairingPhase::Error : pairing.phase;
    const bool pending = phase == CodexPairingPhase::Requesting;
    const auto cause = ui.state.codex_pairing_error == ESP_OK ? pairing.error : ui.state.codex_pairing_error;
    const char *status = CODY::codex_pairing_qr_status() != ESP_OK ? "QR unavailable" :
        pending ? "Requesting code" : phase == CodexPairingPhase::Linked ? "Codex linked" :
        !online ? "Connect to Wi-Fi first" :
        cause == ESP_ERR_TIMEOUT ? "Login timed out" : cause == ESP_ERR_NO_MEM ? "Low memory" :
        cause == ESP_ERR_NOT_ALLOWED ? "Login declined" : cause == ESP_ERR_INVALID_RESPONSE ? "Invalid login reply" :
        "Could not link Codex";
    const auto *hint = pending ? nullptr : meter && phase == CodexPairingPhase::Linked ?
        (frame.codex_connected ? "Tap for Meter" : "Tap to check Meter") : "Tap for menu";
    const auto error = CODY::prepare_device_message(ui.state.view, frame.presentation, "Pair Codex", status,
        hint, nullptr, nullptr, nullptr, DeviceMessageLayout::CodexPairingStatus);
    return error == ESP_OK ? prepare_pairing_muse(ui, frame,
        pending || phase == CodexPairingPhase::Linked ? phase : CodexPairingPhase::Error, now_us) : error;
}

// pet: Single local expression and measured energy selected for the visible Home.
// now_us: Monotonic frame time after acquisition.
// Exception: None. All offsets stay within the existing Muse art controls.
CODY::PixelDemoActing standalone_muse_acting(const CODY::StandalonePetView &pet, int64_t now_us)
{
    using Expression = CODY::StandalonePetExpression;
    using Energy = CODY::StandalonePetEnergy;
    CODY::PixelDemoActing art{};
    const int64_t age = std::max<int64_t>(0, now_us - pet.expression_started_at_us) / 1000;
    art.pose.pose_ms = static_cast<uint32_t>(std::min<int64_t>(age, UINT32_MAX));
    switch (pet.expression) {
    case Expression::Calm:
    case Expression::WantsAffection:
        if (pet.energy == Energy::Hungry) {
            art.pose.symbol = CODY::MuseSymbol::Tension;
            art.face.mouth = CODY::MuseMouthStyle::Thoughtful;
            art.body.eye_openness = 0.72f;
        } else if (pet.energy == Energy::Feeding) {
            art.face.mouth = CODY::MuseMouthStyle::Grin;
            art.body.right_hand_y = -2.0f;
        } else if (pet.expression == Expression::WantsAffection) {
            art.pose.symbol = CODY::MuseSymbol::Question;
            art.body.gaze_y = -0.4f;
        }
        break;
    case Expression::Content:
        art.pose.symbol = CODY::MuseSymbol::Heart;
        art.pose.emotion = CODY::MuseEmotion::Joy;
        art.face.left_eye = art.face.right_eye = CODY::MuseEyeStyle::Happy;
        art.body.body_x = 1.2f;
        break;
    case Expression::Startled:
        art.pose.pose = CODY::PixelAvatarPose::Error;
        art.pose.symbol = CODY::MuseSymbol::Sweat;
        art.pose.emotion = CODY::MuseEmotion::Fear;
        art.body.left_hand_y = art.body.right_hand_y = -4.0f;
        break;
    case Expression::Playful: {
        const float t = std::min(1.0f, art.pose.pose_ms / 560.0f);
        art.body.body_y = -24.0f * t * (1.0f - t);
        art.body.left_hand_y = art.body.right_hand_y = art.body.body_y * 0.6f;
        art.face.mouth = CODY::MuseMouthStyle::Grin;
        art.pose.symbol = CODY::MuseSymbol::Exclamation;
        break;
    }
    case Expression::Dozing:
    case Expression::Sleeping:
        art.resting = true;
        art.dim = pet.night && pet.expression == Expression::Sleeping;
        art.body.motion = 0.35f;
        art.body.breathing_speed = 0.8f;
        art.body.eye_openness = 0.35f;
        art.pose.symbol = CODY::MuseSymbol::Sleep;
        if (pet.expression == Expression::Sleeping) {
            art.pose.pose = CODY::PixelAvatarPose::Sleep;
            art.pose.pose_ms = 1020; // Hold the eyes-closed frame before the power-off fade.
            art.face.left_eye = art.face.right_eye = CODY::MuseEyeStyle::Closed;
        }
        break;
    case Expression::Waking:
        art.pose.pose = CODY::PixelAvatarPose::Waking;
        break;
    }
    return art;
}
#endif

// frame: Receives one visible surface and its native content.
// now_us: Monotonic time for the reset and recording views.
// motion_error: Result of the canonical motion/audio read in this update, if any.
// shaken: True only for the newly admitted shake on this tick.
// Exception: Returns original native preparation failures.
esp_err_t prepare_current_view(FrameView &frame, int64_t now_us, esp_err_t motion_error = ESP_ERR_NOT_FINISHED,
    [[maybe_unused]] bool shaken = false)
{
    auto &ui = *s_ui;
    // Navigation may have entered or left the editor during this tick.
    if constexpr (kStandalonePet) synchronize_character_theme(ui);
    if (ui.state.surprise_page != 0) {
        frame.layer = Layer::Surprise;
        return ESP_OK;
    }
    CODY::update_device_observations(ui.model.dashboard);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto login = CODY::read_codex_pairing();
    frame.codex_connected = standalone_codex_available(ui, login, esp_timer_get_time());
    if (ui.state.codex_pairing_offer && login.meter != CODY::CodexMeterPhase::Restoring &&
        CODY::onboarding_dashboard_active() && !CODY::onboarding_startup_active()) {
        ui.state.codex_pairing_offer = false;
        if (standalone_wifi_ready(ui) && !login.has_login() && ui.state.wifi_return == WifiReturn::None)
            open_codex_pairing(ui, PairingOrigin::Setup);
    }
    if (ui.state.wifi_return != WifiReturn::None && CODY::onboarding_dashboard_active() &&
        !CODY::onboarding_startup_active()) {
        const auto destination = ui.state.wifi_return;
        ui.state.wifi_return = WifiReturn::None;
        const bool connected = standalone_wifi_ready(ui);
        if (destination == WifiReturn::Pairing && connected) {
            ui.state.codex_pairing_open = true;
            ui.state.codex_pairing_step = PairingStep::Intro;
            ui.state.codex_pairing_begin = true;
        } else if (destination == WifiReturn::Meter) {
            open_codex_pairing(ui, PairingOrigin::Meter);
            if (connected && login.has_login()) {
                const auto refresh = CODY::refresh_codex_meter();
                if (refresh != ESP_OK) ESP_LOGW(kTag, "Meter after Wi-Fi failed (%s)", esp_err_to_name(refresh));
            }
        } else {
            ui.state.boot_menu_open = true;
        }
    }
    if (ui.state.boot_menu_open && ui.state.codex_pairing_result_pending) {
        if (login.phase == CODY::CodexPairingPhase::Linked || login.phase == CODY::CodexPairingPhase::Error) {
            open_codex_pairing(ui, PairingOrigin::Menu);
            ui.state.codex_pairing_begin = false;
        }
    }
    if (ui.state.codex_pairing_open && ui.state.pairing_origin == PairingOrigin::Meter &&
        ui.settings.counter_mode_enabled && frame.codex_connected) {
        ui.state.codex_pairing_open = false;
        ui.state.codex_pairing_begin = false;
    }
    if (ui.state.codex_pairing_open) return prepare_codex_pairing(ui, frame, now_us);
#else
    CODY::SettingsModel settings{};
    const auto settings_error = CODY::read_settings_model(settings);
    if (settings_error == ESP_OK && settings.onboarding.setup_progress_pending) {
        const auto &data = ui.model.dashboard;
        const auto &wifi = data.hardware.wifi;
        const auto &link = data.codex_presence.codex_link;
        const bool ready = data.hardware_error == ESP_OK && wifi.connection_state_valid && !wifi.data_stale &&
            wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0' &&
            data.codex_presence_error == ESP_OK && link.data_valid && !link.data_stale && link.last_error == ESP_OK &&
            data.codex_presence.codex_link_state == LUNASHELL::CodexLinkState::Connected &&
            data.codex_presence.codex_app_open;
        if (ready) ui.state.setup_request.requested = true;
    }
#endif
    if constexpr (!kStandalonePet) {
        const auto previous_voucher_series = ui.model.vouchers.series;
        CODY::update_device_vouchers(ui.model);
        if (previous_voucher_series != ui.model.vouchers.series) ui.state.voucher_first_row = 0;
    }
    CODY::update_device_battery(ui.model, ui.state, now_us);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    auto &recorded = ui.character.recorded_voice;
    capture_recorded_voice(recorded);
    const bool codex_available = frame.codex_connected;
    if (!codex_available) {
        recorded.home_action_pressed = false;
        recorded.home_live_pressed = false;
    }
    const bool voice_home = ui.state.mascot_home && !ui.state.asleep && !ui.state.boot_menu_open &&
        !ui.state.audio_open && !ui.state.diagnostics &&
        CODY::onboarding_dashboard_active() && !CODY::onboarding_startup_active();
    LUNASHELL::CodyOptionsObservation voice_options{};
    const bool home_visible = ui.state.retired.valid &&
        (ui.state.retired.layer == Layer::Mascot || ui.state.retired.layer == Layer::Screensaver);
    const bool wake_armed = codex_available && voice_home && home_visible && recorded.view.phase == RecordedPhase::Idle &&
        DeviceSnapshotService::instance().readCodyOptionsObservation(voice_options) == ESP_OK &&
        voice_options.preferences.sofia_valid && voice_options.preferences.sofia_enabled;
    CODY::arm_recorded_voice_wake(wake_armed);
    LUNASHELL::VoiceSnapshot wake{};
    if (DeviceSnapshotService::instance().readVoiceObservation(wake) == ESP_OK &&
        wake.detection_sequence > recorded.live_wake_sequence) {
        recorded.live_wake_sequence = wake.detection_sequence;
        const auto age = now_us - wake.detected_at_us;
        if (wake_armed && wake.detected_at_us > 0 && age >= 0 && age <= 650000) {
            recorded.local_error = CODY::begin_recorded_voice(RecordedMode::Live, true);
            capture_recorded_voice(recorded);
        }
    }
    const bool show_recorded_voice = voice_home &&
        (recorded.view.phase != RecordedPhase::Idle || recorded.local_error != ESP_OK);
    if (show_recorded_voice) {
        const auto phase = recorded.view.phase;
        const bool foreground_audio = phase == RecordedPhase::Introducing || phase == RecordedPhase::Recording ||
            phase == RecordedPhase::Previewing || phase == RecordedPhase::Transcribing ||
            phase == RecordedPhase::Sending || phase == RecordedPhase::Speaking ||
            phase == RecordedPhase::LiveConnecting || phase == RecordedPhase::Live;
        if (foreground_audio && now_us >= recorded.keep_awake_us) {
            LUNASHELL_power_manager_note_activity();
            recorded.keep_awake_us = now_us + 1000000;
        }
        CODY::dismiss_screensaver(ui.state.screensaver, now_us);
        return prepare_recorded_voice(ui, frame, now_us, motion_error);
    }
#endif
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
    bool voice_busy = false;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    voice = &ui.model.voice;
    voice_busy = voice_visible(now_us);
#else
    (void)motion_error;
#endif
    if (!ui.state.audio_open || ui.state.diagnostics) {
        set_audio_demand(false);
    }
    // Optional sound failures remain in the effects model; visual controls keep working.
    (void)CODY::update_device_effects(ui.character.effects, ui.model.dashboard.codex_presence,
        ui.model.dashboard.codex_presence_error == ESP_OK, ui.model.dashboard.hardware,
        ui.model.dashboard.hardware_error == ESP_OK, ui.state.battery_banner, voice, now_us,
        CODY::onboarding_saved_wifi_startup_offline(now_us));
    const bool voucher_attention_allowed = !ui.state.mascot_home && CODY::onboarding_dashboard_active() &&
        !ui.state.diagnostics && !ui.state.audio_open && !voice_busy &&
        !CODY::device_effects_require_attention(ui.character.effects) && ui.state.battery_banner.sequence == 0 &&
        !(ui.state.widgets.selected_screen == WidgetScreen::About && ui.state.info_page == CODY::InfoPage::ProjectLink);
    if (voucher_attention_allowed && !ui.state.asleep && !ui.state.pressed &&
        ui.model.vouchers.warning_expiry == 0) {
        const auto expiry = CODY::pending_device_voucher_warning(ui.model);
        if (expiry != 0) {
            // A visible-only notice never wakes the panel, plays audio or changes the retained dashboard route.
            ui.model.vouchers.warning_expiry = expiry;
        }
    }
    const bool connection_lost = ui.state.mascot_home && CODY::onboarding_connection_lost_active();
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool saver_motion = now_us < ui.state.screensaver_motion_until_us;
    if ((shaken || saver_motion) && ui.state.screensaver.phase == CODY::ScreensaverPhase::Visible) {
        CODY::dismiss_screensaver(ui.state.screensaver, now_us);
        ui.state.screensaver_last_touch_us = now_us;
        ui.character.pet.wake(now_us);
    }
#else
    constexpr bool saver_motion = false;
#endif
    const bool saver_eligible = (!kStandalonePet || (ui.state.mascot_home && !ui.state.asleep && !ui.state.pressed)) &&
        !connection_lost && !saver_motion &&
        CODY::onboarding_dashboard_active() && !CODY::onboarding_startup_active() &&
        (ui.settings.counter_mode_enabled
        ? (ui.state.mascot_home || CODY::onboarding_dashboard_active())
        : (ui.state.mascot_home ? ui.character.pixel_demo.elapsed_us >= CODY::kPixelDemoWakingUs :
           CODY::onboarding_dashboard_active())) &&
        !ui.state.diagnostics && !ui.character.animation_active && !ui.character.usage_alarm_active && !ui.character.event_cody_active && !ui.state.boot_menu_open &&
        !ui.state.audio_open && !voice_busy &&
        ui.model.vouchers.warning_expiry == 0 &&
        !CODY::device_effects_require_attention(ui.character.effects) && ui.state.battery_banner.sequence == 0 &&
        !(!ui.state.mascot_home && ui.state.widgets.selected_screen == WidgetScreen::About &&
          ui.state.info_page == CODY::InfoPage::ProjectLink);
    CODY::update_screensaver(ui.state.screensaver, saver_eligible,
        ui.state.screensaver_last_touch_us, now_us);
    frame.navigation_opacity = ui.state.navigation.opacity(now_us);
    if (ui.state.screensaver.phase == CODY::ScreensaverPhase::Visible) {
        frame.layer = Layer::Screensaver;
        return CODY::prepare_screensaver(ui.state.screensaver, ui.model.dashboard.hardware.clock,
            ui.state.view.screensaver, frame.presentation.content);
    }
    if (ui.character.animation_active && (ui.settings.counter_mode_enabled || voice_busy || CODY::device_effects_require_attention(ui.character.effects) ||
        ui.state.battery_banner.sequence != 0 || ui.state.diagnostics)) {
        ui.character.animation_active = false;
        CODY::reset_muse_animation(0);
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (voice_visible(now_us)) return prepare_voice_frame(ui, frame, now_us, motion_error);
    if (now_us < ui.state.voice_boot_error_until_us) {
        frame.layer = Layer::Message;
        const auto error = CODY::prepare_device_message(ui.state.view, frame.presentation,
            "Voice unavailable", "Check settings", "and connection", nullptr, nullptr, "",
            CODY::DeviceMessageLayout::VoiceFailure);
        return error == ESP_OK ? prepare_message_mascot(ui, frame, now_us) : error;
    }
#endif
    const bool critical_event = CODY::device_effects_require_attention(ui.character.effects) &&
        ui.character.effects.event.kind != LUNASHELL::CodexEventKind::ReplyReady;
    const auto battery_kind = ui.state.battery_banner.kind;
    const bool critical_battery = battery_kind == CODY::BatteryAlertKind::Level5 ||
        battery_kind == CODY::BatteryAlertKind::Empty;
    if (ui.character.event_cody_active && (critical_event ||
        critical_battery || ui.state.diagnostics || ui.state.audio_open)) close_event_cody(ui);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (ui.state.home_mode_open) {
        frame.layer = Layer::HomeModePicker;
        const auto mode = ui.settings.clock_mode_enabled ? CODY::HomeMode::Clock :
            ui.settings.counter_mode_enabled ? CODY::HomeMode::Meter : CODY::HomeMode::Mascot;
        return CODY::prepare_home_mode_picker(ui.state.home_modes, mode, ui.state.home_mode_failed,
            ui.state.home_meter_notice, CODY::standalone_ui_accent(), frame.presentation.content);
    }
#endif
    if (ui.state.boot_menu_open) {
        frame.layer = Layer::BootMenu;
        frame.back = kStandalonePet ? Target::None : Target::Previous;
        const bool in_settings = ui.state.scene.valid && ui.state.scene.definition->id == CODY::SceneId::MakeItYours;
        const bool can_change_route = CODY::onboarding_dashboard_active() ||
            (in_settings && CODY::can_open_wifi_setup_from_home());
        const bool can_open_settings = in_settings ? CODY::can_open_wifi_setup_from_home() : CODY::can_open_setup_menu();
        using MeterLabel = CODY::BootMeterLabel;
        const auto meter_label = !kStandalonePet ? MeterLabel::Counters : ui.settings.clock_mode_enabled ? MeterLabel::Clock :
            ui.settings.counter_mode_enabled ? MeterLabel::Meter : MeterLabel::Mascot;
        return CODY::prepare_boot_menu(ui.state.boot_menu, CODY::SceneData::body_font, true,
            can_change_route, can_open_settings, frame.presentation.content, meter_label,
            kStandalonePet && CODY::can_open_wifi_setup_from_home(), CODY::standalone_ui_accent());
    }
    if (ui.character.animation_active) {
        frame.layer = Layer::Animation;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
        return CODY::prepare_pixel_demo(ui.character.animation_preview, ui.state.awake_us, frame.presentation.content);
    }
    if (ui.character.usage_alarm_active) {
        frame.layer = Layer::UsageAlarm;
        const auto elapsed = std::max<int64_t>(0, now_us - ui.character.usage_alarm_started_us);
        const int64_t half_period = 350000 - ui.character.usage_alarm_notice.intensity * 40000;
        const bool raised = (elapsed / half_period) % 2 != 0;
        const auto amplitude = static_cast<uint16_t>(4U + 4U * ui.character.usage_alarm_notice.intensity);
        const CODY::LogicalRect viewport{113, static_cast<uint16_t>(154U - (raised ? amplitude : 0U)), 240, 240};
        auto error = CODY::set_pixel_demo_viewport(ui.character.animation_preview, viewport);
        if (error != ESP_OK) return error;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
        error = CODY::prepare_pixel_demo(ui.character.animation_preview, ui.state.awake_us, frame.presentation.content);
        if (error != ESP_OK) return error;
        return CODY::prepare_styled_title({ui.character.usage_alarm_title,
            static_cast<uint16_t>(std::strlen(ui.character.usage_alarm_title))}, {73, 85, 320, 44},
            frame.presentation.content.heading, 3, true);
    }
    if (ui.character.event_cody_active) {
        frame.layer = Layer::EventCody;
        const auto severity = ui.character.event_cody_severity;
        const int64_t period = severity == LUNASHELL::CodexEventSeverity::Critical ? 120000 :
            severity == LUNASHELL::CodexEventSeverity::Warning ? 240000 : 360000;
        const bool raised = ((now_us - ui.character.event_cody_started_us) / period) % 2 != 0;
        auto error = CODY::set_pixel_demo_viewport(ui.character.animation_preview,
            {137, static_cast<uint16_t>(raised ? 160U : 174U), 192, 192});
        if (error != ESP_OK) return error;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
        error = CODY::prepare_pixel_demo(ui.character.animation_preview, ui.state.awake_us, frame.presentation.content);
        if (error != ESP_OK) return error;
        ui.character.event_cody_avatar = frame.presentation.content;
        frame.presentation.content.state = &ui.character;
        frame.presentation.content.draw_rows = draw_event_cue_rows;
        frame.presentation.content.bounds = {73, 132, 393, 397};
        const char *title = ui.character.event_cody_title[0] != '\0' ? ui.character.event_cody_title : "NOTICE";
        return CODY::prepare_styled_title({title, static_cast<uint16_t>(std::strlen(title))},
            {73, 85, 320, 44}, frame.presentation.content.heading, 3, true);
    }
    if (ui.state.third_party_open) {
        frame.layer = Layer::ThirdParty;
        frame.back = Target::ThirdPartyBack;
        return CODY::prepare_third_party_view(ui.state.third_party, CODY::SceneData::body_font, frame.presentation.content);
    }
    if (ui.state.prices_open) {
        frame.layer = Layer::Prices;
        frame.back = Target::Previous;
        const auto error = CODY::prepare_prices_view(ui.state.prices, CODY::SceneData::body_font,
            now_us, frame.presentation.content);
        if (error == ESP_OK && CODY::prices_can_move_page(ui.state.prices, 1)) frame.next = Target::Next;
        return error;
    }
    if (ui.state.diagnostics) {
        frame.layer = Layer::Diagnostics;
        frame.back = Target::FirstAction;
        const auto error = DeviceSnapshotService::instance().readDiagnosticsObservation(ui.model.diagnostics);
        return CODY::prepare_device_diagnostics(ui.state.view, frame.presentation, ui.model.diagnostics, error == ESP_OK);
    }
    if (ui.state.audio_open) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        if (ui.state.voice_tools_open) {
            frame.layer = Layer::VoiceTools;
            frame.back = Target::AudioClose;
            return CODY::prepare_device_message(ui.state.view, frame.presentation,
                "Voice tools", "Talk to Cody", "", "Ask Cody", "Live conversation");
        }
#endif
        frame.layer = Layer::Audio;
        frame.back = Target::AudioClose;
        set_audio_demand(true);
#if CONFIG_LUNASHELL_BUILD_AUDIO_INPUT_DRIVER_NONE
        const auto demand_error = ESP_ERR_NOT_SUPPORTED;
#else
        auto demand_error = s_audio_demand_error.load(std::memory_order_acquire);
        if (demand_error == ESP_OK && (!s_audio_demand_confirmed.load(std::memory_order_acquire) ||
            s_audio_demand_inflight.load(std::memory_order_acquire))) {
            demand_error = ESP_ERR_NOT_FINISHED;
        }
#endif
        motion_error = DeviceSnapshotService::instance().readMotionPowerObservation(ui.model.motion);
        const auto playback_error = motion_error;
        const auto &sample = ui.model.motion.audio.microphone;
        const int64_t admitted_at = std::max(ui.state.audio_demand_started_us,
            s_audio_demand_confirmed_at_us.load(std::memory_order_acquire));
        if (demand_error == ESP_OK && motion_error == ESP_OK && sample.data_valid &&
            sample.last_error == ESP_OK && sample.last_success_at_us <= admitted_at) {
            motion_error = ESP_ERR_NOT_FINISHED;
        }
        ui.settings.audio_options_error = DeviceSnapshotService::instance().readCodyOptionsObservation(ui.settings.audio_options);
        return CODY::prepare_audio_view(ui.model.motion.audio,
            demand_error == ESP_OK ? motion_error : demand_error, playback_error, ui.settings.audio_options.preferences,
            ui.settings.audio_options_error, ui.state.audio_setting_pending, ui.state.audio_setting_error, esp_timer_get_time(),
            CODY::SceneData::title_font, CODY::SceneData::body_font, ui.state.audio_page,
            ui.state.audio_view, frame.presentation.content);
    }
    if (CODY::onboarding_startup_active() && ui.state.scene.valid) {
        // The saved Home preference never hides an active connection decision.
        // Voice, diagnostics and explicit menus retain their existing priority.
        frame.layer = Layer::Scene;
        frame.connection_activity_phase = CODY::onboarding_connection_activity_phase(now_us);
        return ESP_OK;
    }
    const bool browser_child = ui.state.browser_destination != CODY::CodexBrowserDestination::None;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (ui.settings.clock_mode_enabled && ui.state.boot_section == BootSection::Default && !browser_child &&
        !ui.state.about_from_options && CODY::onboarding_dashboard_active()) {
        frame.layer = Layer::HomeClock;
        return CODY::prepare_home_clock(ui.state.home_clock, ui.model.dashboard.clock,
            CODY::standalone_ui_accent(), now_us, frame.presentation.content);
    }
#endif
    if (!browser_child && ui.state.codex_browser.route != CODY::CodexBrowserRoute::Closed &&
        (ui.state.menu_child == CODY::BootMenuAction::Codex || CODY::onboarding_codex_tools_active())) {
        if (ui.state.codex_browser.route == CODY::CodexBrowserRoute::CodyNow) {
            frame.layer = Layer::CodyNow;
            frame.back = Target::CodexBrowserBack;
            auto &observation = ui.model.dashboard.context;
            const auto error = DeviceSnapshotService::instance().readCodexTechnicalObservation(observation);
            const bool current = error == ESP_OK && CODY::current_turn_has_data(observation, now_us) &&
                LUNASHELL::codex_presence::is_open(observation.link.app_presence, now_us);
            frame.cody_now_live = current;
            ui.character.muse_frame_due_us = now_us + CODY::kCodyNowFrameUs;
            return CODY::prepare_cody_now(ui.state.cody_now, observation, now_us,
                ui.character.pixel_demo.visual_style.character_theme, current, frame.presentation.content);
        }
        frame.layer = Layer::CodexBrowser;
        frame.back = Target::CodexBrowserBack;
        return CODY::prepare_codex_browser(ui.state.codex_browser, now_us, frame.presentation.content);
    }
    if (
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        !s_boot_voice_requested.load(std::memory_order_acquire) && !ui.state.voice_boot_route_hold &&
#endif
        !browser_child && (ui.state.boot_section == BootSection::Counters ||
        (ui.state.boot_section == BootSection::Default && ui.settings.counter_mode_enabled)) && !ui.state.about_from_options &&
        CODY::onboarding_dashboard_active() && !CODY::onboarding_startup_active()) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (!frame.codex_connected) {
            ui.state.counter_page = 0;
            open_codex_pairing(ui, PairingOrigin::Meter);
            return prepare_codex_pairing(ui, frame, now_us);
        }
#endif
        return prepare_counter_view(ui, frame, now_us);
    }
    const bool mascot_waking = ui.character.pixel_demo.elapsed_us < CODY::kPixelDemoWakingUs;
    if (ui.state.mascot_home && !connection_lost && !browser_child &&
        CODY::onboarding_dashboard_active() && !CODY::onboarding_startup_active() &&
        (mascot_waking || !CODY::device_effects_require_attention(ui.character.effects))) {
        frame.layer = Layer::Mascot;
        ui.character.pixel_demo.manual = false;
        ui.character.pixel_demo.override_background = false;
        ui.character.pixel_demo.suppress_particles = false;
        ui.character.pixel_demo.fixed_touch_bounds = true;
        auto viewport = kMuseViewport;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        viewport = CODY::kMascotHomeViewport;
#else
        viewport.x = static_cast<uint16_t>(static_cast<int>(viewport.x) + ui.character.parallax.x);
        viewport.y = static_cast<uint16_t>(static_cast<int>(viewport.y) + ui.character.parallax.y);
#endif
        const auto viewport_error = CODY::set_pixel_demo_viewport(ui.character.pixel_demo, viewport);
        if (viewport_error != ESP_OK) return viewport_error;
        ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
        CODY::PixelDemoMotion motion{};
#if CONFIG_LUNASHELL_BUILD_ENABLE_IMU
        const auto &imu = ui.model.motion.imu;
        if (motion_error == ESP_OK && imu.health == LUNASHELL::DeviceHealth::Ready &&
            imu.data_valid && !imu.data_stale && imu.last_error == ESP_OK) {
            motion.acceleration_x = imu.acceleration_mps2[0];
            motion.acceleration_y = imu.acceleration_mps2[1];
            motion.angular_velocity_x = imu.angular_velocity_dps[0];
            motion.angular_velocity_y = imu.angular_velocity_dps[1];
            motion.angular_velocity_z = imu.angular_velocity_dps[2];
            motion.angular_valid = std::isfinite(motion.angular_velocity_x) &&
                std::isfinite(motion.angular_velocity_y) && std::isfinite(motion.angular_velocity_z);
            motion.sampled_at_us = imu.last_success_at_us;
            motion.rendering_rotation_degrees = ui.model.motion.rendering_rotation_degrees;
            motion.valid = true;
        }
#endif
        CODY::observe_pixel_demo_motion(ui.character.pixel_demo, motion, esp_timer_get_time());
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        const bool receiving = ui.state.retired.valid && ui.state.retired.layer == Layer::Mascot && motion_error == ESP_OK;
        auto &pet = ui.character.pet;
        const auto &data = ui.model.dashboard;
        const auto result = pet.advance(now_us, true, data.hardware_error == ESP_OK ? &data.hardware : nullptr,
            receiving && shaken ? ui.model.motion.imu.gesture_sampled_at_us : 0,
            receiving ? ui.model.motion.audio.last_external_sound_at_us : 0);
        if (result != ESP_OK) return result;
        const auto art = standalone_muse_acting(pet.view(), now_us);
        if (art.resting) ui.character.muse_frame_due_us = now_us + 160000;
        const bool mascot_awake = ui.character.pixel_demo.elapsed_us >= CODY::kPixelDemoWakingUs;
        const int64_t tap_age = ui.state.mascot_tap_at_us < 0 ? -1 : now_us - ui.state.mascot_tap_at_us;
        const int64_t status_age = ui.state.mascot_status_at_us < 0 ? -1 : now_us - ui.state.mascot_status_at_us;
        frame.mascot_chrome_opacity = mascot_status_opacity(status_age, ui.state.mascot_status_start_opacity);
        const bool voice_controls_visible = tap_age >= 0 && tap_age < kStatusVisibleUs;
        const int64_t hint_age = ui.state.mascot_shake_hint_at_us < 0 ? -1 : now_us - ui.state.mascot_shake_hint_at_us;
        auto &page = ui.character.mascot_page;
        const auto accent = CODY::standalone_ui_accent();
        if (mascot_awake && voice_controls_visible && codex_available) {
            const auto error = CODY::prepare_mascot_voice_footer(page, accent, frame.mascot_footer);
            if (error != ESP_OK) return error;
        } else if (mascot_awake && hint_age >= 0 && hint_age < kMascotShakeHintUs) {
            frame.mascot_speech = MascotSpeech::ShakeHint;
        } else if (mascot_awake && !codex_available && login.meter != CODY::CodexMeterPhase::Restoring &&
            status_age >= kMascotStatusDurationUs && status_age < kMascotStatusDurationUs + kMascotPromptDurationUs) {
            frame.mascot_speech = MascotSpeech::Connect;
        }
        if (frame.mascot_speech != MascotSpeech::None) {
            const auto error = prepare_mascot_speech(ui.character, frame.mascot_speech, accent, frame.mascot_footer);
            if (error != ESP_OK) return error;
        }
        return CODY::prepare_pixel_demo(ui.character.pixel_demo, ui.state.awake_us, frame.presentation.content,
            CODY::PixelDemoActivity::Idle, &art);
#else
        auto activity = CODY::PixelDemoActivity::Idle;
        auto &turn = ui.model.dashboard.context;
        if (DeviceSnapshotService::instance().readCodexTechnicalObservation(turn) == ESP_OK &&
            CODY::current_turn_has_data(turn, now_us) && LUNASHELL::codex_presence::is_open(turn.link.app_presence, now_us)) {
            switch (turn.link.activity.state) {
            case LUNASHELL::CodexActivityState::Working: activity = CODY::PixelDemoActivity::Thinking; break;
            case LUNASHELL::CodexActivityState::Editing:
            case LUNASHELL::CodexActivityState::Running: activity = CODY::PixelDemoActivity::Typing; break;
            default: break;
            }
        }
        return CODY::prepare_pixel_demo(ui.character.pixel_demo, ui.state.awake_us, frame.presentation.content, activity);
#endif
    }
    if (!connection_lost && CODY::onboarding_dashboard_active()) {
        auto &model = ui.model;
        CODY::update_device_statistics(model.dashboard);
        const auto &turn = model.dashboard.context;
        ui.state.current_turn_available = CODY::current_turn_has_data(turn, now_us);
        if (ui.state.activity_page == ActivityPage::Events) {
            frame.layer = Layer::Events;
            frame.back = notifications_back_target(ui.state);
            prepare_notification_list(ui);
            const auto error = CODY::prepare_codex_events(ui.state.codex_panel, ui.state.notifications, now_us,
                frame.presentation.content);
            if (error == ESP_OK && ui.state.codex_panel.inbox_confirmed_empty) CODY::prepare_empty_inbox_cody_theme();
            return error;
        }
        if (ui.state.activity_page == ActivityPage::CurrentTurn) {
            frame.layer = Layer::CurrentTurn;
            frame.back = ui.state.browser_destination == CODY::CodexBrowserDestination::CurrentTurn
                ? Target::CodexBrowserBack : Target::ActivityBack;
            return CODY::prepare_current_turn(ui.state.codex_panel, turn, now_us, frame.presentation.content);
        }
        ui.state.available_statistics = CODY::available_device_statistics(model.dashboard, ui.state.widgets.visibility, now_us);
        if (ui.state.about_from_options) {
            // Opening About from Options is independent of dashboard visibility preferences.
            ui.state.available_statistics.screen_mask |= CODY::WidgetStateDetail::bit(WidgetScreen::About);
        }
        if (!ui.state.statistics_entry &&
            CODY::widget_visible(ui.state.widgets.visibility, ui.state.widgets.selected_screen)) {
            // A provider has no authority to move an already opened page.
            // Retain it so its own unavailable or historical state can be read.
            ui.state.available_statistics.screen_mask |= CODY::WidgetStateDetail::bit(ui.state.widgets.selected_screen);
        }
        if (ui.state.statistics_entry || !CODY::widget_visible(ui.state.available_statistics, ui.state.widgets.selected_screen)) {
            auto usage = ui.state.available_statistics;
            usage.screen_mask &= ~CODY::WidgetStateDetail::bit(WidgetScreen::About);
            const auto first = CODY::first_visible_widget(usage, CODY::WidgetScope::Statistics);
            CODY::select_widget_screen(ui.state.widgets, first.value_or(WidgetScreen::Device));
            ui.state.info_page = CODY::InfoPage::System;
            ui.state.statistics_entry = false;
            invalidate();
        }
        if (ui.model.vouchers.warning_expiry != 0 && voucher_attention_allowed) {
            frame.layer = Layer::VoucherWarning;
            frame.back = Target::VoucherDismiss;
            return CODY::prepare_device_voucher_warning(ui.state.view, frame.presentation, ui.model);
        }
        if (ui.state.widgets.selected_screen == WidgetScreen::About &&
            ui.state.info_page == CODY::InfoPage::ProjectLink) {
            frame.layer = Layer::AboutLink;
            frame.back = Target::Previous;
            const auto error = CODY::prepare_about_project_link(frame.presentation.content);
            if (error == ESP_OK) return ESP_OK;
            return prepare_failure_message(ui, frame, now_us, "QR unavailable", "Could not show code");
        }
        frame.layer = Layer::Dashboard;
        const auto screen = ui.state.widgets.selected_screen;
        if (screen == WidgetScreen::About &&
            (ui.state.about_from_options || ui.state.info_page != CODY::InfoPage::System)) {
            frame.back = ui.state.menu_child == CODY::BootMenuAction::About && ui.state.info_page == CODY::InfoPage::System
                ? Target::ReturnToBootMenu : Target::Previous;
        } else if (browser_child) {
            frame.back = Target::CodexBrowserBack;
        }
        if (screen == WidgetScreen::About) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            const auto *version = model.dashboard.build_version;
            char firmware[30]{};
            std::snprintf(firmware, sizeof(firmware), "Firmware %.16s", version && *version ? version : "N/A");
            return CODY::prepare_device_message(ui.state.view, frame.presentation, "About",
                "Cody Standalone", firmware, nullptr, nullptr, "VibeWare");
#endif
            auto next_info = ui.state.info_page;
            if (CODY::step_info_page(next_info, WidgetStep::Next)) frame.next = Target::Next;
            // Per-field source errors are rendered locally; uptime and navigation remain usable.
            (void)CODY::read_device_info(model, ui.state.info_page);
            return CODY::prepare_device_info(ui.state.view, frame.presentation, model, ui.state.info_page);
        }
        CODY::project_device_statistics_calendar(model.dashboard, screen, ui.state.interval);
        const auto vouchers = screen == WidgetScreen::Credits ? CODY::project_device_voucher_list(model, ui.state.voucher_first_row) : CODY::VoucherList{};
        const auto error = CODY::prepare_device_dashboard(ui.state.view, frame.presentation,
            screen, ui.state.interval, model.dashboard, now_us, vouchers);
        if (error == ESP_OK) return ESP_OK;
        // An optional data provider must leave navigation and power controls usable.
        if (!ui.state.retired.statistics_unavailable) {
            ESP_LOGW(kTag, "Dashboard unavailable (%s)", esp_err_to_name(error));
        }
        frame.statistics_unavailable = true;
        frame.presentation = {};
        return prepare_failure_message(ui, frame, now_us, "Statistics", "Data unavailable", "BOOT opens Menu");
    }
    if (ui.state.scene.valid) {
        frame.layer = Layer::Scene;
        frame.connection_activity_phase = CODY::onboarding_connection_activity_phase(now_us);
        const auto guide_visual = CODY::onboarding_guide_visual();
        const bool wifi_wait = CODY::onboarding_wifi_wait_mascot();
        const auto connection_visual = CODY::onboarding_connection_mascot();
        if (guide_visual != 0 || wifi_wait || connection_visual != 0 || connection_lost) {
            frame.guide_mascot = guide_visual != 0;
            frame.waiting_mascot = wifi_wait || connection_visual != 0 || connection_lost;
            if (connection_visual == 1) frame.connection_activity_phase = 0;
            auto &mascot = ui.character.pixel_demo;
            mascot.override_background = true;
            mascot.suppress_particles = !(ui.character.appearance_preview || wifi_wait || connection_visual == 1);
            mascot.background_color = frame.guide_mascot ? CODY::Theme::surface_pairing : ui.state.scene.definition->background_rgb565;
            const auto pose = connection_visual == 2 ? CODY::PixelAvatarPose::Error :
                (wifi_wait || connection_visual == 1) ? CODY::PixelAvatarPose::Thinking : guide_visual == 2 ? CODY::PixelAvatarPose::Listening :
                guide_visual == 3 || connection_visual == 3 ? CODY::PixelAvatarPose::Reply : CODY::PixelAvatarPose::Idle;
            if (!mascot.manual || mascot.manual_pose != pose) {
                mascot.manual = true;
                mascot.manual_playing = true;
                mascot.manual_pose = pose;
                mascot.manual_symbol = connection_visual == 2 ? CODY::MuseSymbol::Sweat : CODY::MuseSymbol::None;
                mascot.manual_working = false;
                mascot.manual_elapsed_us = 0;
                mascot.manual_needs_compose = true;
            }
            CODY::LogicalRect wifi_portrait{169, 135, 128, 128};
            if (kStandalonePet) {
                wifi_portrait = ui.state.scene.definition->id == CODY::SceneId::Pairing ?
                    CODY::LogicalRect{137, 126, 192, 192} : CODY::LogicalRect{121, 150, 224, 224};
            }
            const auto viewport = ui.character.appearance_preview ? CODY::LogicalRect{153, 89, 160, 160} :
                CODY::onboarding_muse_greeting_active() ? CODY::kMuseGreetingBounds :
                connection_lost ? CODY::LogicalRect{153, 130, 160, 160} :
                wifi_wait ? wifi_portrait :
                ui.state.scene.definition->id == CODY::SceneId::CodexChoice && connection_visual == 3 ?
                    CODY::LogicalRect{153, 63, 160, 160} :
                kStandalonePet && ui.state.scene.definition->id == CODY::SceneId::Online && connection_visual == 3 ?
                    CODY::LogicalRect{143, 118, 180, 180} :
                kStandalonePet && ui.state.scene.definition->id == CODY::SceneId::PairInvitation && connection_visual == 2 ?
                    CODY::LogicalRect{161, 108, 144, 144} :
                ui.state.scene.definition->id == CODY::SceneId::NetworkWait ? CODY::LogicalRect{137, 73, 192, 192} :
                (connection_visual == 1 || connection_visual == 3) ? CODY::LogicalRect{193, 134, 80, 80} :
                connection_visual == 2 ? CODY::LogicalRect{181, 130, 104, 104} :
                CODY::LogicalRect{153, 113, 160, 160};
            const auto error = CODY::set_pixel_demo_viewport(mascot, viewport);
            if (error != ESP_OK) return error;
            ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
            const auto activity = connection_lost ? CODY::PixelDemoActivity::ConnectionLost : CODY::PixelDemoActivity::Showcase;
            return CODY::prepare_pixel_demo(mascot, ui.state.awake_us, frame.presentation.content, activity);
        }
        ui.character.pixel_demo.manual = false;
        ui.character.pixel_demo.override_background = false;
        ui.character.pixel_demo.suppress_particles = false;
        if (CODY::onboarding_pc_alert_detail_active()) {
            frame.pc_alert_detail = true;
            // Keep the moving portrait beneath the heading and above the first line of text.
            const auto error = CODY::set_pixel_demo_viewport(ui.character.pixel_demo, {185, 101, 96, 96});
            if (error != ESP_OK) return error;
            ui.character.muse_frame_due_us = now_us + kMuseFramePeriodUs;
            return CODY::prepare_pixel_demo(ui.character.pixel_demo, ui.state.awake_us, frame.presentation.content);
        }
        return ESP_OK;
    }
    frame.layer = Layer::Message;
    return CODY::prepare_device_message(ui.state.view, frame.presentation, "Device", "Starting services");
}

// metrics: Canonical result published synchronously by this frame's retirement.
// draw_error: First local raster or native transfer result, before frame retirement.
// retired_error: Complete frame result, including the BSP drain and deadline check.
// native_timeout: True only when the first timeout came from native buffer/submission APIs.
// admitted_at_us: Clock sampled after this frame acquired its exclusive display ownership.
// retired_at_us: Clock sampled immediately after this frame released its ownership.
// Exception: None; stale evidence, raster timeouts and uncertain ownership never qualify.
bool can_defer_frame_timeout(const LUNASHELL::DisplayFrameSnapshot &metrics,
    esp_err_t draw_error, esp_err_t retired_error, bool native_timeout,
    int64_t admitted_at_us, int64_t retired_at_us)
{
    return retired_error == ESP_ERR_TIMEOUT &&
        (draw_error == ESP_OK || (draw_error == ESP_ERR_TIMEOUT && native_timeout)) &&
        admitted_at_us > 0 && retired_at_us >= admitted_at_us && metrics.measured &&
        metrics.completed_at_us > admitted_at_us && metrics.completed_at_us <= retired_at_us &&
        metrics.deadline_expired && metrics.last_duration_us >= kFrameBudgetMs * 1000U &&
        metrics.last_error == ESP_ERR_TIMEOUT && metrics.last_completion_error == ESP_OK &&
        !metrics.reset_required && metrics.retained_dma_bytes == 0 &&
        metrics.retained_consumer_bytes == 0 && metrics.retained_consumer_error == ESP_OK;
}

enum class RenderAdmission : uint8_t { Scheduled, LifecycleHandoff };

// admission: Only explicit startup/power handoffs bypass an outstanding retry delay.
// now_us: Current monotonic time sampled by the serialized display owner.
// retry_at_us: Earliest scheduled retry after a certified drained deadline.
// Exception: None; forcing a full redraw does not change admission policy.
bool frame_retry_pending(RenderAdmission admission, int64_t now_us, int64_t retry_at_us)
{
    return admission != RenderAdmission::LifecycleHandoff && now_us < retry_at_us;
}

struct OnboardingPerimeterChord {
    uint16_t outer = 0;
    uint16_t inner = 0;
};

// square: Nonnegative doubled-coordinate squared distance, bounded by 4 * 231 * 231.
// Exception: None; returns the exact integer floor without runtime floating point.
constexpr uint16_t onboarding_integer_root(unsigned square)
{
    unsigned low = 0, high = 463;
    while (low + 1U < high) {
        const unsigned middle = (low + high) / 2U;
        if (middle * middle <= square) low = middle;
        else high = middle;
    }
    return static_cast<uint16_t>(low);
}

// No parameters: builds the bounded panel-edge chords at compile time in read-only storage.
// Exception: None; rows outside the outer circle have an empty chord.
constexpr std::array<OnboardingPerimeterChord, 466> onboarding_perimeter_chords()
{
    std::array<OnboardingPerimeterChord, 466> chords{};
    for (int y = 0; y < 466; ++y) {
        const int dy = 2 * y + 1 - 466;
        const int outer_squared = 4 * 231 * 231 - dy * dy;
        const int inner_squared = 4 * 226 * 226 - dy * dy;
        if (outer_squared > 0) chords[y].outer = onboarding_integer_root(static_cast<unsigned>(outer_squared));
        if (inner_squared > 0) chords[y].inner = onboarding_integer_root(static_cast<unsigned>(inner_squared));
    }
    return chords;
}

inline constexpr auto kOnboardingPerimeterChords = onboarding_perimeter_chords();

// strip: Borrowed RGB565 tile, in the display's explicit storage byte order.
// row: First logical row of the tile.
// column: First logical column of the tile.
// opacity: Whole-ring visibility, including the temporary reveal on QR pages.
// Exception: Returns the original surface error or rejects an out-of-panel tile.
esp_err_t draw_onboarding_perimeter(CODY2D::Surface strip, uint16_t row, uint16_t column, uint8_t opacity,
    uint16_t accent = 0)
{
    if (static_cast<uint32_t>(row) + strip.height > 466U ||
        static_cast<uint32_t>(column) + strip.width > 466U) return ESP_ERR_INVALID_ARG;
    const auto error = CODY2D::validate_surface(strip);
    if (error != ESP_OK || opacity == 0) return error;
    // The fixed ring is decorative, not a fabricated completion percentage.
    // It is bounded to the panel edge and never covers QR or content hit targets.
    constexpr uint16_t colors[]{CODY::Theme::chrome_status_ready, CODY::Theme::chrome_status_warning,
        CODY::Theme::chrome_status_missing, CODY::Theme::primary_muted, CODY::Theme::primary_default,
        CODY::Theme::chrome_status_active, CODY::Theme::chrome_status_active, CODY::Theme::chrome_status_ready,
        CODY::Theme::chrome_status_ready};
    constexpr int outer = 231;
    const int inner = accent ? 229 : 226;
    // The maximum distance within a rectangle is at one of its corners.
    // Mascot and caption damage normally lies wholly inside the clear center.
    const int x0 = 2 * column + 1 - 466;
    const int x1 = 2 * (column + strip.width - 1) + 1 - 466;
    const int y0 = 2 * row + 1 - 466;
    const int y1 = 2 * (row + strip.height - 1) + 1 - 466;
    const int far_x = std::max(std::abs(x0), std::abs(x1));
    const int far_y = std::max(std::abs(y0), std::abs(y1));
    if (far_x * far_x + far_y * far_y < 4 * inner * inner) return ESP_OK;
    for (int y = row; y < row + strip.height; ++y) {
        const int dy = 2 * y + 1 - 466;
        const int outer_x = kOnboardingPerimeterChords[y].outer;
        const int inner_x = kOnboardingPerimeterChords[y].inner;
        if (outer_x == 0) continue;
        const int left = std::max<int>(column, (465 - outer_x) / 2);
        const int right = std::min<int>(column + strip.width, (467 + outer_x) / 2);
        const auto themed_ink = accent ? CODY::UI::ElectricBlue::tint(accent,
            static_cast<uint8_t>(166 + (466 - y) * 69 / 466)) : 0;
        for (int x = left; x < right; ++x) {
            const int dx = 2 * x + 1 - 466;
            const int radius_squared = dx * dx + dy * dy;
            if (radius_squared < 4 * inner * inner) {
                // The inside of the ring is transparent; skip its entire chord.
                if (dx < 0 && inner_x > 0) x = std::max(x, (465 + inner_x) / 2 - 1);
                continue;
            }
            if (radius_squared >= 4 * outer * outer) continue;
            const int ax = std::abs(dx), ay = std::abs(dy);
            const int fraction = ax * 256 / (ax + ay);
            const int phase = dy < 0 ? (dx >= 0 ? fraction : 1024 - fraction) :
                (dx >= 0 ? 512 - fraction : 512 + fraction);
            const unsigned segment = static_cast<unsigned>(phase / 128) % 8U;
            const uint8_t blend = static_cast<uint8_t>((phase % 128) * 2);
            const uint16_t ink = accent ? themed_ink :
                CODY2D::blend_rgb565(colors[segment + 1U], colors[segment], blend);
            auto &pixel = strip.pixels[(y - row) * strip.stride + x - column];
            const auto background = CODY2D::rgb565_stored_to_native(pixel, strip.byte_order);
            pixel = CODY2D::rgb565_native_to_stored(CODY2D::blend_rgb565(ink, background, opacity), strip.byte_order);
        }
    }
    return ESP_OK;
}

// strip: Borrowed RGB565 tile with its declared byte order.
// row: First logical row of the tile.
// column: First logical column of the tile.
// top: Admitted accent row below the heading and above the character.
// Exception: Returns the original fill or surface error.
esp_err_t draw_onboarding_title_accent(CODY2D::Surface strip, uint16_t row, uint16_t column, uint16_t top)
{
    constexpr uint16_t left = 173, right = 293, height = 2;
    const auto x0 = std::max<uint16_t>(left, column);
    const auto x1 = std::min<uint16_t>(right, column + strip.width);
    const auto y0 = std::max<uint16_t>(top, row);
    const auto y1 = std::min<uint16_t>(top + height, row + strip.height);
    if (x0 >= x1 || y0 >= y1) return ESP_OK;
    return CODY2D::fill_rect(strip, {static_cast<uint16_t>(x0 - column), static_cast<uint16_t>(y0 - row),
        static_cast<uint16_t>(x1 - x0), static_cast<uint16_t>(y1 - y0)}, CODY::Theme::secondary_bright);
}

// frame: Prepared view borrowed until synchronous DMA retirement.
// force: Render the complete panel instead of only the damaged region.
// admission: Explicit lifecycle handoffs may bypass backoff but still require retirement.
// Exception: Only a certified, fully drained deadline returns NOT_FINISHED for retry;
// all other lease, raster, transfer and retirement errors retain their original value.
esp_err_t render(const FrameView &frame, bool force = false,
    RenderAdmission admission = RenderAdmission::Scheduled)
{
    // Only this serialized display owner accesses the retry clock. The failed
    // frame remains invalid until a later complete frame actually retires.
    static int64_t frame_retry_at_us = 0;
    if (frame_retry_pending(admission, esp_timer_get_time(), frame_retry_at_us)) return ESP_ERR_NOT_FINISHED;
    auto &ui = *s_ui;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    // Standby retains the route so an eligible dashboard can still wake by voice.
    const bool keep_voice_route = frame.layer == Layer::Blank && voice_route_available(ui);
    const bool admit_voice = voice_route_available(ui) &&
        (frame.layer == Layer::Dashboard || frame.layer == Layer::Events || frame.layer == Layer::CurrentTurn);
    if (!keep_voice_route && !admit_voice) LUNASHELL::setVoiceInputRouteAvailable(false);
#endif
    auto &old = ui.state.retired;
    const auto &view = frame.presentation;
    const auto revision = LUNASHELL_display_runtime_content_revision();
    const auto screen = ui.state.widgets.selected_screen;
    const bool qr_view = frame.layer == Layer::CodexPairingQr || frame.layer == Layer::AboutLink ||
        (frame.layer == Layer::Scene && CODY::onboarding_qr_visible());
    const auto *qr_scene = frame.layer == Layer::Scene && qr_view ? ui.state.scene.definition : nullptr;
    if (!qr_view || ui.state.qr_layer != frame.layer || ui.state.qr_scene_identity != qr_scene) {
        ui.state.qr_reveal_at_us = 0;
        ui.state.qr_layer = qr_view ? frame.layer : Layer::Blank;
        ui.state.qr_scene_identity = qr_scene;
    }
    const int64_t now_us = esp_timer_get_time();
    const int64_t reveal_age = ui.state.qr_reveal_at_us == 0 ? -1 : now_us - ui.state.qr_reveal_at_us;
    const uint8_t qr_opacity = reveal_age < 0 || reveal_age >= 3500000 ? 0 :
        reveal_age <= 3000000 ? 255 : static_cast<uint8_t>((3500000 - reveal_age) * 255 / 500000);
    const bool tutorial = frame.layer == Layer::Scene && CODY::onboarding_standalone_tutorial_active();
    const uint16_t ui_accent = CODY::standalone_ui_accent();
    const CODY::UI::WingPalette *wings = nullptr;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto theme_error = prepare_standalone_theme_rasters(ui, ui_accent);
    if (theme_error != ESP_OK) return theme_error;
    wings = &ui.state.wing_palette;
#endif
    const bool themed_panel = kStandalonePet && (frame.layer == Layer::BootMenu ||
        frame.layer == Layer::HomeModePicker || frame.layer == Layer::HomeClock ||
        (frame.layer == Layer::Scene && (CODY::onboarding_keyboard_active() ||
                                         CODY::onboarding_theme_grid_active())));
    const bool mascot_home = frame.layer == Layer::Mascot;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const uint8_t mascot_chrome_opacity = frame.mascot_chrome_opacity;
    const bool mascot_chrome_changed = old.mascot_chrome_opacity != mascot_chrome_opacity;
#else
    constexpr uint8_t mascot_chrome_opacity = 0;
    constexpr bool mascot_chrome_changed = false;
#endif
    const bool mascot_chrome_visible = mascot_chrome_opacity != 0;
    const uint8_t perimeter_opacity = mascot_home ? mascot_chrome_opacity : 255;
    const bool themed_edge = kStandalonePet && !qr_view && frame.layer != Layer::Blank &&
        frame.layer != Layer::Branding && frame.layer != Layer::Birth && frame.layer != Layer::Surprise &&
        (!mascot_home || mascot_chrome_visible);
    const bool onboarding_chrome = !tutorial && (frame.message_mascot || (frame.layer == Layer::Scene &&
        (CODY::onboarding_first_run_active() || frame.guide_mascot || frame.waiting_mascot)));
    const bool retrying_settings = ui.state.birth_request.error != ESP_OK || ui.state.setup_request.error != ESP_OK;
    const bool failed_music_settings = ui.state.music_request.error != ESP_OK;
    const bool notice_allowed = !tutorial && !qr_view && frame.layer != Layer::Blank && frame.layer != Layer::Branding &&
        frame.layer != Layer::Birth && frame.layer != Layer::Surprise && frame.layer != Layer::Screensaver;
    const bool pin_notice = frame.layer == Layer::Counter && now_us < ui.state.counter_pin_notice_until_us;
    const uint8_t settings_notice = !notice_allowed ? 0 : retrying_settings ? 1 : failed_music_settings ? 2 :
        pin_notice ? ui.state.counter_pin_notice : 0;
    const bool pin_visible = frame.layer == Layer::Counter && counter_page_pinned(ui);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    constexpr bool setup_visible = false;
#else
    const bool setup_eligible = !tutorial && !onboarding_chrome && frame.layer != Layer::Blank &&
        frame.layer != Layer::Branding && frame.layer != Layer::Birth && frame.layer != Layer::Screensaver &&
        frame.layer != Layer::Surprise && (!qr_view || qr_opacity != 0);
    bool setup_pending = false;
    const bool setup_visible = setup_eligible &&
        CODY::read_setup_indicator_pending(setup_pending) == ESP_OK && setup_pending;
#endif
    const uint8_t setup_opacity = setup_visible ? (qr_view ? qr_opacity : 255) : 0;
    const uint8_t setup_phase = static_cast<uint8_t>((now_us / CODY::kSetupProgressFrameUs) % CODY::kSetupProgressSteps);
    const bool show_connection = (frame.layer == Layer::Dashboard && screen != WidgetScreen::Device &&
        !(screen == WidgetScreen::About && ui.state.info_page == CODY::InfoPage::VibeWare)) ||
        frame.layer == Layer::VoucherWarning;
    const bool show_perimeter_status = kStandalonePet ? themed_edge && !tutorial &&
        !CODY::onboarding_muse_setup_active() && frame.layer != Layer::Screensaver :
        !themed_panel && !tutorial && frame.layer != Layer::Blank && frame.layer != Layer::Branding && frame.layer != Layer::Birth &&
        frame.layer != Layer::Screensaver && frame.layer != Layer::Mascot && frame.layer != Layer::Animation && frame.layer != Layer::UsageAlarm && frame.layer != Layer::EventCody &&
        frame.layer != Layer::Surprise &&
        (!qr_view || qr_opacity != 0);
    const auto saved_epoch = frame.layer == Layer::Dashboard && !frame.statistics_unavailable
        ? CODY::device_saved_page_epoch(ui.model.dashboard, screen) : 0;
    const auto chrome_error = CODY::prepare_device_chrome(ui.state.view.chrome, ui.model.dashboard, show_connection, saved_epoch);
    if (chrome_error != ESP_OK) return chrome_error;
    const auto &chrome = ui.state.view.chrome;
    const bool battery_notice_allowed = (mascot_home || frame.layer == Layer::Counter ||
        (frame.layer == Layer::Dashboard && screen != WidgetScreen::About && screen != WidgetScreen::Credits &&
         view.content.bottom_action_bounds.empty())) && settings_notice == 0;
    const int64_t charging_started_us = ui.character.effects.charging_started_us;
    const bool charging_thanks = battery_notice_allowed && (!kStandalonePet || !mascot_home || mascot_chrome_visible) &&
        charging_started_us > 0 &&
        now_us >= charging_started_us && now_us - charging_started_us < kChargingThanksDwellUs;
    const auto power_error = CODY::prepare_device_power_notice(ui.state.view.power_notice,
        battery_notice_allowed ? ui.state.battery_banner : CODY::BatteryAlertNotice{}, charging_thanks,
        mascot_home, ui.character.pixel_demo.visual_style.character_theme,
        ui.character.animation_preview.visual_style.appearance);
    if (power_error != ESP_OK) return power_error;
    const auto &power_notice = ui.state.view.power_notice;
    const bool has_power_notice = power_notice.sequence != 0 || power_notice.charging;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    auto mascot_footer = frame.mascot_footer;
    // The cloud occupies the visible status area. Alerts and settings errors take priority.
    if (mascot_footer.kind == CODY::MascotFooterKind::Speech && (has_power_notice || settings_notice != 0))
        mascot_footer = {};
    const bool mascot_cloud_visible = mascot_footer.kind == CODY::MascotFooterKind::Speech;
#else
    constexpr bool mascot_cloud_visible = false;
#endif
    const bool status_surface_visible = !mascot_cloud_visible && !tutorial && !CODY::onboarding_muse_setup_active() &&
        frame.layer != Layer::Blank && frame.layer != Layer::Branding &&
        frame.layer != Layer::Birth && frame.layer != Layer::Surprise && (!qr_view || qr_opacity != 0);
    // The screensaver readout and the status icons follow separate visibility rules.
    const uint8_t interaction_opacity =
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        mascot_home ? mascot_chrome_opacity : qr_view ? 0 : standalone_status_opacity(ui, now_us);
#else
        ui.state.navigation.opacity(now_us);
#endif
    const uint8_t status_opacity = !status_surface_visible || frame.layer == Layer::Screensaver ? 0 :
        qr_view ? std::min(qr_opacity, interaction_opacity) : interaction_opacity;
    const bool show_status = status_opacity != 0;
    if (show_status) {
        const auto &data = ui.model.dashboard;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        const bool codex_connected = frame.codex_connected;
#else
        const bool codex_connected = data.codex_presence_error == ESP_OK && data.codex_presence.codex_app_open;
#endif
        const auto status_error = CODY::prepare_status_overlay(data.hardware, ui.state.status, codex_connected);
        if (status_error != ESP_OK) return status_error;
    }
    const bool status_changed = status_opacity != ui.state.retired_status_opacity ||
        (show_status && !CODY::status_overlay_equal(ui.state.status, ui.state.retired_status));
    // Settings are read only from the canonical observation. A failed or invalid
    // preference does not invent an enabled ring or alter status/battery alerts.
    static_assert(sizeof(LUNASHELL::CodyOptionsObservation) <= 256U);
    LUNASHELL::CodyOptionsObservation options{};
    const auto options_error = DeviceSnapshotService::instance().readCodyOptionsObservation(options);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool side_buttons = options_error == ESP_OK && options.preferences.side_buttons_valid &&
        options.preferences.side_buttons_enabled && !tutorial;
    force |= side_buttons != CODY::UI::side_buttons_visible;
    CODY::UI::side_buttons_visible = side_buttons;
#endif
    const bool quota_ring =
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        frame.codex_connected &&
#endif
        options_error == ESP_OK && options.preferences.assistant_quota_ring_valid &&
        options.preferences.assistant_quota_ring_error == ESP_OK && options.preferences.assistant_quota_ring_enabled;
    const bool battery_ring = options_error == ESP_OK && options.preferences.battery_ring_valid &&
        options.preferences.battery_ring_error == ESP_OK && options.preferences.battery_ring_enabled;
    uint16_t allowance = 0;
    bool empty_quota_visible = false;
    if (show_perimeter_status && quota_ring) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (meter_quota_current(ui.model.dashboard)) {
            allowance = ui.model.dashboard.weekly.remaining_basis_points;
            empty_quota_visible = allowance == 0;
        }
#else
        allowance = CODY::device_allowance_ring(ui.model.dashboard);
#endif
    }
    const auto &battery = ui.model.dashboard.hardware.battery;
    const bool battery_current = show_perimeter_status && battery_ring && ui.model.dashboard.hardware_error == ESP_OK &&
        battery.data_valid && !battery.data_stale && battery.last_error == ESP_OK && (!kStandalonePet || battery.battery_present) &&
        battery.level_percent_valid && battery.level_percent >= 0 && battery.level_percent <= 100;
    const int8_t battery_percent = battery_current ? static_cast<int8_t>(battery.level_percent) : -1;
    const auto model_background = frame.layer == Layer::Counter && ui.state.counter_page == 2
        ? ui.state.counter_model_background : CODY::ModelBackground::None;
    CODY::DamageRect startup_animation_bounds{};
    const bool startup_animation_changed = frame.layer == Layer::Scene &&
        ui.state.completed_scene.content.revision != ui.state.scene.content.revision &&
        CODY::onboarding_startup_animation_damage(startup_animation_bounds);
    const bool full = force || !old.valid || old.display_revision != revision ||
        old.layer != frame.layer || old.screen != screen || mascot_chrome_changed ||
        old.ui_accent != ui_accent || (kStandalonePet && (old.back != frame.back || old.next != frame.next)) ||
        old.model_background != model_background || old.onboarding_chrome != onboarding_chrome ||
        old.allowance != allowance || old.empty_quota_visible != empty_quota_visible || old.battery_percent != battery_percent ||
        old.statistics_unavailable != frame.statistics_unavailable || old.qr_opacity != qr_opacity ||
        old.setup_opacity != setup_opacity || old.settings_notice != settings_notice ||
        old.counter_pin_visible != pin_visible ||
        (frame.layer == Layer::Scene && ui.state.scene_dirty);
    const uint8_t opacity = frame.layer == Layer::Scene && qr_view ? qr_opacity : 0;
    const bool navigation_opacity_changed = old.navigation_opacity != opacity;
    const bool back_changed = old.back != frame.back;
    const bool next_changed = old.next != frame.next;
    const bool navigation_changed = navigation_opacity_changed || back_changed || next_changed;
    const auto same_bounds = [](const CODY::DamageRect &first, const CODY::DamageRect &second) {
        return first.left == second.left && first.top == second.top &&
            first.right == second.right && first.bottom == second.bottom;
    };
    const auto &heading = (frame.layer == Layer::Scene ? ui.state.scene.content : view.content).heading;
    const auto &slot = heading.bounds;
    const CODY::DamageRect heading_bounds{slot.x, slot.y, static_cast<uint16_t>(slot.x + slot.width),
        static_cast<uint16_t>(slot.y + slot.height)};
    const auto key = heading_key(heading);
    const bool same_heading = key == old.heading_key && same_bounds(heading_bounds, old.heading_bounds);
    const bool same_heading_route = old.valid && old.layer == frame.layer && old.screen == screen &&
        (frame.layer != Layer::Scene || ui.state.completed_scene.definition == ui.state.scene.definition);
    const auto heading_started_us = same_heading && same_heading_route ? old.heading_started_us : ui.state.awake_us;
    const auto heading_width = CODY::TitleStyleDetail::width(heading.text.length, heading.scale);
    const bool heading_scrolls = heading_width > slot.width;
    const auto heading_offset = CODY::styled_title_scroll_offset(heading_width, slot.width,
        ui.state.awake_us - heading_started_us);
    const bool heading_changed = !same_heading || heading_offset != old.heading_offset;
    const bool mascot_footer_changed =
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        old.mascot_footer.kind != mascot_footer.kind || old.mascot_footer.revision != mascot_footer.revision ||
        !same_bounds(old.mascot_footer.bounds, mascot_footer.bounds);
#else
        false;
#endif
    const bool content_changed =
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        old.recorded_generation != frame.recorded_generation ||
#endif
        old.content_revision != view.content.revision ||
        !same_bounds(old.content_bounds, view.content.bounds) ||
        !same_bounds(old.bottom_action_bounds, view.content.bottom_action_bounds);
    const auto &screensaver = ui.state.view.screensaver;
    const uint32_t screensaver_readout_revision = frame.layer == Layer::Screensaver &&
        view.content.state == &screensaver && view.content.revision == screensaver.revision ? screensaver.readout_revision : 0;
    uint8_t carousel_page = 0;
    uint8_t carousel_count = 0;
    uint16_t carousel_mask = 0;
    if (frame.layer == Layer::Counter || frame.layer == Layer::ModelCosts) {
        carousel_mask = ui.state.counter_mask;
        for (uint8_t page = 0; page < kCounterPageCount; ++page) {
            if ((ui.state.counter_mask & (1U << page)) == 0) continue;
            if (page == ui.state.counter_page) carousel_page = carousel_count;
            ++carousel_count;
        }
    } else if (frame.layer == Layer::Dashboard && screen != WidgetScreen::About) {
        for (const auto &entry : CODY::kWidgetScreens) {
            if (!CODY::widget_visible(ui.state.available_statistics, entry.id)) continue;
            if (entry.id == screen) carousel_page = carousel_count;
            ++carousel_count;
            carousel_mask |= CODY::WidgetStateDetail::bit(entry.id);
        }
    }
    const bool carousel_changed = old.page_mark_mask != carousel_mask;
    const bool setup_phase_changed = setup_opacity != 0 && old.setup_phase != setup_phase;
    const bool battery_changed = old.battery_sequence != power_notice.sequence || old.battery_charging != power_notice.charging;
    const bool connection_changed = old.connection_revision != chrome.connection_revision;
    const bool connection_activity_changed = old.connection_activity_phase != frame.connection_activity_phase;
    const bool voice_ribbon_changed = old.voice_ribbon_at_us != frame.voice_ribbon_at_us;
    auto &pixel_view = frame.layer == Layer::Animation || frame.layer == Layer::UsageAlarm || frame.layer == Layer::EventCody ? ui.character.animation_preview : ui.character.pixel_demo;
    const bool pixel_demo_changed = (frame.pc_alert_detail || frame.guide_mascot || frame.waiting_mascot || frame.message_mascot || frame.layer == Layer::Mascot || frame.layer == Layer::Animation || frame.layer == Layer::UsageAlarm || frame.layer == Layer::EventCody) &&
        pixel_view.damage.count != 0;
    const bool tilt_changed =
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        frame.tilt_progress != old.tilt_progress;
#else
        false;
#endif
    CODY::DamageRect selected_label_bounds{};
    uint16_t selected_label_offset = UINT16_MAX;
    const bool has_selected_label = frame.layer == Layer::Scene &&
        CODY::onboarding_selected_label_damage(selected_label_bounds, selected_label_offset);
    const bool selected_label_changed = has_selected_label && old.selected_label_offset != selected_label_offset;
    const bool scene_title_moved = frame.layer == Layer::Scene &&
        CODY::scene_title_scroll_offset(ui.state.completed_scene) != CODY::scene_title_scroll_offset(ui.state.scene);
    if (!full && !content_changed && !navigation_changed && !battery_changed && !connection_changed &&
        !connection_activity_changed && !voice_ribbon_changed && !pixel_demo_changed && !status_changed &&
        !selected_label_changed && !scene_title_moved && !mascot_footer_changed &&
        !heading_changed && !carousel_changed && !setup_phase_changed && !startup_animation_changed && !tilt_changed) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        if (admit_voice) LUNASHELL::setVoiceInputRouteAvailable(true);
#endif
        return ESP_OK;
    }

    bool parked = false;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    const bool studio_target = s_studio_identity.scenario_revision[0] != '\0' && studio_frame_matches(frame);
    cody_host_display_stage_studio_identity(studio_target ? &s_studio_identity : nullptr);
#endif
    esp_err_t error = LUNASHELL_display_frame_begin(kFrameBudgetMs, &parked);
    if (error != ESP_OK) {
        old.valid = false;
        return parked ? ESP_ERR_NOT_FINISHED : error;
    }

    const int64_t admitted_at_us = esp_timer_get_time();
    bool native_timeout = false;
    const uint32_t frame_revision = LUNASHELL_display_runtime_content_revision();
    const bool redraw_all = full || frame_revision != revision;
    constexpr auto back_bounds = CODY::UI::lateral_navigation_raster_bounds(CODY::UI::NavigationDirection::Previous);
    constexpr auto next_bounds = CODY::UI::lateral_navigation_raster_bounds(CODY::UI::NavigationDirection::Next);
    auto bounds = redraw_all ? CODY::DamageRect{0, 0, kGeometry.width, kGeometry.height} : CODY::DamageRect{};
    const auto include_damage = [&bounds](CODY::DamageRect changed) {
        if (changed.empty()) return;
        if (bounds.empty()) bounds = changed;
        else bounds = {std::min(bounds.left, changed.left), std::min(bounds.top, changed.top),
            std::max(bounds.right, changed.right), std::max(bounds.bottom, changed.bottom)};
    };
    if (!redraw_all) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (tilt_changed) include_damage(tutorial ? kTutorialTiltBounds : kTiltVectorBounds);
        if (mascot_footer_changed) {
            include_damage(old.mascot_footer.bounds);
            include_damage(mascot_footer.bounds);
        }
#endif
        if (startup_animation_changed) include_damage(startup_animation_bounds);
        if (content_changed) {
            if (frame.layer == Layer::CodexPairingQr && old.layer == frame.layer &&
                same_bounds(old.bottom_action_bounds, view.content.bottom_action_bounds)) {
                // The login URL is fixed. Keep the QR steady while the seconds tick below it.
                include_damage(view.content.bottom_action_bounds);
            } else if (screensaver_readout_revision != 0 && screensaver_readout_revision == old.screensaver_readout_revision &&
                same_bounds(old.content_bounds, view.content.bounds) &&
                same_bounds(old.bottom_action_bounds, view.content.bottom_action_bounds)) {
                include_damage(CODY::screensaver_globe_damage(screensaver));
            } else {
                include_damage(old.content_bounds);
                include_damage(old.bottom_action_bounds);
                include_damage(view.content.bounds);
                include_damage(view.content.bottom_action_bounds);
            }
        }
        if (carousel_changed) include_damage({170, 435, 296, 439});
        if (setup_phase_changed) {
            include_damage(CODY::setup_progress_damage(old.setup_phase));
            include_damage(CODY::setup_progress_damage(setup_phase));
        }
        if (back_changed || (navigation_opacity_changed && frame.layer == Layer::Scene)) {
            include_damage(back_bounds);
        }
        if (next_changed || (navigation_opacity_changed && frame.layer == Layer::Scene)) {
            include_damage(next_bounds);
        }
        if (navigation_opacity_changed && frame.layer == Layer::Scene) {
            include_damage(ui.state.scene.content.bottom_action_bounds);
        }
        if (battery_changed) {
            const auto area = mascot_home ? CODY::ScreenLayout::BatteryNotice::kHomeArea :
                CODY::ScreenLayout::BatteryNotice::kPanel;
            include_damage({area.x, area.y, static_cast<uint16_t>(area.x + area.width),
                static_cast<uint16_t>(area.y + area.height)});
            if (mascot_home) include_damage(view.content.bounds);
        }
        if (connection_changed) include_damage(CODY::kDeviceChromeConnectionBounds);
        if (connection_activity_changed) include_damage(CODY::kConnectionActivityBounds);
        if (status_changed) include_damage(CODY::status_overlay_damage_bounds());
        if (selected_label_changed) include_damage(selected_label_bounds);
        if (heading_changed) {
            include_damage(old.heading_bounds);
            include_damage(heading_bounds);
        }
        if (scene_title_moved) {
            const auto &title = ui.state.scene.title.bounds;
            include_damage({title.x, title.y, static_cast<uint16_t>(title.x + title.width),
                static_cast<uint16_t>(title.y + title.height)});
        }
        if (voice_ribbon_changed) {
            include_damage({CODY::kVoiceRibbonLeft, CODY::kVoiceRibbonDamageTop,
                CODY::kVoiceRibbonLeft + CODY::kVoiceRibbonWidth, CODY::kVoiceRibbonDamageBottom});
        }
    }
    // region: One half-open display rectangle; shares the current frame's DMA lease.
    const auto draw_region = [&](CODY::DamageRect region) {
        const uint16_t left = region.left & ~1U;
        const uint16_t right = (region.right + 1U) & ~1U;
        const uint16_t top = region.top & ~1U;
        const uint16_t bottom = (region.bottom + 1U) & ~1U;
        const uint16_t width = right - left;
        if (!kGeometry.admits_transfer(left, top, right, bottom)) error = ESP_ERR_INVALID_SIZE;
        for (uint16_t row = top; error == ESP_OK && row < bottom;) {
            void *pixels = nullptr;
            size_t capacity = 0;
            error = LUNASHELL_display_frame_buffer(&pixels, &capacity);
            if (error != ESP_OK) {
                native_timeout = error == ESP_ERR_TIMEOUT;
                break;
            }
            // The driver admits rows by full panel width even for a narrow update.
            const size_t max_rows = (capacity / (kGeometry.width * sizeof(uint16_t))) & ~size_t{1};
            if (pixels == nullptr || max_rows == 0 || reinterpret_cast<uintptr_t>(pixels) % alignof(uint16_t) != 0) {
                error = ESP_ERR_INVALID_SIZE;
                break;
            }
            const auto rows = static_cast<uint16_t>(std::min<size_t>(max_rows, bottom - row));
            const CODY2D::Surface strip{static_cast<uint16_t *>(pixels), width, rows, width,
                static_cast<uint32_t>(capacity / sizeof(uint16_t)), CODY2D::Rgb565ByteOrder::ByteSwapped};
            const uint16_t background = themed_panel ? CODY::UI::ElectricBlue::canvas :
                (frame.guide_mascot || frame.message_mascot) ? CODY::Theme::surface_pairing : frame.layer == Layer::Scene ? ui.state.scene.definition->background_rgb565 :
                frame.layer == Layer::Birth ? ui.state.birth_background : 0;
            const auto art = frame.layer == Layer::Scene && !frame.guide_mascot ? CODY::onboarding_artwork() :
                CODY::OnboardingArtwork::None;
            // Full-panel indexed artwork is opaque and completely initializes
            // every admitted tile. Avoid clearing those same pixels first.
            error = art != CODY::OnboardingArtwork::None ? draw_onboarding_art_rows(art, strip, row, left) :
                frame.layer == Layer::Surprise ? ESP_OK : CODY2D::clear(strip, background);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (error == ESP_OK && themed_edge)
                CODY::UI::draw_corner_light(strip, row, left, ui.state.corner_light, background,
                    art == CODY::OnboardingArtwork::None, perimeter_opacity);
#endif
            if (error == ESP_OK && model_background != CODY::ModelBackground::None) {
                // The artwork stays below all model text and inside the content damage bounds.
                error = CODY::draw_model_background_rows(model_background, {177, 270, 112, 112}, strip, row, left);
            }
            if (error == ESP_OK && frame.layer == Layer::Surprise) {
                error = draw_surprise_rows(ui.state.surprise_page, strip, row, left);
            } else if (error == ESP_OK && frame.layer == Layer::Branding) {
                error = CODY::BootBranding::draw_rows(ui.state.branding, ui.state.branding_scratch, ui.state.branding_frame, strip, row);
            } else if (error == ESP_OK && frame.layer == Layer::Birth && ui.state.birth_frame >= kBirthMuseStartFrame) {
                error = CODY::draw_pixel_avatar_rows(ui.character.birth_avatar, {105, 72, 256, 256}, strip, row, left);
                if (error == ESP_OK && ui.state.birth_frame >= kBirthWelcomeFrame) {
                    const auto &welcome = ui.state.birth_welcome;
                    const auto width = CODY::TitleStyleDetail::width(welcome.text.length, welcome.scale);
                    const auto elapsed_us = (ui.state.birth_frame - kBirthWelcomeFrame) * kBirthFrameMs * 1000ULL;
                    error = CODY::draw_styled_title_rows(welcome, strip, row, left, welcome.text.length, false,
                        CODY::styled_title_scroll_offset(width, welcome.bounds.width, elapsed_us));
                }
            } else if (error == ESP_OK && frame.layer == Layer::Scene) {
                if ((frame.pc_alert_detail || frame.guide_mascot || frame.waiting_mascot) && view.content.draw_rows != nullptr) {
                    error = view.content.draw_rows(view.content.state, strip, row, left);
                }
                if (error == ESP_OK) error = CODY::draw_scene_rows(ui.state.scene, strip, row, left, heading_offset,
                    ui_accent);
                if (error == ESP_OK && frame.connection_activity_phase != 0) {
                    error = CODY::draw_connection_activity_rows(frame.connection_activity_phase, strip, row, left);
                }
            } else if (error == ESP_OK) {
                if (frame.message_mascot && frame.message_mascot_content.draw_rows != nullptr)
                    error = frame.message_mascot_content.draw_rows(frame.message_mascot_content.state, strip, row, left);
                if (error == ESP_OK) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                    if (mascot_home) {
                        error = CODY::draw_mascot_page(ui.character.mascot_page, mascot_footer, view.content,
                            !has_power_notice, strip, row, left);
                    } else
#endif
                    if (view.content.draw_rows != nullptr) {
                        error = view.content.draw_rows(view.content.state, strip, row, left);
                    }
                }
                if (error == ESP_OK) {
                    error = CODY::draw_content_heading_rows(view.content, strip, row, left, heading_offset);
                }
            }
            if (error == ESP_OK && frame.layer == Layer::Scene && ui.state.scene.definition->title_visible &&
                (frame.guide_mascot || CODY::onboarding_connection_mascot() == 2)) {
                const auto accent_top = static_cast<uint16_t>(ui.state.scene.title.bounds.y +
                    ui.state.scene.title.bounds.height + 2U);
                const uint16_t mascot_top = frame.guide_mascot ? 113U : 130U;
                if (accent_top + 2U <= mascot_top) error = draw_onboarding_title_accent(strip, row, left, accent_top);
            } else if (error == ESP_OK && frame.message_mascot && view.content.heading.scale != 0) {
                const auto accent_top = static_cast<uint16_t>(view.content.heading.bounds.y +
                    view.content.heading.bounds.height + 2U);
                if (accent_top + 2U <= 134U) error = draw_onboarding_title_accent(strip, row, left, accent_top);
            }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (error == ESP_OK && (!mascot_home || mascot_chrome_visible))
                error = draw_tilt_vector(strip, row, left, frame.tilt_progress, ui_accent,
                    tutorial ? kTutorialTiltBounds : kTiltVectorBounds);
#endif
            if (error == ESP_OK && carousel_count > 1) {
                error = CODY::draw_page_marks(carousel_page, carousel_count, strip, row, left, 435, true);
            }
            if (error == ESP_OK && has_power_notice) {
                error = CODY::draw_device_power_notice(power_notice, strip, row, left);
            }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT || CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (error == ESP_OK && frame.voice_ribbon_at_us != 0) {
                error = CODY::draw_voice_ribbon_rows(strip, row, left, ui.state.voice_ribbon);
            }
#endif
            if (error == ESP_OK && !kStandalonePet && !onboarding_chrome && (allowance != 0 || battery_percent >= 0)) {
                error = CODY::PerimeterRings::draw_rows({allowance, battery_percent}, strip, row, left, qr_view ? qr_opacity : 255);
            }
            if (error == ESP_OK && !themed_edge && onboarding_chrome && (!qr_view || qr_opacity != 0)) {
                error = draw_onboarding_perimeter(strip, row, left, qr_view ? qr_opacity : 255, ui_accent);
            } else if (error == ESP_OK && setup_opacity != 0) {
                error = CODY::draw_setup_progress_rows(setup_phase, setup_opacity, strip, row, left);
            } else if (error == ESP_OK && qr_view && qr_opacity != 0) {
                error = CODY::draw_setup_progress_rows(0, qr_opacity, strip, row, left, false);
            }
            if (error == ESP_OK && frame.layer == Layer::Scene) {
                error = CODY::draw_onboarding_navigation(strip, row, left, opacity, background, wings);
            }
            if (error == ESP_OK && frame.back != Target::None) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                if (frame.layer != Layer::BootMenu) error = CODY::UI::draw_navigation_wing(
                    CODY::UI::lateral_navigation_button(CODY::UI::NavigationDirection::Previous),
                    strip, row, left, 255, *wings);
#else
                error = CODY::UI::draw_navigation_button(
                    CODY::UI::lateral_navigation_button(CODY::UI::NavigationDirection::Previous),
                    strip, row, left, 255, background);
#endif
            }
            if (error == ESP_OK && frame.next != Target::None) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                error = CODY::UI::draw_navigation_wing(
                    CODY::UI::lateral_navigation_button(CODY::UI::NavigationDirection::Next),
                    strip, row, left, 255, *wings);
#else
                error = CODY::UI::draw_navigation_button(
                    CODY::UI::lateral_navigation_button(CODY::UI::NavigationDirection::Next),
                    strip, row, left, 255, background);
#endif
            }
            if (error == ESP_OK && show_status) {
                error = CODY::draw_status_overlay_rows(ui.state.status, status_opacity, background, strip, row, left);
            }
            if (error == ESP_OK && kStandalonePet && (allowance != 0 || empty_quota_visible || battery_percent >= 0))
                error = CODY::PerimeterRings::draw_rows({allowance, battery_percent, empty_quota_visible},
                    strip, row, left, perimeter_opacity);
            // The decorative border would cover the quota track when a current value is shown.
            if (error == ESP_OK && themed_edge && allowance == 0 && !empty_quota_visible &&
                frame.layer != Layer::Counter && frame.layer != Layer::ModelCosts)
                error = draw_onboarding_perimeter(strip, row, left, perimeter_opacity, ui_accent);
            if (error == ESP_OK && pin_visible) draw_counter_pin(strip, row, left);
            if (error == ESP_OK && frame.layer != Layer::Birth && frame.layer != Layer::Surprise && !qr_view)
                error = CODY::draw_device_chrome(chrome, strip, row, left,
                    settings_notice == 1 ? &ui.state.settings_retry_notice :
                    settings_notice == 2 ? &ui.state.settings_music_notice :
                    settings_notice == 4 ? &ui.state.counter_pinned_notice :
                    settings_notice == 5 ? &ui.state.counter_unpinned_notice :
                    settings_notice == 6 ? &ui.state.counter_pin_failed_notice : nullptr);
            if (error == ESP_OK) {
                error = LUNASHELL_display_frame_submit_rgb565(left, row, right, row + rows, pixels);
                native_timeout = error == ESP_ERR_TIMEOUT;
            }
            row += rows;
        }
    };
    if (!bounds.empty() || !pixel_demo_changed) draw_region(bounds);
    if (!redraw_all && pixel_demo_changed) {
        for (size_t i = 0; error == ESP_OK && i < pixel_view.damage.count; ++i) {
            const auto &rect = pixel_view.damage.rectangles[i];
            draw_region({rect.x, rect.y, static_cast<uint16_t>(rect.x + rect.width),
                static_cast<uint16_t>(rect.y + rect.height)});
        }
    }

    const esp_err_t draw_error = error;
    error = LUNASHELL_display_frame_end(error);
    const int64_t retired_at_us = esp_timer_get_time();
    if (error != ESP_OK) {
        old.valid = false;
        if (error == ESP_ERR_TIMEOUT &&
            (draw_error == ESP_OK || (draw_error == ESP_ERR_TIMEOUT && native_timeout))) {
            static_assert(sizeof(LUNASHELL::DisplayFrameSnapshot) <= 128U);
            LUNASHELL::DisplayFrameSnapshot metrics{};
            const auto observation_error = DeviceSnapshotService::instance().readDisplayFrameObservation(metrics);
            if (observation_error == ESP_OK && can_defer_frame_timeout(metrics, draw_error, error,
                    native_timeout, admitted_at_us, retired_at_us)) {
                // Keep the original TIMEOUT in the published metrics. A deferred
                // frame cannot acknowledge Wake/Sleep, play its cue or commit UI state.
                invalidate();
                frame_retry_at_us = esp_timer_get_time() + 100000;
                ESP_LOGW(kTag, "Frame deadline deferred after confirmed DMA drain; full redraw queued");
                return ESP_ERR_NOT_FINISHED;
            }
        }
        return error;
    }
    frame_retry_at_us = 0;
    const bool held_action = ui.state.contact == Target::FirstAction || ui.state.contact == Target::SecondAction;
    bool same_voice_action = false;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (held_action && frame.layer == Layer::Voice && old.layer == Layer::Voice &&
        ui.state.presented_voice_session == ui.model.voice.input.started_at_us) {
        // Sending, waiting and speaking can repaint the same Stop button during one tap.
        // Only preserve the contact when the same visible action still covers both measured points.
        const int slot = ui.state.contact == Target::FirstAction ? 1 : 2;
        same_voice_action = ui.state.pressed_voice_action == ui.state.view.plain.text[slot + 2] &&
            CODY::device_action_at(ui.state.view, ui.state.activity_touch_start) == slot &&
            CODY::device_action_at(ui.state.view, ui.state.activity_touch_last) == slot;
    }
#endif
    if (!old.valid || old.display_revision != frame_revision || old.layer != frame.layer || old.screen != screen ||
        (content_changed &&
         (frame.layer == Layer::CodexBrowser || (held_action && !same_voice_action) ||
          ui.state.contact == Target::VoucherScroll || ui.state.contact == Target::VoucherDismiss))) {
        ui.state.contact = Target::None;
    }
    if ((back_changed && ui.state.contact == old.back) || (next_changed && ui.state.contact == old.next)) {
        ui.state.contact = Target::None;
    }
    if (power_notice.sequence != 0 && ui.state.battery_banner_until_us == 0 &&
        CODY::acknowledge_battery_alert(ui.model.battery, ui.state.battery_banner)) {
        ui.state.battery_banner_until_us = retired_at_us + kBatteryWarningDwellUs;
    }
    // The recorded voice owner alone uses the speaker across the spoken cue, playback and network turn.
    const auto message_symbol = frame.message_mascot && frame.layer != Layer::RecordedVoice
        ? ui.character.pixel_demo.manual_symbol :
        (frame.layer == Layer::Scene && CODY::onboarding_connection_mascot() == 2) ? CODY::MuseSymbol::Sweat : CODY::MuseSymbol::None;
    if (frame.guide_mascot && !CODY::onboarding_muse_setup_active() && (!old.valid || old.layer != Layer::Scene ||
        ui.state.completed_scene.content.control_revision != ui.state.scene.content.control_revision)) {
        const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        voice = &ui.model.voice;
#endif
        const auto visual = CODY::onboarding_guide_visual();
        const auto cue = visual == 3 ? CODY::PetCue::Jump :
            visual == 2 ? CODY::PetCue::Surprise : CODY::PetCue::Tap;
        (void)CODY::play_pet_cue(ui.character.effects, cue, voice);
    }
    if constexpr (kStandalonePet) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (frame.layer == Layer::Scene) CODY::onboarding_muse_frame_presented(ui.state.scene);
#endif
        const bool greeting = frame.layer == Layer::Scene && CODY::onboarding_muse_greeting_active();
        if (!greeting) ui.state.muse_greeting_visible_since_us = -1;
        if (!tutorial) ui.state.tutorial_visible_since_us = -1;
        auto &visible_since_us = tutorial ? ui.state.tutorial_visible_since_us : ui.state.muse_greeting_visible_since_us;
        if ((greeting || tutorial) && visible_since_us < 0) {
            // The physical touch controller timestamps a pending IRQ when read. Consume
            // the contact already on the glass before admitting a new press in the tour or greeting.
            LUNASHELL_touch_point_t contact{};
            const auto result = LUNASHELL_touch_read_point(&contact);
            if (result == ESP_OK) ui.state.pressed = contact.pressed;
            else if (result != ESP_ERR_NOT_FOUND) {
                ESP_LOGW(kTag, "Onboarding touch handoff failed (%s); waiting for release", esp_err_to_name(result));
                ui.state.pressed = true;
            }
            CODY::cancel_onboarding_touch();
            visible_since_us = retired_at_us;
        }
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (frame.layer != Layer::Mascot) {
        ui.character.stroke_started_us = 0;
        ui.state.mascot_tap_at_us = -1;
        ui.state.mascot_status_at_us = -1;
        ui.state.mascot_shake_hint_at_us = -1;
        const auto pet_error = ui.character.pet.advance(retired_at_us, false, nullptr, 0, 0);
        if (pet_error != ESP_OK) ESP_LOGW(kTag, "Pet pause rejected (%s)", esp_err_to_name(pet_error));
    } else if (frame.mascot_speech == MascotSpeech::ShakeHint && mascot_cloud_visible &&
        retired_at_us >= ui.state.mascot_shake_hint_again_us) {
        ui.state.mascot_shake_hint_again_us = next_mascot_shake_hint_us(retired_at_us);
    }
#endif
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (frame.layer == Layer::HomeClock && (!old.valid || old.layer != frame.layer)) {
        ESP_LOGI(kTag, "Rolling clock frame retired: %u ms",
            unsigned((retired_at_us - admitted_at_us) / 1000));
    }
    if (frame.layer == Layer::CodexPairingQr && !ui.state.codex_qr_deadline_us) {
        ui.state.codex_qr_deadline_us = retired_at_us + kPairingQrUs;
        ESP_LOGI(kTag, "Codex QR frame retired");
    }
#endif
    old = {frame.layer, screen, frame_revision, view.content.revision, power_notice.sequence,
        chrome.connection_revision, allowance, battery_percent, opacity, frame.connection_activity_phase,
        frame.statistics_unavailable, frame.back, frame.next, true};
    old.empty_quota_visible = empty_quota_visible;
    old.voucher_bounds = frame.layer == Layer::Dashboard && screen == WidgetScreen::Credits &&
        !frame.statistics_unavailable ? ui.state.view.account.voucher_bounds : CODY2D::Rect{};
    old.voice_ribbon_at_us = frame.voice_ribbon_at_us;
    old.content_bounds = view.content.bounds;
    old.bottom_action_bounds = view.content.bottom_action_bounds;
    old.screensaver_readout_revision = screensaver_readout_revision;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    old.meter_entry_action = frame.meter_entry_action;
    old.mascot_footer = mascot_footer;
    old.recorded_generation = frame.recorded_generation;
    old.tilt_progress = frame.tilt_progress;
    old.mascot_chrome_opacity = mascot_chrome_opacity;
#endif
    old.selected_label_offset = has_selected_label ? selected_label_offset : UINT16_MAX;
    old.page_mark_mask = carousel_mask;
    old.settings_notice = settings_notice;
    old.counter_pin_visible = pin_visible;
    old.setup_phase = setup_phase;
    old.setup_opacity = setup_opacity;
    old.qr_opacity = qr_opacity;
    old.heading_bounds = heading_bounds;
    old.heading_key = key;
    old.heading_started_us = heading_started_us;
    old.heading_offset = heading_offset;
    old.heading_scrolls = heading_scrolls;
    old.model_background = model_background;
    old.message_symbol = message_symbol;
    old.onboarding_chrome = onboarding_chrome;
    old.ui_accent = ui_accent;
    old.battery_charging = power_notice.charging;
    ui.state.retired_status_opacity = status_opacity;
    if (show_status) ui.state.retired_status = ui.state.status;
    // Sleep and other lifecycle handoffs can retire a new layer outside the
    // normal display tick. Drop old cue retries only after that layer is visible.
    if (ui.character.announced_cue_layer != frame.layer) {
        ui.character.presentation_audio = {};
        ui.character.announced_working = false;
        ui.character.working_cue_pending = false;
        ui.character.announced_cue_layer = frame.layer;
    }
    if (frame.layer == Layer::Mascot || frame.pc_alert_detail || frame.guide_mascot ||
        frame.waiting_mascot || frame.message_mascot) {
        CODY::retire_pixel_demo(ui.character.pixel_demo);
    } else {
        CODY::hide_pixel_demo(ui.character.pixel_demo);
    }
    if (frame.layer == Layer::Animation || frame.layer == Layer::UsageAlarm || frame.layer == Layer::EventCody) {
        CODY::retire_pixel_demo(ui.character.animation_preview);
    } else {
        CODY::hide_pixel_demo(ui.character.animation_preview);
    }
    if (frame.layer == Layer::Scene) {
        ui.state.completed_scene = ui.state.scene;
        ui.state.scene_dirty = false;
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (admit_voice) LUNASHELL::setVoiceInputRouteAvailable(true);
#endif
    return ESP_OK;
}

// point: Logical position on the last fully retired page.
// Exception: None.
Target target_at(CODY2D::Point point)
{
    const auto &ui = *s_ui;
    const auto layer = ui.state.retired.layer;
    if (ui.state.retired.back != Target::None &&
        CODY::lateral_navigation_at(point) == CODY::LateralNavigation::Previous) {
        return ui.state.retired.back;
    }
    if (ui.state.retired.next != Target::None &&
        CODY::UI::lateral_navigation_button(CODY::UI::NavigationDirection::Next).contains(point)) {
        return ui.state.retired.next;
    }
    if (layer == Layer::Audio) {
        // The view is mutable during preparation; admit only the last retired revision.
        if (ui.state.audio_view.revision != ui.state.retired.content_revision) return Target::None;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        if (CODY::audio_voice_tools_at(ui.state.audio_view, point)) return Target::VoiceTools;
#endif
        switch (CODY::audio_adjustment_at(ui.state.audio_view, point)) {
        case CODY::AudioAdjustment::VolumeDown: return Target::AudioVolumeDown;
        case CODY::AudioAdjustment::VolumeUp: return Target::AudioVolumeUp;
        case CODY::AudioAdjustment::GainDown: return Target::AudioGainDown;
        case CODY::AudioAdjustment::GainUp: return Target::AudioGainUp;
        case CODY::AudioAdjustment::VolumeMax: return Target::AudioVolumeMax;
        case CODY::AudioAdjustment::GainMax: return Target::AudioGainMax;
        case CODY::AudioAdjustment::ShowSpeaker: return Target::AudioSpeakerPage;
        case CODY::AudioAdjustment::ShowMicrophone: return Target::AudioMicrophonePage;
        case CODY::AudioAdjustment::TestSound: return Target::AudioTestSound;
        case CODY::AudioAdjustment::Record: return Target::AudioRecord;
        case CODY::AudioAdjustment::Stop: return Target::AudioTestStop;
        case CODY::AudioAdjustment::Play: return Target::AudioPlay;
        case CODY::AudioAdjustment::None: break;
        }
        return CODY::audio_close_at(ui.state.audio_view, point) ? Target::AudioClose : Target::None;
    }
    if (layer == Layer::CodexBrowser) {
        return CODY::codex_browser_control_at(ui.state.codex_browser, point).action != CODY::CodexBrowserAction::None
            ? Target::CodexBrowserControl : Target::None;
    }
    if (layer == Layer::CodyNow) {
        return CODY::cody_now_details_at(ui.state.cody_now, point) ? Target::CodyNowDetails : Target::None;
    }
    if (layer == Layer::Events) return Target::EventsGesture;
    if (layer == Layer::VoucherWarning) {
        return CODY::device_action_at(ui.state.view, point) == 1 ? Target::VoucherDismiss : Target::None;
    }
    if (layer == Layer::Dashboard && ui.state.retired.statistics_unavailable) return Target::None;
    if (layer == Layer::Dashboard && ui.state.retired.screen == WidgetScreen::Credits) {
        const auto &bounds = ui.state.retired.voucher_bounds;
        if (point.x >= bounds.x && point.x < bounds.x + bounds.width &&
            point.y >= bounds.y && point.y < bounds.y + bounds.height) return Target::VoucherScroll;
    }
    if (layer == Layer::Dashboard && ui.state.retired.screen == WidgetScreen::TokenHistory &&
        CODY::hit_token_history_interval(ui.state.view.history, point)) return Target::Interval;
    if (layer == Layer::Voice || layer == Layer::VoiceTools || layer == Layer::Diagnostics ||
        (layer == Layer::Dashboard && ui.state.retired.screen == WidgetScreen::Device)) {
        switch (CODY::device_action_at(ui.state.view, point)) {
        case 1: return Target::FirstAction;
        case 2: return Target::SecondAction;
        default: break;
        }
    }
    return Target::None;
}

// ui: Owns the retired Events view, press identity and local navigation.
// Exception: None. Optional selection errors remain visible in the list.
// Returns the actual Back action for a right swipe from an entered inbox.
Target activate_events_gesture(DeviceRuntime &ui)
{
    const int dx = ui.state.activity_touch_last.x - ui.state.activity_touch_start.x;
    const int dy = ui.state.activity_touch_last.y - ui.state.activity_touch_start.y;
    if (std::abs(dx) >= 44 && std::abs(dx) > std::abs(dy)) {
        if (dx < 0) {
            ui.state.activity_page = ActivityPage::CurrentTurn;
            invalidate();
        } else {
            const auto back = notifications_back_target(ui.state);
            if (back != Target::None) return back;
            select_statistics();
        }
        return Target::None;
    }
    const auto &page = ui.state.codex_panel.page;
    if (CODY::UI::VerticalScroll::is_vertical(dx, dy, 34)) {
        const int maximum = CODY::UI::VerticalScroll::limit(page.total, CODY::kNotificationPageSize);
        ui.state.notification_offset = CODY::UI::VerticalScroll::step(page.offset, dy, maximum);
        ui.state.notification_pc_requested = UINT16_MAX;
        ui.state.notification_action_error = ESP_OK;
        invalidate();
        return Target::None;
    }
    if (std::abs(dx) > 16 || std::abs(dy) > 16) return Target::None;
    const int row = CODY::codex_event_row_at(ui.state.activity_touch_last);
    if (ui.state.codex_panel.revision != ui.state.retired.content_revision || row < 0 || row >= page.count ||
        !(page.rows[row].key == ui.state.touched_event) || !page.rows[row].current) return Target::None;
    const auto &event = page.rows[row];
    // Opening and closing the detail leaves the inbox cursor and its parent with this owner.
    const auto error = event.key.origin == CODY::NotificationOrigin::Local ?
        CODY::open_onboarding_local_notification(event.key.local_id) :
        CODY::open_onboarding_notification(event.key.remote_id);
    if (error == ESP_OK && event.key.origin == CODY::NotificationOrigin::Remote)
        CODY::note_device_notification_opened(ui.character.effects, event.key.remote_id);
    ui.state.notification_action_error = error;
    invalidate();
    if (error != ESP_OK) ESP_LOGW(kTag, "Notification open failed (%s)", esp_err_to_name(error));
    return Target::None;
}

// ui: Display owner whose current page will remain behind the BOOT menu.
// origin: Caller-owned position and navigation state to restore later.
void capture_boot_menu_origin(const DeviceRuntime &ui, UiState::MenuOrigin &origin)
{
    origin.third_party = ui.state.third_party_open;
    origin.prices = ui.state.prices_open;
    origin.audio = ui.state.audio_open;
    origin.diagnostics = ui.state.diagnostics;
    origin.settings = ui.state.scene.valid && ui.state.scene.definition->id == CODY::SceneId::MakeItYours;
    if (origin.settings) origin.settings_page = CODY::onboarding_options_page_token();
    origin.home = ui.state.mascot_home;
    origin.about_from_options = ui.state.about_from_options;
    origin.statistics_entry = ui.state.statistics_entry;
    origin.notifications_return_to_statistics = ui.state.notifications_return_to_statistics;
    origin.section = ui.state.boot_section;
    origin.activity = ui.state.activity_page;
    origin.screen = ui.state.widgets.selected_screen;
    origin.info = ui.state.info_page;
    origin.counter_page = ui.state.counter_page;
    origin.browser = ui.state.codex_browser.route;
    origin.destination = ui.state.browser_destination;
}

// ui: UI owner holding the dismissed route.
// origin: Exact underlying page and section, retained before opening this child.
// child: A previously open BOOT child whose own parent remains intact.
// Returns the original settings-route error if that parent cannot yet be restored.
esp_err_t restore_boot_menu_origin(DeviceRuntime &ui, const UiState::MenuOrigin &origin, CODY::BootMenuAction child)
{
    if (origin.settings) {
        const auto error = CODY::return_to_options_page(ui.state.scene, origin.settings_page);
        if (error != ESP_OK) return error;
    }
    ui.state.menu_child = child;
    ui.state.about_from_options = origin.about_from_options;
    ui.state.statistics_entry = origin.statistics_entry;
    ui.state.notifications_return_to_statistics = origin.notifications_return_to_statistics;
    ui.state.third_party_open = origin.third_party;
    ui.state.prices_open = origin.prices;
    ui.state.audio_open = origin.audio;
    ui.state.diagnostics = origin.diagnostics;
    ui.state.boot_section = origin.section;
    ui.state.mascot_home = origin.home;
    ui.state.activity_page = origin.activity;
    ui.state.widgets.selected_screen = origin.screen;
    ui.state.info_page = origin.info;
    ui.state.counter_page = origin.counter_page;
    ui.state.codex_browser.route = origin.browser;
    ui.state.browser_destination = origin.destination;
    ui.state.boot_menu_open = true;
    invalidate();
    return ESP_OK;
}

esp_err_t return_to_boot_menu(DeviceRuntime &ui)
{
    return restore_boot_menu_origin(ui, ui.state.menu_origin, CODY::BootMenuAction::None);
}

// target: Released control admitted on the same complete frame.
// Exception: Returns a real voice transport admission error.
esp_err_t activate(Target target)
{
    auto &ui = *s_ui;
    const auto layer = ui.state.retired.layer;
    if (target == Target::EventsGesture && layer == Layer::Events) {
        target = activate_events_gesture(ui);
        if (target == Target::None) return ESP_OK;
    }
    if (target == Target::ThirdPartyBack) {
        ui.state.third_party_open = false;
        invalidate();
        return ESP_OK;
    }
    const bool first_menu_about = layer == Layer::Dashboard && ui.state.menu_child == CODY::BootMenuAction::About &&
        ui.state.about_from_options && ui.state.widgets.selected_screen == WidgetScreen::About &&
        ui.state.info_page == CODY::InfoPage::System;
    if (target == Target::ReturnToBootMenu || (target == Target::Previous && first_menu_about)) {
        return return_to_boot_menu(ui);
    }
    if (target == Target::NotificationsBackToStatistics && layer == Layer::Events) {
        ui.state.notifications_return_to_statistics = false;
        ui.state.activity_page = ActivityPage::Statistics;
        // The existing selected widget and its page were retained while reading.
        ui.state.statistics_entry = false;
        invalidate();
        return ESP_OK;
    }
    if (target == Target::CodexBrowserBack) {
        const bool entered_from_boot = ui.state.menu_child == CODY::BootMenuAction::Codex;
        if (layer == Layer::CodexBrowser || layer == Layer::CodyNow) {
            if (entered_from_boot && ui.state.codex_browser.route == CODY::CodexBrowserRoute::Hub) {
                const auto previous = ui.state.codex_previous_menu_child;
                if (previous == CODY::BootMenuAction::None) return return_to_boot_menu(ui);
                const auto error = restore_boot_menu_origin(ui, ui.state.codex_menu_origin, previous);
                if (error == ESP_OK) ui.state.codex_previous_menu_child = CODY::BootMenuAction::None;
                return error;
            }
            CODY::back_codex_browser(ui.state.codex_browser);
        } else if (entered_from_boot) {
            // A child's parent is the retained browser page over the same companion scene.
            ui.state.browser_destination = CODY::CodexBrowserDestination::None;
            ui.state.codex_browser.refresh_at_us = 0;
        } else {
            const auto error = CODY::return_to_options_tools(ui.state.scene);
            if (error != ESP_OK) return error;
            if (!CODY::onboarding_codex_tools_active()) return ESP_OK;
            const auto origin = ui.state.browser_destination;
            ui.state.browser_destination = CODY::CodexBrowserDestination::None;
            if ((origin == CODY::CodexBrowserDestination::Events &&
                 ui.state.codex_browser.route != CODY::CodexBrowserRoute::Closed) ||
                (origin == CODY::CodexBrowserDestination::CurrentTurn &&
                 (ui.state.codex_browser.route == CODY::CodexBrowserRoute::Turns ||
                  ui.state.codex_browser.route == CODY::CodexBrowserRoute::CodyNow))) {
                ui.state.codex_browser.refresh_at_us = 0;
            } else {
                CODY::open_codex_browser(ui.state.codex_browser);
            }
        }
        invalidate();
    } else if (target == Target::CodyNowDetails && layer == Layer::CodyNow) {
        const auto &view = ui.state.cody_now;
        if (!CODY::cody_now_details_at(view, ui.state.activity_touch_start) ||
            !CODY::cody_now_details_at(view, ui.state.activity_touch_last)) return ESP_OK;
        if (!CODY::onboarding_dashboard_active()) {
            const auto error = CODY::open_device_dashboard(ui.state.scene);
            if (error == ESP_ERR_NOT_FINISHED) return ESP_OK;
            if (error != ESP_OK) return error;
        }
        ui.state.browser_destination = CODY::CodexBrowserDestination::CurrentTurn;
        ui.state.activity_page = ActivityPage::CurrentTurn;
        ui.state.activity_navigation_sound_pending = true;
        invalidate();
    } else if (target == Target::CodexBrowserControl && layer == Layer::CodexBrowser) {
        const auto start = CODY::codex_browser_control_at(ui.state.codex_browser, ui.state.activity_touch_start);
        const auto end = CODY::codex_browser_control_at(ui.state.codex_browser, ui.state.activity_touch_last);
        if (start.action == CODY::CodexBrowserAction::None || !(start == end)) return ESP_OK;
        const bool questions_to_events = ui.state.codex_browser.route == CODY::CodexBrowserRoute::PendingQuestions &&
            start.action == CODY::CodexBrowserAction::Events;
        const auto destination = CODY::activate_codex_browser(ui.state.codex_browser, start);
        if (destination != CODY::CodexBrowserDestination::None) {
            if (!CODY::onboarding_dashboard_active()) {
                const auto error = CODY::open_device_dashboard(ui.state.scene);
                if (error == ESP_ERR_NOT_FINISHED) return ESP_OK;
                if (error != ESP_OK) return error;
            }
            ui.state.browser_destination = destination;
            if (destination == CODY::CodexBrowserDestination::Statistics) {
                select_statistics();
            } else if (destination == CODY::CodexBrowserDestination::CurrentTurn) {
                ui.state.activity_page = ActivityPage::CurrentTurn;
                ui.state.activity_navigation_sound_pending = true;
            } else {
                ui.state.notifications_return_to_statistics = false;
                ui.state.activity_page = ActivityPage::Events;
                ui.state.questions_navigation_sound_pending = questions_to_events;
            }
        }
        invalidate();
    } else if (target == Target::ActivityBack) {
        ui.state.activity_page = ActivityPage::Events;
        invalidate();
    } else if (target == Target::CounterNextPage && layer == Layer::Counter) {
        ui.state.counter_page = adjacent_counter_page(ui.state.counter_page, ui.state.counter_mask,
            WidgetStep::Next, false);
        invalidate();
    } else if (layer == Layer::VoucherWarning) {
        if (target == Target::VoucherDismiss) {
            CODY::dismiss_device_voucher_warning(ui.model);
            invalidate();
        }
    } else if (target == Target::VoucherScroll) {
        const int dx = ui.state.voucher_touch_last.x - ui.state.voucher_touch_start.x;
        const int dy = ui.state.voucher_touch_last.y - ui.state.voucher_touch_start.y;
        if (CODY::UI::VerticalScroll::is_vertical(dx, dy, 32)) {
            CODY::step_device_voucher(ui.model.vouchers, ui.state.voucher_first_row, dy < 0 ? WidgetStep::Next : WidgetStep::Previous);
        }
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    else if (layer == Layer::VoiceTools) {
        if (target == Target::AudioClose) {
            ui.state.voice_tools_open = false;
        } else if (target == Target::FirstAction || target == Target::SecondAction) {
            using Mode = LUNASHELL::VoiceInputMode;
            const Mode mode = target == Target::FirstAction ? Mode::Ask : Mode::Live;
            ui.state.voice_tools_open = false;
            ui.state.audio_open = false;
            s_requested_voice_mode.store(mode, std::memory_order_release);
            s_boot_voice_requested_at_us.store(esp_timer_get_time(), std::memory_order_release);
            s_boot_voice_requested.store(true, std::memory_order_release);
        }
        invalidate();
    }
#endif
    else if (layer == Layer::Audio) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (target == Target::AudioTestSound || target == Target::AudioRecord ||
            target == Target::AudioTestStop || target == Target::AudioPlay) {
            if (target_at(ui.state.activity_touch_last) != target) return ESP_OK;
            if (target == Target::AudioTestStop) CODY::stop_audio_test();
            else CODY::start_audio_test(target == Target::AudioTestSound ? CODY::AudioTestPhase::Chime :
                target == Target::AudioRecord ? CODY::AudioTestPhase::Recording : CODY::AudioTestPhase::Playing);
            invalidate();
            return ESP_OK;
        }
        if (target == Target::AudioClose || target == Target::AudioSpeakerPage ||
            target == Target::AudioMicrophonePage || target == Target::VoiceTools) CODY::stop_audio_test();
#endif
        if (target == Target::VoiceTools) {
            ui.state.voice_tools_open = true;
            invalidate();
        } else if (target == Target::AudioClose) {
            ui.state.audio_open = false;
            invalidate();
        } else if (target == Target::AudioSpeakerPage || target == Target::AudioMicrophonePage) {
            ui.state.audio_page = target == Target::AudioSpeakerPage ? CODY::AudioPage::Speaker : CODY::AudioPage::Microphone;
            invalidate();
        } else if (target == Target::AudioVolumeDown || target == Target::AudioVolumeUp ||
                   target == Target::AudioGainDown || target == Target::AudioGainUp ||
                   target == Target::AudioVolumeMax || target == Target::AudioGainMax) {
            // A control may have become disabled while the finger was held.
            if (target_at(ui.state.activity_touch_last) != target) return ESP_OK;
            const bool volume = target == Target::AudioVolumeDown || target == Target::AudioVolumeUp ||
                target == Target::AudioVolumeMax;
            const bool increase = target == Target::AudioVolumeUp || target == Target::AudioGainUp;
            const bool use_maximum = target == Target::AudioVolumeMax || target == Target::AudioGainMax;
            const uint32_t current = volume ? ui.state.audio_view.playback_volume : ui.state.audio_view.microphone_gain;
            const uint32_t step = volume ? (kStandalonePet ? 5U : 10U) : 3U;
            const uint32_t maximum = volume ? LUNASHELL::kSpeakerVolumeMax : LUNASHELL::kMicrophoneGainMax;
            const uint32_t next = use_maximum ? maximum : increase ? std::min(maximum, current + step) :
                current < step ? 0U : current - step;
            const auto preference = volume ? CODY::PreferenceId::PlaybackVolume : CODY::PreferenceId::MicrophoneGain;
            const auto error = CODY::request_audio_preference(preference, next);
            ui.state.audio_setting_error = error;
            ui.state.audio_setting_pending = error == ESP_OK;
            if (error != ESP_OK) ESP_LOGW(kTag, "Audio setting admission failed (%s)", esp_err_to_name(error));
            invalidate();
        }
    } else if (layer == Layer::AboutLink) {
        ui.state.info_page = CODY::InfoPage::VibeWare;
        invalidate();
    } else if (target == Target::Previous || target == Target::Next) {
        if (target == Target::Previous && ui.state.about_from_options &&
            ui.state.widgets.selected_screen == WidgetScreen::About && ui.state.info_page == CODY::InfoPage::System) {
            const auto error = CODY::return_to_options_device(ui.state.scene);
            if (error != ESP_OK) return error;
            ui.state.about_from_options = false;
            invalidate();
            return ESP_OK;
        }
        const auto step = target == Target::Previous ? WidgetStep::Previous : WidgetStep::Next;
        if (kStandalonePet && ui.state.widgets.selected_screen == WidgetScreen::About) return ESP_OK;
        const bool info_changed = ui.state.widgets.selected_screen == WidgetScreen::About &&
            CODY::step_info_page(ui.state.info_page, step);
        if (!info_changed) {
            const auto page = CODY::next_visible_widget(ui.state.available_statistics, ui.state.widgets.selected_screen, step);
            if (page) {
                CODY::select_widget_screen(ui.state.widgets, *page);
                ui.state.info_page = CODY::InfoPage::System;
            }
        }
        invalidate();
    } else if (target == Target::Interval) {
        using Interval = CODY::TokenHistoryInterval;
        switch (ui.state.interval) {
        case Interval::OneHour: ui.state.interval = Interval::FiveHours; break;
        case Interval::FiveHours: ui.state.interval = Interval::TwentyFourHours; break;
        case Interval::TwentyFourHours: ui.state.interval = Interval::OneHour; break;
        }
        invalidate();
    } else if (layer == Layer::Diagnostics) {
        ui.state.diagnostics = false;
        invalidate();
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    else if (layer == Layer::Voice) {
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
        LUNASHELL::VoiceInputPhase studio_phase{};
        if (studio_voice_phase(studio_phase)) return ESP_ERR_NOT_SUPPORTED;
#endif
        bool accepted = false;
        const auto phase = ui.model.voice.input.phase;
        const bool send = target == Target::FirstAction && phase == VoicePhase::Listening;
        const bool interrupt = target == Target::SecondAction && phase == VoicePhase::Listening &&
            ui.model.voice.input.mode == LUNASHELL::VoiceInputMode::Live && ui.model.voice.input.reply_playing;
        const auto error = interrupt ? LUNASHELL::interruptVoiceReply(ui.state.presented_voice_session) :
            send ? LUNASHELL::finishVoiceInput(ui.state.presented_voice_session, accepted) :
            LUNASHELL::cancelVoiceInput(ui.state.presented_voice_session, accepted);
        if (error != ESP_OK) ESP_LOGW(kTag, "Voice action failed (%s)", esp_err_to_name(error));
    }
#endif
    return ESP_OK;
}

// ui: Retained audio state owned by the display worker.
// Exception: None; optional audio outcomes remain with the effects owner.
void play_touch_cue(DeviceRuntime &ui)
{
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    voice = &ui.model.voice;
#endif
    if (ui.state.retired.layer == Layer::Scene && CODY::onboarding_keyboard_active()) {
        CODY::play_device_key_cue(ui.character.effects, voice);
    } else {
        CODY::play_device_tap_cue(ui.character.effects, voice);
    }
}

// ui: Display-owned effects and the current canonical voice observation.
// Exception: None; optional audio outcomes remain with the effects owner.
void play_preference_cue(DeviceRuntime &ui)
{
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    voice = &ui.model.voice;
#endif
    CODY::play_device_preference_cue(ui.character.effects, voice);
}

// ui: Display-owned effects and current voice state for a confirmed bookmark.
// Exception: None; optional audio outcomes remain with the effects owner.
void play_bookmark_cue(DeviceRuntime &ui)
{
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    voice = &ui.model.voice;
#endif
    CODY::play_device_bookmark_cue(ui.character.effects, voice);
}

// ui: Display-owned effects for navigation to the authenticated events list.
// Exception: None; optional audio outcomes remain with the effects owner.
void play_questions_cue(DeviceRuntime &ui)
{
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    voice = &ui.model.voice;
#endif
    CODY::play_device_questions_cue(ui.character.effects, voice);
}

// ui: Display-owned effects for navigation to the PC-followed activity.
// Exception: None; optional audio outcomes remain with the effects owner.
void play_activity_cue(DeviceRuntime &ui)
{
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    voice = &ui.model.voice;
#endif
    CODY::play_device_activity_cue(ui.character.effects, voice);
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// ui: Sole display owner holding the current pet and the retired portrait geometry.
// point: Last physical coordinate measured while this finger was down.
// sample: Acquired contact with its original timestamp; a release has no new position.
// pressed_edge: True only for a new contact on the already-visible Home.
// Exception: Failed care events are logged and never stop the display worker.
void observe_home_caress(DeviceRuntime &ui, CODY2D::Point point, const LUNASHELL_touch_point_t &sample, bool pressed_edge)
{
    auto &character = ui.character;
    const auto &frame = ui.state.retired;
    if (!sample.pressed || frame.battery_sequence != 0 || frame.battery_charging ||
        target_at(point) != Target::None || !CODY::pixel_demo_head_at(character.pixel_demo, point)) {
        character.stroke_started_us = 0;
        return;
    }
    const auto at_us = sample.sample_timestamp_us;
    if (pressed_edge) {
        character.pet.touch(at_us);
        character.stroke_started_us = at_us;
        character.stroke_sample_us = at_us;
        character.stroke_origin = point;
        character.stroke_revision = frame.display_revision;
        character.stroke_rotation = ui.model.motion.rendering_rotation_degrees;
        return;
    }
    if (character.stroke_started_us <= 0 || at_us == character.stroke_sample_us) return;
    const auto elapsed = at_us - character.stroke_started_us;
    if (at_us < character.stroke_sample_us || at_us - character.stroke_sample_us > 250000 ||
        elapsed > 1500000 || frame.display_revision != character.stroke_revision ||
        ui.model.motion.rendering_rotation_degrees != character.stroke_rotation) {
        character.stroke_started_us = 0;
        return;
    }
    character.stroke_sample_us = at_us;
    const int dx = point.x - character.stroke_origin.x;
    const int dy = point.y - character.stroke_origin.y;
    // Four native art cells distinguish a stroke from tap jitter at any viewport scale.
    const int distance = 4 * character.pixel_demo.retired_viewport.width / CODY::kPixelAvatarGridSize;
    if (elapsed >= 80000 && dx * dx + dy * dy >= distance * distance) {
        character.stroke_started_us = 0;
        const auto result = character.pet.caress(at_us);
        if (result != ESP_OK) ESP_LOGW(kTag, "Pet stroke rejected (%s)", esp_err_to_name(result));
    }
}
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// voice: Display owner of the current conversation and optional unsent draft.
// Exception: None. Interrupt microphone and speaker work while retaining an unsent draft.
void suspend_recorded_voice_ui(RecordedVoiceUi &voice)
{
    voice.home_action_pressed = false;
    capture_recorded_voice(voice);
    if (voice.view.phase == RecordedPhase::Previewing)
        (void)CODY::stop_recorded_voice(voice.view.generation);
    else if (voice.view.phase == RecordedPhase::Recording || voice.view.phase == RecordedPhase::Introducing ||
        voice.view.phase == RecordedPhase::Sending || voice.view.phase == RecordedPhase::Transcribing ||
        voice.view.phase == RecordedPhase::Speaking || voice.view.phase == RecordedPhase::LiveConnecting ||
        voice.view.phase == RecordedPhase::Live)
        CODY::cancel_recorded_voice(voice.view.generation);
    CODY::arm_recorded_voice_wake(false);
    voice.home_live_pressed = false;
    voice.contact = RecordedAction::None;
    close_recorded_editor(voice);
}

// ui: Display owner of the visible Mascot and recorded voice state.
// mode: Requested new conversation from a visible Mascot control.
// Exception: Preserves source errors and declines admission after a connection change.
void begin_recorded_ui(DeviceRuntime &ui, RecordedMode mode)
{
    if (!standalone_codex_available_now()) return;
    auto &voice = ui.character.recorded_voice;
    voice.local_error = CODY::begin_recorded_voice(mode);
    capture_recorded_voice(voice);
    ui.character.stroke_started_us = 0;
    recorded_ui_changed(voice);
    invalidate();
}

// ui: Display owner of the current foreground voice generation.
// action: Control admitted from the retired frame.
// Exception: Preserves errors from recorded voice services in the current view.
void activate_recorded_voice(DeviceRuntime &ui, RecordedAction action)
{
    auto &voice = ui.character.recorded_voice;
    const auto generation = voice.view.generation;
    voice.local_error = ESP_OK;
    switch (action) {
    case RecordedAction::Back:
    case RecordedAction::EndLive:
    case RecordedAction::CancelReply:
        CODY::cancel_recorded_voice(generation);
        break;
    case RecordedAction::Interrupt:
        // An acoustic interruption may already have retired this rendered action.
        (void)CODY::interrupt_live_reply(generation);
        break;
    case RecordedAction::Stop: voice.local_error = CODY::stop_recorded_voice(generation); break;
    case RecordedAction::Listen: voice.local_error = CODY::play_recorded_voice(generation); break;
    case RecordedAction::Transcribe: voice.local_error = CODY::transcribe_recorded_voice(generation); break;
    case RecordedAction::Send: voice.local_error = CODY::send_recorded_voice(generation); break;
    case RecordedAction::Edit: {
        voice.append_note = !recorded_editable_text(voice.view.text);
        const auto size = std::strlen(voice.view.text);
        const auto available = static_cast<uint8_t>(voice.append_note
            ? std::min<size_t>(sizeof(voice.view.text) - size - 2, CODY::kTextEntryCapacity) : CODY::kTextEntryCapacity);
        voice.local_error = CODY::begin_text_entry(voice.entry, available);
        if (voice.local_error == ESP_OK && !voice.append_note)
            voice.local_error = CODY::set_text_entry_text(voice.entry, voice.view.text);
        voice.editing = voice.local_error == ESP_OK;
        voice.entry_problem = false;
        voice.entry_touch = {};
        break;
    }
    case RecordedAction::Previous:
        if (voice.page > 0) voice.page_offset = voice.page_starts[--voice.page];
        break;
    case RecordedAction::Next:
        if (voice.next_offset != 0 && voice.page + 1U < voice.page_starts.size()) {
            voice.page_offset = voice.next_offset;
            voice.page_starts[++voice.page] = voice.page_offset;
        }
        break;
    default: return;
    }
    capture_recorded_voice(voice);
    recorded_ui_changed(voice);
    invalidate();
}

// ui: Display owner of the retired screen and the active contact.
// point: Logical location last measured while pressed.
// sample: Current physical contact state.
// pressed_edge: Starts a new contact only against a retired content revision.
// Exception: None. A stable stop action can cross content updates within the same generation.
void recorded_voice_touch(DeviceRuntime &ui, CODY2D::Point point,
    const LUNASHELL_touch_point_t &sample, bool pressed_edge)
{
    auto &voice = ui.character.recorded_voice;
    const auto &retired = ui.state.retired;
    const bool held_stop = !pressed_edge && recorded_stop_persists(voice.contact, voice.view.phase);
    if (retired.recorded_generation != voice.view.generation ||
        (!held_stop && retired.content_revision != voice.revision)) {
        voice.contact = RecordedAction::None;
        voice.entry_touch = {};
        return;
    }
    if (voice.editing) {
        CODY::TextEntryResult result{};
        bool consumed = false;
        const auto error = CODY::handle_text_entry_touch(voice.entry_touch, voice.entry, point,
            sample.pressed, pressed_edge, ui.model.motion.rendering_rotation_degrees, result, consumed);
        if (error != ESP_OK || result == CODY::TextEntryResult::None) return;
        if (result == CODY::TextEntryResult::Submit) {
            if (voice.entry.length == 0) voice.entry_problem = true;
            else {
                char approved[CODY::kRecordedVoiceTextCapacity]{};
                if (voice.append_note) {
                    const size_t prefix = std::strlen(voice.view.text);
                    std::memcpy(approved, voice.view.text, prefix);
                    approved[prefix] = '\n';
                    std::memcpy(approved + prefix + 1, voice.entry.text, voice.entry.length + 1);
                } else {
                    std::memcpy(approved, voice.entry.text, voice.entry.length + 1);
                }
                voice.local_error = CODY::edit_recorded_voice(voice.view.generation, approved);
                result = CODY::TextEntryResult::Cancel;
            }
        }
        if (result == CODY::TextEntryResult::Cancel) close_recorded_editor(voice);
        if (result == CODY::TextEntryResult::Changed) voice.entry_problem = false;
        if (result != CODY::TextEntryResult::Full) {
            capture_recorded_voice(voice);
            recorded_ui_changed(voice);
            invalidate();
        }
        return;
    }

    const auto action = CODY::UI::action_at(recorded_voice_buttons(voice), point);
    if (pressed_edge) {
        voice.contact = action;
        voice.contact_generation = retired.recorded_generation;
        voice.contact_revision = retired.content_revision;
        voice.contact_rotation = ui.model.motion.rendering_rotation_degrees;
    }
    if (voice.contact != action || voice.contact_generation != retired.recorded_generation ||
        voice.contact_rotation != ui.model.motion.rendering_rotation_degrees ||
        (!held_stop && voice.contact_revision != retired.content_revision)) voice.contact = RecordedAction::None;
    if (!sample.pressed) {
        const auto selected = voice.contact;
        voice.contact = RecordedAction::None;
        if (selected != RecordedAction::None) activate_recorded_voice(ui, selected);
    }
}
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// ui: Display owner of the last visible prompt.
// point: Press or release position in logical coordinates.
// Exception: None. Empty space cannot confirm a replacement or change modes.
CodexPairingTap pairing_touch_at(const DeviceRuntime &ui, CODY2D::Point point)
{
    using Action = CodexPairingTap;
    using Layout = CODY::DeviceMessageLayout;
    const auto &state = ui.state;
    const int target = CODY::device_action_at(state.view, point);
    const auto login = CODY::read_codex_pairing();
    switch (state.view.plain.layout) {
    case Layout::CodexChoice:
        if (state.codex_pairing_step == PairingStep::ConfirmReplace)
            return target == 1 ? Action::Menu : target == 2 ? Action::Replace : Action::None;
        if (target == 2) return Action::Later;
        if (target != 1) return Action::None;
        if (state.codex_pairing_step == PairingStep::OfferMeter) return state.retired.meter_entry_action;
        return state.codex_pairing_step == PairingStep::NeedWifi ? Action::Wifi : Action::Start;
    case Layout::CodexPairingIntro:
        if (!login.pairing_pending()) return Action::None;
        return target == 2 ? Action::Later : Action::ShowQr;
    case Layout::CodexPairingQr:
        return Action::ShowCode;
    case Layout::CodexPairingCode:
        if (!login.pairing_pending()) return Action::None;
        return target == 1 ? Action::Done : target == 2 ? Action::ShowQr :
            target == 3 ? Action::Menu : Action::None;
    case Layout::CodexPairingStatus:
        if (login.phase == CODY::CodexPairingPhase::Requesting) return Action::None;
        if (login.phase == CODY::CodexPairingPhase::AwaitingPhone && state.codex_pairing_error == ESP_OK)
            return Action::ShowCode;
        if (login.phase == CODY::CodexPairingPhase::Linked && state.pairing_origin == PairingOrigin::Meter &&
            state.codex_pairing_error == ESP_OK) return Action::OpenMeter;
        return Action::Menu;
    default: return Action::None;
    }
}

// ui: Display owner whose source route must survive until Wi-Fi setup finishes.
// destination: Resume the meter, the approved pairing wizard or the main menu.
// Exception: A rejected setup leaves the current controls usable.
void start_wifi_setup(DeviceRuntime &ui, WifiReturn destination)
{
    const auto error = CODY::open_wifi_setup_from_home(ui.state.scene);
    if (error != ESP_OK) {
        ESP_LOGW(kTag, "Wi-Fi setup unavailable (%s)", esp_err_to_name(error));
        return;
    }
    ui.state.boot_menu_open = false;
    ui.state.codex_pairing_open = false;
    ui.state.wifi_return = destination;
    invalidate();
}
#endif

// No parameters: read touch and dispatch it only to the retired visible route.
// Exception: Returns a mandatory input acquisition or route error.
// Pet delivery is optional for display operation; its failure remains in dashboard.pet.
esp_err_t sample_touch()
{
    auto &ui = *s_ui;
    LUNASHELL_touch_point_t sample{};
    const esp_err_t read = LUNASHELL_touch_read_point(&sample);
    if (read == ESP_ERR_NOT_FOUND) return ESP_OK;
    const bool tutorial = CODY::onboarding_standalone_tutorial_active();
    const bool greeting = CODY::onboarding_muse_greeting_active();
    if (read == ESP_ERR_INVALID_RESPONSE || read == ESP_ERR_TIMEOUT) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        ui.character.recorded_voice.home_action_pressed = false;
        ui.character.recorded_voice.home_live_pressed = false;
        ui.character.recorded_voice.contact = RecordedAction::None;
        ui.character.recorded_voice.entry_touch = {};
        ui.state.status_press_at_us = -1;
#endif
        CODY::cancel_onboarding_touch();
        ui.state.pressed = greeting || tutorial ||
            (kStandalonePet && ui.state.retired.valid && ui.state.retired.layer == Layer::Mascot);
        ui.state.home_swipe_active = false;
        ui.state.qr_touch_active = false;
        invalidate();
        return ESP_OK;
    }
    if (read != ESP_OK) return read;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM) && CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    // Drain static-inspection touches without admitting navigation or services.
    LUNASHELL::VoiceInputPhase studio_phase{};
    if (studio_voice_phase(studio_phase)) {
        ui.state.pressed = false;
        return ESP_OK;
    }
#endif
    const auto visible_since_us = tutorial ? ui.state.tutorial_visible_since_us : ui.state.muse_greeting_visible_since_us;
    if ((greeting || tutorial) && (visible_since_us < 0 || sample.sample_timestamp_us < visible_since_us)) {
        ui.state.pressed = sample.pressed;
        CODY::cancel_onboarding_touch();
        return ESP_OK;
    }
    const bool was_pressed = ui.state.pressed;
    if (!sample.pressed && !was_pressed) return ESP_OK;
    const bool pressed_edge = sample.pressed && !was_pressed;
    ui.state.pressed = sample.pressed;
    // The contact can reveal chrome even while a new route or orientation
    // is awaiting its first frame. Action dispatch still uses the retired frame.
    if (sample.pressed || was_pressed) {
        const int64_t touch_at_us = esp_timer_get_time();
        ui.state.navigation.interact(touch_at_us);
        ui.state.screensaver_last_touch_us = touch_at_us;
        ui.state.idle_applied = false;
    }
    // The touch controller supplies coordinates only while pressed. A release
    // belongs to the last measured position, including the end of a drag.
    if (sample.pressed)
        ui.state.last_pressed_point = {static_cast<int16_t>(sample.x), static_cast<int16_t>(sample.y)};
    const CODY2D::Point point = ui.state.last_pressed_point;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const int64_t status_touch_at_us = esp_timer_get_time();
    if (pressed_edge) {
        ui.state.status_press_at_us = status_touch_at_us;
        ui.state.status_press_start = point;
        ui.state.status_press_mascot = ui.state.retired.valid && ui.state.retired.layer == Layer::Mascot;
    } else if (ui.state.status_press_at_us >= 0) {
        const int dx = point.x - ui.state.status_press_start.x;
        const int dy = point.y - ui.state.status_press_start.y;
        if (dx * dx + dy * dy >= 12 * 12 || status_touch_at_us - ui.state.status_press_at_us > 600000)
            ui.state.status_press_at_us = -1;
        if (!sample.pressed && ui.state.status_press_at_us >= 0) {
            const auto &retired = ui.state.retired;
            if (ui.state.status_press_mascot) {
                if (retired.valid && retired.layer == Layer::Mascot &&
                    retired.display_revision == LUNASHELL_display_runtime_content_revision()) {
                    ui.state.mascot_shake_hint_at_us = -1;
                    ui.state.mascot_tap_at_us = status_touch_at_us;
                    const int64_t status_age = status_touch_at_us - ui.state.mascot_status_at_us;
                    const bool status_resting = ui.state.mascot_status_at_us >= 0 &&
                        status_age >= kMascotStatusDurationUs &&
                        status_age < kMascotStatusDurationUs + kMascotStatusRestUs;
                    // A tap can still reveal voice controls while the indicators rest.
                    if (!status_resting) {
                        ui.state.mascot_status_start_opacity = retired.mascot_chrome_opacity;
                        ui.state.mascot_status_at_us = status_touch_at_us;
                    }
                }
            } else {
                reveal_standalone_status(ui, status_touch_at_us);
            }
            ui.state.status_press_at_us = -1;
        }
    }
    if (ui.state.codex_pairing_open) {
        const auto &retired = ui.state.retired;
        if (!retired.valid || (retired.layer != Layer::CodexPairing && retired.layer != Layer::CodexPairingQr) ||
            retired.display_revision != LUNASHELL_display_runtime_content_revision()) {
            ui.state.codex_pairing_contact = CodexPairingTap::None;
            return ESP_OK;
        }
        if (pressed_edge) {
            ui.state.codex_pairing_contact = pairing_touch_at(ui, point);
            ui.state.codex_pairing_revision = retired.content_revision;
            ui.state.codex_pairing_start = point;
        } else if (!sample.pressed) {
            const auto action = ui.state.codex_pairing_contact;
            ui.state.codex_pairing_contact = CodexPairingTap::None;
            const int dx = point.x - ui.state.codex_pairing_start.x;
            const int dy = point.y - ui.state.codex_pairing_start.y;
            // A countdown tick can retire between press and release without changing the QR action.
            const bool on_qr = action == CodexPairingTap::ShowCode && retired.layer == Layer::CodexPairingQr;
            const bool swipe_to_code = on_qr && dx >= 48 && dx > 2 * std::abs(dy);
            if (action == CodexPairingTap::None || (!on_qr && ui.state.codex_pairing_revision != retired.content_revision) ||
                (!swipe_to_code && dx * dx + dy * dy > 12 * 12)) return ESP_OK;
            if (action != pairing_touch_at(ui, point)) return ESP_OK;
            if (action == CodexPairingTap::ShowCode) {
                ui.state.codex_pairing_step = PairingStep::Code;
            } else if (action == CodexPairingTap::Done) {
                ui.state.codex_pairing_step = PairingStep::Waiting;
            } else if (action == CodexPairingTap::OpenMeter) {
                select_home_mode(ui, CODY::HomeMode::Meter);
            } else if (action == CodexPairingTap::MeterWifi) {
                start_wifi_setup(ui, WifiReturn::Meter);
                return ESP_OK;
            } else if (action == CodexPairingTap::CheckMeter) {
                const auto error = CODY::refresh_codex_meter();
                if (error != ESP_OK) ESP_LOGW(kTag, "Meter connection retry failed (%s)", esp_err_to_name(error));
            } else if (action == CodexPairingTap::Wifi && !standalone_wifi_ready(ui)) {
                start_wifi_setup(ui, WifiReturn::Pairing);
                return ESP_OK;
            } else if (action == CodexPairingTap::Start || action == CodexPairingTap::Replace ||
                       action == CodexPairingTap::Wifi) {
                if (action == CodexPairingTap::Replace) ui.state.replace_approved = true;
                ui.state.codex_pairing_step = PairingStep::Intro;
                ui.state.codex_pairing_begin = true;
            } else if (action == CodexPairingTap::ShowQr) {
                ui.state.codex_pairing_step = PairingStep::Qr;
                ui.state.codex_qr_deadline_us = 0;
            } else if (action == CodexPairingTap::Later) {
                if (ui.state.codex_pairing_step == PairingStep::Intro) CODY::cancel_codex_pairing();
                ui.state.codex_pairing_open = false;
                if (ui.state.pairing_origin == PairingOrigin::Meter) {
                    if (ui.settings.counter_mode_enabled) {
                        ui.state.home_mode_open = true;
                        ui.state.home_meter_notice = false;
                    } else s_home_requested.store(true, std::memory_order_release);
                } else ui.state.boot_menu_open = true;
            } else {
                ui.state.codex_pairing_result_pending =
                    ui.state.view.plain.layout == CODY::DeviceMessageLayout::CodexPairingCode;
                ui.state.codex_pairing_open = false;
                ui.state.boot_menu_open = true;
            }
            invalidate();
        }
        return ESP_OK;
    }
    if (ui.state.counter_page == 1 && ui.state.retired.layer == Layer::ModelCosts) {
        observe_model_costs_touch(ui, point, sample.pressed, pressed_edge);
        return ESP_OK;
    }
    if (ui.state.retired.valid && ui.state.retired.layer == Layer::HomeClock) return ESP_OK;
    if (ui.state.retired.valid && ui.state.retired.layer == Layer::HomeModePicker) {
        auto &gesture = ui.state.home_control_tap;
        const bool current_frame = ui.state.retired.display_revision == LUNASHELL_display_runtime_content_revision();
        if (!CODY::observe_companion_tap(gesture, point.x, point.y, sample.pressed, pressed_edge,
                sample.sample_timestamp_us, ui.model.motion.rendering_rotation_degrees, current_frame, false))
            return ESP_OK;
        if (ui.state.home_meter_notice) {
            ui.state.home_meter_notice = false;
            invalidate();
            return ESP_OK;
        }
        const int option = CODY::home_mode_at(ui.state.home_modes, point);
        if (option < 0 || option != CODY::home_mode_at(ui.state.home_modes, {gesture.origin_x, gesture.origin_y})) return ESP_OK;
        select_home_mode(ui, static_cast<CODY::HomeMode>(option));
        return ESP_OK;
    }
#endif
    if (ui.character.event_cody_active) {
        if (pressed_edge && ui.state.retired.valid && ui.state.retired.layer == Layer::EventCody &&
            ui.state.retired.display_revision == LUNASHELL_display_runtime_content_revision()) {
            const auto open_error = CODY::open_onboarding_notification(ui.character.event_cody_request);
            if (open_error == ESP_OK) {
                // The detail scene covers the current widget without changing its underlying destination.
                CODY::note_device_notification_opened(ui.character.effects, ui.character.event_cody_request);
            } else {
                ESP_LOGW(kTag, "Notification cue open failed (%s)", esp_err_to_name(open_error));
            }
            close_event_cody(ui);
            LUNASHELL_power_manager_note_activity();
        }
        return ESP_OK;
    }
    if (ui.state.boot_menu_open) {
        if (!ui.state.retired.valid || ui.state.retired.layer != Layer::BootMenu ||
            ui.state.retired.display_revision != LUNASHELL_display_runtime_content_revision() ||
            ui.state.retired.content_revision != ui.state.boot_menu.revision) {
            ui.state.boot_menu_contact = CODY::BootMenuAction::None;
            return ESP_OK;
        }
        if (pressed_edge) {
            ui.state.boot_menu_start = ui.state.boot_menu_last = point;
            ui.state.boot_menu_revision = ui.state.retired.display_revision;
            ui.state.boot_menu_contact = CODY::boot_menu_action_at(ui.state.boot_menu, point);
            LUNASHELL_power_manager_note_activity();
        }
        if (sample.pressed) { ui.state.boot_menu_last = point; return ESP_OK; }
        if (!was_pressed || ui.state.boot_menu_revision != ui.state.retired.display_revision) return ESP_OK;
        const int dx = ui.state.boot_menu_last.x - ui.state.boot_menu_start.x;
        const int dy = ui.state.boot_menu_last.y - ui.state.boot_menu_start.y;
        const bool back = ui.state.retired.back == Target::Previous &&
            CODY::lateral_navigation_at(ui.state.boot_menu_start) == CODY::LateralNavigation::Previous &&
            CODY::lateral_navigation_at(ui.state.boot_menu_last) == CODY::LateralNavigation::Previous;
        if (back || (std::abs(dx) >= 48 && std::abs(dx) * 2 > std::abs(dy) * 3)) {
            ui.state.boot_menu_open = false;
            ui.state.boot_menu_contact = CODY::BootMenuAction::None;
            invalidate();
            return ESP_OK;
        }
        const auto action = ui.state.boot_menu_contact;
        ui.state.boot_menu_contact = CODY::BootMenuAction::None;
        if (action == CODY::BootMenuAction::None || CODY::boot_menu_action_at(ui.state.boot_menu, ui.state.boot_menu_last) != action) return ESP_OK;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (action == CODY::BootMenuAction::Codex) {
            open_codex_pairing(ui, PairingOrigin::Menu);
            invalidate();
            return ESP_OK;
        }
        if (action == CODY::BootMenuAction::Wifi) {
            start_wifi_setup(ui, WifiReturn::Menu);
            return ESP_OK;
        }
#endif
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (action == CODY::BootMenuAction::Counters) {
            ui.state.boot_menu_open = false;
            ui.state.home_mode_open = true;
            ui.state.home_mode_failed = false;
            ui.state.home_meter_notice = false;
            invalidate();
            return ESP_OK;
        }
#endif
        if (action == CODY::BootMenuAction::Codex && ui.state.menu_child == action) {
            ui.state.boot_menu_open = false;
            invalidate();
            return ESP_OK;
        }
        if (ui.state.menu_child == CODY::BootMenuAction::None) {
            capture_boot_menu_origin(ui, ui.state.menu_origin);
        }
        if (action == CODY::BootMenuAction::Codex) {
            ui.state.codex_previous_menu_child = ui.state.menu_child;
            if (ui.state.menu_child != CODY::BootMenuAction::None)
                capture_boot_menu_origin(ui, ui.state.codex_menu_origin);
        }
        if (action == CODY::BootMenuAction::Settings) {
            ui.state.menu_child = action;
            s_options_requested.store(true, std::memory_order_release);
            invalidate();
            return ESP_OK;
        }
        if (!CODY::onboarding_dashboard_active()) {
            const auto error = CODY::open_device_dashboard(ui.state.scene);
            if (error == ESP_ERR_NOT_FINISHED) return ESP_OK;
            if (error != ESP_OK) return error;
        }
        ui.state.boot_menu_open = false;
        ui.state.third_party_open = false;
        ui.state.prices_open = false;
        ui.state.audio_open = false;
        ui.state.diagnostics = false;
        ui.state.surprise_page = 0;
        ui.state.about_from_options = false;
        ui.state.mascot_home = false;
        ui.state.codex_browser.route = CODY::CodexBrowserRoute::Closed;
        ui.state.browser_destination = CODY::CodexBrowserDestination::None;
        ui.state.menu_child = action;
        ui.state.notifications_return_to_statistics = false;
        if (action == CODY::BootMenuAction::About) {
            ui.state.about_from_options = true;
            ui.state.activity_page = ActivityPage::Statistics;
            ui.state.statistics_entry = false;
            ui.state.widgets.selected_screen = WidgetScreen::About;
            ui.state.info_page = CODY::InfoPage::System;
        } else if (action == CODY::BootMenuAction::Events) {
            ui.state.boot_section = BootSection::Events;
            ui.state.activity_page = ActivityPage::Events;
        } else if (action == CODY::BootMenuAction::Codex) {
            CODY::open_codex_browser(ui.state.codex_browser);
        } else {
            ui.state.boot_section = BootSection::Counters;
            ui.state.counter_page = counter_start_page(ui.state.counter_pin);
            ui.state.activity_page = ActivityPage::Statistics;
        }
        invalidate();
        return ESP_OK;
    }
    if (ui.state.prices_open) {
        if (!ui.state.retired.valid || ui.state.retired.layer != Layer::Prices ||
            ui.state.retired.display_revision != LUNASHELL_display_runtime_content_revision() ||
            ui.state.retired.content_revision != ui.state.prices.revision) {
            ui.state.prices_touch_row = -1;
            return ESP_OK;
        }
        if (pressed_edge) {
            ui.state.prices_start = ui.state.prices_last = point;
            ui.state.prices_touch_revision = ui.state.retired.display_revision;
            ui.state.prices_touch_row = -1;
            if (!ui.state.prices.detail) {
                for (size_t i = 0; i < ui.state.prices.row_count; ++i)
                    if (CODY2D::capsule_contains(ui.state.prices.rows[i], point)) ui.state.prices_touch_row = static_cast<int8_t>(i);
            }
            LUNASHELL_power_manager_note_activity();
        }
        if (sample.pressed) { ui.state.prices_last = point; return ESP_OK; }
        if (!was_pressed || ui.state.prices_touch_revision != ui.state.retired.display_revision) return ESP_OK;
        const int dx = ui.state.prices_last.x - ui.state.prices_start.x;
        const int dy = ui.state.prices_last.y - ui.state.prices_start.y;
        const bool back = ui.state.retired.back == Target::Previous &&
            CODY::lateral_navigation_at(ui.state.prices_start) == CODY::LateralNavigation::Previous &&
            CODY::lateral_navigation_at(ui.state.prices_last) == CODY::LateralNavigation::Previous;
        const bool next = ui.state.retired.next == Target::Next &&
            CODY::lateral_navigation_at(ui.state.prices_start) == CODY::LateralNavigation::Next &&
            CODY::lateral_navigation_at(ui.state.prices_last) == CODY::LateralNavigation::Next;
        if (back || (dx >= 48 && dx * 2 > std::abs(dy) * 3 && ui.state.prices.detail)) {
            if (!CODY::prices_back(ui.state.prices)) ui.state.prices_open = false;
            invalidate();
        } else if (next || (std::abs(dx) >= 48 && std::abs(dx) * 2 > std::abs(dy) * 3)) {
            if (CODY::prices_move_page(ui.state.prices, (next || dx < 0) ? 1 : -1)) invalidate();
        } else if (ui.state.prices_touch_row >= 0 &&
            CODY2D::capsule_contains(ui.state.prices.rows[static_cast<size_t>(ui.state.prices_touch_row)], ui.state.prices_last)) {
            if (CODY::prices_select_at(ui.state.prices, ui.state.prices_last)) invalidate();
        }
        ui.state.prices_touch_row = -1;
        return ESP_OK;
    }
    if (ui.character.usage_alarm_active) {
        if (pressed_edge && ui.state.retired.valid && ui.state.retired.layer == Layer::UsageAlarm &&
            ui.state.retired.display_revision == LUNASHELL_display_runtime_content_revision()) {
            close_usage_alarm(ui);
            LUNASHELL_power_manager_note_activity();
        }
        return ESP_OK;
    }
    if (ui.state.surprise_page != 0) {
        if (pressed_edge && ui.state.retired.valid && ui.state.retired.layer == Layer::Surprise &&
            ui.state.retired.display_revision == LUNASHELL_display_runtime_content_revision()) {
            LUNASHELL_power_manager_note_activity();
            if (ui.state.surprise_page < 3) ++ui.state.surprise_page;
            else ui.state.surprise_page = 0;
            invalidate();
        }
        return ESP_OK;
    }
    if (pressed_edge && !CODY::onboarding_muse_setup_active() && ui.state.retired.valid &&
        !tutorial && ui.state.retired.layer != Layer::Screensaver &&
        point.y >= 0 && point.y < 73) {
        ui.state.home_swipe_active = true;
        ui.state.home_swipe_valid = true;
        ui.state.home_swipe_start = ui.state.home_swipe_last = point;
        ui.state.home_swipe_revision = ui.state.retired.display_revision;
        ui.state.home_swipe_rotation = ui.model.motion.rendering_rotation_degrees;
        ui.state.contact = Target::None;
        CODY::cancel_onboarding_touch();
    }
    if (ui.state.home_swipe_active) {
        if (!ui.state.retired.valid || ui.state.retired.display_revision != ui.state.home_swipe_revision ||
            ui.state.retired.display_revision != LUNASHELL_display_runtime_content_revision() ||
            ui.state.home_swipe_rotation != ui.model.motion.rendering_rotation_degrees) ui.state.home_swipe_valid = false;
        if (sample.pressed) ui.state.home_swipe_last = point;
        else {
            ui.state.home_swipe_active = false;
            const int dx = ui.state.home_swipe_last.x - ui.state.home_swipe_start.x;
            const int dy = ui.state.home_swipe_last.y - ui.state.home_swipe_start.y;
            if (ui.state.home_swipe_valid && dy >= 60 && dy * 2 > std::abs(dx) * 3) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                if (ui.state.retired.layer == Layer::RecordedVoice)
                    suspend_recorded_voice_ui(ui.character.recorded_voice);
#endif
                LUNASHELL_power_manager_note_activity();
                queue_home();
            } else if (ui.state.home_swipe_valid && dx * dx + dy * dy <= 12 * 12 &&
                (ui.state.retired.layer == Layer::AboutLink ||
                 (ui.state.retired.layer == Layer::Scene && CODY::onboarding_qr_visible()))) {
                ui.state.qr_reveal_at_us = esp_timer_get_time();
            }
        }
        return ESP_OK;
    }
    if (pressed_edge && ui.character.animation_active) {
        ui.character.animation_active = false;
        CODY::reset_muse_animation(0);
        ui.state.contact = Target::None;
        LUNASHELL_power_manager_note_activity();
        invalidate();
        return ESP_OK;
    }
    if (!ui.state.retired.valid || ui.state.retired.display_revision != LUNASHELL_display_runtime_content_revision()) {
        ui.state.contact = Target::None;
        ui.state.qr_touch_active = false;
        ui.character.pixel_demo.touch_candidate = false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        ui.character.recorded_voice.home_action_pressed = false;
        ui.character.recorded_voice.home_live_pressed = false;
        ui.character.recorded_voice.contact = RecordedAction::None;
#endif
        return ESP_OK;
    }
    if (pressed_edge) {
        LUNASHELL_power_manager_note_activity();
        if (ui.state.retired.layer != Layer::Mascot && ui.state.retired.layer != Layer::RecordedVoice &&
            ui.state.retired.layer != Layer::Audio &&
            !CODY::onboarding_muse_greeting_active()) play_touch_cue(ui);
    }
    if (ui.state.screensaver.phase == CODY::ScreensaverPhase::Visible || ui.state.retired.layer == Layer::Screensaver) {
        const int64_t wake_us = esp_timer_get_time();
        CODY::dismiss_screensaver(ui.state.screensaver, wake_us);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (pressed_edge) ui.character.pet.wake(wake_us);
#endif
        // The wake touch owns no underlying target, including its eventual release.
        ui.state.contact = Target::None;
        invalidate();
        return ESP_OK;
    }
    const bool qr_touch = ui.state.retired.layer == Layer::AboutLink ||
        (ui.state.retired.layer == Layer::Scene && CODY::onboarding_qr_visible());
    if (qr_touch) {
        if (pressed_edge) {
            ui.state.qr_touch_active = true;
            ui.state.qr_touch_start = ui.state.qr_touch_last = point;
            ui.state.qr_touch_revision = ui.state.retired.display_revision;
            ui.state.qr_touch_rotation = ui.model.motion.rendering_rotation_degrees;
            ui.state.qr_touch_scene = ui.state.retired.layer == Layer::Scene ? ui.state.scene.definition : nullptr;
        }
        if (ui.state.qr_touch_active && sample.pressed) ui.state.qr_touch_last = point;
        if (ui.state.qr_touch_active && (!ui.state.retired.valid || ui.state.qr_touch_revision != ui.state.retired.display_revision ||
            ui.state.qr_touch_rotation != ui.model.motion.rendering_rotation_degrees ||
            (ui.state.retired.layer == Layer::Scene && ui.state.qr_touch_scene != ui.state.scene.definition))) {
            ui.state.qr_touch_active = false;
            CODY::cancel_onboarding_touch();
        }
        if (!sample.pressed && ui.state.qr_touch_active) {
            ui.state.qr_touch_active = false;
            const int dx = ui.state.qr_touch_last.x - ui.state.qr_touch_start.x;
            const int dy = ui.state.qr_touch_last.y - ui.state.qr_touch_start.y;
            const bool tap = dx * dx + dy * dy <= 12 * 12;
            const bool back = tap &&
                CODY::lateral_navigation_at(ui.state.qr_touch_start) == CODY::LateralNavigation::Previous &&
                CODY::lateral_navigation_at(ui.state.qr_touch_last) == CODY::LateralNavigation::Previous &&
                (ui.state.retired.back != Target::None ||
                 (ui.state.retired.layer == Layer::Scene && CODY::onboarding_lateral_control_at(ui.state.qr_touch_start)));
            if (tap && !back) ui.state.qr_reveal_at_us = esp_timer_get_time();
            if (ui.state.retired.layer == Layer::AboutLink) {
                return back || (dx >= 48 && dx * 2 > std::abs(dy) * 3) ? activate(Target::Previous) : ESP_OK;
            }
        }
        if (ui.state.retired.layer == Layer::AboutLink) return ESP_OK;
        // The scene owns the right-swipe and closes any pairing session before leaving.
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (ui.state.retired.layer == Layer::RecordedVoice) {
        recorded_voice_touch(ui, point, sample, pressed_edge);
        return ESP_OK;
    }
#endif
    if (ui.state.retired.layer == Layer::Mascot) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        auto &voice = ui.character.recorded_voice;
        const auto &retired = ui.state.retired;
        const auto footer_action = CODY::mascot_voice_action_at(ui.character.mascot_page, retired.mascot_footer, point);
        const bool action = footer_action == CODY::MascotVoiceAction::Record;
        const bool live = footer_action == CODY::MascotVoiceAction::Live;
        if (pressed_edge) {
            voice.home_action_pressed = action;
            voice.home_live_pressed = live;
        }
        if (voice.home_live_pressed) {
            voice.home_live_pressed = sample.pressed && live;
            if (!sample.pressed && live) begin_recorded_ui(ui, RecordedMode::Live);
            return ESP_OK;
        }
        if (voice.home_action_pressed) {
            voice.home_action_pressed = sample.pressed && action;
            if (!sample.pressed && action) begin_recorded_ui(ui, RecordedMode::Review);
            return ESP_OK;
        }
        observe_home_caress(ui, point, sample, pressed_edge);
#else
        if (CODY::observe_pixel_demo_touch(ui.character.pixel_demo, point, sample.pressed, pressed_edge,
                sample.sample_timestamp_us, ui.state.retired.display_revision)) {
            const auto pet_error = CODY::record_pet_tap(sample.sample_timestamp_us, ui.model.dashboard.pet);
            if (pet_error != ESP_OK) {
                // The owner logs and publishes rejection. Do not acknowledge it
                // with a reaction or stop the unrelated display worker.
                return ESP_OK;
            }
            CODY::start_pixel_demo_reaction(ui.character.pixel_demo);
        }
#endif
        return ESP_OK;
    }
    if (ui.state.retired.layer == Layer::Scene) {
        if (ui.state.retired.navigation_opacity != 255 && CODY::onboarding_qr_visible() &&
            CODY::lateral_navigation_at(point) == CODY::LateralNavigation::Next &&
            CODY::onboarding_lateral_control_at(point)) {
            CODY::cancel_onboarding_touch();
            return ESP_OK;
        }
        bool consumed = false;
        const auto *previous_definition = ui.state.scene.definition;
        const auto previous_content = ui.state.scene.content.revision;
        const auto previous_controls = ui.state.scene.content.control_revision;
        const auto previous_text = ui.state.scene.content.text_generation;
        const auto previous_visible = ui.state.scene.visible_characters;
        const auto previous_body = ui.state.scene.content.visible_characters;
        auto error = CODY::observe_onboarding_touch_activity(point, sample.pressed, pressed_edge, ui.state.awake_us);
        if (error == ESP_OK) {
            error = CODY::handle_onboarding_touch(ui.state.scene, point, sample.pressed, pressed_edge,
                ui.model.motion.rendering_rotation_degrees, consumed);
        }
        // Consumed means the route owns the touch, not that pixels changed.
        // A held settings row must not force a full redraw on every touch report.
        ui.state.scene_dirty = ui.state.scene_dirty || ui.state.scene.definition != previous_definition ||
            ui.state.scene.content.revision != previous_content || ui.state.scene.content.control_revision != previous_controls ||
            ui.state.scene.content.text_generation != previous_text || ui.state.scene.visible_characters != previous_visible ||
            ui.state.scene.content.visible_characters != previous_body;
        return error;
    }
    if (sample.pressed) {
        const auto target = target_at(point);
        if (pressed_edge) {
            ui.state.contact = target;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
            if (ui.state.retired.layer == Layer::Voice && (target == Target::FirstAction || target == Target::SecondAction))
                ui.state.pressed_voice_action = ui.state.view.plain.text[target == Target::FirstAction ? 3 : 4];
#endif
            ui.state.activity_touch_start = point;
            if (ui.state.retired.layer == Layer::Counter)
                ui.state.counter_pressed_at_us = target == Target::None ? esp_timer_get_time() : 0;
            ui.state.touched_event = {};
            if (target == Target::EventsGesture &&
                ui.state.codex_panel.revision == ui.state.retired.content_revision) {
                const int row = CODY::codex_event_row_at(point);
                if (row >= 0 && row < ui.state.codex_panel.page.count) {
                    ui.state.touched_event = ui.state.codex_panel.page.rows[row].key;
                }
            }
        }
        ui.state.activity_touch_last = point;
        if (ui.state.contact == Target::VoucherScroll) {
            if (pressed_edge) ui.state.voucher_touch_start = point;
            ui.state.voucher_touch_last = point;
        } else if (ui.state.contact != target) {
            ui.state.contact = Target::None;
        }
        if (ui.state.contact == Target::CounterNextPage) {
            const int dx = point.x - ui.state.activity_touch_start.x;
            const int dy = point.y - ui.state.activity_touch_start.y;
            if (dx * dx + dy * dy > 12 * 12) ui.state.contact = Target::None;
        }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        if (pressed_edge && target == Target::VoiceGesture) {
            ui.state.voice_touch_start = point;
            ui.state.voice_touch_started_us = esp_timer_get_time();
        } else if (ui.state.contact == Target::VoiceGesture &&
            (std::abs(point.x - ui.state.voice_touch_start.x) > 16 ||
             std::abs(point.y - ui.state.voice_touch_start.y) > 16)) {
            ui.state.contact = Target::None;
            ui.state.voice_tapped_us = 0;
        }
#endif
        return ESP_OK;
    }
    const auto contact = ui.state.contact;
    ui.state.contact = Target::None;
    if (was_pressed) {
        const int dx = ui.state.activity_touch_last.x - ui.state.activity_touch_start.x;
        const int dy = ui.state.activity_touch_last.y - ui.state.activity_touch_start.y;
        if (!kStandalonePet && ui.state.retired.layer == Layer::Counter)
            observe_counter_tap(ui, esp_timer_get_time(), ui.state.activity_touch_last);
        if (std::abs(dx) >= 48 && std::abs(dx) * 2 > std::abs(dy) * 3) {
            const bool previous = dx > 0;
            if (ui.state.retired.layer == Layer::Counter) {
                if (counter_page_pinned(ui)) return ESP_OK;
                ui.state.counter_page = adjacent_counter_page(ui.state.counter_page, ui.state.counter_mask,
                    previous ? WidgetStep::Previous : WidgetStep::Next, !kStandalonePet);
                invalidate();
                return ESP_OK;
            }
            if (ui.state.retired.layer == Layer::CodexBrowser) {
                if (previous && !ui.state.codex_browser.page.previous) return activate(Target::CodexBrowserBack);
                const auto action = previous ? CODY::CodexBrowserAction::PreviousPage : CODY::CodexBrowserAction::NextPage;
                (void)CODY::activate_codex_browser(ui.state.codex_browser, {action});
                invalidate();
                return ESP_OK;
            }
            if (ui.state.retired.layer == Layer::Dashboard && contact != Target::VoucherScroll) {
                const auto first = CODY::first_visible_widget(ui.state.available_statistics, CODY::WidgetScope::Statistics)
                    .value_or(WidgetScreen::Device);
                if (previous && ui.state.browser_destination != CODY::CodexBrowserDestination::None &&
                    ui.state.retired.screen == first) return activate(Target::CodexBrowserBack);
                if (!kStandalonePet && previous && ui.state.retired.screen == first && ui.state.retired.screen != WidgetScreen::About &&
                    !ui.state.about_from_options &&
                    (ui.state.local_notifications.total != 0 || ui.state.current_turn_available ||
                     (ui.model.inbox.data_valid && !ui.model.inbox.data_stale))) {
                    open_notifications_from_statistics(ui);
                    return ESP_OK;
                }
                return activate(previous ? Target::Previous : Target::Next);
            }
            if (previous && ui.state.retired.layer == Layer::AboutLink)
                return activate(Target::Previous);
            if (previous && (ui.state.retired.layer == Layer::Audio || ui.state.retired.layer == Layer::VoiceTools))
                return activate(Target::AudioClose);
            if (previous && ui.state.retired.layer == Layer::ThirdParty) return activate(Target::ThirdPartyBack);
            if (previous && ui.state.retired.layer == Layer::CodyNow) return activate(Target::CodexBrowserBack);
            if (previous && ui.state.retired.layer == Layer::CurrentTurn) {
                return activate(ui.state.retired.layer == Layer::CurrentTurn &&
                    ui.state.browser_destination == CODY::CodexBrowserDestination::CurrentTurn
                    ? Target::CodexBrowserBack : Target::ActivityBack);
            }
        }
    }
    if (!kStandalonePet && was_pressed && ui.state.retired.layer == Layer::Dashboard && ui.state.retired.screen != WidgetScreen::About &&
        (contact == Target::None || contact == Target::VoiceGesture)) {
        const int dx = ui.state.activity_touch_last.x - ui.state.activity_touch_start.x;
        const int dy = ui.state.activity_touch_last.y - ui.state.activity_touch_start.y;
        if (dx >= 44 && dx > std::abs(dy) && (ui.state.local_notifications.total != 0 || ui.state.current_turn_available ||
            (ui.model.inbox.data_valid && !ui.model.inbox.data_stale))) {
            open_notifications_from_statistics(ui);
            return ESP_OK;
        }
    }
    return contact != Target::None ? activate(contact) : ESP_OK;
}


// No parameters: apply settings outcomes and advance the canonical setup/event route.
// Exception: Returns the first route or snapshot failure.
esp_err_t update_navigation()
{
    auto &ui = *s_ui;
    esp_err_t pin_result = ESP_OK;
    if (CODY::take_counter_pin_result(pin_result)) {
        ui.state.counter_pin_pending = false;
        if (pin_result == ESP_OK) {
            LUNASHELL::CodyOptionsObservation observed{};
            pin_result = DeviceSnapshotService::instance().readCodyOptionsObservation(observed);
            if (pin_result == ESP_OK) pin_result = observed.preferences.counter_pin_error;
            if (pin_result == ESP_OK) {
                ui.state.counter_pin = observed.preferences.counter_pin;
                ui.state.counter_pin_notice = ui.state.counter_pin == LUNASHELL::CodyCounterPin::None ? 5 : 4;
                play_preference_cue(ui);
            }
        }
        if (pin_result != ESP_OK) {
            ESP_LOGW(kTag, "Counter pin was not confirmed (%s)", esp_err_to_name(pin_result));
            ui.state.counter_pin_notice = 6;
        }
        ui.state.counter_pin_notice_until_us = esp_timer_get_time() + kCounterPinNoticeUs;
    }
    bool audio_refresh = false;
    CODY::PreferenceId audio_preference = CODY::PreferenceId::PlaybackVolume;
    esp_err_t audio_result = ESP_OK;
    if (CODY::take_audio_preference_result(audio_refresh, audio_preference, audio_result)) {
        ui.state.audio_setting_pending = false;
        // A reconciliation returns its first error, so a permanent failure on one
        // control must not hide a transient busy result on the other control.
        LUNASHELL::CodyOptionsObservation audio_observed{};
        const auto observation_error = DeviceSnapshotService::instance().readCodyOptionsObservation(audio_observed);
        const bool preference_busy = observation_error == ESP_OK &&
            (audio_observed.preferences.playback_volume_error == ESP_ERR_NOT_FINISHED ||
             audio_observed.preferences.microphone_gain_error == ESP_ERR_NOT_FINISHED);
        // Split pages display reconciliation failures from their own preference snapshot.
        ui.state.audio_setting_error = audio_result == ESP_ERR_NOT_FINISHED || (kStandalonePet && audio_refresh) ?
            ESP_OK : audio_result;
        if (audio_result == ESP_ERR_NOT_FINISHED || preference_busy) {
            ui.state.audio_refresh_needed = true;
            ui.state.audio_refresh_retry_us = esp_timer_get_time() + 2000000;
        }
        if (ui.state.audio_open) invalidate();
    }
    if (ui.state.audio_refresh_needed && !ui.state.audio_setting_pending && !ui.state.asleep &&
        !CODY::onboarding_standalone_tutorial_active() &&
        !s_options_requested.load(std::memory_order_acquire) &&
        !s_home_requested.load(std::memory_order_acquire) &&
        !s_boot_menu_requested.load(std::memory_order_acquire) &&
        !s_surprise_requested.load(std::memory_order_acquire) &&
        esp_timer_get_time() >= ui.state.audio_refresh_retry_us) {
        const auto error = CODY::request_audio_preferences_refresh();
        if (error == ESP_OK) {
            ui.state.audio_refresh_needed = false;
            ui.state.audio_setting_pending = true;
            ui.state.audio_setting_error = ESP_OK;
            if (ui.state.audio_open) invalidate();
        } else if (error == ESP_ERR_NOT_FINISHED) {
            ui.state.audio_refresh_retry_us = esp_timer_get_time() + 2000000;
        } else {
            ui.state.audio_refresh_needed = false;
            ui.state.audio_setting_error = error;
            ESP_LOGW(kTag, "Audio preferences refresh admission failed (%s)", esp_err_to_name(error));
        }
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_boot_menu_requested.load(std::memory_order_acquire)) {
        if (ui.state.retired.layer == Layer::ModelCosts) {
            s_boot_menu_requested.store(false, std::memory_order_release);
            ui.state.counter_page = 0;
            invalidate();
            return ESP_OK;
        }
        bool closed = false;
        auto &record = ui.character.recorded_voice;
        if (record.editing && ui.state.retired.layer == Layer::RecordedVoice) {
            s_boot_menu_requested.store(false, std::memory_order_release);
            close_recorded_editor(record);
            recorded_ui_changed(record);
            invalidate();
            return ESP_OK;
        }
        const auto error = CODY::close_onboarding_keyboard(ui.state.scene, closed);
        if (closed) {
            s_boot_menu_requested.store(false, std::memory_order_release);
            invalidate();
            return error;
        }
    }
#endif
    if (CODY::onboarding_muse_setup_active() || CODY::onboarding_standalone_tutorial_active()) {
        // Physical navigation offered on Home must not skip or outlive the first meeting.
        s_options_requested.store(false, std::memory_order_release);
        s_boot_menu_requested.store(false, std::memory_order_release);
        s_home_requested.store(false, std::memory_order_release);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        ui.state.shake_home_requested = false;
#endif
    }
    if (s_boot_activity.exchange(false, std::memory_order_acq_rel)) {
        const int64_t button_at_us = esp_timer_get_time();
        ui.state.navigation.interact(button_at_us);
        ui.state.screensaver_last_touch_us = button_at_us;
        ui.state.idle_applied = false;
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (ui.state.voice_boot_route_hold) {
        const bool active = LUNASHELL::voice_input_phase_active(ui.model.voice.input.phase);
        if (active) ui.state.voice_boot_phase_seen = true;
        const auto requested_at = s_boot_voice_requested_at_us.load(std::memory_order_acquire);
        if (!active && (ui.state.voice_boot_phase_seen || requested_at <= 0 ||
            esp_timer_get_time() - requested_at > 15000000)) {
            ui.state.voice_boot_route_hold = false;
            ui.state.voice_boot_phase_seen = false;
        }
    }
    if (s_boot_voice_requested.load(std::memory_order_acquire)) {
        const int64_t voice_requested_at = s_boot_voice_requested_at_us.load(std::memory_order_acquire);
        const int64_t voice_now = esp_timer_get_time();
        if (voice_requested_at <= 0 || voice_now < voice_requested_at || voice_now - voice_requested_at > 15000000) {
            s_boot_voice_requested.store(false, std::memory_order_release);
            ui.state.voice_boot_error_until_us = voice_now + 3000000;
            invalidate();
        } else if (LUNASHELL::voice_input_phase_active(ui.model.voice.input.phase)) {
            // A running recording retains its own Send and Cancel controls.
            s_boot_voice_requested.store(false, std::memory_order_release);
            ESP_LOGI(kTag, "BOOT voice request ignored while recording is active");
        } else if (!voice_route_available(ui) ||
                   (ui.state.retired.layer != Layer::Dashboard && ui.state.retired.layer != Layer::Events &&
                    ui.state.retired.layer != Layer::CurrentTurn)) {
            // A voice request needs a completely retired dashboard before it can
            // freeze the destination and admit the microphone.
            const auto error = CODY::onboarding_dashboard_active() ? ESP_OK : CODY::open_device_dashboard(ui.state.scene);
            if (error == ESP_ERR_NOT_FINISHED) return ESP_OK;
            if (error != ESP_OK) {
                s_boot_voice_requested.store(false, std::memory_order_release);
                ui.state.voice_boot_error_until_us = voice_now + 3000000;
                invalidate();
                ESP_LOGW(kTag, "BOOT voice route unavailable (%s)", esp_err_to_name(error));
                return ESP_OK;
            }
            s_options_requested.store(false, std::memory_order_release);
            s_home_requested.store(false, std::memory_order_release);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            ui.state.shake_home_requested = false;
#endif
            s_boot_menu_requested.store(false, std::memory_order_release);
            s_surprise_requested.store(false, std::memory_order_release);
            ui.state.boot_menu_open = false;
            ui.state.third_party_open = false;
            ui.state.prices_open = false;
            ui.character.animation_active = false;
            if (ui.character.usage_alarm_active) close_usage_alarm(ui);
            if (ui.character.event_cody_active) close_event_cody(ui);
            ui.state.audio_open = false;
            ui.state.diagnostics = false;
            ui.state.surprise_page = 0;
            ui.state.mascot_home = false;
            ui.state.activity_page = ActivityPage::Statistics;
            ui.state.notifications_return_to_statistics = false;
            // A retained About QR page does not admit voice; leave that page
            // before waiting for the dashboard to retire its next frame.
            ui.state.about_from_options = false;
            ui.state.menu_child = CODY::BootMenuAction::None;
            ui.state.info_page = CODY::InfoPage::System;
            CODY::dismiss_screensaver(ui.state.screensaver, esp_timer_get_time());
            invalidate();
            return ESP_OK;
        } else if (ui.state.retired.layer == Layer::Dashboard || ui.state.retired.layer == Layer::Events ||
                   ui.state.retired.layer == Layer::CurrentTurn) {
            LUNASHELL::VoiceInputAdmissionObservation admission{};
            const auto admission_error = DeviceSnapshotService::instance().readVoiceInputAdmissionObservation(admission);
            const auto &voice = ui.model.voice;
            if (admission_error == ESP_OK && admission.dictation_valid && admission.dictation_error == ESP_OK &&
                admission.dictation_enabled && (!admission.lan_ready || !voice.data_valid || voice.data_stale ||
                voice.last_error != ESP_OK || voice.state != LUNASHELL::VoiceState::Listening)) {
                // Standby wake may resume the screen before the LAN and AFE owners.
                return ESP_OK;
            }
            s_boot_voice_requested.store(false, std::memory_order_release);
            bool started = false;
            const auto mode = s_requested_voice_mode.exchange(LUNASHELL::VoiceInputMode::Dictation);
            const auto error = LUNASHELL::requestVoiceInput(LUNASHELL::VoiceInputTrigger::DeviceButton, &started, mode);
            if (error != ESP_OK || !started) {
                ui.state.voice_boot_error_until_us = voice_now + 3000000;
                invalidate();
                ESP_LOGW(kTag, "BOOT voice request unavailable: started=%u (%s)",
                    unsigned(started), esp_err_to_name(error));
            } else {
                ui.state.voice_boot_route_hold = true;
                ui.state.voice_boot_phase_seen = false;
            }
        }
    }
#endif
    bool can_open_options = !CODY::onboarding_restart_pending();
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (can_open_options && (s_options_requested.load(std::memory_order_acquire) ||
        s_home_requested.load(std::memory_order_acquire) ||
        s_boot_menu_requested.load(std::memory_order_acquire) ||
        s_surprise_requested.load(std::memory_order_acquire))) {
        // An ongoing recording retains its Cancel/Send controls before BOOT opens Options.
        can_open_options = !LUNASHELL::setVoiceInputRouteAvailable(false);
    }
#endif
    if (can_open_options && !s_home_requested.load(std::memory_order_acquire) &&
        !s_surprise_requested.load(std::memory_order_acquire) &&
        s_boot_menu_requested.exchange(false, std::memory_order_acq_rel)) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        suspend_recorded_voice_ui(ui.character.recorded_voice);
        ui.state.home_mode_open = false;
        ui.state.home_control_tap = {};
        if (ui.state.codex_pairing_open) {
            const auto phase = CODY::read_codex_pairing().phase;
            ui.state.codex_pairing_result_pending = phase == CODY::CodexPairingPhase::Requesting ||
                phase == CODY::CodexPairingPhase::AwaitingPhone;
            ui.state.codex_pairing_open = false;
        }
#endif
        if (ui.character.usage_alarm_active) close_usage_alarm(ui);
        if (ui.character.event_cody_active) close_event_cody(ui);
        ui.state.boot_menu_open = !kStandalonePet || !ui.state.boot_menu_open;
        ui.state.boot_menu_contact = CODY::BootMenuAction::None;
        CODY::dismiss_screensaver(ui.state.screensaver, esp_timer_get_time());
        invalidate();
    }
    if (can_open_options && (s_home_requested.load(std::memory_order_acquire) ||
        s_surprise_requested.load(std::memory_order_acquire))) {
        // Claim the gesture independently so a concurrent third press cannot be lost.
        const bool surprise = s_surprise_requested.exchange(false, std::memory_order_acq_rel);
        const auto error = CODY::open_device_home(ui.state.scene);
        if (error == ESP_ERR_NOT_FINISHED && surprise) {
            s_surprise_requested.store(true, std::memory_order_release);
        }
        if (error != ESP_ERR_NOT_FINISHED) {
            s_home_requested.store(false, std::memory_order_release);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            const bool shook_home = ui.state.shake_home_requested;
            ui.state.shake_home_requested = false;
            if (error == ESP_OK) ui.state.counter_page = 0;
#endif
            if (error != ESP_OK) {
                ESP_LOGE(kTag, "BOOT Home request could not close current route (%s)", esp_err_to_name(error));
                return ESP_OK;
            }
            s_options_requested.store(false, std::memory_order_release);
            s_boot_menu_requested.store(false, std::memory_order_release);
            ui.state.boot_menu_open = false;
            ui.state.third_party_open = false;
            ui.state.prices_open = false;
            ui.state.boot_section = BootSection::Default;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            suspend_recorded_voice_ui(ui.character.recorded_voice);
            ui.state.codex_pairing_open = false;
            ui.state.wifi_return = WifiReturn::None;
            ui.state.home_mode_open = false;
            ui.state.home_control_tap = {};
            ui.state.mascot_tap_at_us = -1;
            ui.state.mascot_status_at_us = -1;
            ui.state.mascot_shake_hint_at_us = -1;
            const int64_t home_at_us = esp_timer_get_time();
            if (shook_home && !surprise && !ui.settings.counter_mode_enabled && !ui.settings.clock_mode_enabled &&
                home_at_us >= ui.state.mascot_shake_hint_again_us) {
                ui.state.mascot_shake_hint_at_us = home_at_us + kMascotShakeSettleUs;
            }
#endif
            if (ui.character.event_cody_active) close_event_cody(ui);
            ui.state.surprise_page = surprise ? 1 : 0;
            ui.state.home_swipe_active = false;
            ui.state.qr_touch_active = false;
            ui.state.audio_open = false;
            ui.state.diagnostics = false;
            ui.model.vouchers.warning_expiry = 0;
            CODY::dismiss_screensaver(ui.state.screensaver, esp_timer_get_time());
            ui.state.codex_browser.route = CODY::CodexBrowserRoute::Closed;
            ui.state.browser_destination = CODY::CodexBrowserDestination::None;
            ui.state.mascot_home = true;
            ui.state.notifications_return_to_statistics = false;
            ui.state.about_from_options = false;
            ui.state.menu_child = CODY::BootMenuAction::None;
            ui.state.options_return_valid = false;
            invalidate();
        }
    }
    if (can_open_options && !s_home_requested.load(std::memory_order_acquire) &&
        !s_surprise_requested.load(std::memory_order_acquire) &&
        s_options_requested.load(std::memory_order_acquire)) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (ui.state.retired.layer == Layer::RecordedVoice)
            suspend_recorded_voice_ui(ui.character.recorded_voice);
        ui.state.counter_page = 0;
#endif
        const int64_t button_at_us = esp_timer_get_time();
        const bool in_options = ui.state.scene.valid && ui.state.scene.definition->id == CODY::SceneId::MakeItYours;
        const bool returning_to_options = in_options || ui.state.about_from_options ||
            ui.state.audio_open || ui.state.codex_browser.route != CODY::CodexBrowserRoute::Closed;
        const bool return_home = ui.state.mascot_home;
        const auto return_activity = ui.state.activity_page;
        const auto return_screen = ui.state.widgets.selected_screen;
        const auto return_info = ui.state.info_page;
        const esp_err_t error = returning_to_options ? CODY::return_to_options_tools(ui.state.scene) :
            CODY::open_companion_options(ui.state.scene);
        if (error != ESP_ERR_NOT_FINISHED) {
            s_options_requested.store(false, std::memory_order_release);
            if (error != ESP_OK) return error;
            ui.state.boot_menu_open = false;
            ui.state.third_party_open = false;
            ui.state.prices_open = false;
            if (ui.character.event_cody_active) close_event_cody(ui);
            ui.state.surprise_page = 0;
            if (!returning_to_options) {
                ui.state.options_return_valid = true;
                ui.state.options_return_home = return_home;
                ui.state.options_return_activity = return_activity;
                ui.state.options_return_screen = return_screen;
                ui.state.options_return_info = return_info;
            }
            ui.state.audio_open = false;
            ui.model.vouchers.warning_expiry = 0;
            CODY::dismiss_screensaver(ui.state.screensaver, button_at_us);
            ui.state.diagnostics = false;
            ui.state.codex_browser.route = CODY::CodexBrowserRoute::Closed;
            ui.state.browser_destination = CODY::CodexBrowserDestination::None;
            ui.state.mascot_home = false;
            ui.state.about_from_options = false;
            if (ui.state.menu_child != CODY::BootMenuAction::Settings)
                ui.state.menu_child = CODY::BootMenuAction::None;
            if (!in_options && ui.state.scene.valid && ui.state.scene.definition->id == CODY::SceneId::MakeItYours) {
                play_touch_cue(ui);
            }
            invalidate();
        }
    }
    const auto request = CODY::take_widget_open_request();
    switch (request) {
    case CODY::WidgetOpenRequest::Prices:
        ui.state.prices_open = true;
        invalidate();
        break;
    case CODY::WidgetOpenRequest::ThirdParty:
        ui.state.third_party_open = true;
        invalidate();
        break;
    case CODY::WidgetOpenRequest::About: {
        const auto error = CODY::open_device_dashboard(ui.state.scene);
        if (error == ESP_ERR_NOT_FINISHED) break;
        if (error != ESP_OK) return error;
        ui.state.mascot_home = false;
        ui.state.about_from_options = true;
        if (ui.state.menu_child != CODY::BootMenuAction::Settings)
            ui.state.menu_child = CODY::BootMenuAction::None;
        ui.state.activity_page = ActivityPage::Statistics;
        ui.state.statistics_entry = false;
        ui.state.widgets.selected_screen = WidgetScreen::About;
        ui.state.info_page = CODY::InfoPage::System;
        invalidate();
        break;
    }
    case CODY::WidgetOpenRequest::CodexBrowser:
        ui.state.audio_open = false;
        if (CODY::onboarding_codex_tools_active()) {
            CODY::open_codex_browser(ui.state.codex_browser);
            ui.state.browser_destination = CODY::CodexBrowserDestination::None;
            invalidate();
        }
        break;
    case CODY::WidgetOpenRequest::ReturnFromOptions: {
        const auto error = CODY::open_device_dashboard(ui.state.scene);
        if (error == ESP_ERR_NOT_FINISHED) break;
        if (error != ESP_OK) return error;
        if (ui.state.menu_child == CODY::BootMenuAction::Settings) {
            ui.state.options_return_valid = false;
            return return_to_boot_menu(ui);
        }
        ui.state.mascot_home = !ui.state.options_return_valid || ui.state.options_return_home;
        if (ui.state.options_return_valid) {
            ui.state.activity_page = ui.state.options_return_activity;
            ui.state.widgets.selected_screen = ui.state.options_return_screen;
            ui.state.info_page = ui.state.options_return_info;
            ui.state.statistics_entry = false;
        }
        ui.state.options_return_valid = false;
        ui.state.about_from_options = false;
        invalidate();
        break;
    }
    case CODY::WidgetOpenRequest::Home:
    case CODY::WidgetOpenRequest::Statistics: {
        ui.state.audio_open = false;
        const auto error = CODY::open_device_dashboard(ui.state.scene);
        if (error == ESP_ERR_NOT_FINISHED) break;
        if (error != ESP_OK) return error;
        ui.state.codex_browser.route = CODY::CodexBrowserRoute::Closed;
        ui.state.browser_destination = CODY::CodexBrowserDestination::None;
        ui.state.mascot_home = request == CODY::WidgetOpenRequest::Home;
        ui.state.notifications_return_to_statistics = false;
        // Returning from Connections must retire the explicit Counter section.
        // The user's canonical counter-mode preference still selects their Home.
        ui.state.boot_section = BootSection::Default;
        ui.state.menu_child = CODY::BootMenuAction::None;
        if (request == CODY::WidgetOpenRequest::Statistics) {
            select_statistics();
        } else {
            invalidate();
        }
        break;
    }
    case CODY::WidgetOpenRequest::Audio:
        ui.state.audio_open = true;
        if (ui.state.audio_setting_error != ESP_OK && !ui.state.audio_setting_pending) {
            ui.state.audio_setting_error = ESP_OK;
            ui.state.audio_refresh_needed = true;
            ui.state.audio_refresh_retry_us = 0;
        }
        invalidate();
        break;
    default: break;
    }
    if constexpr (!kStandalonePet) {
        const auto inbox_error = DeviceSnapshotService::instance().readCodexInboxObservation(ui.model.inbox);
        if (inbox_error != ESP_OK) {
            ui.model.inbox.data_valid = false;
            ui.model.inbox.last_error = inbox_error;
        }
        CODY::set_onboarding_inbox_available(ui.model.inbox.last_success_at_us > 0);
        const auto local_error = CODY::read_notifications(ui.state.notification_offset, ui.state.local_notifications);
        ui.state.local_notifications_error = local_error;
        if (local_error != ESP_OK && local_error != ESP_ERR_NOT_SUPPORTED)
            ESP_LOGW(kTag, "Local notifications unavailable (%s)", esp_err_to_name(local_error));
    }
    bool changed = false;
    const auto error = CODY::update_onboarding(ui.state.scene, ui.state.completed_scene, ui.state.awake_us, ui.state.awake_us, changed,
        ui.state.retired.valid && ui.state.retired.layer == Layer::Scene);
    if (CODY::take_preference_confirmation()) play_preference_cue(ui);
    if (changed) {
        CODY::DamageRect startup_animation_bounds{};
        // A retired startup title/footer stays intact; render consumes the new content revision in the avatar rectangle.
        if (!CODY::onboarding_startup_animation_damage(startup_animation_bounds)) ui.state.scene_dirty = true;
        if (ui.state.audio_open && (!ui.state.scene.valid || ui.state.scene.definition->id != CODY::SceneId::MakeItYours)) {
            ui.state.audio_open = false;
            invalidate();
        }
    }
    return error;
}

// No parameters: apply the current setup timeout through the existing power owner.
esp_err_t apply_standby_override()
{
    auto &ui = *s_ui;
    const bool scene_visible = CODY::onboarding_startup_active() || !ui.state.mascot_home ||
        (ui.state.retired.valid && ui.state.retired.layer == Layer::Scene);
    uint32_t seconds = !ui.state.asleep && scene_visible && ui.state.scene.valid && !CODY::onboarding_dashboard_active()
        ? ui.state.scene.definition->standby_override_seconds : 0;
#if defined(ESP_PLATFORM) && CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool saver_home = ui.state.mascot_home && !ui.state.asleep && ui.state.retired.valid &&
        (ui.state.retired.layer == Layer::Mascot || ui.state.retired.layer == Layer::Screensaver) &&
        ui.state.screensaver.phase != CODY::ScreensaverPhase::Disabled;
    if (seconds == 0 && saver_home) {
        constexpr uint32_t saver_display_seconds = 5;
        const uint32_t saver_deadline = ui.state.screensaver.delay_seconds + saver_display_seconds;
        uint32_t standby_seconds = 0;
        if (LUNASHELL_power_manager_get_timeout(LUNASHELL_POWER_TIMEOUT_SCREEN_IDLE, &standby_seconds) == ESP_OK &&
            standby_seconds != 0 && standby_seconds < saver_deadline) {
            // Leave time to show the globe before automatic standby. Manual standby is unchanged.
            seconds = saver_deadline;
        }
    }
#endif
    if (seconds == ui.state.standby_override) return ESP_OK;
    const auto error = LUNASHELL_power_manager_set_scene_standby_override(seconds);
    if (error == ESP_OK) ui.state.standby_override = seconds;
    return error;
}

// command: Latest startup or power-owner handoff.
// Exception: Acknowledges success only after the requested panel frame retires.
esp_err_t apply_command(Command command)
{
    auto &ui = *s_ui;
    invalidate();
    ui.state.last_active_us = 0;
    ui.state.pressed = false;
    const int64_t now_us = esp_timer_get_time();
    ui.state.screensaver_last_touch_us = now_us;
    ui.state.idle_eligible_since_us = -1;
    ui.state.idle_applied = false;
    synchronize_character_theme(ui);
    CODY::dismiss_screensaver(ui.state.screensaver, now_us);
    CODY::suspend_companion_shake(ui.state.shake, now_us);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    ui.state.tilt = {};
    ui.state.screensaver_motion_until_us = 0;
#endif
    if (command == Command::Ready || command == Command::Wake) ui.state.navigation.interact(now_us);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    ui.state.status_trigger_at_us = -1;
    ui.state.status_press_at_us = -1;
    ui.state.mascot_tap_at_us = -1;
    ui.state.mascot_status_at_us = -1;
    ui.state.mascot_shake_hint_at_us = -1;
    ui.state.shake_home_requested = false;
    ui.state.status_motion_marked = false;
    if (command == Command::Wake) ui.character.pet.wake(now_us);
#endif
    FrameView frame{};
    if (command == Command::Ready) {
        CODY::SettingsModel settings{};
        auto error = CODY::read_settings_model(settings);
        if (error != ESP_OK) return error;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        ui.state.codex_pairing_offer =
            settings.onboarding.onboarding_tour_step != static_cast<uint8_t>(CODY::OnboardingTourStep::Completed);
        ui.state.codex_pairing_error = CODY::start_codex_meter();
        error = prepare_standalone_theme_rasters(ui, CODY::standalone_ui_accent());
        if (error != ESP_OK) return error;
#endif
        error = CODY::start_device_setup(ui.state.scene, settings.onboarding.effective_first_boot,
            settings.onboarding.onboarding_tour_step);
        if (error != ESP_OK) return error;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        ui.state.codex_pairing_offer |= CODY::onboarding_muse_setup_active();
#endif
        select_statistics();
        ui.state.statistics_entry = false;
        ui.state.activity_page = ActivityPage::Events;
        ui.state.mascot_home = kStandalonePet ||
            settings.onboarding.onboarding_tour_step == static_cast<uint8_t>(CODY::OnboardingTourStep::Completed);
        ui.character.pixel_demo.showcase.reset(static_cast<uint32_t>(now_us));
        ui.state.audio_refresh_needed = true;
        ui.state.audio_refresh_retry_us = 0;
    }
    if (command == Command::Sleep || command == Command::Shutdown) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        CODY::stop_audio_test(true);
        auto &record = ui.character.recorded_voice;
        update_oobe_music(ui, false, now_us);
        CODY::arm_recorded_voice_wake(false);
        record.home_action_pressed = false;
        record.home_live_pressed = false;
        capture_recorded_voice(record);
        if (record.view.phase != RecordedPhase::Idle)
            CODY::cancel_recorded_voice(record.view.generation);
        record.local_error = ESP_OK;
        record.contact = RecordedAction::None;
        close_recorded_editor(record);
#endif
        if (ui.character.usage_alarm_active) close_usage_alarm(ui);
        if (ui.character.event_cody_active) close_event_cody(ui);
        if (ui.character.animation_active) CODY::reset_muse_animation(0);
        ui.character.animation_active = false;
        set_audio_demand(false);
        ui.character.effects.event_sound = {};
        const auto audio = CODY::set_codex_audio_suspended(true);
        if (audio != ESP_OK) ESP_LOGW(kTag, "Audio suspension status (%s)", esp_err_to_name(audio));
        esp_err_t error = ESP_OK;
        if (command == Command::Shutdown) {
            frame.layer = Layer::Message;
            error = CODY::prepare_device_message(ui.state.view, frame.presentation, "Device", "Powering off");
        }
        if (error == ESP_OK) error = render(frame, true, RenderAdmission::LifecycleHandoff);
        if (error == ESP_OK) ui.state.asleep = true;
        else (void)CODY::set_codex_audio_suspended(false);
        return error;
    }
    ui.state.asleep = false;
    const auto audio = CODY::set_codex_audio_suspended(false);
    if (audio != ESP_OK) ESP_LOGW(kTag, "Audio resume status (%s)", esp_err_to_name(audio));
    esp_err_t error = ESP_OK;
    if (command == Command::ShutdownFailed) {
        frame.layer = Layer::Message;
        error = prepare_failure_message(ui, frame, esp_timer_get_time(), "Cody needs help", "Power off failed", "Use the device menu");
    } else {
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        // Ready has no sampled voice state yet; Wake may retain a pre-standby
        // session. Refresh before effects consume one-shot event identities.
        error = DeviceSnapshotService::instance().readVoiceObservation(ui.model.voice);
#endif
        if (error == ESP_OK) error = prepare_current_view(frame, esp_timer_get_time());
    }
    if (error == ESP_OK) error = render(frame, true, RenderAdmission::LifecycleHandoff);
    if (error == ESP_OK && command == Command::Wake) {
        const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        voice = &ui.model.voice;
#endif
        CODY::play_device_wake_cue(ui.character.effects, voice);
    }
    return error;
}

// command: Serialized request from the startup or power owner.
// Exception: Returns the original worker result or a bounded handoff timeout.
esp_err_t request_command(Command command)
{
    const auto fault = s_terminal_error.load(std::memory_order_acquire);
    if (fault != ESP_OK) return fault;
    const uint32_t ticket = (s_ticket.fetch_add(1, std::memory_order_relaxed) + 1U) << 8U;
    const uint32_t request = ticket | static_cast<uint32_t>(command);
    s_command.store(request, std::memory_order_release);
    const TickType_t started = xTaskGetTickCount();
    const uint32_t timeout_ms = command == Command::Ready ? kReadyTimeoutMs : kPowerTimeoutMs;
    while (s_ack.load(std::memory_order_acquire) != request) {
        const auto error = s_terminal_error.load(std::memory_order_acquire);
        if (error != ESP_OK) return error;
        if (xTaskGetTickCount() - started >= pdMS_TO_TICKS(timeout_ms)) {
            uint32_t pending = request;
            s_command.compare_exchange_strong(pending, 0, std::memory_order_acq_rel);
            ESP_LOGE(kTag, "Display handoff timed out for command %u", static_cast<unsigned>(command));
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(1);
    }
    return s_command_result.load(std::memory_order_relaxed);
}

// sleeping: Target lifecycle of the panel owned by the power manager.
esp_err_t prepare_lifecycle(bool sleeping)
{
    if (!s_ready.load(std::memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    return request_command(sleeping ? Command::Sleep : Command::Wake);
}

// No parameters: offline standby uses the same dark frame and hardware owner.
esp_err_t prepare_offline_standby()
{
    return prepare_lifecycle(true);
}

// ui: Display owner holding the last retired layer and the authenticated notice observation.
// frame_now_us: Monotonic time of that completed presentation.
// Exception: No exceptions. An unavailable preference or origin leaves the notice in the inbox.
void admit_event_cody(DeviceRuntime &ui, int64_t frame_now_us)
{
    const auto &effects = ui.character.effects;
    if (effects.event_visual_sequence != ui.character.event_visual_seen) {
        LUNASHELL::CodyEventVisualObservation preference{};
        const auto preference_error = DeviceSnapshotService::instance().readCodyEventVisualObservation(preference);
        const bool eligible_layer = ui.state.retired.valid && (ui.state.retired.layer == Layer::Mascot ||
            ui.state.retired.layer == Layer::Dashboard || ui.state.retired.layer == Layer::Counter);
        if (preference_error == ESP_OK && preference.valid && preference.last_error == ESP_OK && preference.enabled &&
            effects.event_online && effects.event_visual_at_us > 0 && frame_now_us >= effects.event_visual_at_us &&
            effects.event.kind == effects.event_visual_kind && effects.event.state == LUNASHELL::CodexEventState::Pending &&
            std::strcmp(effects.event_visual_request, effects.event.request_id) == 0 &&
            eligible_layer && !ui.state.pressed &&
            !ui.state.asleep && !ui.state.boot_menu_open && !ui.character.animation_active && !ui.character.usage_alarm_active &&
            !ui.character.event_cody_active && !ui.state.audio_open && !ui.state.diagnostics &&
            (!CODY::device_effects_require_attention(effects) ||
             effects.event.kind == LUNASHELL::CodexEventKind::ReplyReady) && ui.state.battery_banner.sequence == 0) {
            ui.character.event_cody_active = true;
            ui.character.event_cody_started_us = frame_now_us;
            ui.character.event_cody_kind = effects.event_visual_kind;
            ui.character.event_cody_severity = effects.event.severity;
            std::memcpy(ui.character.event_cody_request, effects.event.request_id, sizeof(ui.character.event_cody_request));
            std::memcpy(ui.character.event_cody_title, effects.event.title, sizeof(ui.character.event_cody_title));
            const char *origin = effects.event.origin_title[0] != '\0' ? effects.event.origin_title : "Chat title unavailable";
            switch (effects.event.severity) {
            case LUNASHELL::CodexEventSeverity::Information: origin = "Computer - information"; break;
            case LUNASHELL::CodexEventSeverity::Warning: origin = "Computer - warning"; break;
            case LUNASHELL::CodexEventSeverity::Critical: origin = "Computer - critical"; break;
            case LUNASHELL::CodexEventSeverity::None: break;
            }
            const auto origin_error = prepare_event_cue_origin(ui.character, origin);
            if (origin_error != ESP_OK) {
                ui.character.event_cody_active = false;
                ESP_LOGW(kTag, "Notification origin preparation failed (%s)", esp_err_to_name(origin_error));
            } else {
                auto &preview = ui.character.animation_preview;
                preview.manual = true;
                preview.manual_playing = true;
                const auto severity = effects.event.severity;
                const bool critical = severity == LUNASHELL::CodexEventSeverity::Critical ||
                    effects.event_visual_kind == LUNASHELL::CodexEventKind::ChecksFailed;
                const bool warning = severity == LUNASHELL::CodexEventSeverity::Warning;
                preview.manual_pose = critical ? CODY::PixelAvatarPose::Error :
                    warning ? CODY::PixelAvatarPose::Thinking : CODY::PixelAvatarPose::Reply;
                preview.manual_symbol = critical ? CODY::MuseSymbol::Exclamation :
                    warning ? CODY::MuseSymbol::Sweat : CODY::MuseSymbol::Heart;
                preview.manual_working = false;
                preview.manual_elapsed_us = 0;
                preview.manual_needs_compose = true;
                invalidate();
            }
            ui.character.event_visual_seen = effects.event_visual_sequence;
        }
    }
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// ui: Display and navigation owner.
// now_us: Monotonic reference after acquiring the IMU observation.
// motion_error: Exact outcome of the canonical motion read.
// shaken: Whether shake already claimed this sample.
// Exception: Preserves the requested navigation transition error.
esp_err_t observe_standalone_tilt(DeviceRuntime &ui, int64_t now_us, esp_err_t motion_error, bool shaken)
{
    auto &tilt = ui.state.tilt;
    const auto clear = [&tilt] { tilt.progress = 0; tilt.started_at_us = 0; };
    const auto &imu = ui.model.motion.imu;
    const int64_t sampled_at = imu.last_success_at_us;
    if (shaken || ui.state.asleep || motion_error != ESP_OK || imu.health != LUNASHELL::DeviceHealth::Ready ||
        !imu.data_valid || imu.data_stale || imu.last_error != ESP_OK || sampled_at <= 0 ||
        sampled_at > now_us || now_us - sampled_at > 350000) {
        tilt.level = false;
        clear();
        return ESP_OK;
    }

    float horizontal = -imu.acceleration_mps2[1];
    float vertical = -imu.acceleration_mps2[0];
    const float z = imu.acceleration_mps2[2];
    const float magnitude = horizontal * horizontal + vertical * vertical + z * z;
    const auto rotation = ui.model.motion.rendering_rotation_degrees;
    switch (rotation) {
    case 90: std::swap(horizontal, vertical); vertical = -vertical; break;
    case 180: horizontal = -horizontal; vertical = -vertical; break;
    case 270: std::swap(horizontal, vertical); horizontal = -horizontal; break;
    default: break;
    }
    if (tilt.rotation != rotation || sampled_at < tilt.sampled_at_us ||
        (tilt.sampled_at_us != 0 && sampled_at - tilt.sampled_at_us > 350000)) {
        tilt = {};
        tilt.rotation = rotation;
    }
    const bool fresh = sampled_at > tilt.sampled_at_us;
    tilt.sampled_at_us = sampled_at;

    // Gravity from a steady hold admits paging. Translational bursts belong to shake.
    if (!std::isfinite(magnitude) || magnitude < 7.8f * 7.8f || magnitude > 11.6f * 11.6f) {
        clear();
        return ESP_OK;
    }
    // A screen held upright has a large steady vertical gravity component.
    // Reject a diagonal push relative to the user's grip, not to a flat desk.
    if (!tilt.level && fresh && std::abs(horizontal) < 2.15f) {
        tilt.neutral_horizontal = horizontal;
        tilt.neutral_vertical = vertical;
        tilt.level = true;
    }
    if (tilt.level && std::abs(horizontal - tilt.neutral_horizontal) < 1.45f) {
        if (fresh) tilt.neutral_vertical = vertical;
        clear();
        return ESP_OK;
    }
    horizontal -= tilt.neutral_horizontal;

    const auto layer = ui.state.retired.layer;
    const bool meter_page = layer == Layer::Counter || layer == Layer::ModelCosts;
    const bool audio = layer == Layer::Audio && ui.state.audio_view.page != CODY::AudioPage::Combined &&
        ui.state.audio_view.test.phase == CODY::AudioTestPhase::Idle;
    if (!tilt.level || ui.state.pressed || !ui.state.retired.valid ||
        (layer != Layer::Scene && !meter_page && !audio)) {
        clear();
        return ESP_OK;
    }
    const uint32_t route = layer == Layer::Scene ? ui.state.completed_scene.content.control_revision :
        audio ? static_cast<uint32_t>(ui.state.audio_page) : ui.state.counter_page;
    // Reverse paging after rotation and grip calibration. The vector and every
    // destination share this sign. Touch and the mascot still use their own axes.
    const int sign = horizontal < 0 ? 1 : -1;
    const auto direction = sign > 0 ? CODY::LateralNavigation::Next : CODY::LateralNavigation::Previous;
    if (tilt.layer != layer || tilt.route_revision != route || tilt.progress * sign < 0) clear();
    tilt.layer = layer;
    tilt.route_revision = route;
    const auto step = sign < 0 ? WidgetStep::Previous : WidgetStep::Next;
    const auto page = adjacent_counter_page(ui.state.counter_page, ui.state.counter_mask, step, false);
    const bool available = audio ? (sign > 0) == (ui.state.audio_page == CODY::AudioPage::Speaker) :
        meter_page ? page != ui.state.counter_page : CODY::onboarding_tilt_available(direction);
    const bool pageable = audio ||
        (meter_page ? ui.state.counter_mask != 0 : CODY::onboarding_uses_tilt_paging());
    const float threshold = tilt.started_at_us == 0 ? 2.55f : 1.9f;
    if (!pageable || std::abs(horizontal) < threshold ||
        std::abs(vertical - tilt.neutral_vertical) > std::abs(horizontal) * 0.88f) {
        clear();
        return ESP_OK;
    }
    if (!fresh) return ESP_OK;

    if (tilt.started_at_us == 0) tilt.started_at_us = sampled_at;
    const auto held_us = sampled_at - tilt.started_at_us;
    // Keep a short indication at the edge of a carousel without initiating a transition.
    tilt.progress = static_cast<int8_t>(sign * std::min<int64_t>(available ? 16 : 4, 1 + held_us * 16 / 610000));
    if (!available || held_us < 650000) return ESP_OK;

    tilt.level = false;
    clear();
    LUNASHELL_power_manager_note_activity();
    ESP_LOGI(kTag, "Tilt page %s at %u degrees", sign > 0 ? "right" : "left", unsigned(rotation));
    if (audio) return activate(sign > 0 ? Target::AudioMicrophonePage : Target::AudioSpeakerPage);
    if (meter_page) {
        ui.state.counter_page = page;
        invalidate();
        return ESP_OK;
    }
    const auto revision = ui.state.scene.content.revision;
    const auto error = CODY::handle_onboarding_tilt(ui.state.scene, direction);
    ui.state.scene_dirty = ui.state.scene_dirty || ui.state.scene.content.revision != revision;
    return error;
}
#endif

// now_us: One worker tick's monotonic sample time.
// Exception: Returns a required acquisition, route or raster failure.
esp_err_t update_and_draw(int64_t now_us)
{
    auto &ui = *s_ui;
    LUNASHELL::CodyOptionsObservation counter_options{};
    const auto counter_error = DeviceSnapshotService::instance().readCodyOptionsObservation(counter_options);
    if constexpr (!kStandalonePet) synchronize_character_theme(ui);
    ui.settings.counter_mode_error = counter_error != ESP_OK ? counter_error :
        counter_options.preferences.counter_mode_error != ESP_OK ? counter_options.preferences.counter_mode_error :
        !counter_options.preferences.counter_mode_valid ? ESP_ERR_INVALID_STATE : ESP_OK;
    ui.settings.counter_mode_valid = ui.settings.counter_mode_error == ESP_OK;
    if (ui.settings.counter_mode_valid &&
        (ui.settings.counter_mode_enabled != counter_options.preferences.counter_mode_enabled ||
         ui.settings.clock_mode_enabled != counter_options.preferences.clock_mode_enabled)) {
        ui.settings.counter_mode_enabled = counter_options.preferences.counter_mode_enabled;
        ui.settings.clock_mode_enabled = counter_options.preferences.clock_mode_enabled;
        ui.state.counter_page = kStandalonePet ? 0 : counter_start_page(ui.state.counter_pin);
        if ((ui.settings.counter_mode_enabled || ui.settings.clock_mode_enabled) && ui.character.animation_active) {
            ui.character.animation_active = false;
            CODY::reset_muse_animation(0);
        }
        invalidate();
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    ui.settings.weekly_alarm_enabled = counter_error == ESP_OK && counter_options.preferences.weekly_alarm_valid &&
        counter_options.preferences.weekly_alarm_error == ESP_OK && counter_options.preferences.weekly_alarm_enabled;
    if (!ui.settings.weekly_alarm_enabled) {
        ui.character.usage_alarm_state.weekly = {};
        ui.character.meter_quota_blink_started_us = -1;
    }
#endif
    if (!kStandalonePet && counter_error == ESP_OK && counter_options.preferences.weekly_alarm_valid &&
        counter_options.preferences.weekly_alarm_error == ESP_OK &&
        (counter_options.preferences.weekly_alarm_enabled || ui.character.usage_alarm_state.weekly.initialized || ui.character.usage_alarm_active)) {
        const auto link_error = DeviceSnapshotService::instance().readCodexTechnicalObservation(ui.model.dashboard.context);
        const auto &link = ui.model.dashboard.context.link;
        bool peer_ready = link_error == ESP_OK && link.data_valid && link.retained_link_present &&
            !link.pending_pairing_present && !link.command_pending && link.paired_pc_id[0] != '\0' &&
            strnlen(link.paired_pc_id, sizeof(link.paired_pc_id)) < sizeof(link.paired_pc_id);
        if (link_error == ESP_OK && link.data_valid && !link.retained_link_present) {
            ui.character.usage_alarm_state.weekly = {};
            ui.character.usage_alarm_peer[0] = '\0';
            if (ui.character.usage_alarm_active) close_usage_alarm(ui);
        } else if (peer_ready && std::strcmp(ui.character.usage_alarm_peer, link.paired_pc_id) != 0) {
            ui.character.usage_alarm_state.weekly = {};
            std::snprintf(ui.character.usage_alarm_peer, sizeof(ui.character.usage_alarm_peer), "%s", link.paired_pc_id);
            if (ui.character.usage_alarm_active) close_usage_alarm(ui);
        }
        LUNASHELL::CodexWeeklyLimitSnapshot weekly{};
        LUNASHELL::ClockSnapshot clock{};
        const auto weekly_error = DeviceSnapshotService::instance().readCodexWeeklyLimit(weekly);
        const auto clock_error = DeviceSnapshotService::instance().readClockObservation(clock);
        if (peer_ready) {
            const auto confirmation = DeviceSnapshotService::instance().readCodexTechnicalObservation(ui.model.dashboard.context);
            const auto &confirmed = ui.model.dashboard.context.link;
            peer_ready = confirmation == ESP_OK && confirmed.data_valid && confirmed.retained_link_present &&
                !confirmed.pending_pairing_present && !confirmed.command_pending &&
                std::strncmp(ui.character.usage_alarm_peer, confirmed.paired_pc_id, sizeof(ui.character.usage_alarm_peer)) == 0;
        }
        if ((peer_ready && weekly_error == ESP_OK && clock_error == ESP_OK) || !counter_options.preferences.weekly_alarm_enabled) {
            CODY::UsageAlarmNotice notice{};
            CODY::UsageAlarmOptions options{};
            options.enabled = counter_options.preferences.weekly_alarm_enabled;
            const auto alarm_error = CODY::observe_usage_alarms(ui.character.usage_alarm_state, options, weekly, clock, notice);
            if (alarm_error != ESP_OK) ESP_LOGE(kTag, "Weekly alarm observation failed (%s)", esp_err_to_name(alarm_error));
            if (notice.sequence != 0 && ui.character.event_cody_active) close_event_cody(ui);
            if (!options.enabled && ui.character.usage_alarm_active) close_usage_alarm(ui);
            if (ui.character.usage_alarm_active && !ui.character.usage_alarm_presented &&
                notice.sequence != ui.character.usage_alarm_notice.sequence) close_usage_alarm(ui);
            const bool eligible_layer = ui.state.retired.valid && (ui.state.retired.layer == Layer::Mascot ||
                ui.state.retired.layer == Layer::Dashboard || ui.state.retired.layer == Layer::Counter);
            if (alarm_error == ESP_OK && notice.sequence != 0 && !ui.character.usage_alarm_active && eligible_layer &&
                !ui.state.asleep && !ui.state.pressed && !ui.character.animation_active && !ui.state.diagnostics && !ui.state.audio_open &&
                !CODY::device_effects_require_attention(ui.character.effects) && ui.state.battery_banner.sequence == 0) {
                ui.character.usage_alarm_notice = notice;
                ui.character.usage_alarm_active = true;
                ui.character.usage_alarm_presented = false;
                ui.character.usage_alarm_started_us = now_us;
                std::snprintf(ui.character.usage_alarm_title, sizeof(ui.character.usage_alarm_title), "WEEKLY %u%%",
                    static_cast<unsigned>(notice.threshold_percent));
                auto &preview = ui.character.animation_preview;
                preview.manual = true;
                preview.manual_playing = true;
                preview.manual_pose = CODY::PixelAvatarPose::Error;
                preview.manual_symbol = CODY::MuseSymbol::Exclamation;
                preview.manual_working = false;
                preview.manual_elapsed_us = 0;
                preview.manual_needs_compose = true;
                CODY::dismiss_screensaver(ui.state.screensaver, now_us);
                invalidate();
            }
        } else if (ui.character.usage_alarm_active && !ui.character.usage_alarm_presented) close_usage_alarm(ui);
    } else if (ui.character.usage_alarm_active && !ui.character.usage_alarm_presented) {
        close_usage_alarm(ui);
    }
    if (ui.character.usage_alarm_active && ui.character.usage_alarm_presented && now_us - ui.character.usage_alarm_started_us >= 6000000)
        close_usage_alarm(ui);
    if (ui.character.event_cody_active && now_us - ui.character.event_cody_started_us >= 3000000) close_event_cody(ui);
    const int64_t delta = ui.state.last_active_us == 0 ? 0 : now_us - ui.state.last_active_us;
    ui.state.awake_us += delta;
    ui.state.last_active_us = now_us;
    esp_err_t error = ESP_OK;
    if (ui.state.scene.valid && ui.state.retired.valid && ui.state.retired.layer == Layer::Scene &&
        ui.state.completed_scene.definition == ui.state.scene.definition) {
        error = CODY::advance_scene(ui.state.scene, delta);
    }
    if (error == ESP_OK) error = update_navigation();
    if (error == ESP_OK) error = apply_standby_override();
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (error == ESP_OK) error = DeviceSnapshotService::instance().readVoiceObservation(ui.model.voice);
#endif
    if (error != ESP_OK) return error;
    LUNASHELL::CodyIdleObservation idle{};
    const auto idle_error = DeviceSnapshotService::instance().readCodyIdleObservation(idle);
    ui.settings.idle_error = idle_error != ESP_OK ? idle_error : idle.last_error != ESP_OK ? idle.last_error :
        !idle.valid ? ESP_ERR_INVALID_STATE : ESP_OK;
    if (idle_error == ESP_OK && idle.valid && idle.last_error == ESP_OK &&
        (!ui.settings.idle_policy.valid || ui.settings.idle_policy.show_muse != idle.show_muse ||
         ui.settings.idle_policy.delay_seconds != idle.delay_seconds)) {
        ui.settings.idle_policy = idle;
        ui.state.idle_eligible_since_us = -1;
        ui.state.idle_applied = false;
    } else if (idle_error != ESP_OK || !idle.valid || idle.last_error != ESP_OK) {
        ui.settings.idle_policy.valid = false;
    }
    bool idle_eligible = !kStandalonePet && ui.settings.idle_policy.valid && !ui.state.asleep && !ui.state.pressed && !ui.state.boot_menu_open &&
        !ui.character.animation_active && !ui.character.usage_alarm_active && !ui.character.event_cody_active && !ui.state.audio_open && !ui.state.diagnostics &&
        CODY::onboarding_dashboard_active() && ui.state.retired.valid &&
        (ui.state.retired.layer == Layer::Counter || ui.state.retired.layer == Layer::Mascot || ui.state.retired.layer == Layer::Dashboard) &&
        ui.state.screensaver.phase != CODY::ScreensaverPhase::Visible &&
        !CODY::device_effects_require_attention(ui.character.effects) && ui.state.battery_banner.sequence == 0;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    idle_eligible = idle_eligible && !voice_visible(now_us);
#endif
    if (!idle_eligible) {
        ui.state.idle_eligible_since_us = -1;
        ui.state.idle_applied = false;
    } else {
        if (ui.state.idle_eligible_since_us < 0 || now_us < ui.state.idle_eligible_since_us)
            ui.state.idle_eligible_since_us = now_us;
        const int64_t idle_since = std::max(ui.state.idle_eligible_since_us, ui.state.screensaver_last_touch_us);
        if (!ui.state.idle_applied && now_us >= idle_since &&
            now_us - idle_since >= static_cast<int64_t>(ui.settings.idle_policy.delay_seconds) * 1000000LL) {
            ui.state.idle_applied = true;
            ui.state.boot_section = ui.settings.idle_policy.show_muse ? BootSection::Events : BootSection::Counters;
            ui.state.mascot_home = ui.settings.idle_policy.show_muse;
            if (!ui.settings.idle_policy.show_muse) ui.state.activity_page = ActivityPage::Statistics;
            invalidate();
        }
    }
    bool shake_allowed = true;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    // Movement during an audio test or recording must not claim a Home transition.
    shake_allowed = !ui.state.asleep && !ui.state.pressed && !ui.state.audio_open &&
        !CODY::onboarding_standalone_audio_active() && ui.state.retired.layer != Layer::RecordedVoice;
#endif
    const auto navigation = CODY::update_device_navigation(ui.model, ui.state, now_us, shake_allowed);
    // Acquisition may have published a new IMU sample during the scene or
    // snapshot update. Compare it against a timestamp taken after the read.
    const int64_t frame_now_us = esp_timer_get_time();
    if (!ui.state.pressed) {
        LUNASHELL::CodyParallaxObservation preference{};
        const auto preference_error = DeviceSnapshotService::instance().readCodyParallaxObservation(preference);
        const auto level = preference_error == ESP_OK && preference.valid && preference.last_error == ESP_OK &&
            preference.level <= 3 ? static_cast<CODY::ParallaxLevel>(preference.level) : CODY::ParallaxLevel::Off;
        const bool active = !ui.state.asleep && ui.state.retired.valid &&
            (ui.state.retired.layer == Layer::Mascot || ui.state.retired.layer == Layer::BootMenu ||
             (ui.state.retired.layer == Layer::Scene && CODY::onboarding_main_menu_active()));
        if (CODY::update_parallax(ui.character.parallax, ui.model.motion.imu, navigation.motion_error,
                ui.model.motion.rendering_rotation_degrees, active, level, frame_now_us)) {
            ui.state.boot_menu.artwork_x = ui.character.parallax.x;
            ui.state.boot_menu.artwork_y = ui.character.parallax.y;
            if (++ui.state.boot_menu.revision == 0) ++ui.state.boot_menu.revision;
            CODY::set_onboarding_menu_parallax(ui.character.parallax.x, ui.character.parallax.y);
            if (ui.state.retired.layer == Layer::Scene && CODY::onboarding_main_menu_active()) ui.state.scene_dirty = true;
        }
    }
    // Animate only the visible quick menu at under one update per second.
    // Never retire a new menu revision while an existing touch is in progress.
    if (!kStandalonePet && ui.state.boot_menu_open && !ui.state.asleep && !ui.state.pressed && ui.state.retired.valid &&
        ui.state.retired.layer == Layer::BootMenu) {
        const int64_t tick = frame_now_us / 1200000;
        if (tick != ui.state.boot_menu_animation_tick) {
            ui.state.boot_menu_animation_tick = tick;
            ui.state.boot_menu.animation_phase = (tick & 1) != 0;
            if (++ui.state.boot_menu.revision == 0) ++ui.state.boot_menu.revision;
        }
    } else if (!ui.state.boot_menu_open) {
        ui.state.boot_menu_animation_tick = -1;
    }
    observe_chrome_motion(ui, frame_now_us, navigation.motion_error);
    bool may_return_home = navigation.shaken && !ui.state.mascot_home && CODY::onboarding_dashboard_active() &&
        !ui.state.audio_open && !ui.state.diagnostics;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    may_return_home = may_return_home && !voice_visible(now_us);
#endif
    const bool standalone_home = ui.state.retired.valid && (ui.state.retired.layer == Layer::Mascot ||
        ui.state.retired.layer == Layer::HomeClock ||
        (ui.state.retired.layer == Layer::Counter && ui.state.counter_page == 0));
    if (kStandalonePet && navigation.shaken && !standalone_home && !CODY::onboarding_first_run_active() &&
        !ui.state.pressed && !CODY::onboarding_restart_pending()) {
        LUNASHELL_power_manager_note_activity();
        ui.state.counter_page = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        ui.state.shake_home_requested = true;
#endif
        s_home_requested.store(true, std::memory_order_release);
    } else if (!kStandalonePet && may_return_home) {
        LUNASHELL_power_manager_note_activity();
        CODY::dismiss_screensaver(ui.state.screensaver, now_us);
        select_statistics();
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto tilt_error = observe_standalone_tilt(ui, frame_now_us, navigation.motion_error, navigation.shaken);
    if (tilt_error != ESP_OK) return tilt_error;
#endif

#if CONFIG_LUNASHELL_BUILD_ENABLE_WIFI && CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
    if (ui.character.animation_active && frame_now_us >= ui.character.animation_deadline_us) {
        ui.character.animation_active = false;
        CODY::reset_muse_animation(0);
        invalidate();
    }
    LUNASHELL::CodexAnimationRequest animation{};
    const auto animation_result = LUNASHELL::takeCodexAnimation(animation);
    esp_err_t animation_outcome = ESP_OK;
    if (animation_result == ESP_OK) {
        if (ui.character.usage_alarm_active) close_usage_alarm(ui);
        if (ui.character.event_cody_active) close_event_cody(ui);
        // Account for the visible interval before changing the playback state.
        auto &preview = ui.character.animation_preview;
        if (ui.character.animation_active && preview.visible && ui.state.awake_us >= preview.observed_active_us) {
            if (preview.manual_playing) {
                preview.manual_elapsed_us += static_cast<uint64_t>(ui.state.awake_us - preview.observed_active_us);
            }
            preview.observed_active_us = ui.state.awake_us;
        }
        using Op = LUNASHELL::CodexAnimationOperation;
        struct Entry { CODY::PixelAvatarPose pose; CODY::MuseSymbol symbol; bool working; };
        static constexpr Entry entries[] = {
            {CODY::PixelAvatarPose::Idle, CODY::MuseSymbol::None, false},
            {CODY::PixelAvatarPose::Listening, CODY::MuseSymbol::Question, false},
            {CODY::PixelAvatarPose::Thinking, CODY::MuseSymbol::Thinking, false},
            {CODY::PixelAvatarPose::Thinking, CODY::MuseSymbol::None, true},
            {CODY::PixelAvatarPose::Reply, CODY::MuseSymbol::Idea, false},
            {CODY::PixelAvatarPose::Error, CODY::MuseSymbol::Exclamation, false},
            {CODY::PixelAvatarPose::Sleep, CODY::MuseSymbol::Sleep, false},
            {CODY::PixelAvatarPose::Waking, CODY::MuseSymbol::None, false},
            {CODY::PixelAvatarPose::Idle, CODY::MuseSymbol::Heart, false},
            {CODY::PixelAvatarPose::Idle, CODY::MuseSymbol::Sweat, false},
            {CODY::PixelAvatarPose::Error, CODY::MuseSymbol::Tension, false},
            {CODY::PixelAvatarPose::Thinking, CODY::MuseSymbol::Question, false},
            {CODY::PixelAvatarPose::Listening, CODY::MuseSymbol::Exclamation, false},
        };
        const auto index = static_cast<size_t>(animation.scene);
        if (index >= std::size(entries)) {
            animation_outcome = ESP_ERR_INVALID_ARG;
        } else if (animation.operation == Op::Normal) {
            if (ui.character.animation_active) CODY::reset_muse_animation(0);
            ui.character.animation_active = false;
            invalidate();
        } else if (animation.operation == Op::Select && !ui.character.animation_active &&
            (!ui.state.retired.valid || (ui.state.retired.layer != Layer::Mascot && ui.state.retired.layer != Layer::Dashboard))) {
            animation_outcome = ESP_ERR_INVALID_STATE;
        } else if (animation.operation == Op::Select) {
            const auto &entry = entries[index];
            CODY::reset_muse_animation(0);
            ui.character.animation_scene = animation.scene;
            ui.character.animation_preview.manual = true;
            ui.character.animation_preview.manual_pose = entry.pose;
            ui.character.animation_preview.manual_symbol = entry.symbol;
            ui.character.animation_preview.manual_working = entry.working;
            ui.character.animation_preview.manual_elapsed_us = 0;
            ui.character.animation_preview.manual_playing = false;
            ui.character.animation_preview.manual_needs_compose = true;
            ui.character.animation_active = true;
            ui.character.animation_deadline_us = frame_now_us + 300000000;
            CODY::dismiss_screensaver(ui.state.screensaver, frame_now_us);
            invalidate();
        } else if (!ui.character.animation_active || animation.scene != ui.character.animation_scene) {
            animation_outcome = ESP_ERR_INVALID_STATE;
        } else {
            if (animation.operation == Op::Restart) {
                CODY::reset_muse_animation(0);
                ui.character.animation_preview.manual_elapsed_us = 0;
            }
            ui.character.animation_preview.manual_playing = animation.operation != Op::Pause;
            ui.character.animation_deadline_us = frame_now_us + 300000000;
            if (animation.operation == Op::Restart || animation.operation == Op::Pause) invalidate();
        }
    }
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_WIFI && CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
    LUNASHELL::CodexDebugScreenRequest debug{};
    const auto debug_result = LUNASHELL::takeCodexDebugScreen(debug);
    if (debug_result == ESP_OK) {
        if (ui.character.animation_active) {
            ui.character.animation_active = false;
            CODY::reset_muse_animation(0);
        }
        ui.state.diagnostics = debug.screen == LUNASHELL::CodexDebugScreen::Character;
        invalidate();
    } else if (debug_result != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(kTag, "Diagnostics request unavailable (%s)", esp_err_to_name(debug_result));
    }
#endif
    FrameView frame{};
    error = prepare_current_view(frame, frame_now_us, navigation.motion_error, navigation.shaken);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (frame.layer == ui.state.tilt.layer) frame.tilt_progress = ui.state.tilt.progress;
#endif
    if (error == ESP_OK) error = render(frame);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (error == ESP_OK) update_oobe_music(ui,
        ui.state.retired.layer == Layer::Scene && CODY::onboarding_standalone_tutorial_active(), frame_now_us);
    if (error == ESP_OK && frame.meter_alarm.sequence != 0 && ui.state.retired.valid &&
        ui.state.retired.layer == Layer::Counter) {
        CODY::acknowledge_usage_alarm(ui.character.usage_alarm_state, frame.meter_alarm);
        ui.character.meter_quota_blink_started_us = esp_timer_get_time();
        if (!ui.model.dashboard.clock.quiet) {
            constexpr lunashell_audio_request_t beep{nullptr, 1920, 16000, 0x4343FF06U,
                LUNASHELL_AUDIO_CODEX, LUNASHELL_CODEX_CUE_NOTICE, 1, 0,
                LUNASHELL_AUDIO_WAVE_TRIANGLE, 940, 1000, 80, 160, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_NOTICE};
            lunashell_audio_cue_status_t status{};
            const auto audio_error = CODY::submit_audio_cue(beep, status, CODY::PreferenceId::AlertLevel);
            if (audio_error != ESP_OK) ESP_LOGW(kTag, "Meter beep failed (%s)", esp_err_to_name(audio_error));
        }
    }
#endif
    if (error == ESP_OK) admit_event_cody(ui, frame_now_us);
    if (error == ESP_OK && ui.character.usage_alarm_active && !ui.character.usage_alarm_presented && ui.state.retired.valid &&
        ui.state.retired.layer == Layer::UsageAlarm) {
        CODY::acknowledge_usage_alarm(ui.character.usage_alarm_state, ui.character.usage_alarm_notice);
        ui.character.usage_alarm_presented = true;
        ui.character.usage_alarm_started_us = esp_timer_get_time();
        const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        voice = &ui.model.voice;
#endif
        (void)CODY::play_pet_cue(ui.character.effects, ui.character.usage_alarm_notice.cue, voice);
    }
    if (error == ESP_OK && ui.state.retired.valid && ui.state.retired.layer == Layer::CodexBrowser &&
        ui.state.codex_browser.bookmark_sound_pending) {
        ui.state.codex_browser.bookmark_sound_pending = false;
        play_bookmark_cue(ui);
    }
    if (error == ESP_OK && ui.state.questions_navigation_sound_pending) {
        ui.state.questions_navigation_sound_pending = false;
        if (ui.state.retired.valid && ui.state.retired.layer == Layer::Events &&
            ui.state.browser_destination == CODY::CodexBrowserDestination::Events &&
            ui.state.codex_browser.route == CODY::CodexBrowserRoute::PendingQuestions) {
            play_questions_cue(ui);
        }
    }
    if (error == ESP_OK && ui.state.activity_navigation_sound_pending) {
        ui.state.activity_navigation_sound_pending = false;
        if (ui.state.retired.valid && ui.state.retired.layer == Layer::CurrentTurn &&
            ui.state.browser_destination == CODY::CodexBrowserDestination::CurrentTurn) {
            play_activity_cue(ui);
        }
    }
    const bool cody_now_retired = error == ESP_OK && frame.cody_now_live && ui.state.retired.valid &&
        ui.state.retired.layer == Layer::CodyNow && ui.state.retired.content_revision == frame.presentation.content.revision;
    if (cody_now_retired || ui.character.effects.cody_now_sound.turn != 0) {
        const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        voice = &ui.model.voice;
#endif
        auto sound_phase = CODY::CodyNowSoundPhase::Quiet;
        if (ui.state.cody_now.pose == CODY::CodyNowPose::Compacting) sound_phase = CODY::CodyNowSoundPhase::Compacting;
        if (ui.state.cody_now.pose == CODY::CodyNowPose::Typing) sound_phase = CODY::CodyNowSoundPhase::Typing;
        CODY::update_cody_now_sound(ui.character.effects,
            cody_now_retired ? &ui.model.dashboard.context : nullptr, sound_phase, voice, esp_timer_get_time());
    }
    const auto cue_layer = ui.state.retired.layer;
    const auto startup_symbol = ui.state.retired.valid && cue_layer == Layer::Scene
        ? CODY::onboarding_startup_retired_symbol(ui.state.completed_scene) : CODY::MuseSymbol::None;
    const bool live_muse = cue_layer == Layer::Mascot || cue_layer == Layer::Animation;
    if (error == ESP_OK && ui.state.retired.valid &&
        (live_muse || ui.state.retired.message_symbol != CODY::MuseSymbol::None || startup_symbol != CODY::MuseSymbol::None)) {
        const auto &visible = cue_layer == Layer::Animation ? ui.character.animation_preview : ui.character.pixel_demo;
        const auto retired_symbol = ui.state.retired.message_symbol != CODY::MuseSymbol::None ? ui.state.retired.message_symbol :
            live_muse ? visible.retired_symbol : startup_symbol;
        const auto emotion = live_muse ? visible.retired_emotion : CODY::MuseEmotion::None;
        const auto emotion_sequence = live_muse ? visible.retired_emotion_sequence : 0U;
        const bool retired_working = live_muse && visible.retired_working;
        const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        voice = &ui.model.voice;
#endif
        auto &audio = ui.character.presentation_audio;
        CODY::observe_muse_presentation_audio(audio, retired_symbol, emotion, emotion_sequence, frame_now_us + kMuseCueWaitUs);
        if (retired_working != ui.character.announced_working) {
            ui.character.announced_working = retired_working;
            ui.character.working_cue_pending = retired_working;
            ui.character.working_cue_deadline_us = frame_now_us + kMuseCueWaitUs;
        }
        // The shared speaker may be busy with a different event. Retry only while
        // the corresponding retired visual is still present and the cue is fresh.
        // Working has priority; a separately visible reaction can follow it.
        if (ui.character.working_cue_pending) {
            if (frame_now_us >= ui.character.working_cue_deadline_us) {
                ui.character.working_cue_pending = false;
            } else {
                const auto status = CODY::play_device_working_cue(ui.character.effects, voice);
                if (status.state != LUNASHELL_CUE_DROPPED_BUSY) ui.character.working_cue_pending = false;
            }
        }
        const auto cue = CODY::next_muse_presentation_cue(audio, frame_now_us);
        if (!ui.character.working_cue_pending &&
            (cue.symbol != CODY::MuseSymbol::None || cue.emotion != CODY::MuseEmotion::None)) {
            const auto status = CODY::play_device_muse_cue(ui.character.effects, cue.symbol, cue.emotion, voice);
            if (status.state != LUNASHELL_CUE_DROPPED_BUSY) CODY::consume_muse_presentation_cue(audio, cue);
        }
    } else if (error == ESP_OK) {
        ui.character.presentation_audio = {};
        ui.character.announced_working = false;
        ui.character.working_cue_pending = false;
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_WIFI && CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
    if (animation_result == ESP_OK) {
        if (animation_outcome == ESP_OK) {
            const bool visible = ui.state.retired.valid && ui.state.retired.layer == Layer::Animation;
            const bool expected = animation.operation != LUNASHELL::CodexAnimationOperation::Normal;
            if (error != ESP_OK) animation_outcome = error;
            else if (visible != expected) animation_outcome = ESP_ERR_INVALID_STATE;
            if (animation_outcome != ESP_OK && expected) {
                ui.character.animation_active = false;
                CODY::reset_muse_animation(0);
            }
        }
        const auto ack = LUNASHELL::completeCodexAnimation(animation, animation_outcome);
        if (ack != ESP_OK) ESP_LOGW(kTag, "Animation acknowledgement failed (%s)", esp_err_to_name(ack));
    }
    if (debug_result == ESP_OK) {
        const bool matched = (debug.screen == LUNASHELL::CodexDebugScreen::Character) ==
            (ui.state.retired.valid && ui.state.retired.layer == Layer::Diagnostics);
        const auto outcome = error == ESP_OK && !matched ? ESP_ERR_INVALID_STATE : error;
        const auto ack = LUNASHELL::completeCodexDebugScreen(debug, outcome, 0);
        if (ack != ESP_OK) ESP_LOGW(kTag, "Diagnostics acknowledgement failed (%s)", esp_err_to_name(ack));
    }
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (error == ESP_OK && frame.layer == Layer::Voice) {
        ui.state.presented_voice_session = ui.model.voice.input.started_at_us;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
        LUNASHELL::VoiceInputPhase studio_phase{};
        if (studio_voice_phase(studio_phase)) return ESP_OK;
#endif
        if (ui.model.voice.input.phase == VoicePhase::Preparing && ui.model.voice.input.destination_title[0] != '\0') {
            bool accepted = false;
            error = LUNASHELL::beginVoiceInputCountdown(ui.state.presented_voice_session, accepted);
        }
    }
#endif
    return error;
}

// ui: Display-owned audio outcome and canonical voice observation.
// cue: One startup transition whose sound has not yet been admitted.
// Returns false while the first-boot voice observation or audio mailbox is pending.
bool try_startup_pet_cue(DeviceRuntime &ui, CODY::PetCue cue)
{
    const LUNASHELL::VoiceSnapshot *voice = nullptr;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    const auto observation_error = DeviceSnapshotService::instance().readVoiceObservation(ui.model.voice);
    if (observation_error != ESP_OK) {
        if (cue == CODY::PetCue::FirstBootMelody) return false;
        ESP_LOGW(kTag, "Startup pet cue voice observation failed (%s)", esp_err_to_name(observation_error));
        return true;
    }
    voice = &ui.model.voice;
#endif
    const auto error = CODY::play_pet_cue(ui.character.effects, cue, voice);
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    const auto &live_cue = ui.character.effects.pet_audio_status;
    if (s_studio_live_active.load(std::memory_order_acquire) &&
        (live_cue.request_sequence != 0 || live_cue.state != LUNASHELL_CUE_DROPPED_BUSY)) {
        if (s_studio_live_cue_count < std::size(s_studio_live_cues))
            s_studio_live_cues[s_studio_live_cue_count++] = live_cue;
        else s_studio_live_record_error.store(ESP_ERR_NO_MEM, std::memory_order_release);
    }
#endif
    if (cue == CODY::PetCue::FirstBootMelody && error == ESP_ERR_NOT_FINISHED) return false;
    return error != ESP_OK || ui.character.effects.pet_audio_status.state != LUNASHELL_CUE_DROPPED_BUSY;
}

// ui: Serialized boot frame state. Each resource frame receives its original visible dwell.
// Exception: Returns the real display frame error; a parked panel can be retried.
esp_err_t advance_branding(DeviceRuntime &ui)
{
    if (!LUNASHELL_display_runtime_writes_allowed()) return ESP_OK;
    const bool starting = ui.state.branding_phase == BrandingPhase::AwaitingReady;
    if (starting) {
        // The startup owner posts Ready after radio DMA parking and final log archival.
        // Until then, the first retired frame stays visible without consuming animation time.
        const auto request = s_command.load(std::memory_order_acquire);
        if (static_cast<Command>(request & 0xffU) != Command::Ready) return ESP_OK;
    } else if (ui.state.boot_ding_pending) {
        const auto now_us = esp_timer_get_time();
        if (ui.state.first_boot_melody && ui.character.effects.boot_cue_requested &&
            ui.character.effects.boot_audio_error != ESP_OK) {
            // A failed restored output policy must not start the first-run melody.
            ui.state.boot_ding_pending = false;
        } else if (ui.state.first_boot_melody && ui.state.music_request.requested) {
            // Storage owns its bounded wait; the animation continues. Never admit
            // music after this boot has abandoned its exact consumption request.
            if (now_us >= ui.state.first_boot_storage_deadline_us) {
                ui.character.effects.boot_cue_requested = true;
                ui.character.effects.boot_audio_error = ESP_ERR_TIMEOUT;
                ui.state.boot_ding_pending = false;
                ESP_LOGW(kTag, "First-boot music consumption exceeded its display wait");
            }
        } else if (ui.state.first_boot_melody && ui.state.music_request.error != ESP_OK) {
            ui.character.effects.boot_cue_requested = true;
            ui.character.effects.boot_audio_error = ui.state.music_request.error;
            ui.state.boot_ding_pending = false;
        } else if (ui.state.boot_ding_deadline_us == 0) {
            // The full audio admission window begins only after durable success.
            ui.state.boot_ding_deadline_us = now_us + kStartupCueWaitUs;
        } else if (now_us >= ui.state.boot_ding_deadline_us) {
            ESP_LOGW(kTag, "Startup music or ding was not admitted before its deadline");
            ui.state.boot_ding_pending = false;
        } else if (try_startup_pet_cue(ui, ui.state.first_boot_melody ? CODY::PetCue::FirstBootMelody : CODY::PetCue::BootDing)) {
            ui.state.boot_ding_pending = false;
            const auto &status = ui.character.effects.pet_audio_status;
            if (ui.state.first_boot_melody && status.cue_id == static_cast<uint32_t>(CODY::PetCue::FirstBootMelody) &&
                status.state == LUNASHELL_CUE_DISPATCHED && status.request_sequence != 0) {
                ui.state.first_boot_melody_sequence = status.request_sequence;
                ui.state.first_boot_melody_deadline_us = now_us + 8000000LL;
            }
        }
    }
    if (!starting && esp_timer_get_time() < ui.state.branding_due_us) {
        return ESP_OK;
    }
    const uint16_t next = starting ? 0 : static_cast<uint16_t>(ui.state.branding_frame + 1U);
    if (next == VIBEWARE_BOOT_FRAME_COUNT) {
        if (ui.state.boot_ding_pending) return ESP_OK;
        if (ui.state.first_boot_melody_sequence != 0) {
            lunashell_audio_cue_status_t status{};
            const uint32_t cue_id = static_cast<uint32_t>(CODY::PetCue::FirstBootMelody);
            const auto status_error = LUNASHELL_audio_get_cue_status(ui.state.first_boot_melody_sequence, cue_id, &status);
            const bool active = status_error == ESP_OK &&
                (status.state == LUNASHELL_CUE_DISPATCHED || status.state == LUNASHELL_CUE_PLAYING);
            if (active && esp_timer_get_time() < ui.state.first_boot_melody_deadline_us) return ESP_OK;
            if (active) {
                const auto cancel_error = LUNASHELL_audio_cancel_cue(ui.state.first_boot_melody_sequence, cue_id);
                ESP_LOGW(kTag, "First-boot melody exceeded its deadline; cancel=%s", esp_err_to_name(cancel_error));
            } else if (status_error != ESP_OK || status.state == LUNASHELL_CUE_FAILED) {
                ESP_LOGW(kTag, "First-boot melody did not complete: observation=%s playback=%s",
                    esp_err_to_name(status_error), esp_err_to_name(status.last_error));
            }
            ui.state.first_boot_melody_sequence = 0;
        }
        ui.state.branding_phase = BrandingPhase::Inactive;
        ui.state.birth_active = ui.state.birth_requested;
        ESP_LOGI(kTag, "Boot disk animation completed: %u frames retired", VIBEWARE_BOOT_FRAME_COUNT);
        return ESP_OK;
    }
    const auto previous = ui.state.branding_frame;
    ui.state.branding_frame = next;
    FrameView frame{};
    frame.layer = Layer::Branding;
    const auto error = render(frame, true);
    if (error == ESP_OK) {
        ui.state.branding_due_us = esp_timer_get_time() + VIBEWARE_boot_frames[next].duration_ms * 1000LL;
        if (starting) {
            ui.state.branding_phase = BrandingPhase::Playing;
            if (ui.state.first_boot_melody) {
                // A visible frame precedes asynchronous durable consumption. Audio
                // admission waits for this exact request's successful receipt.
                ui.state.music_request.requested = true;
            }
            ui.state.boot_ding_pending = true;
            ui.state.first_boot_storage_deadline_us = esp_timer_get_time() + 22000000LL;
            ui.state.boot_ding_deadline_us = ui.state.first_boot_melody ? 0 : esp_timer_get_time() + kStartupCueWaitUs;
            ESP_LOGI(kTag, "Boot disk visible cycle started after service readiness");
        }
    } else if (error == ESP_ERR_NOT_FINISHED) {
        ui.state.branding_frame = previous;
    }
    return error;
}

// ui: Serialized startup state with one authored birth_frame selected by its owner.
// Exception: No exceptions; preparing this selected frame neither advances a lifecycle clock nor requests audio.
void prepare_birth_view(DeviceRuntime &ui)
{
    uint8_t white = 0;
    if (ui.state.birth_frame < kBirthWhiteHoldFrames) white = 255;
    else if (ui.state.birth_frame < kBirthMuseStartFrame) {
        white = static_cast<uint8_t>((kBirthMuseStartFrame - 1U - ui.state.birth_frame) * 255U /
                                     (kBirthMuseStartFrame - kBirthWhiteHoldFrames - 1U));
    }
    ui.state.birth_background = CODY2D::fade_rgb565_to_black(CODY::Theme::text_bright, white);
    if (ui.state.birth_frame >= kBirthMuseStartFrame) {
        const bool greeting = ui.state.birth_frame >= kBirthWelcomeFrame;
        const uint32_t avatar_ms = (ui.state.birth_frame - kBirthMuseStartFrame) * kBirthFrameMs;
        const uint32_t greeting_ms = greeting ? (ui.state.birth_frame - kBirthWelcomeFrame) * kBirthFrameMs : 0;
        CODY::MuseVisualStyle birth_style{};
        birth_style.appearance = ui.character.animation_preview.visual_style.appearance;
        CODY::compose_pixel_avatar(ui.character.birth_avatar,
            greeting ? CODY::PixelAvatarPose::Reply : CODY::PixelAvatarPose::Idle,
            avatar_ms, greeting ? greeting_ms : avatar_ms,
            greeting ? greeting_ms : CODY::kPixelAvatarReactionMs, 0.0f, false, birth_style);
        const auto opacity = static_cast<uint8_t>(std::min<uint32_t>(255U,
            (ui.state.birth_frame - kBirthMuseStartFrame) * 255U / (kBirthMuseFadeFrames - 1U)));
        for (auto &color : ui.character.birth_avatar.palette) color = CODY2D::fade_rgb565_to_black(color, opacity);
        for (auto &color : ui.character.birth_avatar.dim_palette) color = CODY2D::fade_rgb565_to_black(color, opacity);
    }
}

// ui: Serialized startup state; only successfully retired frames advance the sequence.
// Exception: Preserves the original rendering failure; parked frames can be retried.
esp_err_t advance_birth_intro(DeviceRuntime &ui)
{
    if (!LUNASHELL_display_runtime_writes_allowed() || esp_timer_get_time() < ui.state.birth_due_us) return ESP_OK;
    if (ui.state.birth_rise_pending) {
        const int64_t now_us = esp_timer_get_time();
        if (now_us >= ui.state.birth_rise_deadline_us) {
            ESP_LOGW(kTag, "Birth rise was not admitted before its deadline");
            ui.state.birth_rise_pending = false;
        } else if (!ui.state.boot_ding_pending && try_startup_pet_cue(ui, CODY::PetCue::BirthRise)) {
            ui.state.birth_rise_pending = false;
        } else {
            // Keep the first white frame on screen while the admitted ding retires.
            ui.state.birth_due_us = now_us + kBirthFrameMs * 1000LL;
            return ESP_OK;
        }
    }
    prepare_birth_view(ui);
    FrameView frame{};
    frame.layer = Layer::Birth;
    const auto error = render(frame, true);
    if (error != ESP_OK) return error;
    if (ui.state.birth_frame == 0 && !ui.state.first_boot_melody) {
        ui.state.birth_rise_pending = true;
        ui.state.birth_rise_deadline_us = esp_timer_get_time() + kStartupCueWaitUs;
    } else if (ui.state.birth_frame == kBirthWelcomeFrame && !ui.state.first_boot_melody) {
        (void)try_startup_pet_cue(ui, CODY::PetCue::BirthGreeting);
    }
    ++ui.state.birth_frame;
    ui.state.birth_due_us = esp_timer_get_time() + kBirthFrameMs * 1000LL;
    return ESP_OK;
}

// request: Display-owned admission identity and retry timing, never confirmed settings.
// operation: Exact service command to submit or observe.
// now_us: Monotonic retry clock.
// retry: Lifecycle completions retry; one-shot music failure remains silent for this boot.
// Exception: Keeps the original asynchronous error without failing the display worker.
void advance_lifecycle_request(LifecycleRequest &request, CODY::SettingsLifecycleOperation operation,
    int64_t now_us, bool retry)
{
    if (!request.requested) return;
    if (request.sequence != 0) {
        CODY::SettingsLifecycleReceipt receipt{};
        const auto observed = CODY::read_settings_lifecycle_receipt(operation, request.sequence, receipt);
        if (observed == ESP_OK && (receipt.state == CODY::SettingsCommandState::Queued ||
            receipt.state == CODY::SettingsCommandState::Running)) return;
        if (observed == ESP_OK && receipt.state == CODY::SettingsCommandState::Superseded) {
            // A newer explicit setting owns this field. Never replay an old
            // intro-completion intent over a newly requested birth replay.
            request.sequence = 0;
            request.requested = false;
            request.error = ESP_OK;
            return;
        }
        const auto error = observed != ESP_OK ? observed : receipt.error;
        request.sequence = 0;
        request.error = error;
        if (error == ESP_OK) {
            request.requested = false;
            return;
        }
        ESP_LOGW(kTag, "Lifecycle settings operation %u failed (%s)",
            static_cast<unsigned>(operation), esp_err_to_name(error));
        request.retry_at_us = now_us + 5000000;
        if (!retry) request.requested = false;
        return;
    }
    if (now_us < request.retry_at_us) return;
    const auto error = CODY::request_settings_lifecycle(operation, request.sequence, request.expected_revision);
    if (error != ESP_OK) {
        request.error = error;
        request.retry_at_us = now_us + 5000000;
        if (!retry) request.requested = false;
        ESP_LOGW(kTag, "Lifecycle settings operation %u not admitted (%s)",
            static_cast<unsigned>(operation), esp_err_to_name(error));
    }
}

#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
// target: Validated semantic browser target.
// Exception: No exceptions; unknown targets remain Closed and are never treated as browser pages.
CODY::CodexBrowserRoute studio_browser_route(const char *target)
{
    using Route = CODY::CodexBrowserRoute;
    struct NamedRoute { const char *target; Route route; };
    static constexpr NamedRoute routes[]{
        {"cody.codex.hub", Route::Hub}, {"cody.codex.chats", Route::Chats},
        {"cody.codex.turns", Route::Turns}, {"cody.codex.calls", Route::Calls},
        {"cody.codex.active", Route::ActiveCalls}, {"cody.codex.questions", Route::PendingQuestions},
    };
    for (const auto &route : routes) if (std::strcmp(target, route.target) == 0) return route.route;
    return Route::Closed;
}

// target: Stable About child identity selected by the host controller.
// page: Receives the typed InfoPage only for a supported target.
// Exception: No exceptions; unsupported names leave page unchanged.
bool studio_info_page(const char *target, CODY::InfoPage &page)
{
    struct NamedPage { const char *target; CODY::InfoPage page; };
    static constexpr NamedPage pages[]{
        {"cody.info.system", CODY::InfoPage::System}, {"cody.info.memory", CODY::InfoPage::Memory},
        {"cody.info.firmware", CODY::InfoPage::Firmware}, {"cody.info.vibeware", CODY::InfoPage::VibeWare},
        {"cody.info.project", CODY::InfoPage::ProjectLink},
    };
    for (const auto &candidate : pages) if (std::strcmp(target, candidate.target) == 0) {
        page = candidate.page;
        return true;
    }
    return false;
}

// target: Stable dashboard destination with an explicitly prepared account owner.
// screen: Receives the native typed carousel page only for an exact supported name.
// Exception: No exceptions; unknown targets leave screen unchanged.
bool studio_dashboard_page(const char *target, WidgetScreen &screen)
{
    struct NamedPage { const char *target; WidgetScreen screen; };
    static constexpr NamedPage pages[]{
        {"cody.dashboard.device", WidgetScreen::Device}, {"cody.dashboard.reset", WidgetScreen::Reset},
        {"cody.dashboard.limits", WidgetScreen::Limits}, {"cody.dashboard.today", WidgetScreen::Today},
        {"cody.dashboard.seven-days", WidgetScreen::LastSevenDays},
        {"cody.dashboard.token-history", WidgetScreen::TokenHistory},
        {"cody.dashboard.credits", WidgetScreen::Credits}, {"cody.dashboard.account", WidgetScreen::Account},
        {"cody.dashboard.context", WidgetScreen::Context}, {"cody.dashboard.about", WidgetScreen::About},
    };
    for (const auto &page : pages) if (std::strcmp(target, page.target) == 0) {
        screen = page.screen;
        return true;
    }
    return false;
}

// The original debug presenter has no active runtime route in this profile.
// Its bounded readout belongs exclusively to the display owner between frames.
CODY::MemoryDiagnosticReadout s_studio_memory{};

// state: Immutable bounded canonical heap projection retained for this native frame.
// strip: Borrowed logical RGB565 tile owned by the common display transaction.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Preserves the original diagnostic renderer and Back raster errors.
esp_err_t draw_studio_memory_rows(const void *state, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    if (state != &s_studio_memory) return ESP_ERR_INVALID_ARG;
    auto error = CODY::draw_memory_diagnostics_rows(s_studio_memory, CODY::SceneData::body_font,
        strip, first_row, first_column);
    if (error == ESP_OK) error = CODY::draw_debug_view_back_rows(strip, first_row, first_column);
    return error;
}

// ui: Exclusive display owner retaining the canonical diagnostics observation.
// frame: Receives the isolated production memory presenter and its native Back glyph.
// Exception: No numeric heap data is emitted when its acquisition is unavailable.
void prepare_studio_memory(DeviceRuntime &ui, FrameView &frame)
{
    s_studio_memory = {};
    const auto &memory = ui.model.diagnostics.memory;
    if (memory.data_valid && !memory.data_stale && memory.last_error == ESP_OK) {
        s_studio_memory.internal = {memory.internal_heap_total_bytes, memory.internal_free_bytes,
            memory.internal_largest_block_bytes, memory.internal_minimum_free_bytes,
            memory.internal_free_blocks, memory.internal_heap_total_bytes > 0, false};
        s_studio_memory.psram = {memory.psram_heap_total_bytes, memory.psram_free_bytes,
            memory.psram_largest_block_bytes, memory.psram_minimum_free_bytes,
            memory.psram_free_blocks, memory.psram_heap_total_bytes > 0, false};
    }
    frame.presentation = {};
    frame.presentation.content.state = &s_studio_memory;
    frame.presentation.content.draw_rows = draw_studio_memory_rows;
    frame.presentation.content.bounds = {0, 0, kGeometry.width, kGeometry.height};
    frame.back = Target::None;
}

// ui: Exclusive display owner with a freshly reconstructed native mascot view.
// Exception: Preserves canonical theme and native composition errors; no custom pose is substituted.
esp_err_t prepare_studio_muse(DeviceRuntime &ui)
{
    ui.state.mascot_home = true;
    ui.state.boot_section = BootSection::Default;
    ui.state.about_from_options = false;
    ui.state.menu_child = CODY::BootMenuAction::None;
    ui.state.activity_page = ActivityPage::Statistics;
    ui.character.applied_character_theme = UINT8_MAX;
    synchronize_character_theme(ui);
    if (ui.character.theme_error != ESP_OK) return ui.character.theme_error;
    auto &view = ui.character.pixel_demo;
    view.showcase.reset(0);
    CODY::SceneContent primed{};
    const auto error = CODY::prepare_pixel_demo(view, 0, primed);
    if (error == ESP_OK) ui.state.awake_us = CODY::kPixelDemoWakingUs;
    return error;
}

// ui: Display owner retaining the real Muse underlay and canonical saver preference.
// frame: Receives the production saver grid at its first visible animation frame.
// Exception: Preserves owner/preference errors and rejects a blocked or unavailable underlay.
esp_err_t prepare_studio_screensaver(DeviceRuntime &ui, FrameView &frame)
{
    if (frame.layer != Layer::Mascot || !ui.state.mascot_home ||
        ui.character.pixel_demo.elapsed_us < CODY::kPixelDemoWakingUs) return ESP_ERR_INVALID_STATE;
    // This isolated static sample runs only the original presentation owner with
    // an explicit local idle history. It never advances workers or the host clock.
    CODY::ScreensaverModel sample{};
    CODY::update_screensaver(sample, true, 0, 0);
    CODY::update_screensaver(sample, true, 0, static_cast<int64_t>(sample.delay_seconds) * 1000000LL);
    if (sample.settings_error != ESP_OK) return sample.settings_error;
    if (sample.phase != CODY::ScreensaverPhase::Visible || sample.frame != 0) return ESP_ERR_INVALID_STATE;
    ui.state.screensaver = sample;
    frame = {};
    frame.layer = Layer::Screensaver;
    return CODY::prepare_screensaver(ui.state.screensaver, ui.model.dashboard.hardware.clock,
        ui.state.view.screensaver, frame.presentation.content);
}

// frame: Actual display layer selected during a running PC connection replay.
// Exception: No exceptions; an unrelated scene or unexpected surface has no replay identity.
const char *pc_connection_frame_target(const FrameView &frame)
{
    if (frame.layer == Layer::Scene) {
        if (CODY::studio_scene_active("cody.codex.discovering")) return "cody.codex.discovering";
        if (CODY::studio_scene_active("cody.codex.connected")) return "cody.codex.connected";
        if (CODY::studio_scene_active("cody.guide.thanks")) return "cody.guide.thanks";
    }
    if (CODY::onboarding_dashboard_active()) {
        switch (frame.layer) {
        case Layer::Events: return "cody.activity.events";
        case Layer::Dashboard: return "cody.runtime.dashboard";
        case Layer::Mascot: return "cody.home.muse";
        case Layer::Counter: return "cody.runtime.counter";
        case Layer::ModelCosts: return "cody.runtime.model-costs";
        case Layer::HomeClock: return "cody.home.clock";
        case Layer::HomeModePicker: return "cody.home.mode-picker";
        default: break;
        }
    }
    return nullptr;
}

// ui: Display owner retaining the cue request until it is selected or expires.
// frame: Presentation whose concrete layer and model are about to retire.
// Exception: None. Returns null for a different surface or a notice from a different source identity.
const char *notice_frame_target(const DeviceRuntime &ui, const FrameView &frame)
{
    if (frame.layer == Layer::EventCody && ui.character.event_cody_active &&
        frame.presentation.content.state == &ui.character && frame.presentation.content.draw_rows == draw_event_cue_rows &&
        std::strcmp(ui.character.event_cody_request, CODY::host_onboarding::kStudioNoticeId) == 0)
        return "cody.notifications.reaction";
    const char *selected = CODY::studio_open_notice_id();
    if (frame.layer == Layer::Scene && selected &&
        std::strcmp(selected, CODY::host_onboarding::kStudioNoticeId) == 0) return "cody.notifications.detail";
    if (frame.layer == Layer::Mascot && ui.state.mascot_home && CODY::onboarding_dashboard_active())
        return "cody.home.muse";
    return nullptr;
}

// frame: Owner-prepared view about to enter the display transaction.
// Exception: No exceptions; rejects a different effective layer, page or query scope.
bool studio_frame_matches(const FrameView &frame)
{
    const char *target = s_studio_identity.target;
    auto &ui = *s_ui;
    if (s_studio_worker.notice || std::strcmp(target, "cody.notifications.reaction") == 0 ||
        std::strcmp(target, "cody.notifications.detail") == 0) {
        const char *actual = notice_frame_target(ui, frame);
        return actual && std::strcmp(actual, target) == 0;
    }
    if (s_studio_worker.pc_connection) {
        const char *actual = pc_connection_frame_target(frame);
        return actual && std::strcmp(target, actual) == 0;
    }
    if (std::strcmp(target, "cody.boot.branding") == 0) return frame.layer == Layer::Branding;
    if (std::strcmp(target, "cody.boot.birth") == 0) return frame.layer == Layer::Birth &&
        ui.state.birth_frame == s_studio_identity.source_animation_sample_ms / kBirthFrameMs;
    if (!CODY::studio_scene_active(target)) return false;
    if (std::strcmp(target, "cody.home.standby") == 0) return ui.state.asleep &&
        frame.layer == Layer::Blank && std::strcmp(s_studio_identity.service_outcome, "standby") == 0;
    if (std::strcmp(target, "cody.home.wake") == 0) return !ui.state.asleep && ui.state.mascot_home &&
        frame.layer == Layer::Mascot && std::strcmp(s_studio_identity.service_outcome, "woke-from-standby") == 0;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    LUNASHELL::VoiceInputPhase studio_phase{};
    if (studio_voice_phase(studio_phase)) {
        const auto &input = ui.model.voice.input;
        if (frame.layer != Layer::Voice || !ui.model.voice.data_valid || ui.model.voice.data_stale ||
            ui.model.voice.last_error != ESP_OK || input.phase != studio_phase ||
            input.started_at_us != esp_timer_get_time()) return false;
        if (studio_phase == VoicePhase::Delivered || studio_phase == VoicePhase::Failed) {
            const bool delivered = studio_phase == VoicePhase::Delivered;
            return frame.message_mascot && input.end_sent && input.acknowledged_samples == input.captured_samples &&
                input.captured_samples > 0 && std::strcmp(input.destination_title, "Design notes") == 0 &&
                input.error == (delivered ? ESP_OK : ESP_ERR_NOT_ALLOWED) &&
                input.failure == (delivered ? LUNASHELL::VoiceInputFailure::None : LUNASHELL::VoiceInputFailure::PcRejected) &&
                ui.character.pixel_demo.manual_symbol == (delivered ? CODY::MuseSymbol::Heart : CODY::MuseSymbol::Sweat);
        }
        return true;
    }
#endif
    if (std::strcmp(target, "cody.home.muse") == 0)
        return frame.layer == Layer::Mascot && ui.state.mascot_home &&
            ui.character.pixel_demo.visible && !ui.character.pixel_demo.manual &&
            ui.character.pixel_demo.elapsed_us == CODY::kPixelDemoWakingUs;
    if (std::strcmp(target, "cody.home.screensaver") == 0)
        return frame.layer == Layer::Screensaver && ui.state.mascot_home &&
            ui.state.screensaver.phase == CODY::ScreensaverPhase::Visible && ui.state.screensaver.frame == 0 &&
            frame.presentation.content.state == &ui.state.view.screensaver && ui.state.view.screensaver.frame == 0;
    if (std::strcmp(target, "cody.codex.connected") == 0) return frame.layer == Layer::Scene;
    if (std::strcmp(target, "cody.home.boot-menu") == 0)
        return frame.layer == Layer::BootMenu && ui.state.boot_menu_open && ui.state.boot_menu.prepared &&
            frame.presentation.content.state == &ui.state.boot_menu;
    if (std::strcmp(target, "cody.activity.events") == 0)
        return frame.layer == Layer::Events && ui.state.activity_page == ActivityPage::Events;
    if (std::strcmp(target, "cody.activity.current-turn") == 0)
        return frame.layer == Layer::CurrentTurn && ui.state.activity_page == ActivityPage::CurrentTurn &&
            CODY::current_turn_has_data(ui.model.dashboard.context, esp_timer_get_time());
    if (std::strcmp(target, "cody.activity.cody-now") == 0)
        return frame.layer == Layer::CodyNow && frame.presentation.content.state == &ui.state.cody_now &&
            ui.state.cody_now.show_details;
    WidgetScreen screen{};
    if (studio_dashboard_page(target, screen))
        return frame.layer == Layer::Dashboard && ui.state.widgets.selected_screen == screen &&
            (screen != WidgetScreen::About || (!ui.state.about_from_options && ui.state.menu_child != CODY::BootMenuAction::About &&
                ui.state.info_page == CODY::InfoPage::System));
    if (std::strcmp(target, "cody.settings.audio") == 0)
        return frame.layer == Layer::Audio && ui.state.audio_open;
    if (std::strcmp(target, "cody.settings.third-party") == 0)
        return frame.layer == Layer::ThirdParty && ui.state.third_party_open && ui.state.third_party.prepared &&
            frame.presentation.content.state == &ui.state.third_party;
    if (std::strcmp(target, "cody.settings.model-prices") == 0)
        return frame.layer == Layer::Prices && ui.state.prices_open && ui.state.prices.prepared &&
            frame.presentation.content.state == &ui.state.prices && !ui.state.prices.status.valid &&
            ui.state.prices.status.last_error == ESP_ERR_NOT_SUPPORTED && ui.state.prices.row_count == 0;
    if (std::strcmp(target, "cody.diagnostics.memory") == 0)
        return frame.layer == Layer::Diagnostics && frame.presentation.content.state == &s_studio_memory;
    if (std::strcmp(target, "cody.diagnostics.overview") == 0)
        return frame.layer == Layer::Diagnostics && ui.state.diagnostics;
    CODY::InfoPage info{};
    if (studio_info_page(target, info)) return ui.state.widgets.selected_screen == WidgetScreen::About &&
        ui.state.info_page == info && frame.layer == (info == CODY::InfoPage::ProjectLink ? Layer::AboutLink : Layer::Dashboard);
    const auto browser_route = studio_browser_route(target);
    if (browser_route != CODY::CodexBrowserRoute::Closed)
        return frame.layer == Layer::CodexBrowser && ui.state.codex_browser.route == browser_route &&
            ui.state.codex_browser.chat.source.value == s_studio_identity.source_id &&
            ui.state.codex_browser.chat.value == s_studio_identity.chat_id &&
            ui.state.codex_browser.turn.value == s_studio_identity.turn_id;
    return frame.layer == Layer::Scene;
}

// ui: Display owner containing the retained Home route and its retired framebuffer.
// wake: Requests the native wake handoff after a successful dark retirement.
// frame: Receives the final view of this same native display owner.
// Exception: Stops on a failed handoff, an unexpected retired layer or a lost route.
esp_err_t prepare_studio_power_handoff(DeviceRuntime &ui, bool wake, FrameView &frame)
{
    auto error = prepare_current_view(frame, esp_timer_get_time());
    if (error != ESP_OK) return error;
    if (frame.layer != Layer::Mascot || !CODY::onboarding_dashboard_active()) return ESP_ERR_INVALID_STATE;
    error = render(frame, true, RenderAdmission::LifecycleHandoff);
    if (error == ESP_OK) error = apply_command(Command::Sleep);
    if (error != ESP_OK) return error;
    if (!ui.state.asleep || !ui.state.retired.valid || ui.state.retired.layer != Layer::Blank ||
        !ui.state.mascot_home || !CODY::onboarding_dashboard_active()) return ESP_ERR_INVALID_STATE;
    frame = {};
    if (wake) {
        error = apply_command(Command::Wake);
        if (error != ESP_OK) return error;
        if (ui.state.asleep || !ui.state.retired.valid || ui.state.retired.layer != Layer::Mascot ||
            !ui.state.mascot_home || !CODY::onboarding_dashboard_active()) return ESP_ERR_INVALID_STATE;
        error = prepare_current_view(frame, esp_timer_get_time());
    }
    if (error == ESP_OK) std::strcpy(s_studio_identity.service_outcome, wake ? "woke-from-standby" : "standby");
    return error;
}

// ui: Serialized display owner whose browser scratch retains the exact query rows.
// request: Explicit selection checked against the synthetic canonical query owner.
// Exception: Returns unavailable, mismatched parent scope or original query errors.
esp_err_t prepare_studio_browser(DeviceRuntime &ui, const CodyHostStudioCase &request)
{
    auto &browser = ui.state.codex_browser;
    CODY::Domain::StateQuery query{};
    query.kind = CODY::Domain::StateQueryKind::Turn;
    query.turn = {{request.identity.source_id}, request.identity.turn_id};
    auto error = DeviceSnapshotService::instance().readCodexDomainObservation(query, browser.observation);
    if (error != ESP_OK) return error;
    const auto *turn = std::get_if<CODY::Domain::StateTurnPage>(&browser.observation.page);
    if (!turn || turn->count != 1 || turn->rows[0].id != query.turn ||
        turn->rows[0].chat.source.value != request.identity.source_id ||
        turn->rows[0].chat.value != request.identity.chat_id) return ESP_ERR_INVALID_STATE;
    browser.chat = turn->rows[0].chat;
    browser.turn = turn->rows[0].id;
    browser.turns_parent = CODY::CodexBrowserRoute::Chats;
    browser.route = studio_browser_route(request.identity.target);
    browser.refresh_at_us = 0;
    return browser.route == CODY::CodexBrowserRoute::Closed ? ESP_ERR_NOT_SUPPORTED : ESP_OK;
}

enum class StudioRouteGesture : uint8_t { Touch, SwipeLeft, SwipeRight };

struct StudioRouteDefinition {
    const char *id;
    const char *origin;
    const char *destination;
    uint16_t x;
    uint16_t y;
    StudioRouteGesture gesture = StudioRouteGesture::Touch;
};

// These are host gesture contracts, not Python enum ordinals. Scene admission
// and the resulting destination remain verified by the native owner.
constexpr StudioRouteDefinition kStudioRoutes[]{
    {"settings-menu-to-display", "cody.settings.menu", "cody.settings.display", 233, 216},
    {"display-to-settings-menu", "cody.settings.display", "cody.settings.menu", 40, 233},
    {"settings-menu-to-preferences", "cody.settings.menu", "cody.settings.preferences", 330, 233, StudioRouteGesture::SwipeLeft},
    {"preferences-to-settings-menu", "cody.settings.preferences", "cody.settings.menu", 40, 233},
    {"preferences-to-device", "cody.settings.preferences", "cody.settings.device", 330, 233, StudioRouteGesture::SwipeLeft},
    {"device-to-preferences", "cody.settings.device", "cody.settings.preferences", 40, 233},
    {"settings-menu-to-behavior", "cody.settings.menu", "cody.settings.behavior", 233, 278},
    {"behavior-to-settings-menu", "cody.settings.behavior", "cody.settings.menu", 40, 233},
    {"menu-to-personalization", "cody.settings.menu", "cody.settings.personalization", 233, 340},
    {"personalization-to-menu", "cody.settings.personalization", "cody.settings.menu", 40, 233},
    {"display-to-rings", "cody.settings.display", "cody.settings.display-rings", 330, 233, StudioRouteGesture::SwipeLeft},
    {"rings-to-display", "cody.settings.display-rings", "cody.settings.display", 40, 233},
    {"rings-to-time", "cody.settings.display-rings", "cody.settings.time", 330, 233, StudioRouteGesture::SwipeLeft},
    {"time-to-rings", "cody.settings.time", "cody.settings.display-rings", 40, 233},
    {"behavior-to-more", "cody.settings.behavior", "cody.settings.behavior-more", 330, 233, StudioRouteGesture::SwipeLeft},
    {"more-to-behavior", "cody.settings.behavior-more", "cody.settings.behavior", 40, 233},
    {"behavior-more-to-settings", "cody.settings.behavior-more", "cody.settings.behavior-settings", 330, 233, StudioRouteGesture::SwipeLeft},
    {"behavior-settings-to-more", "cody.settings.behavior-settings", "cody.settings.behavior-more", 40, 233},
    {"restart-confirm-to-preferences", "cody.settings.restart-confirm", "cody.settings.preferences", 40, 233},
    {"reset-confirm-to-preferences", "cody.settings.reset-confirm", "cody.settings.preferences", 40, 233},
    {"info-system-to-memory", "cody.info.system", "cody.info.memory", 330, 233, StudioRouteGesture::SwipeLeft},
    {"info-memory-to-system", "cody.info.memory", "cody.info.system", 130, 233, StudioRouteGesture::SwipeRight},
    {"info-memory-to-firmware", "cody.info.memory", "cody.info.firmware", 330, 233, StudioRouteGesture::SwipeLeft},
    {"info-firmware-to-memory", "cody.info.firmware", "cody.info.memory", 130, 233, StudioRouteGesture::SwipeRight},
    {"info-firmware-to-vibeware", "cody.info.firmware", "cody.info.vibeware", 330, 233, StudioRouteGesture::SwipeLeft},
    {"info-vibeware-to-firmware", "cody.info.vibeware", "cody.info.firmware", 130, 233, StudioRouteGesture::SwipeRight},
    {"info-vibeware-to-project", "cody.info.vibeware", "cody.info.project", 330, 233, StudioRouteGesture::SwipeLeft},
    {"info-project-to-vibeware", "cody.info.project", "cody.info.vibeware", 130, 233, StudioRouteGesture::SwipeRight},
    {"info-system-to-settings-parent", "cody.info.system", "cody.settings.preferences", 130, 233, StudioRouteGesture::SwipeRight},
    {"bluetooth-to-wifi-choice", "cody.setup.bluetooth-instructions", "cody.setup.wifi-guide", 130, 120, StudioRouteGesture::SwipeRight},
    {"retained-pc-to-connections", "cody.codex.retained-pc", "cody.setup.connections", 130, 120, StudioRouteGesture::SwipeRight},
    {"forget-to-retained-pc", "cody.codex.forget-pc", "cody.codex.retained-pc", 130, 120, StudioRouteGesture::SwipeRight},
    {"guide-buttons-to-touch", "cody.guide.buttons", "cody.guide.touch", 426, 233},
    {"guide-touch-to-buttons", "cody.guide.touch", "cody.guide.buttons", 40, 233},
#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
    {"guide-touch-to-sofia", "cody.guide.touch", "cody.guide.sofia", 426, 233},
    {"guide-sofia-to-touch", "cody.guide.sofia", "cody.guide.touch", 40, 233},
    {"guide-sofia-to-offline", "cody.guide.sofia", "cody.guide.offline", 426, 233},
    {"guide-offline-to-sofia", "cody.guide.offline", "cody.guide.sofia", 40, 233},
#endif
    {"guide-offline-to-project", "cody.guide.offline", "cody.guide.project", 426, 233},
    {"guide-project-to-offline", "cody.guide.project", "cody.guide.offline", 40, 233},
    {"guide-project-to-thanks", "cody.guide.project", "cody.guide.thanks", 426, 233},
    {"guide-thanks-to-project", "cody.guide.thanks", "cody.guide.project", 40, 233},
};

// route_id: Null-terminated host route identity.
// Returns its compiled-profile contract or null when unavailable.
const StudioRouteDefinition *studio_route_definition(const char *route_id)
{
    if (!route_id) return nullptr;
    for (const auto &route : kStudioRoutes) if (std::strcmp(route.id, route_id) == 0) return &route;
    return nullptr;
}

// ui: Exclusive display owner with the origin frame already retired.
// request: Validated route and scenario revisions copied into the mailbox.
// Exception: Preserves input, route, presentation and frame errors without publishing a route receipt.
esp_err_t replay_studio_route(DeviceRuntime &ui, const CodyHostStudioRouteRequest &request)
{
    const auto *route = studio_route_definition(request.route_id);
    if (!route) return ESP_ERR_NOT_SUPPORTED;
    const char *origin = route->origin;
    const char *destination = route->destination;
    CodyHostStudioFrameIdentity observed{};
    auto error = cody_host_display_read_studio_identity(&observed);
    if (error != ESP_OK) return error;
    const bool source_layer = ui.state.retired.layer == Layer::Scene ||
        ui.state.retired.layer == Layer::Dashboard || ui.state.retired.layer == Layer::AboutLink;
    if (!ui.state.retired.valid || !source_layer ||
        std::strcmp(observed.target, origin) != 0 ||
        std::strcmp(observed.scenario_revision, request.origin_scenario_revision) != 0 ||
        std::strcmp(s_studio_identity.target, origin) != 0 ||
        std::strcmp(s_studio_identity.scenario_revision, request.origin_scenario_revision) != 0 ||
        !CODY::studio_scene_active(origin)) return ESP_ERR_INVALID_STATE;
    error = cody_host_studio_touch_begin();
    if (error != ESP_OK) return error;
    if (std::strcmp(origin, "cody.guide.project") == 0 ||
        std::strcmp(origin, "cody.info.project") == 0) {
        // QR pages initially hide native chrome. A real central tap reveals
        // it; retain input ownership while the intermediate frame retires.
        error = cody_host_studio_touch_event(1, 233, 233);
        if (error == ESP_OK) error = sample_touch();
        if (error == ESP_OK) error = cody_host_studio_touch_event(0, 233, 233);
        if (error == ESP_OK) error = sample_touch();
        if (error != ESP_OK) {
            (void)cody_host_studio_touch_end(true);
            ui.state.pressed = false;
            CODY::cancel_onboarding_touch();
            invalidate();
            return error;
        }
        if (!CODY::studio_scene_active(origin)) {
            (void)cody_host_studio_touch_end(true);
            invalidate();
            return ESP_ERR_INVALID_STATE;
        }
        FrameView reveal{};
        error = prepare_current_view(reveal, esp_timer_get_time());
        if (error == ESP_OK && !studio_frame_matches(reveal)) error = ESP_ERR_INVALID_STATE;
        if (error == ESP_OK) error = render(reveal, true, RenderAdmission::LifecycleHandoff);
        if (error != ESP_OK || !ui.state.retired.valid || ui.state.retired.navigation_opacity != 255 ||
            !CODY::studio_scene_active(origin)) {
            (void)cody_host_studio_touch_end(true);
            invalidate();
            return error != ESP_OK ? error : ESP_ERR_INVALID_STATE;
        }
    }
    // Coordinates are native logical hit targets or authored swipe endpoints.
    // sample_touch applies the same retired-frame admission and owner handling
    // as an ordinary simulated contact.
    const uint16_t x = route->x;
    const uint16_t y = route->y;
    error = cody_host_studio_touch_event(1, x, y);
    const bool dispatched = error == ESP_OK;
    if (dispatched) {
        const auto press_error = sample_touch();
        const bool swipe = route->gesture != StudioRouteGesture::Touch;
        const uint16_t release_x = route->gesture == StudioRouteGesture::SwipeLeft ? 130U :
            route->gesture == StudioRouteGesture::SwipeRight ? 330U : x;
        esp_err_t motion_error = ESP_OK;
        if (press_error == ESP_OK && swipe) {
            // Settings and About pagination use the authored horizontal gesture.
            // The held report establishes dx for the same native touch owner.
            motion_error = cody_host_studio_touch_event(1, release_x, y);
            if (motion_error == ESP_OK) motion_error = sample_touch();
        }
        error = press_error != ESP_OK ? press_error : motion_error;
        if (error == ESP_OK) {
            const auto release_error = cody_host_studio_touch_event(0, release_x, y);
            error = release_error == ESP_OK ? sample_touch() : release_error;
        }
        // A failed held report must be aborted below, never converted into a
        // released tap that could enqueue a settings write on the start row.
    }
    if (error == ESP_OK) error = cody_host_studio_touch_end(false);
    if (error != ESP_OK) {
        const auto cleanup = cody_host_studio_touch_end(true);
        if (cleanup != ESP_OK) ESP_LOGE(kTag, "Studio touch cleanup failed (%s)", esp_err_to_name(cleanup));
        ui.state.pressed = false;
        CODY::cancel_onboarding_touch();
        if (dispatched) invalidate();
        return error;
    }
    if (!CODY::studio_scene_active(destination)) {
        invalidate();
        return ESP_ERR_INVALID_STATE;
    }
    error = CODY::settle_studio_scene(ui.state.scene);
    if (error != ESP_OK) {
        invalidate();
        return error;
    }
    auto identity = observed;
    std::strcpy(identity.target, destination);
    std::strcpy(identity.scenario_revision, request.destination_scenario_revision);
    identity.frame_revision = 0;
    s_studio_identity = identity;
    FrameView frame{};
    error = prepare_current_view(frame, esp_timer_get_time());
    if (error != ESP_OK) {
        invalidate();
        return error;
    }
    if (!studio_frame_matches(frame)) {
        invalidate();
        return ESP_ERR_INVALID_STATE;
    }
    CodyHostStudioRouteReceipt receipt{};
    receipt.origin_frame_revision = observed.frame_revision;
    std::strcpy(receipt.origin_scenario_revision, observed.scenario_revision);
    std::strcpy(receipt.route_id, request.route_id);
    cody_host_display_stage_studio_route(&receipt);
    error = render(frame, true, RenderAdmission::LifecycleHandoff);
    cody_host_display_stage_studio_route(nullptr);
    return error;
}

// observed: Identity returned under the completed native display lock.
// request: Monotonic sample request associated with this worker session.
// Exception: Returns the display acknowledgement error if the frame was displaced.
esp_err_t acknowledge_studio_worker(const CodyHostStudioFrameIdentity &observed,
                                    const CodyHostStudioWorkerRequest &request)
{
    CodyHostStudioWorkerReceipt receipt{};
    receipt.frame_revision = observed.frame_revision;
    receipt.requested_ms = request.requested_ms;
    receipt.frame_at_ms = observed.at_ms;
    receipt.tick_count = s_studio_worker.ticks;
    std::strcpy(receipt.target, observed.target);
    std::strcpy(receipt.scenario_revision, observed.scenario_revision);
    if (std::strcmp(observed.target, "cody.notifications.reaction") == 0)
        std::strcpy(receipt.notification_id, s_ui->character.event_cody_request);
    if (std::strcmp(observed.target, "cody.notifications.detail") == 0) {
        const char *selected = CODY::studio_open_notice_id();
        if (!selected) return ESP_ERR_INVALID_STATE;
        std::strcpy(receipt.notification_id, selected);
    }
    if (receipt.notification_id[0]) receipt.abi = 2;
    return cody_host_display_ack_studio_worker(&receipt);
}

// ui: Display owner with the regular onboarding controller and retired touch mapping.
// delta_us: Elapsed simulated display time; zero for the independent static samples.
// frame: Receives the actual native view prepared from the current event and selection.
// Exception: Returns the original snapshot, onboarding or rendering error.
esp_err_t prepare_notice_tick(DeviceRuntime &ui, int64_t delta_us, FrameView &frame)
{
    const auto now = esp_timer_get_time();
    if (ui.character.event_cody_active && now - ui.character.event_cody_started_us >= 3000000) close_event_cody(ui);
    esp_err_t error = ESP_OK;
    ui.state.awake_us += delta_us;
    if (ui.state.retired.valid && ui.state.retired.layer == Layer::Scene &&
        ui.state.completed_scene.definition == ui.state.scene.definition)
        error = CODY::advance_scene(ui.state.scene, delta_us);
    if (error == ESP_OK) error = DeviceSnapshotService::instance().readCodexInboxObservation(ui.model.inbox);
    if (error != ESP_OK) return error;
    CODY::set_onboarding_inbox_available(ui.model.inbox.last_success_at_us > 0);
    bool changed = false;
    error = CODY::update_onboarding(ui.state.scene, ui.state.completed_scene, ui.state.awake_us,
        ui.state.awake_us, changed, ui.state.retired.valid && ui.state.retired.layer == Layer::Scene);
    if (error != ESP_OK) return error;
    frame = {};
    error = prepare_current_view(frame, now);
    if (error != ESP_OK) return error;
    const bool was_active = ui.character.event_cody_active;
    admit_event_cody(ui, now);
    if (!was_active && ui.character.event_cody_active) {
        frame = {};
        error = prepare_current_view(frame, now);
    }
    return error;
}

// ui: Freshly prepared native Home owner for a direct, zero-time Studio case.
// detail: Whether to continue through a real touch on the retired reaction.
// frame: Receives the same production presentation reached by the continuous replay.
// Exception: Returns the original publication, input or drawing failure; a missing cue cannot yield a detail.
esp_err_t prepare_studio_notice(DeviceRuntime &ui, bool detail, FrameView &frame)
{
    ui.character.effects.recent_events.fill({});
    ui.character.effects.event_sound = {};
    ui.character.effects.event_visual_sequence = 0;
    ui.character.event_visual_seen = 0;
    auto error = CODY::host_onboarding::prepare_notice_source();
    if (error == ESP_OK) error = prepare_notice_tick(ui, 0, frame);
    if (error == ESP_OK && frame.layer != Layer::Mascot) error = ESP_ERR_INVALID_STATE;
    if (error == ESP_OK) error = render(frame, true, RenderAdmission::LifecycleHandoff);
    if (error == ESP_OK) error = CODY::host_onboarding::publish_notice();
    if (error == ESP_OK) error = prepare_notice_tick(ui, 0, frame);
    if (error == ESP_OK && frame.layer != Layer::EventCody) error = ESP_ERR_INVALID_STATE;
    if (error != ESP_OK || !detail) return error;
    error = render(frame, true, RenderAdmission::LifecycleHandoff);
    if (error == ESP_OK) error = cody_host_studio_touch_begin();
    if (error != ESP_OK) return error;
    error = cody_host_studio_touch_event(1, 233, 250);
    if (error == ESP_OK) error = sample_touch();
    if (error == ESP_OK) error = prepare_notice_tick(ui, 0, frame);
    if (error == ESP_OK) error = cody_host_studio_touch_event(0, 233, 250);
    if (error == ESP_OK) error = sample_touch();
    const auto end = cody_host_studio_touch_end(error != ESP_OK);
    return error == ESP_OK ? end : error;
}

// ui: Display owner whose native Home image has already retired.
// request: One monotonically increasing display sample, up to 80 ms after the previous one.
// observed: Previously committed origin, replaced by the new framebuffer identity.
// Exception: Preserves the original service, input and renderer errors; rejects unrelated frames.
esp_err_t advance_studio_notice(DeviceRuntime &ui, const CodyHostStudioWorkerRequest &request,
                               CodyHostStudioFrameIdentity &observed)
{
    constexpr int64_t origin_us = 1000000;
    if (!s_studio_worker.active) {
        if (request.requested_ms != 0 || observed.at_ms != 0 || !ui.state.retired.valid ||
            ui.state.retired.layer != Layer::Mascot || esp_timer_get_time() != origin_us) return ESP_ERR_INVALID_STATE;
        const auto error = CODY::host_onboarding::prepare_notice_source();
        if (error != ESP_OK) return error;
        s_studio_worker.active = s_studio_worker.notice = true;
        std::strcpy(s_studio_worker.scenario_revision, request.scenario_revision);
        s_studio_worker_active.store(true, std::memory_order_release);
    } else if (!s_studio_worker.notice || request.requested_ms <= s_studio_worker.requested_ms ||
               request.requested_ms - s_studio_worker.requested_ms > 80) return ESP_ERR_INVALID_STATE;
    const auto delta = static_cast<int64_t>(request.requested_ms - s_studio_worker.requested_ms) * 1000;
    cody_host_manual_time_us.store(origin_us + static_cast<int64_t>(request.requested_ms) * 1000,
        std::memory_order_release);
    FrameView frame{};
    auto error = sample_touch();
    if (error == ESP_OK) error = prepare_notice_tick(ui, delta, frame);
    if (error != ESP_OK) return error;
    const char *target = notice_frame_target(ui, frame);
    if (!target) return ESP_ERR_INVALID_STATE;
    std::strcpy(s_studio_identity.target, target);
    s_studio_identity.at_ms = request.requested_ms;
    error = render(frame, true, RenderAdmission::LifecycleHandoff);
    const auto prior = observed.frame_revision;
    if (error == ESP_OK) error = cody_host_display_read_studio_identity(&observed);
    if (error != ESP_OK) return error;
    if (observed.frame_revision == prior || observed.at_ms != request.requested_ms ||
        std::strcmp(observed.target, target) != 0 || std::strcmp(observed.scenario_revision, request.scenario_revision) != 0)
        return ESP_ERR_INVALID_STATE;
    ++s_studio_worker.ticks;
    s_studio_worker.requested_ms = request.requested_ms;
    return acknowledge_studio_worker(observed, request);
}

// ui: Exclusive device display owner initially prepared on the waiting-for-PC screen.
// request: One bounded forward frame, sampled from the running onboarding state.
// observed: Previously retired native origin; receives the new observed frame.
// Exception: Preserves original controller/render failures; an unexpected page cannot be labelled connected.
esp_err_t advance_studio_pc_connection(DeviceRuntime &ui, const CodyHostStudioWorkerRequest &request,
                                       CodyHostStudioFrameIdentity &observed)
{
    static constexpr char waiting[] = "cody.codex.discovering";
    constexpr int64_t origin_us = 1000000;
    if (!s_studio_worker.active) {
        if (request.requested_ms != 0 || observed.at_ms != 0 || std::strcmp(observed.target, waiting) != 0 ||
            !ui.state.retired.valid || ui.state.retired.layer != Layer::Scene ||
            !CODY::studio_scene_active(waiting) || esp_timer_get_time() != origin_us) return ESP_ERR_INVALID_STATE;
        s_studio_worker.active = s_studio_worker.pc_connection = true;
        std::strcpy(s_studio_worker.scenario_revision, request.scenario_revision);
        s_studio_worker_active.store(true, std::memory_order_release);
    } else if (!s_studio_worker.pc_connection || request.requested_ms <= s_studio_worker.requested_ms ||
               request.requested_ms - s_studio_worker.requested_ms > 80) {
        return ESP_ERR_INVALID_STATE;
    }
    const auto delta_us = static_cast<int64_t>(request.requested_ms - s_studio_worker.requested_ms) * 1000;
    const int64_t now = origin_us + static_cast<int64_t>(request.requested_ms) * 1000;
    cody_host_manual_time_us.store(now, std::memory_order_release);
    ui.state.awake_us += delta_us;
    auto error = CODY::advance_scene(ui.state.scene, delta_us);
    bool changed = false;
    if (error == ESP_OK) error = CODY::update_onboarding(ui.state.scene, ui.state.completed_scene,
        ui.state.awake_us, ui.state.awake_us, changed, ui.state.retired.valid && ui.state.retired.layer == Layer::Scene);
    if (error != ESP_OK) return error;
    FrameView frame{};
    error = prepare_current_view(frame, now);
    if (error != ESP_OK) return error;
    const char *target = pc_connection_frame_target(frame);
    if (!target) return ESP_ERR_INVALID_STATE;
    std::strcpy(s_studio_identity.target, target);
    s_studio_identity.at_ms = request.requested_ms;
    error = render(frame, true, RenderAdmission::LifecycleHandoff);
    const uint32_t prior_revision = observed.frame_revision;
    if (error == ESP_OK) error = cody_host_display_read_studio_identity(&observed);
    if (error != ESP_OK) return error;
    if (observed.frame_revision == prior_revision || observed.at_ms != request.requested_ms ||
        std::strcmp(observed.target, target) != 0 || std::strcmp(observed.scenario_revision, request.scenario_revision))
        return ESP_ERR_INVALID_STATE;
    ++s_studio_worker.ticks;
    s_studio_worker.requested_ms = request.requested_ms;
    return acknowledge_studio_worker(observed, request);
}

// ui: Display owner with a prepared weekly reset or limits dashboard.
// request: Forward-only synthetic clock sample relative to the prepared scenario.
// observed: Previously retired frame, replaced by the next dashboard frame.
// Exception: Preserves the original clock, renderer or frame verification error.
esp_err_t advance_studio_quota(DeviceRuntime &ui, const CodyHostStudioWorkerRequest &request,
                              CodyHostStudioFrameIdentity &observed)
{
    constexpr int64_t origin_us = 1000000;
    if (!s_studio_worker.active) {
        if (request.requested_ms != 0 || observed.at_ms != 0 || !ui.state.retired.valid ||
            ui.state.retired.layer != Layer::Dashboard || esp_timer_get_time() != origin_us) return ESP_ERR_INVALID_STATE;
        s_studio_worker.active = s_studio_worker.quota = true;
        std::strcpy(s_studio_worker.scenario_revision, request.scenario_revision);
        s_studio_worker_active.store(true, std::memory_order_release);
    } else if (!s_studio_worker.quota || request.requested_ms <= s_studio_worker.requested_ms ||
               request.requested_ms >= 7000) {
        return ESP_ERR_INVALID_STATE;
    }
    const int64_t now = origin_us + static_cast<int64_t>(request.requested_ms) * 1000;
    cody_host_manual_time_us.store(now, std::memory_order_release);
    auto error = LUNASHELL_time_refresh_snapshot();
    FrameView frame{};
    if (error == ESP_OK) error = prepare_current_view(frame, now);
    if (error != ESP_OK) return error;
    if (!studio_frame_matches(frame)) return ESP_ERR_INVALID_STATE;
    s_studio_identity.at_ms = request.requested_ms;
    error = render(frame, true, RenderAdmission::LifecycleHandoff);
    const auto previous = observed.frame_revision;
    if (error == ESP_OK) error = cody_host_display_read_studio_identity(&observed);
    if (error != ESP_OK) return error;
    if (observed.frame_revision == previous || observed.at_ms != request.requested_ms ||
        std::strcmp(observed.target, s_studio_identity.target) != 0 ||
        std::strcmp(observed.scenario_revision, request.scenario_revision) != 0) return ESP_ERR_INVALID_STATE;
    ++s_studio_worker.ticks;
    s_studio_worker.requested_ms = request.requested_ms;
    return acknowledge_studio_worker(observed, request);
}

// ui: Serialized display worker whose first source frame was already prepared.
// request: Scenario identity and monotonically increasing requested instant.
// Exception: Returns original settings, worker, clock or display failures.
esp_err_t replay_studio_worker(DeviceRuntime &ui, const CodyHostStudioWorkerRequest &request)
{
    constexpr int64_t kOriginUs = 1000000;
    CodyHostStudioFrameIdentity observed{};
    auto error = cody_host_display_read_studio_identity(&observed);
    if (error != ESP_OK) return error;
    if (std::strcmp(observed.scenario_revision, request.scenario_revision) != 0 ||
        std::strcmp(s_studio_identity.scenario_revision, request.scenario_revision) != 0)
        return ESP_ERR_INVALID_STATE;
    if (s_studio_worker.pc_connection || std::strcmp(observed.target, "cody.codex.discovering") == 0)
        return advance_studio_pc_connection(ui, request, observed);
    if (s_studio_worker.notice || std::strcmp(observed.target, "cody.home.muse") == 0)
        return advance_studio_notice(ui, request, observed);
    if (s_studio_worker.quota || std::strcmp(observed.target, "cody.dashboard.reset") == 0 ||
        std::strcmp(observed.target, "cody.dashboard.limits") == 0)
        return advance_studio_quota(ui, request, observed);
    if (!s_studio_worker.active) {
        const bool birth = std::strcmp(observed.target, "cody.boot.birth") == 0;
        const bool branding = std::strcmp(observed.target, "cody.boot.branding") == 0;
        if ((!birth && !branding) || observed.at_ms != 0 || observed.source_animation_sample_ms != 0 ||
            cody_host_manual_time_us.load(std::memory_order_acquire) != kOriginUs ||
            !ui.state.retired.valid || ui.state.retired.layer != (birth ? Layer::Birth : Layer::Branding))
            return ESP_ERR_INVALID_STATE;
        LUNASHELL::CodyOptionsObservation options{};
        error = DeviceSnapshotService::instance().readCodyOptionsObservation(options);
        if (error != ESP_OK) return error;
        if (!options.preferences.data_valid || options.preferences.data_stale ||
            options.preferences.last_error != ESP_OK || options.preferences.sounds_enabled)
            return ESP_ERR_INVALID_STATE;
        if (request.requested_ms >= (birth ? kBirthFrameCount * kBirthFrameMs : VIBEWARE_BOOT_DURATION_MS))
            return ESP_ERR_INVALID_ARG;
        s_studio_worker.active = true;
        s_studio_worker.birth = birth;
        std::strcpy(s_studio_worker.scenario_revision, request.scenario_revision);
        s_studio_worker_active.store(true, std::memory_order_release);
        // Ready is an explicitly pre-admitted host event; audio policy remains
        // owned by the real sound-off service and is not bypassed here.
        if (birth) {
            ui.state.birth_active = true;
            ui.state.birth_frame = 0;
            ui.state.birth_due_us = kOriginUs;
            error = advance_birth_intro(ui);
        } else {
            uint32_t expected = 0;
            if (!s_command.compare_exchange_strong(expected, static_cast<uint32_t>(Command::Ready),
                                                    std::memory_order_acq_rel)) return ESP_ERR_NOT_FINISHED;
            ui.state.branding_phase = BrandingPhase::AwaitingReady;
            error = advance_branding(ui);
            s_command.store(0, std::memory_order_release);
        }
        if (error != ESP_OK) return error;
        CodyHostStudioFrameIdentity first_tick{};
        error = cody_host_display_read_studio_identity(&first_tick);
        if (error != ESP_OK) return error;
        if (first_tick.frame_revision == observed.frame_revision || first_tick.at_ms != 0 ||
            std::strcmp(first_tick.target, observed.target) != 0 ||
            std::strcmp(first_tick.scenario_revision, observed.scenario_revision) != 0)
            return ESP_ERR_INVALID_STATE;
        ++s_studio_worker.ticks;
    } else if (std::strcmp(s_studio_worker.scenario_revision, request.scenario_revision) != 0 ||
               request.requested_ms < s_studio_worker.requested_ms) {
        return ESP_ERR_INVALID_STATE;
    }
    const auto duration = s_studio_worker.birth ? kBirthFrameCount * kBirthFrameMs : VIBEWARE_BOOT_DURATION_MS;
    if (request.requested_ms >= duration) return ESP_ERR_INVALID_ARG;
    const int64_t until = kOriginUs + static_cast<int64_t>(request.requested_ms) * 1000;
    while (true) {
        const int64_t due = s_studio_worker.birth ? ui.state.birth_due_us : ui.state.branding_due_us;
        if (due > until) break;
        if (due < cody_host_manual_time_us.load(std::memory_order_acquire)) return ESP_ERR_INVALID_STATE;
        cody_host_manual_time_us.store(due, std::memory_order_release);
        s_studio_identity.at_ms = static_cast<uint32_t>((due - kOriginUs) / 1000);
        s_studio_identity.source_animation_sample_ms = s_studio_worker.birth ?
            ui.state.birth_frame * kBirthFrameMs : s_studio_identity.at_ms;
        error = s_studio_worker.birth ? advance_birth_intro(ui) : advance_branding(ui);
        if (error != ESP_OK) return error;
        ++s_studio_worker.ticks;
        const int64_t next = s_studio_worker.birth ? ui.state.birth_due_us : ui.state.branding_due_us;
        if (next <= due) return ESP_ERR_INVALID_STATE;
    }
    cody_host_manual_time_us.store(until, std::memory_order_release);
    s_studio_worker.requested_ms = request.requested_ms;
    error = cody_host_display_read_studio_identity(&observed);
    if (error != ESP_OK) return error;
    return acknowledge_studio_worker(observed, request);
}

// ui: Exclusive native display worker state; never read from a Python pointer.
// Exception: Returns an unavailable mailbox allocation; individual preparation
// errors are published to the host while the worker remains ready for another case.
esp_err_t process_studio_request(DeviceRuntime &ui)
{
    if (!s_studio) return ESP_ERR_NO_MEM;
    // The fixed request lives in the process-lifetime mailbox, not on the render
    // worker stack. running prevents its caller from replacing these borrowed bytes.
    const CodyHostStudioCase *request = nullptr;
    {
        std::unique_lock<std::mutex> lock(s_studio->mutex);
        s_studio->changed.wait_for(lock, std::chrono::milliseconds(100), [] { return s_studio->pending; });
        if (!s_studio->pending) return ESP_OK;
        request = &s_studio->request;
        s_studio->pending = false;
        s_studio->running = true;
    }
    if (s_studio->live) {
        CodyHostStudioFrameIdentity observed{};
        auto error = cody_host_display_read_studio_identity(&observed);
        const bool birth = std::strcmp(observed.target, "cody.boot.birth") == 0;
        const bool branding = std::strcmp(observed.target, "cody.boot.branding") == 0;
        if (error == ESP_OK && ((!birth && !branding) || observed.at_ms != 0 ||
            observed.source_animation_sample_ms != 0 || !ui.state.retired.valid ||
            ui.state.retired.layer != (birth ? Layer::Birth : Layer::Branding))) error = ESP_ERR_INVALID_STATE;
        if (error == ESP_OK && s_studio->live_sounds)
            error = CODY::persist_companion_preference(CODY::PreferenceId::PlaybackVolume, s_studio->live_volume);
        if (error == ESP_OK) error = CODY::persist_companion_preference(CODY::PreferenceId::Sounds, s_studio->live_sounds);
        if (error == ESP_OK) {
            // Live frames have neither static scenario identity nor a controlled
            // capture timestamp. Never attach the previous prepared identity.
            s_studio_identity = {};
            s_studio_live_active.store(true, std::memory_order_release);
            // Publish the steady anchor first, then release the manual gate. No
            // observer can see a backwards jump when the display worker resumes.
            using clock = std::chrono::steady_clock;
            const auto now = std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch()).count();
            cody_host_live_origin_steady_us.store(now, std::memory_order_release);
            cody_host_manual_time_us.store(0, std::memory_order_release);
            if (birth) {
                ui.state.birth_active = true;
                ui.state.birth_frame = 0;
                ui.state.birth_due_us = esp_timer_get_time();
                error = advance_birth_intro(ui);
            } else {
                uint32_t expected = 0;
                if (!s_command.compare_exchange_strong(expected, static_cast<uint32_t>(Command::Ready), std::memory_order_acq_rel)) {
                    error = ESP_ERR_NOT_FINISHED;
                } else {
                    ui.state.branding_phase = BrandingPhase::AwaitingReady;
                    error = advance_branding(ui);
                    s_command.store(0, std::memory_order_release);
                }
            }
        }
        {
            std::lock_guard<std::mutex> lock(s_studio->mutex);
            s_studio->error = error;
            s_studio->running = false;
            s_studio->complete = true;
        }
        s_studio->changed.notify_all();
        return ESP_OK;
    }
    if (s_studio->worker) {
        const auto error = replay_studio_worker(ui, s_studio->worker_request);
        if (error != ESP_OK) ESP_LOGE(kTag, "Studio worker replay failed (%s)", esp_err_to_name(error));
        {
            std::lock_guard<std::mutex> lock(s_studio->mutex);
            s_studio->error = error;
            s_studio->running = false;
            s_studio->complete = true;
        }
        s_studio->changed.notify_all();
        return ESP_OK;
    }
    if (s_studio->replay) {
        const auto error = replay_studio_route(ui, s_studio->route_request);
        if (error != ESP_OK) ESP_LOGE(kTag, "Studio route replay failed: route=%s cause=%s (0x%08x)",
            s_studio->route_request.route_id, esp_err_to_name(error), static_cast<unsigned>(error));
        {
            std::lock_guard<std::mutex> lock(s_studio->mutex);
            s_studio->error = error;
            s_studio->running = false;
            s_studio->complete = true;
        }
        s_studio->changed.notify_all();
        return ESP_OK;
    }
    cody_host_display_stage_studio_route(nullptr);
    // A fresh case starts awake, even when the previous static sample stopped
    // immediately after its real display sleep handoff.
    if (ui.state.asleep) (void)CODY::set_codex_audio_suspended(false);
    ui.state = UiState{};
    // Each static preparation starts a new scenario at the same native instant.
    // Retaining a prior sample timestamp or warning acknowledgment would reject
    // edited battery values or suppress a warning on a repeated capture.
    // The canonical battery observation remains owned by the host snapshot service.
    ui.model.battery = {};
    ui.state.boot_section = BootSection::Events;
    ui.character.animation_active = false;
    ui.character.event_cody_active = false;
    ui.character.usage_alarm_active = false;
    // These views have immutable viewport members and own no heap resource.
    // Reconstruct them only between retired frames on their owning host thread.
    ui.character.pixel_demo.~PixelDemoView();
    new (&ui.character.pixel_demo) CODY::PixelDemoView{kMuseViewport};
    ui.character.animation_preview.~PixelDemoView();
    new (&ui.character.animation_preview) CODY::PixelDemoView{kMuseViewport};
    CODY::reset_muse_animation(0);
    // Retire prior touch and artwork ownership before preparing the new frame.
    // invalidate() hides mascot views; after preparation their borrowed pixels
    // must remain visible until render() has retired the complete transaction.
    invalidate();
    ui.state.navigation.interact(esp_timer_get_time());
    CODY::update_device_observations(ui.model.dashboard);
    CODY::update_device_vouchers(ui.model);
    LUNASHELL::CodyOptionsObservation options{};
    const auto options_error = DeviceSnapshotService::instance().readCodyOptionsObservation(options);
    ui.settings.counter_mode_enabled = options_error == ESP_OK && options.preferences.counter_mode_valid &&
        options.preferences.counter_mode_error == ESP_OK && options.preferences.counter_mode_enabled;
    ui.settings.clock_mode_enabled = options_error == ESP_OK && options.preferences.counter_mode_valid &&
        options.preferences.counter_mode_error == ESP_OK && options.preferences.clock_mode_enabled;
    const char *stage = "read-motion";
    auto error = DeviceSnapshotService::instance().readMotionPowerObservation(ui.model.motion);
    s_studio_identity = request->identity;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    ui.model.voice = {};
    LUNASHELL::VoiceInputPhase studio_phase{};
    const bool studio_voice = studio_voice_phase(studio_phase);
    if (error == ESP_OK && studio_voice)
        error = DeviceSnapshotService::instance().readVoiceObservation(ui.model.voice);
#else
    constexpr bool studio_voice = false;
#endif
    const char *target = s_studio_identity.target;
    const bool branding = std::strcmp(target, "cody.boot.branding") == 0;
    const bool birth = std::strcmp(target, "cody.boot.birth") == 0;
    const auto browser_route = studio_browser_route(target);
    const bool browser = browser_route != CODY::CodexBrowserRoute::Closed;
    const bool calls = browser_route == CODY::CodexBrowserRoute::Calls || browser_route == CODY::CodexBrowserRoute::ActiveCalls;
    const bool memory = std::strcmp(target, "cody.diagnostics.memory") == 0;
    const bool muse = std::strcmp(target, "cody.home.muse") == 0;
    const bool wake = std::strcmp(target, "cody.home.wake") == 0;
    const bool power_handoff = wake || std::strcmp(target, "cody.home.standby") == 0;
    const bool notice_detail = std::strcmp(target, "cody.notifications.detail") == 0;
    const bool notice = notice_detail || std::strcmp(target, "cody.notifications.reaction") == 0;
    const bool screensaver = std::strcmp(target, "cody.home.screensaver") == 0;
    const bool connected = std::strcmp(target, "cody.codex.connected") == 0;
    const bool debug_provisioning = std::strcmp(target, "cody.provisioning.debug") == 0;
    const bool event = CODY::host_studio_events::is_target(target);
    const bool maintenance = std::strcmp(target, "cody.settings.restart-pending") == 0 ||
        std::strcmp(target, "cody.settings.reset-pending") == 0 ||
        std::strcmp(target, "cody.settings.reset-failed") == 0;
    const bool questions = browser_route == CODY::CodexBrowserRoute::PendingQuestions &&
        std::strcmp(request->domain_questions_outcome, "supported") == 0;
    std::strcpy(s_studio_identity.rendering_mode, browser || memory || screensaver || connected || maintenance || event || debug_provisioning || studio_voice ?
        "presenter-isolated" : "runtime-full");
    FrameView frame{};
    if (error == ESP_OK && branding) {
        stage = "prepare-branding";
        error = CODY::BootBranding::prepare(CODY::SceneData::title_font, CODY::SceneData::body_font, ui.state.branding);
        uint32_t elapsed_ms = 0;
        while (ui.state.branding_frame + 1U < VIBEWARE_BOOT_FRAME_COUNT &&
            elapsed_ms + VIBEWARE_boot_frames[ui.state.branding_frame].duration_ms <= s_studio_identity.source_animation_sample_ms) {
            elapsed_ms += VIBEWARE_boot_frames[ui.state.branding_frame].duration_ms;
            ++ui.state.branding_frame;
        }
        frame.layer = Layer::Branding;
    } else if (error == ESP_OK && birth) {
        stage = "prepare-birth";
        ui.state.birth_frame = s_studio_identity.source_animation_sample_ms / kBirthFrameMs;
        ui.character.birth_avatar = {};
        error = CODY::prepare_styled_title({"Welcome!", 8}, {73, 356, 320, 40}, ui.state.birth_welcome, 3, true);
        if (error == ESP_OK) prepare_birth_view(ui);
        frame.layer = Layer::Birth;
    } else if (error == ESP_OK) {
        stage = "prepare-route";
        error = CODY::prepare_studio_scene(ui.state.scene, *request);
        if (error == ESP_OK && std::strcmp(target, "cody.home.boot-menu") == 0)
            ui.state.boot_menu_open = true;
        if (error == ESP_OK && browser) {
            stage = "prepare-browser-scope";
            error = prepare_studio_browser(ui, *request);
        }
        if (error == ESP_OK && (muse || screensaver || notice || power_handoff)) {
            stage = "prepare-muse-sample";
            error = prepare_studio_muse(ui);
        }
        if (error == ESP_OK && std::strcmp(target, "cody.activity.events") == 0) {
            // The PC observation uses the snapshot owner. Current Studio fixtures
            // also supply a successful read of an explicitly empty local store.
            stage = "read-notification-owners";
            ui.model.inbox = {};
            const auto inbox_error = DeviceSnapshotService::instance().readCodexInboxObservation(ui.model.inbox);
            if (inbox_error != ESP_OK) ui.model.inbox.last_error = inbox_error;
            ui.state.local_notifications = {};
            const auto local_error = request->inbox != CodyHostStudioInbox::Unavailable ? ESP_OK :
                CODY::read_notifications(0, ui.state.local_notifications);
            ui.state.local_notifications_error = local_error;
            if (local_error != ESP_OK && local_error != ESP_ERR_NOT_SUPPORTED) error = local_error;
            ui.state.activity_page = ActivityPage::Events;
        }
        if (error == ESP_OK && std::strcmp(target, "cody.activity.current-turn") == 0)
            ui.state.activity_page = ActivityPage::CurrentTurn;
        if (error == ESP_OK && std::strcmp(target, "cody.activity.cody-now") == 0) {
            ui.state.codex_browser.route = CODY::CodexBrowserRoute::CodyNow;
            ui.state.menu_child = CODY::BootMenuAction::Codex;
        }
        WidgetScreen screen{};
        if (error == ESP_OK && studio_dashboard_page(target, screen)) {
            ui.state.activity_page = ActivityPage::Statistics;
            CODY::select_widget_screen(ui.state.widgets, screen);
            if (screen == WidgetScreen::About) {
                ui.state.about_from_options = false;
                ui.state.menu_child = CODY::BootMenuAction::None;
                ui.state.info_page = CODY::InfoPage::System;
            }
        }
        if (error == ESP_OK && std::strcmp(target, "cody.settings.audio") == 0)
            ui.state.audio_open = true;
        if (error == ESP_OK && std::strcmp(target, "cody.settings.third-party") == 0)
            ui.state.third_party_open = true;
        if (error == ESP_OK && std::strcmp(target, "cody.settings.model-prices") == 0)
            ui.state.prices_open = true;
        CODY::InfoPage info{};
        if (error == ESP_OK && studio_info_page(target, info)) {
            ui.state.activity_page = ActivityPage::Statistics;
            ui.state.about_from_options = true;
            ui.state.info_page = info;
            CODY::select_widget_screen(ui.state.widgets, WidgetScreen::About);
        }
        if (error == ESP_OK && (memory || std::strcmp(target, "cody.diagnostics.overview") == 0)) {
            ui.state.activity_page = ActivityPage::Statistics;
            ui.state.diagnostics = true;
        }
        if (error == ESP_OK) {
            stage = "prepare-view";
            if (connected || maintenance || event) frame.layer = Layer::Scene;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
            // A presenter-isolated case observes an existing session. Opening a new
            // recording route would require microphone hardware the host does not have.
            else if (studio_voice) error = prepare_voice_frame(ui, frame, esp_timer_get_time(), ESP_ERR_NOT_SUPPORTED);
#endif
            else if (power_handoff) error = prepare_studio_power_handoff(ui, wake, frame);
            else if (notice) error = prepare_studio_notice(ui, notice_detail, frame);
            else error = prepare_current_view(frame, esp_timer_get_time());
            if (error == ESP_OK && memory) prepare_studio_memory(ui, frame);
            if (error == ESP_OK && screensaver) error = prepare_studio_screensaver(ui, frame);
        }
    }
    if (error == ESP_OK && calls) {
        stage = "verify-calls-scope";
        const auto &observed = ui.state.codex_browser.observation;
        const auto *page = std::get_if<CODY::Domain::StateCallPage>(&observed.page);
        if (!page || observed.summary.source.value != ui.state.codex_browser.chat.source.value ||
            page->count != ui.state.codex_browser.page.count || page->count > 3) error = ESP_ERR_INVALID_STATE;
        else {
            s_studio_identity.source_id = observed.summary.source.value;
            s_studio_identity.chat_id = ui.state.codex_browser.chat.value;
            s_studio_identity.turn_id = ui.state.codex_browser.turn.value;
            s_studio_identity.call_count = page->count;
            for (uint8_t index = 0; index < page->count; ++index) {
                if (page->rows[index].turn != ui.state.codex_browser.turn) { error = ESP_ERR_INVALID_STATE; break; }
                s_studio_identity.call_ids[index] = page->rows[index].id.value;
            }
        }
    }
    if (error == ESP_OK && questions) {
        stage = "verify-questions-scope";
        const auto &observed = ui.state.codex_browser.observation;
        const auto *page = std::get_if<CODY::Domain::StateQuestionPage>(&observed.page);
        if (!page || observed.summary.source.value != request->domain_source_id ||
            page->count != request->domain_question_count || page->count != ui.state.codex_browser.page.count ||
            page->count > 3) error = ESP_ERR_INVALID_STATE;
        else {
            using CODY::Domain::Availability;
            using CODY::Domain::Freshness;
            s_studio_identity.question_count = page->count;
            for (uint8_t index = 0; index < page->count; ++index) {
                const auto &row = page->rows[index];
                const auto &expected = request->domain_questions[index];
                if (row.id.source.value != request->domain_source_id || row.id.value != expected.id ||
                    row.chat.fact.availability != Availability::Known || row.chat.fact.freshness != Freshness::Current ||
                    row.chat.value.source.value != request->domain_source_id || row.chat.value.value != expected.chat_id ||
                    row.turn.fact.availability != Availability::Known || row.turn.fact.freshness != Freshness::Current ||
                    row.turn.value.source.value != request->domain_source_id || row.turn.value.value != expected.turn_id ||
                    row.prompt.fact.availability != Availability::Known || row.prompt.fact.freshness != Freshness::Current ||
                    std::strcmp(row.prompt.value.data(), expected.prompt) != 0) {
                    error = ESP_ERR_INVALID_STATE;
                    break;
                }
                s_studio_identity.question_ids[index] = row.id.value;
            }
        }
    }
    if (error == ESP_OK && std::strcmp(target, "cody.provisioning.error") == 0) {
        stage = "read-provisioning-result";
        LUNASHELL::ConnectivityObservation observation{};
        error = DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (error == ESP_OK) {
            const auto &pairing = observation.radios.pairing;
            s_studio_identity.service_error = pairing.last_error;
            std::strcpy(s_studio_identity.service_outcome, pairing.state == LUNASHELL::PairingSessionState::TimedOut ? "timeout" :
                pairing.failure_reason == LUNASHELL::ProvisioningFailureReason::Authentication ? "authentication" : "network-not-found");
        }
    }
    if (error == ESP_OK) {
        stage = "verify-destination";
        if (!studio_frame_matches(frame)) error = ESP_ERR_INVALID_STATE;
    }
    if (error == ESP_OK) {
        stage = "render-frame";
        error = render(frame, true, RenderAdmission::LifecycleHandoff);
    }
    if (error != ESP_OK) ESP_LOGE(kTag, "Studio preparation failed: target=%s stage=%s cause=%s (0x%08x)",
        target, stage, esp_err_to_name(error), static_cast<unsigned>(error));
    {
        std::lock_guard<std::mutex> lock(s_studio->mutex);
        s_studio->error = error;
        s_studio->running = false;
        s_studio->complete = true;
    }
    s_studio->changed.notify_all();
    return ESP_OK;
}
#endif

// context: Unused; the task exclusively owns native navigation and presentation.
// Exception: Publishes terminal display failures through the snapshot owner.
void device_ui_worker(void *context)
{
    (void)context;
    auto &ui = *s_ui;
    esp_err_t error = kStandalonePet ? ESP_OK : CODY::initialize_empty_inbox_cody();
    while (error == ESP_OK) {
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
        if (cody_host_manual_time_us.load(std::memory_order_acquire) > 0 || cody_host_audio_audition_active()) {
            error = process_studio_request(ui);
            continue;
        }
#endif
        const auto lifecycle_now_us = esp_timer_get_time();
        advance_lifecycle_request(ui.state.music_request, CODY::SettingsLifecycleOperation::ConsumeFirstBootMusic,
            lifecycle_now_us, false);
        advance_lifecycle_request(ui.state.birth_request, CODY::SettingsLifecycleOperation::CompleteBirthIntro,
            lifecycle_now_us, true);
        advance_lifecycle_request(ui.state.setup_request, CODY::SettingsLifecycleOperation::CompleteSetup,
            lifecycle_now_us, true);
        CODY::update_device_uptime(ui.model.dashboard, esp_timer_get_time());
        if (ui.state.branding_phase != BrandingPhase::Inactive) {
            error = advance_branding(ui);
            if (error == ESP_ERR_NOT_FINISHED) error = ESP_OK;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
            if (s_studio_live_active.load(std::memory_order_acquire) &&
                ui.state.branding_phase == BrandingPhase::Inactive)
                s_studio_live_complete.store(true, std::memory_order_release);
#endif
            if (error == ESP_OK && ui.state.branding_phase != BrandingPhase::Inactive) {
                const uint32_t wait_ms = ui.state.branding_phase == BrandingPhase::AwaitingReady ? kPollMs : 10U;
                vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(wait_ms)));
            }
            continue;
        }
        if (ui.state.birth_active) {
            if (ui.state.birth_frame == kBirthFrameCount && esp_timer_get_time() >= ui.state.birth_due_us) {
                // Playback completion is volatile. Persistence is retried independently
                // while the normal display, touch and power mailbox keep progressing.
                ui.state.birth_active = false;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
                if (s_studio_live_active.load(std::memory_order_acquire))
                    s_studio_live_complete.store(true, std::memory_order_release);
#endif
                ui.state.birth_request.requested = true;
                ESP_LOGI(kTag, "Muse introduction completed; durable completion queued");
            } else if (ui.state.birth_frame < kBirthFrameCount) {
                error = advance_birth_intro(ui);
                if (error == ESP_ERR_NOT_FINISHED) error = ESP_OK;
            }
            if (error == ESP_OK && ui.state.birth_active) vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(10)));
            continue;
        }
        const uint32_t request = s_command.exchange(0, std::memory_order_acq_rel);
        if (request != 0) {
            const auto result = apply_command(static_cast<Command>(request & 0xffU));
            s_command_result.store(result, std::memory_order_relaxed);
            s_ack.store(request, std::memory_order_release);
        }
        if (!s_ready.load(std::memory_order_acquire) || ui.state.asleep ||
            !LUNASHELL_display_runtime_writes_allowed()) {
            vTaskDelay(pdMS_TO_TICKS(kPollMs));
            continue;
        }
        bool status_fading = ui.state.navigation.primed &&
            ui.state.navigation.opacity(esp_timer_get_time()) != ui.state.navigation.target_opacity;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        const int64_t now_us = esp_timer_get_time();
        const int64_t status_age = now_us - ui.state.status_trigger_at_us;
        const int64_t mascot_age = now_us - ui.state.mascot_status_at_us;
        status_fading = status_fading || ui.state.tilt.progress != 0 ||
            (ui.state.retired.layer == Layer::HomeClock && ui.state.home_clock.roll != 0) ||
            (ui.state.retired.layer == Layer::Mascot && ui.state.mascot_status_at_us >= 0 && mascot_age >= 0 &&
            (mascot_age < kMascotStatusFadeUs || (mascot_age >= kMascotStatusFadeUs + kMascotStatusHoldUs &&
                mascot_age < kMascotStatusDurationUs))) ||
            (ui.state.status_trigger_at_us >= 0 && status_age >= 0 &&
            (status_age < kStatusFadeUs || (status_age >= kStatusVisibleUs - kStatusFadeUs &&
                status_age < kStatusVisibleUs)));
#endif
        const bool animating = status_fading || ui.state.retired.voice_ribbon_at_us != 0 || ui.state.view.countdown.animating() ||
            ui.state.retired.heading_scrolls ||
            (ui.state.retired.layer == Layer::Scene && CODY::scene_title_overflows(ui.state.completed_scene));
        uint32_t wait_ms = kPollMs;
        if (ui.state.screensaver.phase == CODY::ScreensaverPhase::Visible) {
            wait_ms = static_cast<uint32_t>(CODY::kScreensaverFrameUs / 1000);
        } else if (animating) {
            wait_ms = 33;
        } else if (ui.state.retired.valid && (ui.state.retired.layer == Layer::Mascot || ui.state.retired.layer == Layer::Animation ||
            (ui.state.retired.layer == Layer::CodyNow && ui.state.cody_now.animating) ||
            ui.state.retired.message_symbol != CODY::MuseSymbol::None ||
            (ui.state.retired.layer == Layer::Scene && (CODY::onboarding_pc_alert_detail_active() ||
                CODY::onboarding_guide_visual() != 0 || CODY::onboarding_wifi_wait_mascot() ||
                CODY::onboarding_connection_mascot() != 0 || CODY::onboarding_connection_lost_active())) ||
            ui.state.retired.layer == Layer::UsageAlarm || ui.state.retired.layer == Layer::EventCody)) {
            const int64_t remaining_us = std::max<int64_t>(0, ui.character.muse_frame_due_us - esp_timer_get_time());
            wait_ms = static_cast<uint32_t>((remaining_us + 999) / 1000);
        }
        const auto wait = LUNASHELL_touch_wait_for_report(wait_ms);
        if (wait != ESP_OK && wait != ESP_ERR_NOT_FOUND) {
            error = wait;
            break;
        }
        if (s_command.load(std::memory_order_acquire) != 0) continue;
        if (wait == ESP_OK || ui.state.pressed) error = sample_touch();
        if (error == ESP_OK) error = update_and_draw(esp_timer_get_time());
        if (error == ESP_ERR_NOT_FINISHED) error = ESP_OK;
    }
    set_audio_demand(false);
    s_audio_demand_stop.store(true, std::memory_order_release);
    s_terminal_error.store(error, std::memory_order_release);
    DeviceSnapshotService::instance().reportDisplay(false, error);
    ESP_LOGE(kTag, "Device display worker stopped (%s)", esp_err_to_name(error));
    vTaskDeleteWithCaps(nullptr);
}
} // namespace

// No parameters: initialize the device model and retire the first native boot frame.
// Exception: Returns original mandatory settings/display/worker failures; optional audio retains its own error.
extern "C" esp_err_t CODY_companion_start(void)
{
    if (s_ui != nullptr) return ESP_ERR_INVALID_STATE;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    if (cody_host_manual_time_us.load(std::memory_order_acquire) > 0 && !s_studio)
        return ESP_ERR_NO_MEM;
#endif
    s_ui = new (s_ui_storage) DeviceRuntime{};
    CODY::initialize_device_uptime(s_ui->model.dashboard);
    CODY::SettingsBootstrapResult bootstrap{};
    auto error = CODY::bootstrap_device_settings(bootstrap);
    if (error == ESP_OK) error = CODY::onboarding_service_init();
    if (error != ESP_OK) return error;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    synchronize_character_theme(*s_ui); // A later Replay intro uses the confirmed coat from its first frame.
#endif
    LUNASHELL::CodyOptionsObservation startup_options{};
    const auto options_error = DeviceSnapshotService::instance().readCodyOptionsObservation(startup_options);
    s_ui->settings.counter_mode_error = options_error != ESP_OK ? options_error :
        startup_options.preferences.counter_mode_error != ESP_OK ? startup_options.preferences.counter_mode_error :
        !startup_options.preferences.counter_mode_valid ? ESP_ERR_INVALID_STATE : ESP_OK;
    s_ui->settings.counter_mode_valid = s_ui->settings.counter_mode_error == ESP_OK;
    if (s_ui->settings.counter_mode_valid) {
        s_ui->settings.counter_mode_enabled = startup_options.preferences.counter_mode_enabled;
        s_ui->settings.clock_mode_enabled = startup_options.preferences.clock_mode_enabled;
    }
    if (options_error == ESP_OK && startup_options.preferences.counter_pin_error == ESP_OK) {
        s_ui->state.counter_pin = startup_options.preferences.counter_pin;
        s_ui->state.counter_page = kStandalonePet ? 0 : counter_start_page(s_ui->state.counter_pin);
    }
    // The settings bootstrap restored output before any optional Cody cue can play.
    const auto startup_volume_error = bootstrap.audio_output_error;
    // Reconcile input and retry transient output contention on the action worker.
    s_ui->state.audio_refresh_needed = true;
    s_ui->state.audio_refresh_retry_us = 0;
    // The acquisition owner has initialized the codec; prepare its shared notification worker.
    // A failed optional sound worker does not remove pairing or power controls.
    (void)CODY::prepare_device_effects(s_ui->character.effects);
    if (startup_volume_error != ESP_OK) {
        s_ui->character.effects.boot_cue_requested = true;
        s_ui->character.effects.boot_audio_error = startup_volume_error;
        ESP_LOGW(kTag, "Boot cue omitted: saved output policy unavailable (%s)",
            esp_err_to_name(startup_volume_error));
    }
    CODY::SettingsModel settings{};
    error = CODY::read_settings_model(settings);
    if (error != ESP_OK) return error;
    s_ui->state.birth_requested = settings.onboarding.birth_intro_pending && esp_reset_reason() != ESP_RST_DEEPSLEEP;
    s_ui->state.birth_request.expected_revision = settings.storage.birth_intro.revision;
    // The first visible boot frame consumes this separate one-shot marker before
    // audio admission, keeping ordinary sounds on later restarts or birth replays.
    s_ui->state.first_boot_melody = settings.onboarding.first_boot_music_pending && esp_reset_reason() != ESP_RST_DEEPSLEEP;
    error = CODY::prepare_status_caption(CODY::kSettingsRetryCaption, CODY::Theme::status_error,
        s_ui->state.settings_retry_notice);
    if (error == ESP_OK) error = CODY::prepare_status_caption(CODY::kBootSoundSettingsCaption, CODY::Theme::status_error,
        s_ui->state.settings_music_notice);
    if (error == ESP_OK) error = CODY::prepare_status_caption(CODY::ScreenText::kCounterPinned,
        CODY::Theme::primary_muted, s_ui->state.counter_pinned_notice);
    if (error == ESP_OK) error = CODY::prepare_status_caption(CODY::ScreenText::kCounterUnpinned,
        CODY::Theme::secondary_default, s_ui->state.counter_unpinned_notice);
    if (error == ESP_OK) error = CODY::prepare_status_caption(CODY::ScreenText::kCounterPinSaveFailed,
        CODY::Theme::status_error, s_ui->state.counter_pin_failed_notice);
    if (error != ESP_OK) return error;
    static constexpr char welcome[] = "Welcome!";
    const CODY2D::TextSpan welcome_text{welcome, sizeof(welcome) - 1U};
    error = CODY::prepare_styled_title(welcome_text, {73, 356, 320, 40}, s_ui->state.birth_welcome, 3, true);
    if (error != ESP_OK) return error;
    FrameView frame{};
    const bool show_branding = esp_reset_reason() != ESP_RST_DEEPSLEEP;
    if (show_branding) s_ui->state.branding_phase = BrandingPhase::AwaitingReady;
    ESP_LOGI(kTag, "Boot disk animation: reset_reason=%u requested=%u frames=%u",
        static_cast<unsigned>(esp_reset_reason()), static_cast<unsigned>(show_branding), VIBEWARE_BOOT_FRAME_COUNT);
    if (show_branding) {
        frame.layer = Layer::Branding;
        error = VIBEWARE_boot_validate();
        if (error == ESP_OK) error = CODY::BootBranding::prepare(
            CODY::SceneData::title_font, CODY::SceneData::body_font, s_ui->state.branding);
    } else {
        frame.layer = Layer::Message;
        error = CODY::prepare_device_message(s_ui->state.view, frame.presentation, "Device", "Starting services");
    }
    if (error == ESP_OK) error = render(frame, true);
    if (error == ESP_OK && show_branding) {
        ESP_LOGI(kTag, "Boot disk first frame retired; awaiting service readiness");
    }
    if (error == ESP_OK) error = LUNASHELL_power_manager_register_display_lifecycle(prepare_lifecycle);
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    if (error == ESP_OK) error = LUNASHELL_power_manager_register_boot_options(queue_boot_voice);
#else
    if (error == ESP_OK) error = LUNASHELL_power_manager_register_boot_options(queue_options);
#endif
    if (error == ESP_OK) error = LUNASHELL_power_manager_register_boot_home(queue_boot_home);
#if CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
    if (error == ESP_OK) error = LUNASHELL_power_manager_register_offline_farewell(prepare_offline_standby);
#endif
    if (error == ESP_OK) error = LUNASHELL_power_manager_register_shutdown_callbacks(
        CODY_companion_prepare_shutdown, CODY_companion_report_shutdown_error);
    if (error != ESP_OK) return error;
    if (xTaskCreatePinnedToCoreWithCaps(device_ui_worker, "LUNA_device_ui", kWorkerStackBytes,
        nullptr, 2, nullptr, LUNASHELL::task_affinity::kCodyRenderCoreId,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

extern "C" esp_err_t CODY_companion_boot_completed(void)
{
    const auto error = request_command(Command::Ready);
    if (error == ESP_OK) s_ready.store(true, std::memory_order_release);
    return error;
}

extern "C" esp_err_t CODY_companion_prepare_shutdown(void)
{
    return s_ready.load(std::memory_order_acquire) ? request_command(Command::Shutdown) : ESP_ERR_INVALID_STATE;
}

extern "C" esp_err_t CODY_companion_report_shutdown_error(esp_err_t error)
{
    return error != ESP_OK ? request_command(Command::ShutdownFailed) : ESP_ERR_INVALID_ARG;
}

#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
namespace {
// text: Fixed-capacity ABI string whose terminator and printable payload are required.
// Exception: No exceptions; rejects unterminated or non-ASCII input without reading past capacity.
template<size_t Size>
bool studio_ascii(const char (&text)[Size])
{
    const auto *end = static_cast<const char *>(std::memchr(text, '\0', Size));
    if (!end) return false;
    return std::all_of(text, end, [](char value) { return value >= 32 && value <= 126; });
}

// request: Bounded caller copy, with no settings or service mutation admitted yet.
// Exception: Returns precise ABI, identity, target, scalar or owner-validation errors.
esp_err_t validate_studio_request(const CodyHostStudioCase &request)
{
    const auto &identity = request.identity;
    if (request.abi != 3 || request.size != sizeof(CodyHostStudioCase) || identity.abi != 3)
        return ESP_ERR_INVALID_SIZE;
    if (!studio_ascii(identity.target) || !studio_ascii(identity.scenario_revision) ||
        !studio_ascii(identity.rendering_mode) || !studio_ascii(identity.service_outcome) ||
        !studio_ascii(request.provisioning_outcome) || !studio_ascii(request.codex_link_outcome) ||
        !studio_ascii(request.domain_chat_title) ||
        !studio_ascii(request.domain_execution) || !studio_ascii(request.domain_questions_outcome) ||
        std::strlen(identity.scenario_revision) != 64)
        return ESP_ERR_INVALID_ARG;
    for (size_t index = 0; index < 64; ++index) {
        const char value = identity.scenario_revision[index];
        if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'))) return ESP_ERR_INVALID_ARG;
    }
    if (std::strcmp(identity.target, "cody.boot.branding") != 0 &&
        std::strcmp(identity.target, "cody.boot.birth") != 0 &&
        !CODY::studio_scene_supported(identity.target)) return ESP_ERR_NOT_SUPPORTED;
    if (identity.at_ms != 0 || identity.frame_revision != 0 || identity.rendering_mode[0] != '\0' ||
        identity.call_count != 0 || identity.question_count != 0 || identity.service_error != 0 || identity.service_outcome[0] != '\0' ||
        std::any_of(std::begin(identity.call_ids), std::end(identity.call_ids), [](uint64_t id) { return id != 0; }) ||
        std::any_of(std::begin(identity.question_ids), std::end(identity.question_ids), [](uint64_t id) { return id != 0; }) ||
        request.brightness_percent < 10 || request.brightness_percent > 100 || request.auto_rotate > 1 ||
        (request.orientation_degrees != 0 && request.orientation_degrees != 180) ||
        request.sounds_enabled > 1 || request.playback_volume > 100 ||
        request.quiet_enabled > 1 || request.quiet_edit_start > 1 ||
        request.quiet_start_minute >= 1440 || request.quiet_end_minute >= 1440 || request.quiet_draft_minute >= 1440 ||
        (request.quiet_enabled && request.quiet_start_minute == request.quiet_end_minute)) return ESP_ERR_INVALID_ARG;
    if (studio_browser_route(identity.target) == CODY::CodexBrowserRoute::Closed &&
        (identity.source_id || identity.chat_id || identity.turn_id)) return ESP_ERR_INVALID_ARG;
    for (const auto &call : request.domain_calls) {
        if (!studio_ascii(call.tool_name) || !studio_ascii(call.label) || !studio_ascii(call.category) ||
            !studio_ascii(call.state) || !studio_ascii(call.outcome)) return ESP_ERR_INVALID_ARG;
    }
    for (const auto &question : request.domain_questions)
        if (!studio_ascii(question.prompt)) return ESP_ERR_INVALID_ARG;
    auto error = CODY::host_onboarding::validate_studio_case(request);
    if (error == ESP_OK) error = CODY::host_studio_domain::validate(request);
    if (error == ESP_OK) error = CODY::host_studio_statistics::validate(request);
    return error;
}
}

// No parameters: exact request capacity for the current host-only ABI.
// Exception: No exceptions; callers must compare before passing a ctypes allocation.
CODY_HOST_STUDIO_API size_t cody_host_studio_case_size()
{
    return sizeof(CodyHostStudioCase);
}

// output: Receives three bounded captions from the real native presenter.
// capacity: Complete output size; each caption owns a 64-byte slot.
// Exception: Rejects invalid capacity and preserves a native text preparation failure.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_notification_subtitles(char *output, size_t capacity)
{
    if (!output) return ESP_ERR_INVALID_ARG;
    constexpr size_t kCaptionSize = sizeof(CODY::CodexPanelView::subtitle);
    if (capacity < 3 * kCaptionSize) return ESP_ERR_INVALID_SIZE;
    CODY::CodexPanelView view{};
    CODY::NotificationListPage page{};
    CODY::SceneContent content{};
    const esp_err_t outcomes[]{ESP_OK, ESP_ERR_NOT_SUPPORTED, ESP_OK};
    for (size_t index = 0; index < std::size(outcomes); ++index) {
        page.local_error = outcomes[index];
        page.remote_current = index < 2;
        const auto error = CODY::prepare_codex_events(view, page, 1000000, content);
        if (error != ESP_OK) return error;
        std::memcpy(output + index * kCaptionSize, view.subtitle, kCaptionSize);
    }
    return ESP_OK;
}

// request: Fixed-size named case; copied into a process-lifetime mailbox before enqueue.
// Exception: Validates before any mutation, then preserves original settings/service/render failures.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_prepare_case(const CodyHostStudioCase *request)
{
    if (!request) return ESP_ERR_INVALID_ARG;
    if (request->abi != 3 || request->size != sizeof(CodyHostStudioCase)) return ESP_ERR_INVALID_SIZE;
    auto error = validate_studio_request(*request);
    if (error != ESP_OK) return error;
    // Firmware cue drain uses the monotonic clock. A frozen Studio clock cannot
    // safely admit sound playback; use a live-clock session for audible cues.
    if (request->sounds_enabled) return ESP_ERR_NOT_SUPPORTED;
    if (!s_ui || s_studio_worker_active.load(std::memory_order_acquire) ||
        cody_host_manual_time_us.load(std::memory_order_acquire) != 1000000)
        return ESP_ERR_INVALID_STATE;
    if (!s_studio) return ESP_ERR_NO_MEM;
    std::unique_lock<std::mutex> lock(s_studio->mutex);
    if (s_studio->pending || s_studio->running) return ESP_ERR_NOT_FINISHED;
    // Fixed storage owns the entire request. Neither worker nor frame retains a
    // borrowed ctypes buffer. Storage waits remain on this host caller thread.
    s_studio->request = *request;
    s_studio->replay = false;
    s_studio->worker = false;
    s_studio->live = false;
    const auto &value = s_studio->request;
    error = CODY::persist_companion_preference(CODY::PreferenceId::Brightness, value.brightness_percent);
    if (error == ESP_OK) error = CODY::persist_companion_preference(CODY::PreferenceId::AutoRotate, value.auto_rotate);
    if (error == ESP_OK) error = CODY::persist_companion_preference(CODY::PreferenceId::Orientation, value.orientation_degrees);
    // Fixed Studio base dependencies are host-only and applied through their
    // actual owners: standard statistics/browser routing and a known quiet policy.
    if (error == ESP_OK) error = CODY::persist_companion_preference(CODY::PreferenceId::CounterMode, 0);
    if (error == ESP_OK) error = CODY::persist_companion_preference(CODY::PreferenceId::Screensaver,
        std::strcmp(value.identity.target, "cody.home.screensaver") == 0 ? 1U : 0U);
    if (error == ESP_OK && (std::strcmp(value.identity.target, "cody.home.muse") == 0 ||
        std::strcmp(value.identity.target, "cody.home.screensaver") == 0))
        error = CODY::persist_companion_preference(CODY::PreferenceId::CharacterTheme, 0);
    if (error == ESP_OK) error = CODY::persist_companion_preference(CODY::PreferenceId::Sounds, value.sounds_enabled);
    // Playback volume is applied in the live child, where an audio codec exists.
    // Static capture deliberately has no output backend to confirm its readback.
    LUNASHELL::ClockPreferences clock{};
    if (error == ESP_OK) error = LUNASHELL::read_clock_preferences(clock);
    if (error == ESP_OK) {
        clock.quiet_hours_enabled = value.quiet_enabled != 0;
        clock.quiet_start_minute = static_cast<uint16_t>(value.quiet_start_minute);
        clock.quiet_end_minute = static_cast<uint16_t>(value.quiet_end_minute);
        error = LUNASHELL::configure_clock_preferences(clock);
    }
    if (error == ESP_OK) error = CODY::host_onboarding::publish_studio_case(value);
    if (error == ESP_OK) error = CODY::host_studio_domain::publish(value);
    if (error == ESP_OK) error = CODY::host_studio_statistics::publish(value);
    if (error != ESP_OK) return error;
    s_studio->complete = false;
    s_studio->pending = true;
    s_studio->changed.notify_all();
    if (!s_studio->changed.wait_for(lock, std::chrono::seconds(10), [] { return s_studio->complete; }))
        return ESP_ERR_TIMEOUT;
    return s_studio->error;
}

// sounds_enabled: explicit firmware sound policy; playback_volume: 0..100.
// Exception: Live playback is isolated, one-way, and only starts from a static source frame.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_start_live(uint32_t sounds_enabled, uint32_t playback_volume)
{
    if (sounds_enabled > 1 || playback_volume > 100) return ESP_ERR_INVALID_ARG;
    if (!s_ui || !s_studio || s_studio_worker_active.load(std::memory_order_acquire) ||
        cody_host_manual_time_us.load(std::memory_order_acquire) != 1000000) return ESP_ERR_INVALID_STATE;
    std::unique_lock<std::mutex> lock(s_studio->mutex);
    if (s_studio->pending || s_studio->running) return ESP_ERR_NOT_FINISHED;
    s_studio->live_sounds = sounds_enabled;
    s_studio->live_volume = playback_volume;
    s_studio->live = true;
    s_studio->worker = false;
    s_studio->replay = false;
    s_studio->complete = false;
    s_studio->pending = true;
    s_studio->changed.notify_all();
    if (!s_studio->changed.wait_for(lock, std::chrono::seconds(10), [] { return s_studio->complete; }))
        return ESP_ERR_TIMEOUT;
    return s_studio->error;
}

// status: Host-owned live animation and startup-cue observation.
// Exception: Rejects invalid capacities, absent live runs and lost cue records.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_live_status(CodyHostStudioLiveStatus *status, size_t capacity)
{
    if (!status) return ESP_ERR_INVALID_ARG;
    if (capacity != sizeof(*status)) return ESP_ERR_INVALID_SIZE;
    if (!s_studio_live_active.load(std::memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    CodyHostStudioLiveStatus value{};
    value.worker_error = s_terminal_error.load(std::memory_order_acquire);
    value.animation_complete = s_studio_live_complete.load(std::memory_order_acquire) ? 1U : 0U;
    if (value.animation_complete) {
        const auto record_error = s_studio_live_record_error.load(std::memory_order_acquire);
        if (record_error != ESP_OK) return record_error;
        value.cue_count = static_cast<uint32_t>(s_studio_live_cue_count);
        value.audio_complete = 1;
        for (size_t index = 0; index < s_studio_live_cue_count; ++index) {
            auto cue = s_studio_live_cues[index];
            if (cue.request_sequence != 0) {
                const auto error = LUNASHELL_audio_get_cue_status(cue.request_sequence, cue.cue_id, &cue);
                if (error != ESP_OK) return error;
            }
            const char *name = nullptr;
            switch (cue.state) {
            case LUNASHELL_CUE_IDLE: name = "idle"; break;
            case LUNASHELL_CUE_DISPATCHED: name = "dispatched"; value.audio_complete = 0; break;
            case LUNASHELL_CUE_PLAYING: name = "playing"; value.audio_complete = 0; break;
            case LUNASHELL_CUE_COMPLETED: name = "completed"; break;
            case LUNASHELL_CUE_DROPPED_BUSY: name = "dropped-busy"; break;
            case LUNASHELL_CUE_DROPPED_COOLDOWN: name = "dropped-cooldown"; break;
            case LUNASHELL_CUE_SUPPRESSED: name = "suppressed"; break;
            case LUNASHELL_CUE_EXPIRED: name = "expired"; break;
            case LUNASHELL_CUE_FAILED: name = "failed"; break;
            case LUNASHELL_CUE_UNAVAILABLE: name = "unavailable"; break;
            default: return ESP_ERR_INVALID_STATE;
            }
            auto &out = value.cues[index];
            out.id = cue.cue_id; out.sequence = cue.request_sequence; out.error = cue.last_error;
            std::strcpy(out.state, name);
        }
    }
    *status = value;
    return ESP_OK;
}

// request: Fixed-size, printable route and revisions copied before the owner runs.
// Exception: Rejects invalid requests/origins and preserves the original gesture/frame failure.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_replay_route(const CodyHostStudioRouteRequest *request)
{
    if (!request) return ESP_ERR_INVALID_ARG;
    if (request->abi != 1 || request->size != sizeof(*request)) return ESP_ERR_INVALID_SIZE;
    if (!studio_ascii(request->route_id) || !studio_ascii(request->origin_scenario_revision) ||
        !studio_ascii(request->destination_scenario_revision)) return ESP_ERR_INVALID_ARG;
    if (!studio_route_definition(request->route_id)) return ESP_ERR_NOT_SUPPORTED;
    const auto valid_revision = [](const char *value) {
        if (std::strlen(value) != 64) return false;
        return std::all_of(value, value + 64, [](char character) {
            return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
        });
    };
    if (!valid_revision(request->origin_scenario_revision) || !valid_revision(request->destination_scenario_revision))
        return ESP_ERR_INVALID_ARG;
    if (!s_ui || s_studio_worker_active.load(std::memory_order_acquire) ||
        cody_host_manual_time_us.load(std::memory_order_acquire) != 1000000) return ESP_ERR_INVALID_STATE;
    if (!s_studio) return ESP_ERR_NO_MEM;
    std::unique_lock<std::mutex> lock(s_studio->mutex);
    if (s_studio->pending || s_studio->running) return ESP_ERR_NOT_FINISHED;
    s_studio->route_request = *request;
    s_studio->replay = true;
    s_studio->worker = false;
    s_studio->live = false;
    s_studio->complete = false;
    s_studio->pending = true;
    s_studio->changed.notify_all();
    if (!s_studio->changed.wait_for(lock, std::chrono::seconds(10), [] { return s_studio->complete; }))
        return ESP_ERR_TIMEOUT;
    return s_studio->error;
}

// request: Isolated worker scenario identity and forward-only requested time.
// Exception: Validates before enqueue and returns the original owner failure.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_replay_worker(const CodyHostStudioWorkerRequest *request)
{
    if (!request) return ESP_ERR_INVALID_ARG;
    if (request->abi != 1 || request->size != sizeof(*request)) return ESP_ERR_INVALID_SIZE;
    if (!studio_ascii(request->scenario_revision) || std::strlen(request->scenario_revision) != 64 ||
        !std::all_of(request->scenario_revision, request->scenario_revision + 64, [](char character) {
            return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
        })) return ESP_ERR_INVALID_ARG;
    if (!s_ui || cody_host_manual_time_us.load(std::memory_order_acquire) < 1000000)
        return ESP_ERR_INVALID_STATE;
    if (!s_studio) return ESP_ERR_NO_MEM;
    std::unique_lock<std::mutex> lock(s_studio->mutex);
    if (s_studio->pending || s_studio->running) return ESP_ERR_NOT_FINISHED;
    s_studio->worker_request = *request;
    s_studio->worker = true;
    s_studio->live = false;
    s_studio->replay = false;
    s_studio->complete = false;
    s_studio->pending = true;
    s_studio->changed.notify_all();
    if (!s_studio->changed.wait_for(lock, std::chrono::seconds(30), [] { return s_studio->complete; }))
        return ESP_ERR_TIMEOUT;
    return s_studio->error;
}

// name: Capability selected by its stable host identity.
// available: Receives the compiled feature state.
// Exception: Rejects unknown capability names without writing the output.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_has_capability(const char *name, uint8_t *available)
{
    if (!name || !available) return ESP_ERR_INVALID_ARG;
    if (std::strcmp(name, "debug-provisioning") == 0) {
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
        *available = 1;
#else
        *available = 0;
#endif
        return ESP_OK;
    }
    if (std::strcmp(name, "voice-input") == 0) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        *available = 1;
#else
        *available = 0;
#endif
        return ESP_OK;
    }
    if (std::strcmp(name, "wake-word") != 0) return ESP_ERR_NOT_SUPPORTED;
#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
    *available = 1;
#else
    *available = 0;
#endif
    return ESP_OK;
}

// target: Native compiled source animation identity, independent of Python enum values.
// index: Authored source-frame index; invalid values publish no output.
// count: Receives the number of actual source-frame intervals.
// start_ms: Receives the selected interval's inclusive starting instant.
// duration_ms: Receives the interval length in milliseconds.
// cycle_ms: Receives the full source animation duration in milliseconds.
// Exception: Returns invalid argument, unsupported target or out-of-range index before output writes.
CODY_HOST_STUDIO_API esp_err_t cody_host_studio_animation_frame(const char *target, uint32_t index,
    uint32_t *count, uint32_t *start_ms, uint32_t *duration_ms, uint32_t *cycle_ms)
{
    if (!target || !count || !start_ms || !duration_ms || !cycle_ms) return ESP_ERR_INVALID_ARG;
    uint32_t frames = 0, start = 0, duration = 0, cycle = 0;
    if (std::strcmp(target, "cody.boot.branding") == 0) {
        frames = VIBEWARE_BOOT_FRAME_COUNT;
        if (index >= frames) return ESP_ERR_INVALID_ARG;
        for (uint32_t current = 0; current < frames; ++current) {
            if (current < index) start += VIBEWARE_boot_frames[current].duration_ms;
            cycle += VIBEWARE_boot_frames[current].duration_ms;
        }
        duration = VIBEWARE_boot_frames[index].duration_ms;
    } else if (std::strcmp(target, "cody.boot.birth") == 0) {
        frames = kBirthFrameCount;
        if (index >= frames) return ESP_ERR_INVALID_ARG;
        start = index * kBirthFrameMs;
        duration = kBirthFrameMs;
        cycle = frames * kBirthFrameMs;
    } else {
        return ESP_ERR_NOT_SUPPORTED;
    }
    *count = frames;
    *start_ms = start;
    *duration_ms = duration;
    *cycle_ms = cycle;
    return ESP_OK;
}
#endif

