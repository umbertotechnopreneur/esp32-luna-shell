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

#include "CODY_onboarding.hpp"
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
#include "cody_host_studio.h"
#include "cody_host_studio_events.hpp"
#endif
#include "CODY_onboarding_catalog.hpp"
#include "CODY_guide_presenter.hpp"
#include "CODY_wifi_list_presenter.hpp"
#include "CODY_settings_view.hpp"
#include "CODY_audio_mix.hpp"
#include "CODY_settings_service.hpp"
#include "CODY_startup_model.hpp"
#include "CODY_indexed_image.hpp"
#include "CODY_text_entry.hpp"
#include "CODY_ui_navigation.hpp"
#include "CODY_selected_label.hpp"
#include "CODY_activity_description.hpp"
#include "CODY_activity_identity.hpp"
#include "CODY_command_hints.hpp"
#include "CODY_activity_observation.hpp"
#include "CODY_codex_event_presentation.hpp"
#include "CODY_muse_frame.hpp"
#include "CODY_menu_portrait.hpp"
#include "CODY_pixel_avatar.hpp"
#include "CODY_wifi_menu_art.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <new>

#if defined(ESP_PLATFORM) || (defined(CODY_HOST_REAL_AUDIO) && CONFIG_LUNASHELL_BUILD_ENABLE_TTS)
#include "esp_attr.h"
#endif

#include "CODY2D_controls.hpp"
#include "CODY_title_style.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_flat_menu.hpp"
#include "CODY_screen_resources.hpp"
#include "CODY_muse_themes.hpp"
#include "CODY_settings.hpp"
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include "CODY_standalone_profile.hpp"
#include "CODY_openai_setup_portal.hpp"
#include "CODY_openai_setup_view.hpp"
#endif
#include "CODY_page_marks.hpp"
#include "CODY_gradient_text.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_widget_state.hpp"
#include "CODY_codex_audio.hpp"
#include "CODY_notifications.hpp"
#include "LUNASHELL_build_mode.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
#include "LUNASHELL_tts.hpp"
#endif
#include "scene_data.hpp"
#include "home_dashboard_fonts.hpp"
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "qrcode.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if defined(CODY_DEVICE_UI_ONLY)
extern "C" {
extern const uint8_t cody_onboarding_button_start[], cody_onboarding_button_end[];
}
#endif

#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
#include "CODY_relay_probe.hpp"
#include "esp_heap_caps.h"
#include "freertos/idf_additions.h"
#endif

namespace CODY {
// scene: Worker-owned setup destination selected from canonical radio state.
// changed: Receives whether the startup decision requires a new frame.
// Exception: Returns the original snapshot, route or admission failure.
esp_err_t evaluate_saved_setup(SceneFrame &scene, bool &changed);

#if CONFIG_LUNASHELL_CODY_AUDIO_AUDITION
// No parameters. Starts one asynchronous speaker audition at user request.
// Exception: Returns the admission error if playback cannot start.
esp_err_t start_audio_audition();
#endif

namespace {
namespace WifiLayout = ScreenLayout::Wifi;
constexpr char kTag[] = "CODY_onboarding";
#if defined(CODY_DEVICE_UI_ONLY)
constexpr bool kDeviceFirstSetup = true;
#else
constexpr bool kDeviceFirstSetup = false;
#endif
constexpr char kInstallUrl[] = "https://play.google.com/store/apps/details?id=com.espressif.provble";
constexpr char kAppleInstallUrl[] = "https://apps.apple.com/app/esp-ble-provisioning/id1473590141";
constexpr CODY2D::Rect kHomePairButton{83, 282, 300, 52};
constexpr CODY2D::Rect kHomeLocalWifiButton{83, 340, 300, 52};
constexpr CODY2D::Rect kHomeMenuMascot{157, 125, 152, 152};
constexpr CODY2D::Rect kRestartMascot{137, 190, 192, 192};
constexpr CODY2D::Rect kIntroApple{105, 304, 116, 75};
constexpr CODY2D::Rect kIntroAndroid{245, 304, 116, 75};
constexpr DamageRect kHomeMenuContent{73, 80, 393, 392};
constexpr CODY2D::Rect kAndroidButton{83, 154, 145, 42};
constexpr CODY2D::Rect kAppleButton{238, 154, 145, 42};
// Largest centered square below the title whose corners remain inside the round panel.
constexpr CODY2D::Rect kLargeQrBounds{89, 128, 288, 288};
constexpr uint16_t kQrModulesMax = 77; // Version 15.
constexpr uint16_t kQrBytes = (kQrModulesMax * kQrModulesMax + 7U) / 8U;
constexpr uint16_t kQrQuietModules = 4;
constexpr CODY2D::Rect kInstallQrBounds{137, 140, 192, 192};
constexpr CODY2D::Rect kSessionQrBounds = kLargeQrBounds;
constexpr uint16_t kSessionCaptionTop = 156;
constexpr CODY2D::Rect kFooterBounds{123, 390, 220, 44};
constexpr CODY2D::Rect kOptionsFooterBounds = kDeviceFirstSetup
    ? CODY2D::Rect{123, 382, 220, 52} : kFooterBounds;
constexpr CODY2D::Rect kResetCancelBounds{93, 250, 280, 56};
constexpr CODY2D::Rect kResetConfirmBounds{93, 310, 280, 56};
constexpr CODY2D::Rect kSingleActionBounds{113, 352, 240, 72};
constexpr CODY2D::Rect kFirstRunNetworkBounds{93, 317, 280, 52};
constexpr CODY2D::Rect kLeftCardBounds{73, 260, 154, 104};
constexpr CODY2D::Rect kRightCardBounds{239, 260, 154, 104};
constexpr uint16_t kCodexChoiceTitleTop = 224;
constexpr CODY2D::Rect kCodexChoiceConnectBounds{93, 285, 280, 52};
constexpr CODY2D::Rect kCodexChoiceSkipBounds{93, 348, 280, 48};
constexpr CODY2D::Rect kOptionsBounds{153, 376, 160, 52};
constexpr CODY2D::Rect kKeepPcBounds{83, 302, 90, 90};
constexpr CODY2D::Rect kPairPcBounds{181, 302, 104, 90};
constexpr CODY2D::Rect kForgetPcBounds{293, 302, 90, 90};
constexpr CODY2D::Rect kSetupCodexBounds = kDeviceFirstSetup
    ? CODY2D::Rect{78, 170, 140, 158} : CODY2D::Rect{93, 230, 280, 56};
constexpr CODY2D::Rect kSetupWifiBounds = kDeviceFirstSetup
    ? CODY2D::Rect{248, 170, 140, 158} : CODY2D::Rect{93, 298, 280, 56};
constexpr uint16_t kConnectionIconSize = 54;
constexpr int16_t kConnectionIconY = 219;
constexpr uint16_t kConnectionsHintTop = 136;
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
constexpr CODY2D::Rect kRelayCheckBounds{123, 376, 220, 42};
// Start with the ESP-IDF HTTPS example's budget on a separate internal stack.
// Handshake high-water and minimum free internal heap remain board checks.
constexpr uint32_t kRelayStackBytes = 8192;
#endif
constexpr CODY2D::Rect kSetupOptionsBounds{153, 382, 160, 52};
constexpr uint16_t kPairingBackground = Theme::surface_pairing;
constexpr uint16_t kPairingAccent = Theme::primary_default;
constexpr uint16_t kPairingTitle = Theme::text_primary;
constexpr uint16_t kPairingCaption = Theme::text_secondary;
constexpr uint16_t kOfflineAmber = Theme::accent_warm;
constexpr uint16_t kOfflineDiscColor = Theme::surface_offline_disc;
constexpr int64_t kWifiConnectingStepUs = 200000;
constexpr uint16_t kWifiConnectingHighlightTop[]{172, 158, 144, 130};
constexpr uint16_t kWifiConnectingMuted = Theme::chrome_wifi_search_muted;
constexpr CODY2D::Rect kWifiConnectingGlyph{197, 116, 72, 72};
constexpr uint16_t kWifiStatusTitleTop = 200;
constexpr uint16_t kWifiStatusDetailTop = 248;
constexpr uint16_t kWifiStatusNetworkTop = 280;
constexpr uint16_t kWifiReadyMint = Theme::secondary_default;
constexpr CODY2D::Rect kCodexPairingGlyph{205, 148, 56, 56};
constexpr int64_t kCodexWaitingStepUs = 400000;
constexpr uint16_t kCodexWaitingColors[]{Theme::gradients_codex_waiting_frames_0,
    Theme::gradients_codex_waiting_frames_1, Theme::gradients_codex_waiting_frames_2,
    Theme::gradients_codex_waiting_frames_3};
constexpr uint16_t kCodexPairingTitleTop = 88;
constexpr uint16_t kCodexPairingContentTop = 140;
constexpr uint16_t kCodexPairingCodeTop = kDeviceFirstSetup ? 236 : 338;
constexpr uint16_t kPcWaitCaptionTop = kDeviceFirstSetup ? 256 : 300;
constexpr uint16_t kPcWaitDetailTop = kDeviceFirstSetup ? 284 : 327;
// The native title occupies 40 rows and each body line 25. The footer starts at row 352.
constexpr uint16_t kPcPortraitTitleTop = 67;
constexpr CODY2D::Rect kPcPortraitBounds{137, 109, 192, 192};
constexpr uint16_t kPcPortraitCaptionTop = kPcPortraitBounds.y + kPcPortraitBounds.height;
constexpr uint16_t kPcPortraitDetailTop = 327;
constexpr int64_t kPcSmileStartUs = 240000;
constexpr int64_t kPcSmileEndUs = 1040000;
constexpr int64_t kPcGreetingEndUs = 1500000;
constexpr CODY2D::Rect kOfflineDisc{191, 76, 84, 84};
constexpr CODY2D::Rect kOfflineGlyph{203, 88, 60, 60};
constexpr CODY2D::Rect kGuideGlyph{206, 66, 54, 54};
constexpr uint16_t kGuideTitleTop = 130;
constexpr uint16_t kGuideCaptionTop = 186;
constexpr CODY2D::Rect kGuideDownloadBounds{93, 274, 280, 62};
constexpr CODY2D::Rect kGuidePairBounds{93, 348, 280, 64};
constexpr CODY2D::Rect kOfflineSetupBounds{93, 272, 280, 58};
constexpr CODY2D::Rect kOfflineLaterBounds{153, 350, 160, 50};
constexpr uint16_t kOfflineHintTop = 250;
// One grid keeps the category rows aligned with the Options menu.
constexpr uint16_t kOptionsTitleTop = 82;
constexpr uint16_t kPreferenceLeft = kDeviceFirstSetup ? ScreenLayout::kMenuRowLeft : 113;
constexpr uint16_t kPreferenceWidth = kDeviceFirstSetup ? ScreenLayout::kMenuRowWidth : 240;
constexpr uint16_t kPreferenceTop = kDeviceFirstSetup ? 130 : 194;
constexpr uint16_t kPreferenceHeight = kDeviceFirstSetup ? 56 : 50;
constexpr uint16_t kPreferenceStep = kDeviceFirstSetup ? 58 : 60;
constexpr uint8_t kPreferencesPerPage = 4;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr DamageRect kThemeGridBounds{78, 126, 388, 376};
constexpr uint16_t kThemeTileWidth = 148;
constexpr uint16_t kThemeTileHeight = 104;

constexpr CODY2D::Rect theme_tile_bounds(size_t index)
{
    return {static_cast<uint16_t>(kThemeGridBounds.left + index % 2 * 162),
        static_cast<uint16_t>(kThemeGridBounds.top + index / 2 * 116), kThemeTileWidth, kThemeTileHeight};
}
#endif

static_assert(!kDeviceFirstSetup || kPreferenceTop + (kPreferencesPerPage - 1U) * kPreferenceStep +
    kPreferenceHeight < kOptionsFooterBounds.y);
static_assert(kDeviceFirstSetup || kPreferenceTop + 2U * kPreferenceStep +
    kPreferenceHeight < kOptionsFooterBounds.y);
constexpr uint16_t kEventCaptionWidth = 300;
constexpr uint16_t kCaptionWidth = 232;
// Authenticated PC presence does not imply a selected chat.
constexpr char kCodexConnectedCaption[] = "Codex connected";
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
constexpr uint16_t kDebugTextWidth = 386;
constexpr uint16_t kDebugTextColor = Theme::text_default;
constexpr uint8_t kPairingDebugLineCount = 6;
#endif
constexpr uint8_t kContentLineCapacity = 8;
constexpr size_t kDebugLineBytes = 64;
constexpr int64_t kHelloReadableHoldUs = 1000000;
constexpr bool kPairingDebugEnabled = LUNASHELL::build_mode::kDevelopmentDiagnosticsEnabled;
#if CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
constexpr bool kCodexIntegrationEnabled = true;
#else
constexpr bool kCodexIntegrationEnabled = false;
#endif
using PairState = LUNASHELL::PairingSessionState;
using CodexState = LUNASHELL::CodexLinkState;

using event_presentation::Route;
using event_presentation::EventStage;
using event_presentation::EventRetry;
using event_presentation::is_codex_event_route;
enum class Work : uint8_t {
    InstallQr,
    InstallQrApple,
    SessionQr,
    Start,
    Retry,
    Cancel,
    CompleteFirstBoot,
    UseCompanion,
    CodexStart,
    CodexReplace,
    CodexCopyCode,
    CodexDiscover,
    CodexCancel,
    CodexForget,
    SavePreference,
    ScheduleBirthIntro,
    RefreshAudioPreferences,
    SaveAudioPreference,
    LocalWifiScan,
    LocalWifiConnect,
    CompleteLocalWifiFirstBoot,
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    CheckRelay,
#endif
    TestSynthVoice,
    EventSpeech,
    SaveTourStep,
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    SaveMuseProfile,
    StartOpenAISetup,
    ConfirmOpenAISetup,
    RejectOpenAISetup,
#endif
    SyncNetworkTime,
    SaveCounterPin,
};
using NavigationDirection = UI::NavigationDirection;
constexpr auto kBackDamage = UI::lateral_navigation_bounds(NavigationDirection::Previous);
constexpr auto kNextDamage = UI::lateral_navigation_bounds(NavigationDirection::Next);
enum class CodexConnectionIntent : uint8_t { Setup, Retry, ConfirmReplacement };
enum class CodexCleanup : uint8_t { None, Cancel, Forget };
enum class OnboardingAction : uint8_t {
    None = 0,
    ShowQr = 1,
    PairCody = 2,
    Cancel = 3,
    Retry = 4,
    Continue = 5,
    Next = 6,
    Done = 7,
    LetsGo = 8,
    AcceptCodex = 9,
    DeclineCodex = 10,
    ConnectCodex = 11,
    NetworkSetup = 12,
    Later = 13,
    Options = 14,
    KeepPairing = 15,
    ReplacePairing = 16,
    ForgetPairing = 17,
    ConfirmForget = 18,
    KeepSaved = 19,
    DisplayOptions = 20,
    BehaviorOptions = 21,
    MoreBehavior = 22,
    MoreDisplay = 23,
    OpenTime = 24,
    SyncNetworkTime = 25,
    ScheduleBirthIntro = 26,
    Connections = 27,
    CodexStatistics = 28,
    OpenPairingGuide = 29,
    FactoryReset = 30,
    ConfirmFactoryReset = 31,
    RestartDevice = 32,
    ConfirmRestart = 33,
    QuickGuide = 34,
    CheckRelay = 35,
    SynthOptions = 36,
    AndroidApp = 38,
    AppleApp = 39,
    LocalWifi = 40,
    AudioLevels = 41,
    OpenAbout = 42,
    ThirdParty = 43,
    Prices = 44,
    MoreBehaviorSettings = 45,
    Alarms = 46,
    IdleOptions = 47,
    CodyOptions = 48,
    CharacterThemes = 49,
    QuietHours = 50,
    QuietToggle = 51,
    QuietStart = 52,
    QuietEnd = 53,
    QuietHour = 54,
    QuietMinute = 55,
    QuietSave = 56,
    TestSynthVoice = 57,
    OpenEvent = 64,
    ViewFailures = 65,
    SendReply = 66,
    DismissEvent = 67,
    RetryEvent = 68,
    SkipTour = 69,
    ReplayTutorial = 71,
    BackToSettings = 72,
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    PersonalizeMuse = 73,
    WebSetup = 74,
    PowerOptions = 75,
    OpenAudio = 76,
    OpenMixer = 77,
    OpenSounds = 78,
    OpenSetupReset = 79,
    ReplayTour = 80,
#endif
};
enum class GestureAxis : uint8_t { Undecided, Horizontal, Vertical };


struct ScreenInactivityPolicy {
    Route route;
    int64_t timeout_us;
    Route destination;
};
constexpr ScreenInactivityPolicy kScreenInactivityPolicies[] = {
    {Route::Invitation05, 30LL * 1000000LL, Route::Hello04},
    {Route::Install06, 30LL * 1000000LL, Route::Hello04},
    {Route::Pairing07, 90LL * 1000000LL, Route::Hello04},
};
struct ScreenActivity {
    Route route = Route::None;
    int64_t last_activity_us = -1;
};
struct PairingProgress {
    bool valid = false;
    PairState state = PairState::Idle;
    LUNASHELL::ProvisioningState provisioning_state = LUNASHELL::ProvisioningState::Idle;
    uint32_t provisioning_events = 0;
    uint32_t ble_connections = 0;
    bool ble_connected = false;
    bool wifi_connected = false;
    bool wifi_has_ip = false;
};
struct TimeoutCleanup {
    bool pending = false;
    bool awaiting_start_result = false;
    bool cancel_requested = false;
    uint32_t retired_generation = 0;
    uint32_t attempt = 0;
};
struct QrModules {
    uint8_t bits[kQrBytes]{};
    uint16_t side = 0;
};
struct Command {
    Work work = Work::InstallQr;
    uint32_t generation = 0;
    uint32_t attempt = 0;
    uint32_t session = 0;
    PreferenceId preference = PreferenceId::ShakeWake;
    uint32_t preference_value = 0;
};
struct Result {
    Command command{};
    esp_err_t error = ESP_OK;
    bool preference_changed = false;
    bool setup_saved = false;
    uint32_t speech_request_id = 0;
    QrModules qr{};
    char codex_code[7]{};
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    RelayProbeResult relay{};
#endif
};
struct PreferenceControl {
    OnboardingAction action = OnboardingAction::None;
    PreferenceId identity = PreferenceId::ShakeWake;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    CODY2D::CapsuleControl adjust[2]{};
#endif
    CODY2D::CapsuleControl control{};
    CODY2D::TextLine value{};
    // Include the terminator for every value of the canonical uint16_t angle.
    char value_text[12]{};
    char label_text[48]{};
    uint32_t requested_value = 0;
    bool theme_swatch = false;
    std::array<uint16_t, 4> theme_colors{};
    PreferencePresentation presented{};
};
struct EventChoiceControl {
    char id[13]{};
    CODY2D::CapsuleControl control{};
    CODY2D::TextLine second{};
};

enum class PcPortrait : uint8_t { None, Looking, Turning, Smiling, Resting };
enum class RecoveryCause : uint8_t { Pc, WifiDisconnected, WifiReconnecting, WifiUnavailable };

// Display-task-owned buffers for one prepared route. TextLine borrows these
// buffers, so serialized route preparation controls their lifetime and PSRAM access.
struct ContentView {
    RecoveryCause recovery_cause = RecoveryCause::WifiUnavailable;
    CODY2D::TextLine lines[kContentLineCapacity]{};
    uint8_t line_count = 0;
    uint16_t visible_characters[kContentLineCapacity]{};
    bool instant_lines[kContentLineCapacity]{};
    CODY2D::CapsuleControl action{};
    bool action_visible = false;
    bool actions_visible = false;
    uint16_t action_icon_size = 0; // A nonzero size draws the two action glyphs on the page background.
    uint16_t action_visible_characters = 0;
    OnboardingAction action_id = OnboardingAction::None;
    CODY2D::CapsuleControl alternative{};
    uint16_t alternative_visible_characters = 0;
    OnboardingAction alternative_id = OnboardingAction::None;
    CODY2D::TextLine action_second_line{};
    CODY2D::TextLine alternative_second_line{};
    uint16_t action_second_visible = 0;
    uint16_t alternative_second_visible = 0;
    CODY2D::CapsuleControl options{};
    OnboardingAction options_id = OnboardingAction::None;
    uint16_t options_visible_characters = 0;
    PreferenceControl preferences[kPreferencesPerPage]{};
    uint8_t preference_count = 0;
    uint8_t menu_page = 0;
    uint8_t menu_page_count = 3;
    EventChoiceControl event_choices[3]{};
    uint8_t event_choice_count = 0;
    bool chat_waiting = false;
    QrModules qr{};
    CODY2D::Rect qr_bounds{};
    bool wifi_pairing_progress = false;
    bool wifi_waiting_for_ip = false;
    bool wifi_result_online = false;
    LUNASHELL::WifiTimeState wifi_time_state = LUNASHELL::WifiTimeState::Unknown;
    CODY2D::Rect header_icon_bounds{};
    uint16_t header_icon_color = 0;
    CODY2D::ActionIcon header_icon = CODY2D::ActionIcon::None;
    bool wifi_menu = false;
    bool platform_choices = false;
    bool button_illustration = false;
    bool restart_mascot = false;
    bool startup_mascot = false;
    bool pc_alert_detail = false;
    PcPortrait pc_portrait = PcPortrait::None;
    char wifi_menu_name[wifi_menu_art::kNameLength + 1U]{};
    char error_text[32]{};
    char debug_text[kContentLineCapacity][kDebugLineBytes]{};
    // Serialized scene-owned metadata and one bounded font window, outside the UI task stack.
    ActivityDescriptionState activity_description{};
    ActivityIdentityState activity_identity{};
};
#ifdef ESP_PLATFORM
// IDF constructs the default view after PSRAM startup; host fixtures use ordinary RAM.
alignas(ContentView) EXT_RAM_BSS_ATTR uint8_t s_view_storage[sizeof(ContentView)]{};
ContentView &s_view = *new (s_view_storage) ContentView{};
#else
ContentView s_view;
#endif
// Only the display owner reads this transient QR copy; it is wiped after use.
#ifdef ESP_PLATFORM
// The display worker keeps the static menu pose off its call stack.
alignas(PixelAvatarFrame) EXT_RAM_BSS_ATTR uint8_t s_wifi_mascot_storage[sizeof(PixelAvatarFrame)]{};
PixelAvatarFrame &s_wifi_mascot = *new (s_wifi_mascot_storage) PixelAvatarFrame{};
alignas(PixelAvatarFrame) EXT_RAM_BSS_ATTR uint8_t s_menu_portrait_storage[sizeof(PixelAvatarFrame)]{};
PixelAvatarFrame &s_menu_portrait = *new (s_menu_portrait_storage) PixelAvatarFrame{};
#else
PixelAvatarFrame s_wifi_mascot{};
PixelAvatarFrame s_menu_portrait{};
#endif
decltype(PixelAvatarFrame::palette) s_menu_portrait_classic{};
decltype(PixelAvatarFrame::dim_palette) s_menu_portrait_classic_dim{};
uint8_t s_menu_portrait_theme = 0;
uint8_t s_wifi_mascot_theme = 0;
bool s_wifi_mascot_static = true;
// Active only for a fresh READY received while the matching connection is being awaited.
int64_t s_pc_greeting_started_us = -1;
uint32_t s_pc_portrait_attempt = 0;
StartupConnectionModel s_startup_connection{};
uint32_t s_startup_mascot_frame_ms = UINT32_MAX;
bool s_startup_avatar_only = false;
bool s_startup_success_presented = false;
MuseSymbol s_startup_rendered_symbol = MuseSymbol::None;
#ifdef ESP_PLATFORM
alignas(LUNASHELL::ConnectivityObservation) EXT_RAM_BSS_ATTR
    uint8_t s_startup_observation_storage[sizeof(LUNASHELL::ConnectivityObservation)]{};
auto &s_startup_observation = *new (s_startup_observation_storage) LUNASHELL::ConnectivityObservation{};
#else
LUNASHELL::ConnectivityObservation s_startup_observation{};
#endif
int64_t s_restart_mascot_started_us = 0;
uint32_t s_restart_mascot_frame_ms = 0;

// elapsed_ms: Elapsed restart time, quantized to the existing Muse frame cadence.
// background: Native scene color surrounding the character.
// Exception: Returns INVALID_STATE after logging a rejected composition; allocates no second avatar buffer.
esp_err_t compose_restart_mascot(uint32_t elapsed_ms, uint16_t background)
{
    // Restart is terminal: the Wi-Fi menu cannot be shown again before reboot.
    // Its display-owned frame is therefore available for this final presentation.
    PixelAvatarInput input{PixelAvatarPose::Sleep, elapsed_ms, 0, kPixelAvatarReactionMs};
    input.style.character_theme = s_wifi_mascot_theme;
    const auto status = compose_muse_frame(s_wifi_mascot, input);
    if (status != PixelAvatarComposeStatus::Ok) {
        ESP_LOGE(kTag, "Restart mascot composition failed: %u", static_cast<unsigned>(status));
        return ESP_ERR_INVALID_STATE;
    }
    // Hold the existing farewell's waving phase; its fade must not hide Cody before restart.
    s_wifi_mascot.palette[0] = s_wifi_mascot.dim_palette[0] = background;
    s_restart_mascot_frame_ms = elapsed_ms;
    return ESP_OK;
}

// No parameters: refresh only the static Wi-Fi artwork from a confirmed theme.
// Exception: Optional unavailable preferences preserve the previous cached artwork.
void refresh_wifi_mascot_theme()
{
    LUNASHELL::CodyCharacterThemeObservation theme{};
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyCharacterThemeObservation(theme);
    const auto theme_id = error == ESP_OK && theme.valid && theme.last_error == ESP_OK && theme.theme < 8
        ? theme.theme : s_wifi_mascot_theme;
    if (theme_id == s_wifi_mascot_theme && s_wifi_mascot_static) return;
    PixelAvatarInput input{PixelAvatarPose::Idle, 1000, 1000, kPixelAvatarReactionMs};
    input.style.character_theme = theme_id;
    const auto status = compose_muse_frame(s_wifi_mascot, input);
    if (status != PixelAvatarComposeStatus::Ok) {
        ESP_LOGW(kTag, "Wi-Fi mascot theme composition failed: %u", static_cast<unsigned>(status));
        return;
    }
    s_wifi_mascot.palette[0] = s_wifi_mascot.dim_palette[0] = kPairingBackground;
    s_wifi_mascot_theme = theme_id;
    s_wifi_mascot_static = true;
    reset_muse_animation(0);
}

// portrait: One step of the visible PC-link gesture; static entries use Looking or Resting.
// background: Native color surrounding the opaque, integer-scaled portrait.
// Exception: Returns INVALID_STATE when the display-owned Muse frame cannot be composed.
esp_err_t prepare_pc_portrait(PcPortrait portrait, uint16_t background)
{
    // This content and the Wi-Fi menu are mutually exclusive display owners of the same pixel grid.
    PixelAvatarInput input{PixelAvatarPose::Idle, 1000, 1000, kPixelAvatarReactionMs};
    input.style.character_theme = s_wifi_mascot_theme;
    input.style.particles.count = 0;
    input.style.pose.motion = 0;
    input.style.pose_transition_seconds = 0;
    input.style.face.left_eye = input.style.face.right_eye = MuseEyeStyle::Normal;
    input.style.face.mouth = MuseMouthStyle::Smile;
    if (portrait == PcPortrait::Looking) {
        input.style.pose.body_x = 3.0f;
        input.style.pose.gaze_x = 1.0f;
        input.style.face.mouth = MuseMouthStyle::Thoughtful;
    } else if (portrait == PcPortrait::Turning) {
        input.style.pose.body_x = 1.0f;
        input.style.pose.gaze_x = 0.4f;
        input.style.pose.right_hand_y = -2.0f;
    } else if (portrait == PcPortrait::Smiling) {
        input.style.face.left_eye = input.style.face.right_eye = MuseEyeStyle::Happy;
        input.style.face.mouth = MuseMouthStyle::Grin;
        input.style.pose.body_y = -2.0f;
        input.style.pose.right_hand_x = 2.0f;
        input.style.pose.right_hand_y = -6.0f;
    }
    const auto result = compose_muse_frame(s_wifi_mascot, input);
    if (result != PixelAvatarComposeStatus::Ok) {
        ESP_LOGE(kTag, "PC portrait composition failed: %u", static_cast<unsigned>(result));
        return ESP_ERR_INVALID_STATE;
    }
    s_wifi_mascot.palette[0] = s_wifi_mascot.dim_palette[0] = background;
    s_wifi_mascot_static = false;
    s_view.pc_portrait = portrait;
    return ESP_OK;
}

// elapsed_ms: Bounded boot-window time, quantized to the existing Muse cadence.
// background: Current scene background; the existing Wi-Fi avatar buffer is reused exclusively.
// Exception: Returns the actual composition failure without allocating another pixel grid.
esp_err_t compose_startup_mascot(uint32_t elapsed_ms, uint16_t background)
{
    const bool happy = s_startup_success_presented;
    const bool worried = !s_startup_connection.presented.wifi_ready;
    const auto pose = happy ? PixelAvatarPose::Idle :
        worried ? PixelAvatarPose::Thinking : PixelAvatarPose::Listening;
    PixelAvatarInput input{pose, elapsed_ms, elapsed_ms, kPixelAvatarReactionMs};
    input.style.character_theme = s_wifi_mascot_theme;
    input.style.symbol.symbol = happy ? MuseSymbol::Heart : worried ? MuseSymbol::Sweat : MuseSymbol::Question;
    input.style.symbol.bob_speed = happy ? 4.0f : 1.5f;
    input.style.pose_transition_seconds = 0.18f;
    if (happy) {
        const auto since_success_ms = std::max<int64_t>(0, static_cast<int64_t>(elapsed_ms) -
            (s_startup_connection.wifi_success_started_us - s_startup_connection.started_us) / 1000);
        input.pose_ms = input.reaction_ms = static_cast<uint32_t>(since_success_ms);
        input.style.face.left_eye = input.style.face.right_eye = MuseEyeStyle::Happy;
        input.style.face.mouth = MuseMouthStyle::Grin;
        input.style.particles.count = 10;
        input.style.particles.size = 1;
        input.style.particles.speed = 3.8f;
        input.style.particles.radius = 22.0f;
        input.style.particles.vertical_scale = 0.65f;
        input.style.particles.twinkle_speed = 10.0f;
        input.style.particles.custom_color = true;
        // Expand the shared positive-state color; character themes remain independent.
        constexpr uint32_t green = Theme::dashboard_positive;
        input.style.particles.color_rgb = (((green >> 11U) * 255U / 31U) << 16U) |
            ((((green >> 5U) & 63U) * 255U / 63U) << 8U) | ((green & 31U) * 255U / 31U);
    } else if (worried) {
        input.style.face.left_eye = input.style.face.right_eye = MuseEyeStyle::Wide;
        input.style.face.mouth = MuseMouthStyle::Thoughtful;
        input.style.particles.count = 3;
        input.style.particles.speed = 0.45f;
        input.style.particles.radius = 22.0f;
    }
    const auto status = compose_muse_frame(s_wifi_mascot, input);
    if (status != PixelAvatarComposeStatus::Ok) {
        ESP_LOGE(kTag, "Startup mascot composition failed: %u", static_cast<unsigned>(status));
        return ESP_ERR_INVALID_STATE;
    }
    s_wifi_mascot.palette[0] = s_wifi_mascot.dim_palette[0] = background;
    s_wifi_mascot_static = false;
    s_startup_rendered_symbol = input.style.symbol.symbol;
    s_startup_mascot_frame_ms = elapsed_ms;
    return ESP_OK;
}

enum class LocalWifiPage : uint8_t { None, Networks, Password, ConfirmOpen, Connecting };
enum class LocalWifiPhase : uint8_t { Joining, WaitingForIp, AuthenticationFailed, HandshakeTimeout, IpTimeout, NetworkMissing };
enum class LocalWifiControl : int8_t { Swipe = -2, None, FirstRow, SecondRow, ThirdRow, Scan, Confirm, Continue, Back };
struct LocalWifiView {
    CODY2D::TextLine subtitle{};
    CODY2D::TextLine detail{};
    CODY2D::CapsuleControl rows[WifiLayout::kRowsPerPage]{};
    CODY2D::TextLine network_signals[WifiLayout::kRowsPerPage]{};
    CODY2D::CapsuleControl scan{};
    CODY2D::CapsuleControl confirm{};
    char labels[WifiLayout::kRowsPerPage][34]{};
    char detail_text[64]{};
    bool failure_visible = false;
    TextEntry entry{};
    TextEntryView keyboard{};
    TextEntryTouch keyboard_touch{};
    SceneContent keyboard_content{};
    SelectedLabel selected_label{};
    LUNASHELL::WifiScanSnapshot scan_observation{};
    LUNASHELL::WifiScanSnapshot scan_scratch{};
    LUNASHELL::ConnectivityObservation connectivity_scratch{};
    char selected_ssid[33]{};
    LUNASHELL_wifi_selection_t selected_ap{};
    uint64_t presented_revision = 0;
    uint64_t touch_scan_revision = 0;
    uint32_t scan_baseline_generation = 0;
    uint32_t selected_scan_generation = 0;
    uint32_t connection_attempt_baseline = 0;
    uint32_t association_baseline = 0;
    uint32_t disconnect_baseline = 0;
    int64_t connect_started_us = 0;
    uint32_t revision = 0;
    uint8_t offset = 0;
    uint8_t hourglass_frame = 0;
    int8_t selected_network = -1;
    LocalWifiControl touch_control = LocalWifiControl::None;
    CODY2D::Point touch_start{};
    CODY2D::Point touch_last{};
    uint16_t touch_rotation = 0;
    LocalWifiPage page = LocalWifiPage::None;
    LocalWifiPhase phase = LocalWifiPhase::Joining;
    bool scanning_requested = false;
    bool connect_submitted = false;
    bool touch_moved = false;
};
#ifdef ESP_PLATFORM
alignas(LocalWifiView) EXT_RAM_BSS_ATTR uint8_t s_local_wifi_storage[sizeof(LocalWifiView)]{};
LocalWifiView &s_local_wifi = *new (s_local_wifi_storage) LocalWifiView{};
#else
LocalWifiView s_local_wifi{};
#endif
// The worker consumes this bounded mailbox once. It is never copied to Result.
struct LocalWifiCredentials {
    char ssid[33]{};
    char password[65]{};
    LUNASHELL_wifi_selection_t selection{};
};
LocalWifiCredentials s_local_wifi_credentials{};
// Immutable worker evidence for a confirmed local Wi-Fi attempt; no password is retained.
struct LocalWifiFirstBootEvidence {
    char ssid[33]{};
    uint8_t bssid[6]{};
    uint32_t connection_attempt_baseline = 0;
    uint32_t association_baseline = 0;
    int64_t connect_started_us = 0;
};
LocalWifiFirstBootEvidence s_local_wifi_first_boot{};
#ifdef ESP_PLATFORM
// Menu entry and Debug exit share one hardware-only buffer outside the touch stack.
alignas(LUNASHELL::HardwareStatus) EXT_RAM_BSS_ATTR
    uint8_t s_connection_status_storage[sizeof(LUNASHELL::HardwareStatus)]{};
LUNASHELL::HardwareStatus &s_connection_status =
    *new (s_connection_status_storage) LUNASHELL::HardwareStatus{};
#else
LUNASHELL::HardwareStatus s_connection_status{};
#endif
#ifdef ESP_PLATFORM
// One canonical observation stays outside the nested display worker call chain.
alignas(LUNASHELL::CodexTechnicalObservation) EXT_RAM_BSS_ATTR
    uint8_t s_technical_observation_storage[sizeof(LUNASHELL::CodexTechnicalObservation)]{};
LUNASHELL::CodexTechnicalObservation &s_technical_observation =
    *new (s_technical_observation_storage) LUNASHELL::CodexTechnicalObservation{};
#else
LUNASHELL::CodexTechnicalObservation s_technical_observation{};
#endif
LUNASHELL::CodexCompactionState s_presented_compaction = LUNASHELL::CodexCompactionState::None;
bool s_presented_compaction_feedback = false;
Route s_route = Route::None;
bool s_options_from_setup = false;
bool s_connections_from_options = false;
WidgetOpenRequest s_widget_open_request = WidgetOpenRequest::None;
OptionsPage s_options_page = OptionsPage::Menu;
int8_t s_menu_artwork_x = 0;
int8_t s_menu_artwork_y = 0;
esp_err_t s_preference_error = ESP_OK;
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
EXT_RAM_BSS_ATTR LUNASHELL::SpeechObservation s_speech_observation{};
uint32_t s_speech_test_id = 0;
LUNASHELL::SpeechState s_speech_test_state = LUNASHELL::SpeechState::Idle;
esp_err_t s_speech_test_error = ESP_OK;
struct EventSpeechRequest {
    char text[LUNASHELL::kSpeechMaximumTextBytes + 1U]{};
    char event_id[33]{};
    char selected_id[13]{};
    size_t text_bytes = 0;
    uint64_t revision = 0;
    LUNASHELL::CodexEventKind kind = LUNASHELL::CodexEventKind::None;
    LUNASHELL::CodexEventState state = LUNASHELL::CodexEventState::None;
};
EXT_RAM_BSS_ATTR EventSpeechRequest s_event_speech{};
EventSpeechResult s_event_speech_result{};
std::atomic_bool s_event_speech_result_ready{false};
EXT_RAM_BSS_ATTR LUNASHELL::CodexEventSnapshot s_event_speech_observation{};
EXT_RAM_BSS_ATTR LUNASHELL::CodyOptionsObservation s_event_speech_options{};
LUNASHELL::CodexPresenceStatus s_event_speech_presence{};
#endif
bool s_retry_birth_intro = false;
bool s_birth_intro_scheduled = false;
uint32_t s_factory_reset_request_id = 0;
esp_err_t s_factory_reset_error = ESP_OK;
esp_err_t s_restart_error = ESP_OK;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
// Display-owner-only static inspection never admits a maintenance operation.
bool s_studio_maintenance_inspection = false;
// Static host event presentation never submits reply, dismissal or navigation.
bool s_studio_event_inspection = false;
// Debug provisioning inspection is a retained view, never a pairing operation.
bool s_studio_provisioning_debug_inspection = false;
#endif
PreferenceId s_requested_preference = PreferenceId::ShakeWake;
uint32_t s_requested_preference_value = 0;
// Display-owned capture and retained projections never become settings owners.
#ifdef ESP_PLATFORM
alignas(SettingsView) EXT_RAM_BSS_ATTR uint8_t s_settings_capture_storage[sizeof(SettingsView)]{};
auto &s_settings_capture = *new (s_settings_capture_storage) SettingsView{};
alignas(SettingsView) EXT_RAM_BSS_ATTR uint8_t s_preference_before_write_storage[sizeof(SettingsView)]{};
auto &s_preference_before_write = *new (s_preference_before_write_storage) SettingsView{};
alignas(GuidePresentation) EXT_RAM_BSS_ATTR uint8_t s_guide_presentation_storage[sizeof(GuidePresentation)]{};
auto &s_guide_presentation = *new (s_guide_presentation_storage) GuidePresentation{};
#else
SettingsView s_settings_capture{};
SettingsView s_preference_before_write{};
GuidePresentation s_guide_presentation{};
#endif
QuietHoursPresentation s_presented_quiet{};
QuietHoursDraft s_quiet_draft{};
bool s_preference_confirmation = false;
LUNASHELL::HardwareStatus s_network_time_observation{};
LUNASHELL::NetworkTimeSyncState s_presented_network_time_state = LUNASHELL::NetworkTimeSyncState::Idle;
esp_err_t s_presented_network_time_error = ESP_OK;
esp_err_t s_presented_network_auto_error = ESP_OK;
bool s_presented_network_time_connected = false;
esp_err_t s_manual_network_time_error = ESP_OK;
Route s_setup_return = Route::None;
Route s_pairing_guide_return = Route::Hello04;
bool s_home_wifi_flow = false;
bool s_home_wifi_pairing_direct = false;
bool s_home_wifi_intro = false;
bool s_home_wifi_apple = false;
bool s_home_wifi_exit_pending = false;
bool s_companion_seen_selection = false;
int64_t s_session_ended_at_us = -1;
LUNASHELL::CodexActivitySnapshot s_presented_activity{};
bool s_home_codex = false;
bool s_local_presentation_valid = false;
CommandHintsState s_command_hints{};
HomeReadyDwell s_home_ready_dwell{};
HomeReplyDwell s_home_reply_dwell{};
uint32_t s_activity_description_revision = 0;
uint32_t s_activity_identity_revision = 0;
ActivityObservationState s_activity_observation{};
LUNASHELL::CodexActivityState s_presented_work_phase = LUNASHELL::CodexActivityState::Working;
LUNASHELL::CodexEventSnapshot s_presented_event{};
// The display owner alone reads this scratch snapshot. Schema growth must not
// add a second large by-value event to the nested renderer stack.
LUNASHELL::CodexEventSnapshot s_observed_event{};
enum class EventOrigin : uint8_t { None, Codex, Local };
EventOrigin s_event_origin = EventOrigin::None;
uint32_t s_local_notification_id = 0;
Notification s_local_notification{};
esp_err_t s_local_notification_error = ESP_OK;
bool s_local_notification_dirty = false;
EventStage s_event_stage = EventStage::Notice;
EventRetry s_event_retry = EventRetry::None;
esp_err_t s_event_ui_error = ESP_OK;
esp_err_t s_event_observation_error = ESP_OK;
bool s_event_online = false;
bool s_event_reply_admitted = false;
bool s_event_dismiss_admitted = false;
char s_event_selected_id[13]{};
char s_event_selection_target[33]{};
char s_open_notification[33]{};
bool s_inbox_available = false;
uint8_t s_event_failure_page = 0;
uint8_t s_event_choice_page = 0;
uint8_t s_event_detail_page = 0;
// Display-owner buffer avoids putting the complete presentation plan on its task stack.
event_presentation::Plan s_event_plan{};
#if !defined(CODY_DEVICE_UI_ONLY)
char s_last_event_audio_request[33]{};
char s_last_delivered_audio_request[33]{};
#endif
QuestionAudioSchedule s_question_audio_schedule{};
// Cue history survives Setup re-entry; hidden status is never replayed as a new action.
#if !defined(CODY_DEVICE_UI_ONLY)
char s_last_audio_chat[65]{};
LUNASHELL::CodexActivityState s_last_audio_phase = LUNASHELL::CodexActivityState::None;
#endif
bool s_startup_pending = false;
bool s_startup_pair_missing = false;
esp_err_t s_startup_wifi_error = ESP_OK;
bool s_startup_offline_home = false;
bool s_startup_network_passive = false;
bool s_startup_network_presented = false;
uint32_t s_generation = 1;
std::atomic<uint32_t> s_presentation_generation{1};
uint32_t s_revision = 0;
uint32_t s_navigation_revision = 0;
uint32_t s_text_generation = 0;
uint32_t s_attempt = 0;
uint32_t s_session = 0;
bool s_command_pending = false;
bool s_cancel_to_install = false;
bool s_pairing_from_guide = false;
bool s_retry_to_invitation = false; // 08 requested cleanup; only confirmed Cancelled may enter 05.
bool s_pairing_owned = false;
bool s_online_link = false;
bool s_online_presentation_current = false;
bool s_first_boot_persisted = false;
bool s_first_run_guide = false;
bool s_first_run_guide_replay = false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// A single immutable profile travels with each admitted write; only the internal-stack worker writes NVS.
OpenAISetupViewModel s_web_view{};
OpenAISetupControl s_web_contact = OpenAISetupControl::None;
uint32_t s_web_revision = 0;
uint32_t s_web_retired_revision = 0;
bool s_web_start_pending = false;
bool s_web_has_session = false;
bool s_web_watch = false;
int64_t s_web_next_poll_us = 0;
std::atomic<bool> s_web_cleanup_pending{false};
std::atomic<uint32_t> s_web_visit{0};
StandaloneProfile s_muse_draft{};
StandaloneProfile s_muse_write{};
MuseSetupStep s_muse_next = MuseSetupStep::Greeting;
bool s_muse_open_wifi = false;
bool s_muse_editing = false;
const char *s_muse_hint = nullptr;
uint32_t s_muse_revision = 0;
uint32_t s_muse_retired_revision = 0;
enum class MuseControl : uint8_t { None, Next, Back, Wifi, Skip, FirstPreset };
MuseControl s_muse_contact = MuseControl::None;
constexpr MuseAppearance kMusePresets[] = {
    {0, 100, false}, {30, 74, false}, {65, 90, false}, {97, 72, false},
    {130, 98, false}, {164, 76, false}, {195, 98, false}, {227, 68, false},
    {259, 91, false}, {292, 70, false}, {325, 96, false}, {0, 100, true},
};
std::array<uint16_t, std::size(kMusePresets)> s_muse_swatches{};
std::array<CODY2D::CapsuleControl, 3> s_muse_buttons{};

// index: Preset index in the four-column palette, shared by drawing and touch.
constexpr CODY2D::Rect muse_preset_bounds(size_t index)
{
    return {static_cast<uint16_t>(114 + (index % 4) * 62),
        static_cast<uint16_t>(251 + (index / 4) * 43), 52, 36};
}
constexpr CODY2D::Rect kMuseNext{151, 389, 164, 46};
constexpr CODY2D::Rect kMuseWifi{102, 313, 262, 48};
constexpr CODY2D::Rect kMuseSkip{123, 368, 220, 49};

#endif
enum class FirstRunIntro : uint8_t { None, Welcome, Connect };
// The setup preference remains durable until Wi-Fi succeeds; these pages are
// intentionally replayed after a restart before that decision is saved.
FirstRunIntro s_first_run_intro = FirstRunIntro::None;
bool s_first_run_offline_pending = false;
bool s_first_run_wifi_result_pending = false;
// Volatile handoff only: the existing first-boot and tour preferences remain
// the durable source of truth across power loss.
bool s_first_run_wifi_pending = false;
esp_err_t s_guide_save_error = ESP_OK;
bool s_pairing_debug_dismissed = false;
int64_t s_hello_completed_at_us = -1;
int64_t s_last_pairing_change_us = -1;
ScreenActivity s_screen_activity{};
PairingProgress s_pairing_progress{};
TimeoutCleanup s_timeout_cleanup{};
bool s_hello_waits_for_touch = false;
bool s_activity_touch_pressed = false;
CODY2D::Point s_activity_touch_point{};
uint32_t s_codex_attempt = 0;
int64_t s_last_codex_change_us = -1;
bool s_codex_discovery_presented = false;
bool s_codex_owned = false;
uint32_t s_codex_replacement_attempt = 0;
bool s_codex_manage_pending = false;
bool s_codex_manage_repair = false;
CodexCleanup s_codex_cleanup = CodexCleanup::None;
CodexCleanup s_codex_retry_cleanup = CodexCleanup::None;
bool s_codex_defer_after_cleanup = false;
bool s_codex_cleanup_admitted = false;
bool s_codex_error_visible = false;
bool s_codex_wifi_required = false;
Route s_codex_parent = Route::SetupMenu;
OptionsPage s_codex_choice_guide_parent = OptionsPage::GuideOffline;
CodexConnectionIntent s_codex_retry_intent = CodexConnectionIntent::Setup;
bool s_options_failure_visible = false;
bool s_home_closing_codex = false;
bool s_codex_error_allows_setup = false;
esp_err_t s_codex_visible_error = ESP_OK;
char s_codex_code[7]{};
esp_err_t s_visible_error = ESP_OK;
Work s_failed_work = Work::Start;
bool s_local_failure = false;
bool s_swipe_active = false;
bool s_swipe_moved = false;
bool s_options_tap_admitted = false;
CODY2D::Point s_swipe_start{};
CODY2D::Point s_swipe_last{};
Route s_swipe_route = Route::None;
uint16_t s_swipe_rotation = 0;
GestureAxis s_swipe_axis = GestureAxis::Undecided;

// A single-slot mailbox keeps blocking radio admission and QR encoding off the
// display worker. Release/acquire transfers ownership; no per-frame queue allocation.
TaskHandle_t s_worker = nullptr;
StaticTask_t s_worker_control{};
#ifdef ESP_PLATFORM
// Actions delegate persisted writes to the internal NVS executor.
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// This worker starts the temporary local HTTP listener before encoding the URL QR.
// ESP-IDF xTaskCreateStatic receives stack capacity in bytes.
constexpr size_t kStandaloneActionStackBytes = 12U * 1024U;
EXT_RAM_BSS_ATTR StackType_t s_worker_stack[kStandaloneActionStackBytes / sizeof(StackType_t)]{};
static_assert(sizeof(s_worker_stack) == kStandaloneActionStackBytes);
#else
EXT_RAM_BSS_ATTR StackType_t s_worker_stack[4096]{};
#endif
#else
StackType_t s_worker_stack[4096]{};
#endif
std::atomic<bool> s_work_busy{false};
// Distinct from receipt ownership: a lifecycle wake must never replay an executed action.
std::atomic<bool> s_action_queued{false};
std::atomic<bool> s_result_ready{false};
Command s_command{};
#ifdef ESP_PLATFORM
alignas(Result) EXT_RAM_BSS_ATTR uint8_t s_result_storage[sizeof(Result)]{};
Result &s_result = *new (s_result_storage) Result{};
alignas(LUNASHELL::ConnectivityObservation) EXT_RAM_BSS_ATTR
    uint8_t s_action_connectivity_storage[sizeof(LUNASHELL::ConnectivityObservation)]{};
auto &s_action_connectivity = *new (s_action_connectivity_storage) LUNASHELL::ConnectivityObservation{};
#else
Result s_result{};
LUNASHELL::ConnectivityObservation s_action_connectivity{};
#endif
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
// Display-owned receipt for the current Connections visit.
RelayProbeResult s_relay_result{};
bool s_relay_attempted = false;
#endif
// Startup encodes the static About link before the action worker owns the library.
QrModules *s_encoding_target = nullptr;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// Only the public, constant sign-in URL is encoded. The temporary code stays on page one.
QrModules s_device_login_qr{};
esp_err_t s_device_login_error = ESP_ERR_INVALID_STATE;
#endif
#if defined(CODY_DEVICE_UI_ONLY)
constexpr char kAboutProjectUrl[] = "https://github.com/umbertotechnopreneur/esp32-luna-shell";
constexpr char kAboutProjectHeading[] = "Cody on GitHub";
// Leave the shared page marks below the complete four-module QR quiet zone.
constexpr CODY2D::Rect kAboutProjectBounds{117, 128, 232, 232};
QrModules s_about_project_qr{};
esp_err_t s_about_project_error = ESP_ERR_INVALID_STATE;
#endif

// route: Stable route identity whose bounded local inactivity policy is requested.
const ScreenInactivityPolicy *screen_inactivity_policy(Route route)
{
    // The device-first pairing service owns expiry even while the phone is idle.
    if (s_home_wifi_flow && (route == Route::Invitation05 || route == Route::Install06 ||
        (s_home_wifi_pairing_direct && route == Route::Pairing07))) return nullptr;
    if (kDeviceFirstSetup && route == Route::Pairing07) {
        return nullptr;
    }
    for (const auto &policy : kScreenInactivityPolicies) {
        if (policy.route == route) {
            return &policy;
        }
    }
    return nullptr;
}

// active_time_us: Awake route clock, including animation pause and excluding standby.
// Exception: Rejects a negative or regressing clock rather than inventing elapsed time.
esp_err_t synchronize_screen_activity(int64_t active_time_us)
{
    if (active_time_us < 0 || (s_screen_activity.last_activity_us >= 0 &&
        active_time_us < s_screen_activity.last_activity_us)) {
        ESP_LOGE(kTag, "Screen activity clock rejected: current=%lld previous=%lld (%s)",
            static_cast<long long>(active_time_us),
            static_cast<long long>(s_screen_activity.last_activity_us),
            esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (s_screen_activity.route != s_route) {
        s_screen_activity = {s_route, active_time_us};
        s_pairing_progress = {};
    }
    return ESP_OK;
}

// active_time_us: Real interaction or canonical progress time on the awake route clock.
// Exception: Returns the original clock error without refreshing inactivity.
esp_err_t refresh_screen_activity(int64_t active_time_us)
{
    const esp_err_t error = synchronize_screen_activity(active_time_us);
    if (error != ESP_OK) {
        return error;
    }
    if (screen_inactivity_policy(s_route) != nullptr) {
        s_screen_activity.last_activity_us = active_time_us;
    }
    return ESP_OK;
}

// inactivity_policy: Current screen 07 policy that must match its authored scene interval.
// Exception: Returns the original scene or power error; interval disagreement is invalid state.
esp_err_t refresh_pairing_standby(const ScreenInactivityPolicy &inactivity_policy)
{
    const SceneDefinition *definition = nullptr;
    const esp_err_t scene_error = find_scene(SceneId::Pairing, definition);
    if (scene_error != ESP_OK) {
        return scene_error;
    }
    if (definition == nullptr ||
        static_cast<int64_t>(definition->standby_override_seconds) * 1000000LL !=
            inactivity_policy.timeout_us) {
        ESP_LOGE(kTag, "Pairing standby and inactivity intervals disagree (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    // Only canonical progress calls this: real Touch already extends the power
    // owner's standby reference and must not republish/log every dragged point.
    return LUNASHELL_power_manager_set_scene_standby_override(
        definition->standby_override_seconds);
}

// observation: One canonical connectivity snapshot; no radio or sensor reads occur here.
// active_time_us: Awake route clock on which genuine progress refreshes the policy.
// Exception: Returns the original activity error without consuming a failed progress refresh.
esp_err_t observe_pairing_progress(const LUNASHELL::ConnectivityObservation &observation,
                                   int64_t active_time_us)
{
    const auto *inactivity_policy = screen_inactivity_policy(s_route);
    if (inactivity_policy == nullptr) {
        return ESP_OK;
    }
    const auto &pairing = observation.radios.pairing;
    const bool owned_attempt = s_pairing_owned && pairing.attempt_id == s_attempt;
    const bool admitted_pending_start = s_command_pending && s_command.generation == s_generation &&
        (s_command.work == Work::Start || s_command.work == Work::Retry) &&
        s_command.attempt < UINT32_MAX && pairing.attempt_id == s_command.attempt + 1U;
    if ((!owned_attempt && !admitted_pending_start) || !pairing.data_valid || pairing.data_stale) {
        return ESP_OK;
    }
    const bool progressing_state = pairing.state == PairState::Starting ||
        pairing.state == PairState::ReadyToScan || pairing.state == PairState::Connecting ||
        pairing.state == PairState::Completing || pairing.state == PairState::Online;
    if (!progressing_state) {
        return ESP_OK;
    }
    // Keep only the last observed transition signature when an optional field is
    // unavailable. Recovery of validity alone must not invent pairing progress.
    PairingProgress current = s_pairing_progress;
    current.valid = true;
    current.state = pairing.state;
    const auto &provisioning = observation.radios.provisioning;
    if (provisioning.data_valid && !provisioning.data_stale &&
        provisioning.session_id == pairing.provisioning_session_id) {
        current.provisioning_state = provisioning.state;
        current.provisioning_events = provisioning.event_sequence;
    }
    const auto &ble = observation.radios.ble;
    if (ble.data_valid && !ble.data_stale) {
        current.ble_connected = ble.connected;
        current.ble_connections = ble.connection_count;
    }
    const auto &wifi = observation.radios.wifi;
    if (wifi.data_valid && !wifi.data_stale && wifi.last_error == ESP_OK) {
        current.wifi_connected = wifi.connected;
        current.wifi_has_ip = wifi.ip_acquired && wifi.ip_address[0] != '\0';
    }
    const bool credential_progress = current.provisioning_state == LUNASHELL::ProvisioningState::CredentialsReceived ||
        current.provisioning_state == LUNASHELL::ProvisioningState::Connecting ||
        current.provisioning_state == LUNASHELL::ProvisioningState::Success;
    const bool progressed = !s_pairing_progress.valid || current.state != s_pairing_progress.state ||
        (credential_progress && (current.provisioning_state != s_pairing_progress.provisioning_state ||
            current.provisioning_events != s_pairing_progress.provisioning_events)) ||
        (current.ble_connected && (!s_pairing_progress.ble_connected ||
            current.ble_connections != s_pairing_progress.ble_connections)) ||
        (current.wifi_connected && !s_pairing_progress.wifi_connected) ||
        (current.wifi_has_ip && !s_pairing_progress.wifi_has_ip);
    if (progressed) {
        esp_err_t error = synchronize_screen_activity(active_time_us);
        if (error == ESP_OK && s_route == Route::Pairing07) {
            error = refresh_pairing_standby(*inactivity_policy);
        }
        if (error == ESP_OK) {
            error = refresh_screen_activity(active_time_us);
        }
        if (error != ESP_OK) {
            return error;
        }
    }
    s_pairing_progress = current;
    return ESP_OK;
}

// bytes: Owned storage that may contain a proof-of-possession-derived QR.
// size: Exact writable byte count; volatile stores are not optimized away.
void wipe(void *bytes, size_t size)
{
    volatile uint8_t *cursor = static_cast<volatile uint8_t *>(bytes);
    while (size-- != 0) {
        *cursor++ = 0;
    }
}

// handle: Library-owned QR, borrowed only for this synchronous callback.
void copy_qr_modules(esp_qrcode_handle_t handle)
{
    if (handle == nullptr || s_encoding_target == nullptr) {
        return;
    }
    const int side = esp_qrcode_get_size(handle);
    if (side < 21 || side > kQrModulesMax) {
        return;
    }
    s_encoding_target->side = static_cast<uint16_t>(side);
    for (uint16_t row = 0; row < side; ++row) {
        for (uint16_t column = 0; column < side; ++column) {
            if (esp_qrcode_get_module(handle, column, row)) {
                const uint32_t bit = row * side + column;
                s_encoding_target->bits[bit / 8U] |= 1U << (bit % 8U);
            }
        }
    }
}

// payload: Counted by the underlying library; never logged or published in snapshots.
// qr: Receives compact modules, never a full RGB framebuffer.
esp_err_t encode_qr(const char *payload, QrModules &qr)
{
    wipe(&qr, sizeof(qr));
    esp_qrcode_config_t config = ESP_QRCODE_CONFIG_DEFAULT();
    config.max_qrcode_version = 15;
    config.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
    config.display_func = copy_qr_modules; // Never use the console QR callback.
    s_encoding_target = &qr;
    const esp_err_t error = esp_qrcode_generate(&config, payload);
    s_encoding_target = nullptr;
    if (error != ESP_OK) {
        return error;
    }
    return qr.side != 0 ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

// command: Typed action and attempt/session identities acquired by the route owner.
// result: Original operation result and optional QR.
// Exception: The result retains every persistence, snapshot and radio failure.
void execute_command(const Command &command, Result &result)
{
    result.command = command;
    if (command.work == Work::LocalWifiScan || command.work == Work::LocalWifiConnect) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
        } else if (command.work == Work::LocalWifiScan) {
            result.error = LUNASHELL_wifi_start_scan();
        } else {
            result.error = LUNASHELL_wifi_connect_selected(s_local_wifi_credentials.ssid,
                s_local_wifi_credentials.password, true, &s_local_wifi_credentials.selection);
        }
        if (command.work == Work::LocalWifiConnect) wipe(&s_local_wifi_credentials, sizeof(s_local_wifi_credentials));
        return;
    }
    if (command.work == Work::CompleteLocalWifiFirstBoot) {
        auto &observation = s_action_connectivity;
        result.error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (result.error == ESP_OK) {
            const auto &wifi = observation.radios.wifi;
            if (command.generation != s_presentation_generation.load(std::memory_order_acquire) ||
                !wifi.data_valid || wifi.data_stale || !wifi.connection_state_valid ||
                wifi.health != LUNASHELL::DeviceHealth::Ready || wifi.last_error != ESP_OK ||
                !wifi.connected || !wifi.ip_acquired || wifi.ip_address[0] == '\0' ||
                std::strcmp(wifi.ssid, s_local_wifi_first_boot.ssid) != 0 ||
                !wifi.bssid_valid || std::memcmp(wifi.bssid, s_local_wifi_first_boot.bssid,
                    sizeof(s_local_wifi_first_boot.bssid)) != 0 ||
                wifi.connect_attempt_count == s_local_wifi_first_boot.connection_attempt_baseline ||
                wifi.association_count == s_local_wifi_first_boot.association_baseline) {
                result.error = ESP_ERR_INVALID_STATE;
            }
        }
        if (result.error == ESP_OK && command.generation != s_presentation_generation.load(std::memory_order_acquire))
            result.error = ESP_ERR_INVALID_STATE;
        if (result.error == ESP_OK) result.error = persist_first_boot(false);
        wipe(&s_local_wifi_first_boot, sizeof(s_local_wifi_first_boot));
        if (result.error != ESP_OK)
            ESP_LOGE(kTag, "Local Wi-Fi first-boot completion failed (%s)", esp_err_to_name(result.error));
        return;
    }
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    if (command.work == Work::CheckRelay) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.relay.error = ESP_ERR_INVALID_STATE;
        } else {
            result.relay = check_relay_liveness();
        }
        result.error = result.relay.error;
        if (result.error != ESP_OK) {
            ESP_LOGE(kTag, "Relay check failed: stage=%u http=%d (%s)",
                static_cast<unsigned>(result.relay.stage), result.relay.http_status,
                esp_err_to_name(result.error));
        }
        return;
    }
#endif
    if (command.work == Work::UseCompanion) {
        // An explicit local choice uses the same internal-stack persistence owner
        // as commissioning; connectivity is not a requirement for a companion.
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            ESP_LOGE(kTag, "Local companion choice retired before persistence (%s)", esp_err_to_name(result.error));
            return;
        }
        result.error = persist_first_boot(false);
        return;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (command.work == Work::StartOpenAISetup) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire) ||
            command.attempt != s_web_visit.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            return;
        }
        result.error = start_openai_setup_portal();
        if (result.error == ESP_OK && command.attempt != s_web_visit.load(std::memory_order_acquire)) {
            // Back may have retired this visit before the listener's session id was published.
            result.error = stop_openai_setup_portal(0);
            return;
        }
        if (result.error == ESP_OK) {
            OpenAISetupPortalSnapshot portal{};
            read_openai_setup_portal(portal);
            // The QR carries only the HTTP address. Its temporary password is shown separately on Cody.
            if (portal.state == OpenAISetupPortalState::Listening) {
                const auto qr_error = encode_qr(portal.url, result.qr);
                if (qr_error != ESP_OK) result.qr = {}; // The same URL is available as text.
            }
            wipe(&portal, sizeof(portal));
        }
        return;
    }
    if (command.work == Work::ConfirmOpenAISetup || command.work == Work::RejectOpenAISetup) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            return;
        }
        result.error = command.work == Work::ConfirmOpenAISetup
            ? confirm_openai_setup_portal(command.session) : stop_openai_setup_portal(command.session);
        return;
    }
    if (command.work == Work::SaveMuseProfile) {
        result.error = command.generation == s_presentation_generation.load(std::memory_order_acquire)
            ? save_standalone_profile(s_muse_write) : ESP_ERR_INVALID_STATE;
        return;
    }
#endif
    if (command.work == Work::SaveTourStep) {
        result.error = command.generation == s_presentation_generation.load(std::memory_order_acquire)
            ? persist_onboarding_tour_step(command.attempt) : ESP_ERR_INVALID_STATE;
        return;
    }
    if (command.work == Work::SyncNetworkTime) {
        // SNTP start waits on the TCP/IP executor; never run it on the display worker.
        result.error = command.generation == s_presentation_generation.load(std::memory_order_acquire)
            ? LUNASHELL_time_request_network_sync() : ESP_ERR_INVALID_STATE;
        return;
    }
    if (command.work == Work::CompleteFirstBoot) {
        auto &observation = s_action_connectivity;
        result.error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (result.error != ESP_OK) {
            return;
        }
        const auto &pairing = observation.radios.pairing;
        const auto &wifi = observation.radios.wifi;
        if (!pairing.data_valid || pairing.data_stale || pairing.state != PairState::Online ||
            pairing.attempt_id != command.attempt || !wifi.data_valid || wifi.data_stale ||
            wifi.health != LUNASHELL::DeviceHealth::Ready || wifi.last_error != ESP_OK ||
            !wifi.connected || !wifi.ip_acquired || wifi.ip_address[0] == '\0') {
            result.error = ESP_ERR_INVALID_STATE;
            ESP_LOGE(kTag,
                "First-boot completion rejected: pairing-valid=%u stale=%u state=%u attempt=%lu/%lu "
                "wifi-valid=%u stale=%u health=%u error=%s connected=%u ip=%u (%s)",
                pairing.data_valid, pairing.data_stale, to_index(pairing.state),
                static_cast<unsigned long>(pairing.attempt_id),
                static_cast<unsigned long>(command.attempt), wifi.data_valid, wifi.data_stale,
                to_index(wifi.health), esp_err_to_name(wifi.last_error), wifi.connected,
                wifi.ip_acquired, esp_err_to_name(result.error));
            return;
        }
        // A queued write belongs to its admitted presentation generation. Once
        // NVS starts it keeps ownership; retirement can only reject it beforehand.
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            ESP_LOGW(kTag, "First-boot write retired before persistence: attempt=%lu generation=%lu (%s)",
                static_cast<unsigned long>(command.attempt),
                static_cast<unsigned long>(command.generation), esp_err_to_name(result.error));
            return;
        }
        result.error = persist_first_boot(false);
        return;
    }
    if (command.work == Work::EventSpeech) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        auto &snapshots = LUNASHELL::DeviceSnapshotService::instance();
        result.error = snapshots.readCodexEventObservation(s_event_speech_observation);
        if (result.error == ESP_OK) result.error = snapshots.readCodyOptionsObservation(s_event_speech_options);
        if (result.error == ESP_OK) result.error = snapshots.readCodexPresenceStatus(s_event_speech_presence);
        const auto &event = s_event_speech_observation;
        const auto &preferences = s_event_speech_options.preferences;
        const auto &presence = s_event_speech_presence;
        if (result.error == ESP_OK && (!presence.codex_link.data_valid || presence.codex_link.data_stale ||
            presence.codex_link.last_error != ESP_OK || !presence.codex_app_open ||
            presence.codex_link_state != LUNASHELL::CodexLinkState::Connected ||
            !event.data_valid || event.data_stale || event.last_error != ESP_OK ||
            (event.expires_at_us > 0 && esp_timer_get_time() >= event.expires_at_us) ||
            std::strcmp(event.request_id, s_event_speech.event_id) != 0 || event.revision != s_event_speech.revision ||
            event.kind != s_event_speech.kind || event.state != s_event_speech.state ||
            std::strcmp(event.selected_id, s_event_speech.selected_id) != 0 ||
            !preferences.synth_voice_valid || preferences.synth_voice_error != ESP_OK || !preferences.synth_voice_enabled ||
            !LUNASHELL_audio_user_sounds_enabled())) {
            result.error = ESP_ERR_INVALID_STATE;
        }
        if (result.error == ESP_OK) {
            LUNASHELL::SpeechRequest request{};
            request.language = LUNASHELL::SpeechLanguage::English;
            request.text = s_event_speech.text;
            request.text_bytes = s_event_speech.text_bytes;
            const LUNASHELL::SpeechEventIdentity identity{s_event_speech.event_id, s_event_speech.revision,
                s_event_speech.kind, s_event_speech.state, s_event_speech.selected_id};
            result.error = LUNASHELL::request_codex_speech(request, identity, result.speech_request_id);
        }
        wipe(s_event_speech_observation.reply_speech, sizeof(s_event_speech_observation.reply_speech));
#else
        result.error = ESP_ERR_NOT_SUPPORTED;
#endif
        return;
    }
    if (command.work == Work::TestSynthVoice) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            return;
        }
        if (!LUNASHELL_audio_user_sounds_enabled()) {
            ESP_LOGW(kTag, "Voice test suppressed because Sounds is off");
            result.error = ESP_ERR_INVALID_STATE;
            return;
        }
#if CONFIG_LUNASHELL_CODY_AUDIO_AUDITION
        result.error = start_audio_audition();
#else
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        StandaloneProfile profile{};
        result.error = read_standalone_profile(profile);
        if (result.error != ESP_OK) return;
        constexpr char greeting[] = "Hi, I'm %s. I'm happy you're here.";
        char text[sizeof(greeting) + sizeof(profile.name)]{};
        const int bytes = std::snprintf(text, sizeof(text), greeting, profile.name);
        if (bytes < 0 || static_cast<size_t>(bytes) >= sizeof(text)) {
            result.error = ESP_ERR_INVALID_SIZE;
            return;
        }
        const size_t text_bytes = static_cast<size_t>(bytes);
#else
        constexpr char text[] = "Hello from Cody";
        constexpr size_t text_bytes = sizeof(text) - 1U;
#endif
        LUNASHELL::SpeechRequest request{};
        request.language = LUNASHELL::SpeechLanguage::English;
        request.text = text;
        request.text_bytes = text_bytes;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        result.error = request_local_voice(request, result.speech_request_id);
#else
        result.error = LUNASHELL::request_speech(request, result.speech_request_id);
#endif
#endif
#else
        result.error = ESP_ERR_NOT_SUPPORTED;
#endif
        return;
    }
    if (command.work == Work::SavePreference) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            ESP_LOGE(kTag, "Preference write retired before persistence (%s)", esp_err_to_name(result.error));
            return;
        }
        capture_settings_view(s_preference_before_write, preference_domains(command.preference));
        const bool changed = preference_would_change(command.preference, command.preference_value, s_preference_before_write);
        result.error = persist_companion_preference(command.preference, command.preference_value);
        result.preference_changed = result.error == ESP_OK && changed;
        return;
    }
    if (command.work == Work::ScheduleBirthIntro) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            ESP_LOGE(kTag, "Birth intro request retired before persistence (%s)", esp_err_to_name(result.error));
            return;
        }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        StandaloneProfile profile{};
        result.error = read_standalone_profile(profile);
        // The illustrated tour and the editable Muse profile have separate resume points.
        // Verify both before asking the power owner to restart. Never clear the settings store.
        if (result.error == ESP_OK)
            result.error = persist_onboarding_tour_step(static_cast<uint32_t>(OnboardingTourStep::Buttons));
        if (result.error == ESP_OK) result.error = persist_first_boot_music_pending(true);
        if (result.error == ESP_OK) result.error = persist_birth_intro_pending(true);
        if (result.error == ESP_OK) {
            profile.step = MuseSetupStep::Greeting;
            result.error = save_standalone_profile(profile);
        }
        if (result.error == ESP_OK) {
            result.setup_saved = true;
            result.error = LUNASHELL_power_manager_request_restart();
            if (result.error != ESP_OK)
                ESP_LOGE(kTag, "Setup saved but restart failed (%s)", esp_err_to_name(result.error));
        }
#else
        result.error = persist_birth_intro_pending(true);
#endif
        return;
    }
    if (command.work == Work::RefreshAudioPreferences) {
        result.error = reconcile_audio_preferences();
        return;
    }
    if (command.work == Work::SaveCounterPin) {
        result.error = persist_companion_preference(PreferenceId::CounterPin, command.preference_value);
        return;
    }
    if (command.work == Work::SaveAudioPreference) {
        if (command.generation != s_presentation_generation.load(std::memory_order_acquire)) {
            result.error = ESP_ERR_INVALID_STATE;
            ESP_LOGE(kTag, "Audio preference write retired before persistence (%s)", esp_err_to_name(result.error));
            return;
        }
        result.error = persist_companion_preference(command.preference, command.preference_value);
        return;
    }
    if (command.work == Work::InstallQr || command.work == Work::InstallQrApple) {
        result.error = encode_qr(command.work == Work::InstallQrApple ? kAppleInstallUrl : kInstallUrl, result.qr);
        return;
    }
    if (command.work == Work::SessionQr) {
        auto &observation = s_action_connectivity;
        result.error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (result.error != ESP_OK) {
            return;
        }
        const auto &pairing = observation.radios.pairing;
        if (!pairing.data_valid || pairing.data_stale || pairing.state != PairState::ReadyToScan ||
            pairing.attempt_id != command.attempt || pairing.provisioning_session_id != command.session) {
            result.error = ESP_ERR_INVALID_STATE;
            return;
        }
        char payload[192]{};
        result.error = LUNASHELL_provisioning_copy_qr(payload, sizeof(payload), command.session);
        if (result.error == ESP_OK) {
            result.error = encode_qr(payload, result.qr);
        }
        wipe(payload, sizeof(payload));
        return;
    }
    if (command.work == Work::CodexCopyCode) {
        result.error = LUNASHELL_codex_link_copy_pairing_code(
            result.codex_code,
            sizeof(result.codex_code),
            command.attempt
        );
        return;
    }
    if (command.work == Work::CodexStart || command.work == Work::CodexReplace ||
        command.work == Work::CodexDiscover || command.work == Work::CodexCancel ||
        command.work == Work::CodexForget) {
        LUNASHELL_codex_link_action_t action = LUNASHELL_CODEX_LINK_ACTION_START_PAIRING;
        switch (command.work) {
        case Work::CodexReplace: action = LUNASHELL_CODEX_LINK_ACTION_REPLACE_PAIRING; break;
        case Work::CodexDiscover: action = LUNASHELL_CODEX_LINK_ACTION_START_DISCOVERY; break;
        case Work::CodexCancel: action = LUNASHELL_CODEX_LINK_ACTION_CANCEL; break;
        case Work::CodexForget: action = LUNASHELL_CODEX_LINK_ACTION_FORGET_PAIRING; break;
        default: break;
        }
        result.error = LUNASHELL_codex_link_request(action, command.attempt);
        return;
    }
    LUNASHELL_pairing_action_t action;
    switch (command.work) {
    case Work::Start:
        action = LUNASHELL_PAIRING_ACTION_START;
        break;
    case Work::Retry:
        action = LUNASHELL_PAIRING_ACTION_RETRY;
        break;
    case Work::Cancel:
        action = LUNASHELL_PAIRING_ACTION_CANCEL;
        break;
    default:
        result.error = ESP_ERR_INVALID_ARG;
        return;
    }
    result.error = LUNASHELL_pairing_request(action, command.attempt);
}

// No parameters: The admitted worker publishes the single command receipt.
void complete_action()
{
    // The worker owns the mailbox until ready is published. The consumer
    // copies and clears the result before releasing the next command.
    Result &completed = *new (&s_result) Result{};
    execute_command(s_command, completed);
    if (completed.error != ESP_OK) {
        ESP_LOGE(kTag, "Action %u attempt=%lu session=%lu failed (%s)",
            to_index(completed.command.work), static_cast<unsigned long>(completed.command.attempt),
            static_cast<unsigned long>(completed.command.session), esp_err_to_name(completed.error));
    }
    if (completed.command.work == Work::EventSpeech) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        s_event_speech_result = {};
        std::memcpy(s_event_speech_result.event_id, s_event_speech.event_id, sizeof(s_event_speech_result.event_id));
        std::memcpy(s_event_speech_result.selected_id, s_event_speech.selected_id, sizeof(s_event_speech_result.selected_id));
        s_event_speech_result.revision = s_event_speech.revision;
        s_event_speech_result.kind = s_event_speech.kind;
        s_event_speech_result.state = s_event_speech.state;
        s_event_speech_result.error = completed.error;
        s_event_speech_result.speech_request_id = completed.speech_request_id;
        wipe(&s_event_speech, sizeof(s_event_speech));
        wipe(&s_event_speech_observation, sizeof(s_event_speech_observation));
        wipe(&s_event_speech_options, sizeof(s_event_speech_options));
        wipe(&s_event_speech_presence, sizeof(s_event_speech_presence));
        s_event_speech_result_ready.store(true, std::memory_order_release);
#endif
        s_work_busy.store(false, std::memory_order_release);
        return;
    }
    s_result_ready.store(true, std::memory_order_release);
}

#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
// Unnamed context: No borrowed UI pointers cross to the relay worker.
void relay_worker(void *)
{
    // Task creation follows mailbox publication. Acquire before reading it.
    if (s_work_busy.load(std::memory_order_acquire)) {
        complete_action();
    }
    vTaskDeleteWithCaps(nullptr);
}
#endif

// No parameters: wake the existing worker for lifecycle work without admitting an ordinary action.
void wake_settings_worker()
{
    if (s_worker != nullptr) xTaskNotifyGive(s_worker);
}

// No parameters: admit the already-published ordinary mailbox exactly once before notifying its owner.
// Exception: Returns the RTOS notification result; a failed wake revokes only this admission.
BaseType_t notify_action_worker()
{
    s_action_queued.store(true, std::memory_order_release);
    const auto notified = xTaskNotifyGive(s_worker);
    if (notified != pdPASS) s_action_queued.store(false, std::memory_order_release);
    return notified;
}

// context: Unused; the existing worker serializes ordinary actions and bounded settings lifecycle work.
void action_worker(void *context)
{
    (void)context;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        // Cancel even when a forced route exit came before the listener returned its session id.
        if (s_web_cleanup_pending.exchange(false, std::memory_order_acq_rel)) {
            const auto stopped = stop_openai_setup_portal(0);
            if (stopped != ESP_OK) ESP_LOGW(kTag, "Web setup cleanup failed (%s)", esp_err_to_name(stopped));
        }
#endif
        while (process_settings_lifecycle_command()) {}
        // Busy includes completed receipts; only this distinct one-shot admission executes work.
        if (s_action_queued.exchange(false, std::memory_order_acq_rel)) complete_action();
    }
}

// work: Explicit radio, Codex-link or QR preparation action.
// attempt: Current canonical attempt identity; never an inferred UI list position.
// session: Current canonical provisioning-session identity, or zero for other actions.
// preference_value: Confirmed counter pin, or zero for other actions.
// Exception: Rejects a busy mailbox, failed worker notification or relay worker allocation.
esp_err_t enqueue(Work work, uint32_t attempt, uint32_t session = 0, uint32_t preference_value = 0)
{
    if (s_worker == nullptr || s_work_busy.load(std::memory_order_acquire)) {
        ESP_LOGE(kTag, "Action mailbox unavailable (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    s_command = {work, s_generation, attempt, session};
    s_command.preference_value = preference_value;
    s_command_pending = true;
    ++s_navigation_revision;
    s_work_busy.store(true, std::memory_order_release);
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    if (work == Work::CheckRelay) {
        const auto created = xTaskCreateWithCaps(relay_worker, "CODY_relay", kRelayStackBytes,
            nullptr, 3, nullptr, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (created != pdPASS) {
            s_work_busy.store(false, std::memory_order_release);
            s_command_pending = false;
            ESP_LOGE(kTag, "Relay worker allocation failed (%s)", esp_err_to_name(ESP_ERR_NO_MEM));
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }
#endif
    if (notify_action_worker() != pdPASS) {
        s_command_pending = false;
        s_work_busy.store(false, std::memory_order_release);
        ESP_LOGE(kTag, "Action worker notification failed (%s)", esp_err_to_name(ESP_FAIL));
        return ESP_FAIL;
    }
    return ESP_OK;
}

// preference: Stable identity of the actual row pressed, never a row index.
// value: Exact user-selected target, also retained for an explicit Retry.
// Exception: Returns mailbox admission failure without starting a write.
esp_err_t enqueue_preference(PreferenceId preference, uint32_t value)
{
    s_retry_birth_intro = false;
    s_requested_preference = preference;
    s_requested_preference_value = value;
    if (s_worker == nullptr || s_work_busy.load(std::memory_order_acquire)) {
        ESP_LOGE(kTag, "Preference mailbox unavailable (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    s_command = {};
    s_command.work = Work::SavePreference;
    s_command.generation = s_generation;
    s_command.preference = preference;
    s_command.preference_value = value;
    s_command_pending = true;
    ++s_navigation_revision;
    s_work_busy.store(true, std::memory_order_release);
    if (notify_action_worker() != pdPASS) {
        s_command_pending = false;
        s_work_busy.store(false, std::memory_order_release);
        ESP_LOGE(kTag, "Preference worker notification failed (%s)", esp_err_to_name(ESP_FAIL));
        return ESP_FAIL;
    }
    return ESP_OK;
}

// text: Bounded immutable English text, retained through frame retirement.
// top: Logical caption baseline container, entirely inside the shared content chord.
// line: Receives the prepared flash-font layout.
// max_width: Admitted caption width for this route; ordinary setup keeps its narrow slot.
// font: Canonical body or headline font for the selected caption.
// Exception: Returns ESP_ERR_INVALID_SIZE for empty, unsupported or out-of-canvas text.
esp_err_t prepare_caption(const char *text, uint16_t top, CODY2D::TextLine &line,
                          uint16_t max_width = kCaptionWidth, const CODY2D::MonoFont &font = SceneData::body_font)
{
    const size_t length = std::strlen(text);
    const uint32_t width = length == 0 ? 0 : (length - 1U) * font.advance + font.width;
    if (length == 0 || length > 31 || width > max_width || top + font.height > 466) {
        ESP_LOGE(kTag, "Caption rejected: length=%u width=%lu top=%u (%s)",
                 static_cast<unsigned>(length), static_cast<unsigned long>(width), top,
                 esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    return CODY2D::prepare_text_line(font, {text, static_cast<uint16_t>(length)},
        {static_cast<int16_t>((466U - width) / 2U), static_cast<int16_t>(top)}, Theme::text_bright, line);
}

// wifi: Canonical snapshot already read by the route caller.
// top: First name row; a full 32-byte printable SSID uses two rows.
// first_line: First available narrative slot, with two reserved backing buffers.
// Exception: Returns a caption error if the available rows cannot hold the name.
esp_err_t prepare_network_name(const LUNASHELL::WifiSnapshot &wifi, uint16_t top, uint8_t first_line)
{
    const char *name = wifi.ssid;
    const auto *end = std::find(name, name + sizeof(wifi.ssid), '\0');
    const bool printable = end != name + sizeof(wifi.ssid) &&
        std::all_of(name, end, [](char ch) { return ch >= 32 && ch <= 126; });
    // The saved profile is configuration, independent of a failed association or IP read.
    if (wifi.data_stale || (!wifi.data_valid && !wifi.credentials_configured)) {
        name = wifi.data_stale ? "Network name stale" : "Network unavailable";
    } else if (!wifi.credentials_configured) {
        name = "No configured Wi-Fi";
    } else if (!printable) {
        name = "Name cannot be displayed";
    } else if (end == name) {
        name = "Network name unavailable";
    }
    const auto length = std::strlen(name);
    // TextLine borrows route storage, never the mutable canonical-read scratch.
    constexpr size_t columns = 26;
    const auto row_count = (length + columns - 1U) / columns;
    if (first_line + row_count > kContentLineCapacity) { return ESP_ERR_INVALID_SIZE; }
    for (size_t row = 0; row < row_count; ++row) {
        const auto count = std::min(columns, length - row * columns);
        auto *text = s_view.debug_text[first_line + row];
        std::memcpy(text, name + row * columns, count);
        text[count] = '\0';
        const auto error = prepare_caption(text, top + row * 26U,
            s_view.lines[first_line + row], 300);
        if (error != ESP_OK) { return error; }
        s_view.lines[first_line + row].color = kPairingTitle;
    }
    s_view.line_count = first_line + row_count;
    return ESP_OK;
}

// line: Receives the complete six-character code in the existing larger title font.
// Exception: Returns the real code-length, font or layout error without logging the code.
esp_err_t prepare_codex_code(CODY2D::TextLine &line)
{
    const auto &font = SceneData::title_font;
    const size_t length = std::strlen(s_codex_code);
    if (length != 6) {
        ESP_LOGE(kTag, "CCP display code rejected: length=%u (%s)",
            static_cast<unsigned>(length), esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const uint32_t width = (length - 1U) * font.advance + font.width;
    if (width > kCaptionWidth || kCodexPairingCodeTop + font.height > 393U) {
        ESP_LOGE(kTag, "CCP display code geometry rejected (%s)",
            esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    return CODY2D::prepare_text_line(font, {s_codex_code, static_cast<uint16_t>(length)},
        {static_cast<int16_t>((466U - width) / 2U), static_cast<int16_t>(kCodexPairingCodeTop)}, Theme::accent_active, line);
}

// code_ready: True only after the pairing owner supplied the display code.
// Exception: Returns the first native glyph or caption preparation error.
esp_err_t prepare_device_pairing_content(bool code_ready)
{
    if (!code_ready) {
        s_view.line_count = 1;
        return prepare_caption("Creating pairing code", kPcWaitCaptionTop, s_view.lines[0]);
    }
    s_view.header_icon = CODY2D::ActionIcon::Link;
    s_view.header_icon_bounds = kCodexPairingGlyph;
    s_view.instant_lines[0] = true;
    s_view.line_count = 3;
    auto error = prepare_codex_code(s_view.lines[0]);
    if (error == ESP_OK) {
        error = prepare_caption("Enter this code", 292, s_view.lines[1]);
    }
    if (error == ESP_OK) {
        error = prepare_caption("in the Cody plugin", 320, s_view.lines[2]);
        s_view.lines[2].color = kPairingCaption;
    }
    return error;
}

// destination: Fixed route-owned buffer retaining the formatted text through frame retirement.
// capacity: Exact writable capacity including the null terminator.
// format: Printable-ASCII format containing exactly one string conversion.
// value: Canonical snapshot value copied into the debug record.
// Exception: Returns ESP_ERR_INVALID_SIZE rather than truncating a diagnostic value.
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
esp_err_t format_debug_line(char *destination, size_t capacity, const char *format, const char *value)
{
    if (destination == nullptr || capacity == 0 || format == nullptr || value == nullptr) {
        ESP_LOGE(kTag, "Debug line format rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    const int length = std::snprintf(destination, capacity, format, value);
    if (length <= 0 || static_cast<size_t>(length) >= capacity) {
        ESP_LOGE(kTag, "Debug line would be truncated: length=%d capacity=%u (%s)",
                 length, static_cast<unsigned>(capacity), esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

// text: Bounded printable-ASCII line retained in ContentView.
// top: Logical top edge selected against the circle chord at this row.
// line: Receives the centered whitesmoke text geometry.
// Exception: Returns the real font or circular-layout preparation error.
esp_err_t prepare_debug_caption(const char *text, uint16_t top, CODY2D::TextLine &line)
{
    const auto &font = SceneData::body_font;
    const size_t length = text == nullptr ? 0 : std::strlen(text);
    const uint32_t width = length == 0 ? 0 : (length - 1U) * font.advance + font.width;
    if (length == 0 || length >= kDebugLineBytes || width > kDebugTextWidth ||
        top + font.height > 356) {
        ESP_LOGE(kTag, "Debug caption rejected: length=%u width=%lu top=%u (%s)",
                 static_cast<unsigned>(length), static_cast<unsigned long>(width), top,
                 esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    return CODY2D::prepare_text_line(font, {text, static_cast<uint16_t>(length)},
        {static_cast<int16_t>((466U - width) / 2U), static_cast<int16_t>(top)},
        kDebugTextColor, line);
}
#endif

// No parameters. Only setup-owned discovery has a pairing parent; Home owns its passive waiting view.
bool has_codex_setup_parent()
{
    return s_route == Route::CodexChoice || s_route == Route::ConnectCodex12 ||
        s_route == Route::SetupComplete13 || (s_route == Route::LookingForPc14 && (s_codex_owned || s_first_run_guide));
}

// No parameters: primary setup actions use a captioned footer, not lateral arrows.
bool uses_footer_action()
{
    return (kDeviceFirstSetup && s_route == Route::Hello04) ||
        s_route == Route::Invitation05 || s_route == Route::Install06 ||
        s_route == Route::Pairing07 || s_route == Route::Failed08 || s_route == Route::Online09 ||
        s_route == Route::MakeItYours10 ||
        s_route == Route::ConnectCodex12 || s_route == Route::SetupComplete13 || s_route == Route::LookingForPc14 ||
        s_route == Route::CodexChoice || s_route == Route::SetupMenu || s_route == Route::NetworkWait ||
        s_route == Route::CodexReplace || s_route == Route::CodexForget || s_route == Route::CodexForgotten ||
        s_route == Route::Lost32 ||
        is_codex_event_route(s_route);
}

// No parameters: QR and Options pages retain clearance above their compact action.
CODY2D::Rect single_action_bounds()
{
    if (s_route == Route::MakeItYours10) {
        return kOptionsFooterBounds;
    }
    return s_route == Route::Install06 || s_route == Route::Pairing07 ||
        (s_route == Route::ConnectCodex12 && !s_codex_error_visible) ?
        kFooterBounds : kSingleActionBounds;
}

// No parameters: a confirmed reboot or reset owns the route until the power owner finishes.
bool maintenance_pending()
{
    return s_options_page == OptionsPage::RestartPending || s_options_page == OptionsPage::ResetPending;
}

// No parameters: Back returns from a category or leaves the root options page.
bool options_back_available()
{
    return s_route == Route::MakeItYours10 && !maintenance_pending();
}

// No parameters: all menu pages use static navigation rows and the same exit action.
bool on_options_menu()
{
    return s_options_page == OptionsPage::Menu || s_options_page == OptionsPage::MenuMore ||
        s_options_page == OptionsPage::MenuMaintenance;
}

// No parameters: keep maintenance pages independent of the preference reader.
bool on_maintenance_page()
{
    return s_route == Route::MakeItYours10 && (maintenance_pending() ||
        s_options_page == OptionsPage::RestartConfirm || s_options_page == OptionsPage::ResetConfirm ||
        s_options_page == OptionsPage::ResetFailed);
}

// No parameters: guide pages are static Options content and never read preferences.
bool on_quick_guide()
{
    return s_route == Route::MakeItYours10 && is_guide_page(s_options_page);
}


// No parameters: art selection depends only on the currently presented guide page.
OnboardingArtwork onboarding_artwork_for_page()
{
    if (!on_quick_guide()) return OnboardingArtwork::None;
    if (onboarding_standalone_tutorial_active()) {
        switch (s_options_page) {
        case OptionsPage::GuideButtons: return OnboardingArtwork::OobeControls;
        case OptionsPage::GuideSofia: return OnboardingArtwork::OobeTilt;
        case OptionsPage::GuideTouch: return OnboardingArtwork::OobePersonalize;
        case OptionsPage::GuideOffline: return OnboardingArtwork::OobeWifi;
        case OptionsPage::GuideThanks: return OnboardingArtwork::OobeCodex;
        default: return OnboardingArtwork::None;
        }
    }
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::GuideSofia) return OnboardingArtwork::Sofia;
#endif
    return OnboardingArtwork::None;
}

// action: Footer identity that requires a complete, released Options gesture.
bool released_options_confirmation(OnboardingAction action)
{
    return action == OnboardingAction::Retry || action == OnboardingAction::ConfirmFactoryReset ||
        action == OnboardingAction::ConfirmRestart || action == OnboardingAction::ScheduleBirthIntro;
}

// No parameters: Options and guide paging are independent of their footer actions.
bool options_next_page_available()
{
    if (s_route != Route::MakeItYours10 || s_preference_error != ESP_OK) return false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (on_options_menu()) return s_options_page == OptionsPage::Menu;
    if (s_options_page == OptionsPage::DisplayRings) return false;
#endif
    if (on_quick_guide()) return true; // The last guide page admits explicit completion.
    const auto *page = options_page_definition(s_options_page);
    if (page == nullptr || page->next == OptionsPage::None) return false;
    return kDeviceFirstSetup || s_options_page == OptionsPage::Menu || s_options_page == OptionsPage::ThemesFirst;
}

// action: Stable action identity; the returned English label has flash lifetime.
// label: Receives the primary capsule caption, or null for no action.
// Exception: Unknown identities are rejected rather than inferred from route order.
esp_err_t action_label(OnboardingAction action, const char *&label)
{
    switch (action) {
    case OnboardingAction::None:
        label = nullptr;
        break;
    case OnboardingAction::ShowQr:
        label = s_home_wifi_flow ? "Download app" : kDeviceFirstSetup ? "App download QR" : "Show QR";
        break;
    case OnboardingAction::OpenPairingGuide:
        label = "Tap to pair";
        break;
    case OnboardingAction::PairCody:
        label = s_home_wifi_flow && s_route == Route::Invitation05 ? wifi_menu_art::kPairText :
            kDeviceFirstSetup ? "Show pairing QR" : "Pair Cody";
        break;
    case OnboardingAction::AndroidApp:
        label = "Android";
        break;
    case OnboardingAction::AppleApp:
        label = "Apple";
        break;
    case OnboardingAction::LocalWifi:
        label = wifi_menu_art::kWifiText;
        break;
    case OnboardingAction::Cancel:
        label = "Cancel";
        break;
    case OnboardingAction::Retry:
        label = ScreenText::kTryAgain;
        break;
    case OnboardingAction::Continue:
        label = "Continue";
        break;
    case OnboardingAction::BackToSettings:
        label = onboarding_standalone_tutorial_active() ? "Done" : ScreenText::kBackToSettings;
        break;
    case OnboardingAction::Next:
        label = "Next";
        break;
    case OnboardingAction::DisplayOptions:
        label = "Display";
        break;
    case OnboardingAction::BehaviorOptions:
        label = "Behavior";
        break;
    case OnboardingAction::MoreBehavior:
    case OnboardingAction::MoreBehaviorSettings:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = "More...";
        break;
    case OnboardingAction::MoreDisplay:
        label = "Display";
#else
    case OnboardingAction::MoreDisplay:
        label = "More...";
#endif
        break;
    case OnboardingAction::Alarms: label = "Alarms"; break;
    case OnboardingAction::ThirdParty: label = "Third party"; break;
    case OnboardingAction::Prices: label = "Model prices"; break;
    case OnboardingAction::CodyOptions: label = "Cody"; break;
    case OnboardingAction::CharacterThemes: label = "Themes"; break;
    case OnboardingAction::IdleOptions: label = "Idle display"; break;
    case OnboardingAction::QuietHours: label = "Quiet hours"; break;
    case OnboardingAction::QuietToggle: label = "Mute on a schedule"; break;
    case OnboardingAction::QuietStart: label = "Start time"; break;
    case OnboardingAction::QuietEnd: label = "End time"; break;
    case OnboardingAction::QuietHour: label = "Hour"; break;
    case OnboardingAction::QuietMinute: label = "Minute"; break;
    case OnboardingAction::QuietSave: label = "Save time"; break;
    case OnboardingAction::OpenTime:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = "Time and zone";
#else
        label = "Time";
#endif
        break;
    case OnboardingAction::SyncNetworkTime:
        label = "Sync time";
        break;
    case OnboardingAction::ScheduleBirthIntro:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = s_birth_intro_scheduled || (s_command_pending && s_command.work == Work::ScheduleBirthIntro)
            ? "Restarting" : "Restart setup";
#else
        label = s_birth_intro_scheduled ? "Next restart" : "Replay intro";
#endif
        break;
    case OnboardingAction::SynthOptions:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = "Local voice";
#else
        label = "Read aloud";
#endif
        break;
    case OnboardingAction::TestSynthVoice:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = "Say hello";
#elif CONFIG_LUNASHELL_CODY_AUDIO_AUDITION
        label = "Test sounds";
#else
        label = "Test voice";
#endif
        break;
    case OnboardingAction::CodexStatistics:
        label = "Codex stats";
        break;
    case OnboardingAction::AudioLevels:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = "Speaker & mic";
#else
        label = "Audio";
#endif
        break;
    case OnboardingAction::QuickGuide:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        label = "Quick guide";
#else
        label = "Replay tutorial";
#endif
        break;
    case OnboardingAction::ReplayTutorial:
        label = "Replay tutorial";
        break;
    case OnboardingAction::SkipTour:
        label = "Skip tour";
        break;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case OnboardingAction::OpenSetupReset: label = "Reset setup"; break;
    case OnboardingAction::ReplayTour: label = "Replay tour"; break;
    case OnboardingAction::WebSetup: label = "Web setup"; break;
    case OnboardingAction::PersonalizeMuse: label = "Personalize Muse"; break;
    case OnboardingAction::PowerOptions: label = "Power"; break;
    case OnboardingAction::OpenAudio: label = "Audio"; break;
    case OnboardingAction::OpenMixer: label = "Mixer"; break;
    case OnboardingAction::OpenSounds: label = "Sounds & hours"; break;
#endif
    case OnboardingAction::OpenAbout:
        label = "About";
        break;
    case OnboardingAction::Connections:
        label = "Connections";
        break;
    case OnboardingAction::Done:
        label = "OK";
        break;
    case OnboardingAction::LetsGo:
        label = "Let's go";
        break;
    case OnboardingAction::AcceptCodex:
        label = "Connect Codex";
        break;
    case OnboardingAction::DeclineCodex:
        label = "Not now";
        break;
    case OnboardingAction::ConnectCodex:
        label = "Connect Codex";
        break;
    case OnboardingAction::NetworkSetup:
        label = "Set up Wi-Fi";
        break;
    case OnboardingAction::Later:
        label = "Later";
        break;
    case OnboardingAction::Options:
        label = "Options";
        break;
    case OnboardingAction::CheckRelay:
        label = "Check relay";
        break;
    case OnboardingAction::KeepPairing:
        label = "Keep link";
        break;
    case OnboardingAction::ReplacePairing:
        label = "Pair again";
        break;
    case OnboardingAction::ForgetPairing:
        label = "Forget link";
        break;
    case OnboardingAction::ConfirmForget:
        label = "Forget";
        break;
    case OnboardingAction::KeepSaved:
        label = "Keep";
        break;
    case OnboardingAction::FactoryReset:
        label = "Factory reset";
        break;
    case OnboardingAction::RestartDevice:
    case OnboardingAction::ConfirmRestart:
        label = "Restart device";
        break;
    case OnboardingAction::ConfirmFactoryReset:
        label = "Reset device";
        break;
    case OnboardingAction::OpenEvent: label = "Open"; break;
    case OnboardingAction::ViewFailures: label = "View failures"; break;
    case OnboardingAction::SendReply: label = "Send reply"; break;
    case OnboardingAction::DismissEvent: label = "OK"; break;
    case OnboardingAction::RetryEvent: label = "Try again"; break;
    default:
        ESP_LOGE(kTag, "Unknown navigation action %u (%s)", to_index(action), esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

// action: Typed semantic purpose, independent of caption and storage order.
// control: Receives native dark gradients, border and the default iconless style.
void style_action(OnboardingAction action, CODY2D::CapsuleControl &control)
{
    control.top_color = Theme::controls_primary_top;
    control.bottom_color = Theme::controls_primary_bottom;
    control.border_color = Theme::controls_primary_border;
    control.icon_color = Theme::controls_primary_icon;
    control.icon = CODY2D::ActionIcon::None;
    switch (action) {
    case OnboardingAction::AcceptCodex:
    case OnboardingAction::KeepPairing:
    case OnboardingAction::KeepSaved:
    case OnboardingAction::Done:
    case OnboardingAction::DismissEvent:
        break;
    case OnboardingAction::ConnectCodex:
    case OnboardingAction::PairCody:
    case OnboardingAction::SendReply:
        break;
    case OnboardingAction::OpenPairingGuide:
        if (kDeviceFirstSetup) { break; }
        control.top_color = Theme::controls_setup_highlight_top;
        control.bottom_color = Theme::controls_setup_highlight_bottom;
        control.border_color = Theme::controls_setup_highlight_border;
        break;
    case OnboardingAction::NetworkSetup:
    case OnboardingAction::ShowQr:
        if (kDeviceFirstSetup) { break; }
        control.top_color = Theme::controls_tertiary_top;
        control.bottom_color = Theme::controls_tertiary_bottom;
        control.border_color = Theme::controls_tertiary_border;
        control.icon_color = Theme::controls_tertiary_icon;
        break;
    case OnboardingAction::DeclineCodex:
    case OnboardingAction::Later:
    case OnboardingAction::Options:
    case OnboardingAction::MoreBehavior:
    case OnboardingAction::MoreDisplay:
    case OnboardingAction::SynthOptions:
    case OnboardingAction::CheckRelay:
        control.top_color = Theme::controls_secondary_top;
        control.bottom_color = Theme::controls_secondary_bottom;
        control.border_color = action == OnboardingAction::MoreBehavior || action == OnboardingAction::MoreDisplay || action == OnboardingAction::SynthOptions
            ? 0 : Theme::controls_secondary_border;
        control.icon_color = Theme::controls_secondary_icon;
        break;
    case OnboardingAction::Cancel:
    case OnboardingAction::Retry:
    case OnboardingAction::RetryEvent:
    case OnboardingAction::ViewFailures:
    case OnboardingAction::ReplacePairing:
        control.top_color = Theme::controls_attention_top;
        control.bottom_color = Theme::controls_attention_bottom;
        control.border_color = Theme::controls_attention_border;
        control.icon_color = Theme::controls_attention_icon;
        break;
    case OnboardingAction::ForgetPairing:
    case OnboardingAction::ConfirmForget:
    case OnboardingAction::ConfirmFactoryReset:
        control.top_color = Theme::controls_destructive_top;
        control.bottom_color = Theme::controls_destructive_bottom;
        control.border_color = Theme::controls_destructive_border;
        control.icon_color = Theme::controls_destructive_icon;
        break;
    default:
        break;
    }
}

// action: Stable action identity selecting the shared semantic button material.
UI::ButtonTone onboarding_button_tone(OnboardingAction action)
{
    switch (action) {
    case OnboardingAction::PairCody:
    case OnboardingAction::KeepPairing:
        return UI::ButtonTone::Positive;
    case OnboardingAction::DeclineCodex:
    case OnboardingAction::Later:
    case OnboardingAction::Cancel:
    case OnboardingAction::BackToSettings:
    case OnboardingAction::SkipTour:
    case OnboardingAction::ReplayTutorial:
        return UI::ButtonTone::Secondary;
    case OnboardingAction::Retry:
    case OnboardingAction::ConfirmRestart:
        return UI::ButtonTone::Attention;
    case OnboardingAction::ConfirmForget:
    case OnboardingAction::ConfirmFactoryReset:
        return UI::ButtonTone::Destructive;
    default:
        return UI::ButtonTone::Primary;
    }
}

// action: Validated stable action identity.
// label: Printable primary caption with an optional split at its first space.
// bounds: Shared logical raster and hit rectangle.
// enabled: Backend admission state.
// card: True for the two-column rounded card layout.
// control: Receives the rounded gradient button and first caption line.
// second: Receives a second line only for a two-word card caption.
// icon: Optional left-aligned glyph for a one-line Setup row.
// Exception: Returns the real caption layout failure.
esp_err_t prepare_button(OnboardingAction action, const char *label, CODY2D::Rect bounds,
                         bool enabled, bool card, CODY2D::CapsuleControl &control,
                         CODY2D::TextLine &second, CODY2D::ActionIcon icon = CODY2D::ActionIcon::None)
{
    control = {bounds, {}, 0, 0, enabled};
    second = {};
    style_action(action, control);
    control.corner_radius = card ? 28 : 0;
    if (label == nullptr) {
        control.icon = CODY2D::ActionIcon::None;
        return ESP_OK;
    }
    const bool setup_row = icon != CODY2D::ActionIcon::None;
    if (setup_row) {
        control.corner_radius = 16;
        control.icon = icon;
        control.icon_center = {static_cast<int16_t>(bounds.x + 28U),
            static_cast<int16_t>(bounds.y + bounds.height / 2U)};
    }
    const auto &font = SceneData::body_font;
    const char *space = card ? std::strchr(label, ' ') : nullptr;
    if (space == label || (space != nullptr && space[1] == '\0')) {
        space = nullptr;
    }
    const uint16_t length = static_cast<uint16_t>(space != nullptr ? space - label : std::strlen(label));
    const uint16_t caption_inset = setup_row ? 56U : 10U;
    const uint16_t reserved_width = caption_inset + 10U;
    const uint16_t width = (length - 1U) * font.advance + font.width;
    if (length == 0 || width + reserved_width > bounds.width || font.height > bounds.height) {
        ESP_LOGE(kTag, "Action caption does not fit: %s (%s)", label, esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const uint16_t caption_height = space != nullptr ? font.height * 2U + 2U : font.height;
    if (caption_height > bounds.height) { return ESP_ERR_INVALID_SIZE; }
    const uint16_t top = bounds.y + (bounds.height - caption_height) / 2U;
    const uint16_t caption_left = bounds.x + (setup_row ? caption_inset : (bounds.width - width) / 2U);
    esp_err_t error = CODY2D::prepare_text_line(font, {label, length},
        {static_cast<int16_t>(caption_left), static_cast<int16_t>(top)},
        enabled ? Theme::text_bright : Theme::text_muted, control.caption);
    if (error == ESP_OK && space != nullptr) {
        const char *text = space + 1;
        const uint16_t count = static_cast<uint16_t>(std::strlen(text));
        const uint16_t line_width = (count - 1U) * font.advance + font.width;
        if (line_width > bounds.width) {
            ESP_LOGE(kTag, "Second action line does not fit: %s (%s)", text, esp_err_to_name(ESP_ERR_INVALID_SIZE));
            return ESP_ERR_INVALID_SIZE;
        }
        error = CODY2D::prepare_text_line(font, {text, count},
            {static_cast<int16_t>(bounds.x + (bounds.width - line_width) / 2U),
             static_cast<int16_t>(top + font.height + 2U)}, enabled ? Theme::text_bright : Theme::text_muted, second);
    }
    return error;
}

// action: Codex pairing or Wi-Fi setup identity.
// enabled: True when the corresponding connection action is available.
// control: Receives the glyph, first caption line and full touch rectangle.
// second: Receives the second centered caption line.
// Exception: Returns the original caption error or rejects an unknown action.
esp_err_t prepare_connection_action(OnboardingAction action, bool enabled,
    CODY2D::CapsuleControl &control, CODY2D::TextLine &second)
{
    const bool codex = action == OnboardingAction::ConnectCodex;
    if (!codex && action != OnboardingAction::NetworkSetup) {
        return ESP_ERR_INVALID_ARG;
    }
    const char *label = codex ? "Codex" : "Wi-Fi";
    const char *hint = codex ? "Link your PC" : "Join network";
    const auto bounds = codex ? kSetupCodexBounds : kSetupWifiBounds;
    const auto center_x = static_cast<int16_t>(bounds.x + bounds.width / 2);
    control = {};
    control.bounds = bounds;
    control.enabled = enabled;
    control.icon = codex ? CODY2D::ActionIcon::Link : CODY2D::ActionIcon::Wifi;
    control.icon_color = enabled ? (codex ? Theme::primary_muted : kWifiReadyMint) : kPairingCaption;
    control.icon_center = {center_x, kConnectionIconY};

    const uint16_t color = enabled ? kPairingTitle : kPairingCaption;
    // caption: Complete caption for this column.
    // font: The label or supporting-text face.
    // top: Logical row inside the touch area.
    // caption_color: Main caption or subordinate hint color.
    // line: Receives the centered text.
    // Exception: Preserves the native layout error or rejects a wide caption.
    const auto prepare_line = [&](const char *caption, const CODY2D::MonoFont &font,
                                  int16_t top, uint16_t caption_color, CODY2D::TextLine &line) {
        const CODY2D::TextSpan text{caption, static_cast<uint16_t>(std::strlen(caption))};
        uint32_t width = 0;
        const auto error = CODY2D::measure_text_width(font, text, width);
        if (error != ESP_OK) {
            return error;
        }
        if (width == 0 || width > bounds.width) {
            return ESP_ERR_INVALID_SIZE;
        }
        return CODY2D::prepare_text_line(font, text,
            {static_cast<int16_t>(center_x - static_cast<int16_t>(width / 2)), top}, caption_color, line);
    };
    const auto error = prepare_line(label, Typography::system(), 264, color, control.caption);
    return error == ESP_OK ? prepare_line(hint, Typography::secondary(), 296, kPairingCaption, second) : error;
}

#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
// No parameters: Uses the receipt and admission state owned by Connections.
// Exception: Returns the original caption or action layout error.
esp_err_t prepare_relay_footer()
{
    const char *status = "Choose what to connect";
    uint16_t color = kPairingCaption;
    if (s_command_pending) {
        status = "Checking relay...";
    } else if (s_relay_attempted) {
        if (s_relay_result.error == ESP_OK) {
            status = "Relay reachable";
            color = kWifiReadyMint;
        } else {
            color = kOfflineAmber;
            switch (s_relay_result.stage) {
            case RelayProbeStage::Start: status = "Check could not start"; break;
            case RelayProbeStage::Wifi: status = "Wi-Fi not ready"; break;
            case RelayProbeStage::Clock: status = "Device time unavailable"; break;
            case RelayProbeStage::Https:
                status = s_relay_result.error == ESP_ERR_TIMEOUT ? "HTTPS timed out" : "HTTPS check failed";
                break;
            case RelayProbeStage::Http:
                std::snprintf(s_view.error_text, sizeof(s_view.error_text), "Relay HTTP %d",
                    s_relay_result.http_status);
                status = s_view.error_text;
                break;
            case RelayProbeStage::Response: status = "Unexpected relay response"; break;
            case RelayProbeStage::WebSocketUpgrade: status = "WebSocket upgrade failed"; break;
            case RelayProbeStage::WebSocketFrame:
                status = s_relay_result.error == ESP_ERR_TIMEOUT ? "WebSocket timed out" : "WebSocket check failed";
                break;
            }
        }
    }
    const auto error = prepare_caption(status, kConnectionsHintTop, s_view.lines[0], 300);
    if (error != ESP_OK) { return error; }
    s_view.lines[0].color = color;
    s_view.line_count = 1;
    s_view.instant_lines[0] = s_relay_attempted;
    s_view.action.enabled = !s_command_pending;
    s_view.alternative.enabled = !s_command_pending && kCodexIntegrationEnabled;
    s_view.options_id = OnboardingAction::CheckRelay;
    CODY2D::TextLine unused;
    return prepare_button(s_view.options_id, "Check relay", kRelayCheckBounds,
        !s_command_pending, false, s_view.options, unused);
}
#endif

// action: Explicit connect or skip choice, selecting the button hierarchy and geometry.
// label: Complete single-line caption for the selected choice.
// enabled: Whether the current setup state admits this action.
// control: Receives the prepared shared raised button and its touch bounds.
// second: Cleared because both choices use one line.
// Exception: Returns the native caption preparation failure.
esp_err_t prepare_codex_choice_button(OnboardingAction action, const char *label, bool enabled,
    CODY2D::CapsuleControl &control, CODY2D::TextLine &second)
{
    const bool connect = action == OnboardingAction::AcceptCodex;
    const auto error = prepare_button(action, label, connect ? kCodexChoiceConnectBounds : kCodexChoiceSkipBounds,
        enabled, false, control, second);
    if (error == ESP_OK) UI::style_themed_button(control, onboarding_button_tone(action), standalone_ui_accent());
    return error;
}

// action: Semantic pairing command or Options home navigation.
// label: Prepared single-line English caption.
// bounds: Capsule rectangle used for both drawing and touch.
// enabled: Backend admission or navigation readiness.
// icon: Glyph paired with the caption.
// control: Receives the complete capsule with a centered glyph and caption.
// second: Cleared unused second line.
// Exception: Returns the real caption-layout error.
esp_err_t prepare_icon_pill(OnboardingAction action, const char *label, CODY2D::Rect bounds,
    bool enabled, CODY2D::ActionIcon icon, CODY2D::CapsuleControl &control, CODY2D::TextLine &second)
{
    const auto error = prepare_button(action, label, bounds, enabled, false, control, second);
    if (error != ESP_OK) {
        return error;
    }
    const bool secondary = action == OnboardingAction::Later;
    control.icon = icon;
    UI::style_themed_button(control, onboarding_button_tone(action), standalone_ui_accent());
    const auto x = control.caption.origin.x;
    const auto y = static_cast<int16_t>(bounds.y + bounds.height / 2U);
    // Shift the centered caption half the icon-and-gap width so the pair stays centered.
    constexpr int16_t half_glyph_and_gap = 17;
    const auto caption_x = static_cast<int16_t>(x + (secondary ? -half_glyph_and_gap : half_glyph_and_gap));
    control.icon_center = {static_cast<int16_t>(secondary ? x + control.caption.bounds.width + 5 : x - 5), y};
    return CODY2D::prepare_text_line(SceneData::body_font, control.caption.text,
        {caption_x, control.caption.origin.y}, control.caption.color, control.caption);
}

// action: Keep, replace or forget the retained PC association.
// enabled: Canonical admission for the selected operation.
// control: Receives a standalone icon, caption and complete touch bounds.
// second: Cleared because these short captions occupy one line.
// Exception: Rejects an unknown identity or returns the native caption error.
esp_err_t prepare_saved_pc_action(OnboardingAction action, bool enabled,
    CODY2D::CapsuleControl &control, CODY2D::TextLine &second)
{
    using Icon = CODY2D::ActionIcon;
    control = {};
    second = {};
    const char *label = nullptr;
    switch (action) {
    case OnboardingAction::KeepPairing:
        control.bounds = kKeepPcBounds;
        control.icon = Icon::Check;
        control.icon_color = Theme::secondary_default;
        label = "Keep";
        break;
    case OnboardingAction::ReplacePairing:
        control.bounds = kPairPcBounds;
        control.icon = Icon::Retry;
        control.icon_color = Theme::primary_muted;
        label = "Pair again";
        break;
    case OnboardingAction::ForgetPairing:
        control.bounds = kForgetPcBounds;
        control.icon = Icon::Close;
        control.icon_color = Theme::accent_error_icon;
        label = "Forget";
        break;
    default: return ESP_ERR_INVALID_ARG;
    }
    control.enabled = enabled;
    const auto center = static_cast<int16_t>(control.bounds.x + control.bounds.width / 2U);
    control.icon_center = {center, 329};
    return UI::prepare_text(Typography::system(), label,
        {control.bounds.x, 352, control.bounds.width, 32},
        enabled ? kPairingTitle : kPairingCaption, control.caption, 16);
}

// action: Explicit route action; never inferred from an English label.
// enabled: True only when the route has an admissible backend or navigation action.
// Exception: Rejects an unknown action identity without changing the view.
esp_err_t prepare_action(OnboardingAction action, bool enabled)
{
    const char *label = nullptr;
    esp_err_t error = action_label(action, label);
    if (error != ESP_OK) {
        return error;
    }
    if (s_view.action_id != action || s_view.action.enabled != enabled) {
        ++s_navigation_revision;
    }
    if (s_view.action_id != action) {
        ++s_text_generation;
    }
    s_view.action_id = action;
    s_view.action_visible = action != OnboardingAction::None;
    if (s_route == Route::CodexChoice) {
        return prepare_codex_choice_button(action, label, enabled, s_view.action, s_view.action_second_line);
    }
    if (kDeviceFirstSetup && s_route == Route::CodexReplace) {
        return prepare_saved_pc_action(action, enabled, s_view.action, s_view.action_second_line);
    }
    if (s_home_wifi_flow && s_route == Route::Invitation05) {
        if (action == OnboardingAction::PairCody) {
            s_view.action_second_line = {};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            return UI::prepare_choice(s_view.action, Typography::system(), label, kHomePairButton,
                standalone_ui_accent(), false, enabled, CODY2D::ActionIcon::Bluetooth);
#else
            return wifi_menu_art::prepare_choice(label, CODY2D::ActionIcon::Bluetooth, UI::ButtonTone::Secondary,
                kHomePairButton, enabled, s_view.action);
#endif
        }
        return prepare_button(action, label, kHomePairButton, enabled, false,
            s_view.action, s_view.action_second_line);
    }
    if (kDeviceFirstSetup) {
        using Icon = CODY2D::ActionIcon;
        if (s_route == Route::NetworkWait && action == OnboardingAction::Later) {
            if (s_startup_network_passive)
                return prepare_icon_pill(action,
                    s_startup_connection.presented.phase == StartupConnectionPhase::Ready ? "Continue" : "Use offline",
                    kFooterBounds, enabled, Icon::ChevronRight,
                    s_view.action, s_view.action_second_line);
            return prepare_icon_pill(action, label, kOfflineLaterBounds, enabled, Icon::ChevronRight,
                s_view.action, s_view.action_second_line);
        }
        if (s_home_wifi_flow && s_route == Route::Install06) {
            return prepare_button(action, label, kAppleButton, enabled, false,
                s_view.action, s_view.action_second_line);
        }
        if (s_route == Route::Invitation05) {
            return prepare_icon_pill(action, label, kGuidePairBounds, enabled, Icon::Bluetooth,
                s_view.action, s_view.action_second_line);
        }
        if (s_route == Route::Hello04 || s_route == Route::Install06) {
            const auto icon = s_route == Route::Hello04 ?
                (s_first_run_intro == FirstRunIntro::Welcome ? Icon::ChevronRight : Icon::Wifi) : Icon::Bluetooth;
            const auto bounds = s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect ?
                kFirstRunNetworkBounds : single_action_bounds();
            return prepare_icon_pill(action, label, bounds, enabled, icon,
                s_view.action, s_view.action_second_line);
        }
    }
    if (s_route == Route::SetupMenu) {
        if (kDeviceFirstSetup) {
            return prepare_connection_action(action, enabled, s_view.action, s_view.action_second_line);
        }
        return prepare_button(action, label, kSetupWifiBounds, enabled, false,
            s_view.action, s_view.action_second_line, CODY2D::ActionIcon::Wifi);
    }
    const bool card = s_route == Route::NetworkWait || s_route == Route::CodexReplace || s_route == Route::CodexForget;
    const auto bounds = card ? kRightCardBounds : uses_footer_action() ? single_action_bounds() :
        UI::lateral_navigation_button(action == OnboardingAction::Cancel ?
            NavigationDirection::Previous : NavigationDirection::Next).bounds;
    if (uses_footer_action()) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (label && !card && !is_codex_event_route(s_route) && s_route != Route::Lost32 &&
            !(s_route == Route::ConnectCodex12 && action == OnboardingAction::Retry)) {
            s_view.action_second_line = {};
            return UI::prepare_choice(s_view.action, Typography::system(), label, bounds, standalone_ui_accent(),
                onboarding_button_tone(action) != UI::ButtonTone::Secondary, enabled);
        }
#endif
        error = prepare_button(action, label, bounds, enabled, card,
            s_view.action, s_view.action_second_line);
        const bool standalone = s_route != Route::MakeItYours10 || on_quick_guide() || action == OnboardingAction::OpenAbout;
        if (error == ESP_OK && s_view.action.caption.valid && !card && standalone && !is_codex_event_route(s_route))
            UI::style_themed_button(s_view.action, onboarding_button_tone(action), standalone_ui_accent());
        return error;
    }
    s_view.action = {bounds, {}, Theme::controls_secondary_top, Theme::controls_secondary_bottom, enabled};
    return error;
}

// action: Explicit second choice; no action leaves the secondary capsule hidden.
// enabled: Admission state for this choice, independent of its label.
// Exception: Returns label or text-layout errors without inventing a usable control.
esp_err_t prepare_alternative(OnboardingAction action, bool enabled)
{
    const char *label = nullptr;
    esp_err_t error = action_label(action, label);
    if (error != ESP_OK) {
        return error;
    }
    s_view.alternative_id = action;
    if (s_route == Route::CodexChoice) {
        return prepare_codex_choice_button(action, label, enabled, s_view.alternative, s_view.alternative_second_line);
    }
    if (s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect && action == OnboardingAction::Later) {
        error = prepare_button(action, label, kFooterBounds, enabled, false,
            s_view.alternative, s_view.alternative_second_line);
        if (error == ESP_OK) UI::style_themed_button(s_view.alternative, onboarding_button_tone(action), standalone_ui_accent());
        return error;
    }
    if (kDeviceFirstSetup && s_route == Route::CodexReplace) {
        return prepare_saved_pc_action(action, enabled, s_view.alternative, s_view.alternative_second_line);
    }
    if (s_home_wifi_flow && s_route == Route::Invitation05 && action == OnboardingAction::LocalWifi) {
        s_view.alternative_second_line = {};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        return UI::prepare_choice(s_view.alternative, Typography::system(), label, kHomeLocalWifiButton,
            standalone_ui_accent(), true, enabled, CODY2D::ActionIcon::Wifi);
#else
        return wifi_menu_art::prepare_choice(label, CODY2D::ActionIcon::Wifi, UI::ButtonTone::Positive,
            kHomeLocalWifiButton, enabled, s_view.alternative);
#endif
    }
    if (s_home_wifi_flow && s_route == Route::Install06 && action == OnboardingAction::AndroidApp) {
        return prepare_button(action, label, kAndroidButton, enabled, false,
            s_view.alternative, s_view.alternative_second_line);
    }
    if (kDeviceFirstSetup && s_route == Route::Invitation05 && action == OnboardingAction::ShowQr) {
        return prepare_icon_pill(action, label, kGuideDownloadBounds, enabled, CODY2D::ActionIcon::Qr,
            s_view.alternative, s_view.alternative_second_line);
    }
    if (kDeviceFirstSetup && s_route == Route::NetworkWait && action == OnboardingAction::NetworkSetup) {
        return prepare_icon_pill(action, label, kOfflineSetupBounds, enabled, CODY2D::ActionIcon::Wifi,
            s_view.alternative, s_view.alternative_second_line);
    }
    if (s_route == Route::SetupMenu) {
        if (kDeviceFirstSetup) {
            return prepare_connection_action(action, enabled, s_view.alternative, s_view.alternative_second_line);
        }
        return prepare_button(action, label, kSetupCodexBounds, enabled, false,
            s_view.alternative, s_view.alternative_second_line, CODY2D::ActionIcon::Link);
    }
    return prepare_button(action, label, kLeftCardBounds, enabled, true,
        s_view.alternative, s_view.alternative_second_line);
}

// qr: Compact immutable module map from the encoder.
// bounds: Route-owned square viewport; quiet zones and integer modules stay intact.
// strip: Already clipped caller-owned content tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Rejects unsupported QR geometry before grid arithmetic or pixel writes.
esp_err_t draw_qr_rows(const QrModules &qr, CODY2D::Rect bounds, CODY2D::Surface strip,
                       uint16_t first_row, uint16_t first_column)
{
    if (qr.side == 0) {
        return ESP_OK;
    }
    if (qr.side < 21 || qr.side > kQrModulesMax || (qr.side - 21U) % 4U != 0 ||
        bounds.width != bounds.height || bounds.x + bounds.width > 466 || bounds.y + bounds.height > 466) {
        ESP_LOGE(kTag, "QR module extent rejected: side=%u (%s)", qr.side, esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const uint16_t grid_side = qr.side + 2U * kQrQuietModules;
    const uint16_t scale = bounds.width / grid_side;
    if (scale == 0) {
        ESP_LOGE(kTag, "QR viewport cannot fit side=%u (%s)", qr.side, esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const uint16_t inset = (bounds.width - grid_side * scale) / 2U;
    const uint16_t top = std::max(first_row, bounds.y);
    const uint16_t bottom = std::min<uint16_t>(first_row + strip.height, bounds.y + bounds.height);
    const uint16_t left = std::max(first_column, bounds.x);
    const uint16_t right = std::min<uint16_t>(first_column + strip.width, bounds.x + bounds.width);
    if (left >= right) return ESP_OK;
    for (uint16_t row = top; row < bottom; ++row) {
        // Rows within one QR module are identical, including the quiet area.
        if (row > top && row >= bounds.y + inset && (row - bounds.y - inset) % scale != 0) {
            auto *output = strip.pixels + (row - first_row) * strip.stride + (left - first_column);
            std::memcpy(output, output - strip.stride, (right - left) * sizeof(*output));
            continue;
        }
        for (uint16_t column = left; column < right; ++column) {
            const int module_x = (static_cast<int>(column) - bounds.x - inset) / scale - kQrQuietModules;
            const int module_y = (static_cast<int>(row) - bounds.y - inset) / scale - kQrQuietModules;
            const bool inside = column >= bounds.x + inset && row >= bounds.y + inset &&
                module_x >= 0 && module_y >= 0 && module_x < qr.side && module_y < qr.side;
            const uint32_t bit = inside ? module_y * qr.side + module_x : 0;
            const bool dark = inside && (qr.bits[bit / 8U] & (1U << (bit % 8U))) != 0;
            strip.pixels[(row - first_row) * strip.stride + column - first_column] =
                CODY2D::rgb565_native_to_stored(dark ? Theme::qr_dark : Theme::qr_light, strip.byte_order);
        }
    }
    return ESP_OK;
}

#if defined(CODY_DEVICE_UI_ONLY)
// state: Immutable static project QR.
// strip: Caller-owned content tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns the original QR raster error.
esp_err_t draw_about_project_rows(const void *state, CODY2D::Surface strip,
                                 uint16_t first_row, uint16_t first_column)
{
    const auto &qr = *static_cast<const QrModules *>(state);
    return draw_qr_rows(qr, kAboutProjectBounds, strip, first_row, first_column);
}
#endif

// control: Prepared action geometry and glyph.
// icon_size: Standalone glyph size, or zero for a text-only action.
// strip: Caller-owned content tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Returns the original native glyph or surface error.
esp_err_t draw_action_visual(const CODY2D::CapsuleControl &control, uint16_t icon_size,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    if (icon_size != 0) {
        const CODY2D::Rect icon_bounds{
            static_cast<uint16_t>(control.icon_center.x - icon_size / 2),
            static_cast<uint16_t>(control.icon_center.y - icon_size / 2),
            icon_size, icon_size,
        };
        const auto color = control.enabled ? control.icon_color : kPairingCaption;
        return CODY2D::draw_action_icon_rows(control.icon, icon_bounds, color,
            strip, first_row, first_column);
    }
    return UI::draw_action_icon(control, strip, first_row, first_column);
}

// line: Prepared caption with flash-owned glyphs.
// visible: Number of characters admitted by the current presentation.
// enabled: Whether the action accepts input.
// bounds: Existing action and complete touch bounds.
// strip: Borrowed RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Preserves the original surface and text drawing errors.
esp_err_t draw_gradient_action_caption(const CODY2D::TextLine &line, uint16_t visible, bool enabled,
    CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    auto error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) return error;
    if (!line.valid || line.text.characters == nullptr || line.text.length == 0 || visible > line.text.length)
        return ESP_ERR_INVALID_ARG;
    for (uint16_t index = 0; index < line.text.length; ++index) {
        if (line.text.characters[index] != ' ' && gradient_pixel_glyph(line.text.characters[index]) == nullptr)
            return ESP_ERR_INVALID_ARG;
    }
    const uint32_t columns = 6U * line.text.length - 1U;
    const uint16_t scale = columns * 3U <= bounds.width ? 3 : 2;
    const uint32_t width = columns * scale;
    const uint16_t height = 7U * scale;
    if (width > bounds.width || height > bounds.height) return ESP_ERR_INVALID_SIZE;
    const int origin_x = bounds.x + (bounds.width - width) / 2U;
    const int origin_y = bounds.y + (bounds.height - height) / 2U;
    const int top = std::max<int>(first_row, origin_y);
    const int bottom = std::min<int>(first_row + strip.height, origin_y + height);
    for (int y = top; y < bottom; ++y) {
        const auto color = gradient_action_color(static_cast<uint16_t>(y - origin_y), height, enabled ? 255 : 128);
        const auto stored = CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        auto *row = strip.pixels + static_cast<size_t>(y - first_row) * strip.stride;
        const uint8_t glyph_row = static_cast<uint8_t>((y - origin_y) / scale);
        for (uint16_t index = 0; index < visible; ++index) {
            const auto *glyph = gradient_pixel_glyph(line.text.characters[index]);
            if (glyph == nullptr) continue; // Space was admitted during validation.
            for (uint8_t column = 0; column < 5; ++column) {
                if (((*glyph)[glyph_row] & (1U << (4U - column))) == 0) continue;
                const int x = origin_x + (index * 6U + column) * scale;
                const int left = std::max<int>(first_column, x);
                const int right = std::min<int>(first_column + strip.width, x + scale);
                if (left < right) std::fill_n(row + left - first_column, right - left, stored);
            }
        }
    }
    return ESP_OK;
}

// preference: Prepared menu or setting row, sharing its existing touch rectangle.
// strip: Caller-owned content tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Returns the first native glyph, divider or text error.
esp_err_t draw_preference_row(const PreferenceControl &preference, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    auto control = preference.control;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (preference.action == OnboardingAction::BackToSettings)
        return UI::draw_text_action(control, strip, first_row, first_column, 16);
    if (preference.adjust[0].bounds.width) {
        auto error = CODY2D::draw_text_rows(control.caption, control.caption.text.length, strip, first_row, first_column);
        if (error == ESP_OK)
            error = CODY2D::draw_text_rows(preference.value, preference.value.text.length, strip, first_row, first_column);
        for (unsigned i = 0; i < 2 && error == ESP_OK; ++i)
            error = UI::draw_adjustment_button(preference.adjust[i], i != 0, strip, first_row, first_column);
        return error;
    }
#endif
    if (kDeviceFirstSetup && s_route == Route::MakeItYours10 && on_options_menu()) {
        control.icon_center.x += s_menu_artwork_x;
        control.icon_center.y += s_menu_artwork_y;
    }
    if (control.lip_height != 0 || (onboarding_theme_grid_active() && preference.theme_swatch)) {
        return CODY2D::draw_capsule_rows(control, strip, first_row, first_column);
    }
    // Text-only legacy actions have no icon-center geometry to validate.
    if (!kDeviceFirstSetup ||
        (preference.action == OnboardingAction::ReplayTutorial && control.icon == CODY2D::ActionIcon::None)) {
        auto error = UI::draw_text_action(control, strip, first_row, first_column);
        if (error == ESP_OK && preference.value.valid) {
            error = CODY2D::draw_text_rows(preference.value, preference.value.text.length,
                strip, first_row, first_column);
        }
        return error;
    }
    return FlatMenuRow::draw(control, control.bounds.height < 40U ? 24U : FlatMenuRow::kIconSize,
        strip, first_row, first_column, preference.value);
}

// view: Display-owned menu text that is retained through frame retirement.
// ble: Canonical boot-scoped identity, independent of current advertising state.
bool update_wifi_menu_name(ContentView &view, const LUNASHELL::BleSnapshot &ble)
{
    constexpr auto prefix_size = sizeof(wifi_menu_art::kNamePrefix) - 1U;
    constexpr auto length = wifi_menu_art::kNameLength;
    static_assert(length < sizeof(ble.device_name));
    const char *name = ble.device_name;
    const bool valid = name[length] == '\0' &&
        std::memcmp(name, wifi_menu_art::kNamePrefix, prefix_size) == 0 &&
        std::all_of(name + prefix_size, name + length, [](char value) {
            return (value >= '0' && value <= '9') || (value >= 'A' && value <= 'F');
        });
    if (!valid) {
        const bool changed = view.wifi_menu_name[0] != '\0';
        view.wifi_menu_name[0] = '\0';
        return changed;
    }
    if (std::memcmp(view.wifi_menu_name, name, length + 1U) == 0) return false;
    std::memcpy(view.wifi_menu_name, name, length + 1U);
    return true;
}

// view: Prepared menu with its canonical name and two complete touch targets.
// strip: Valid content-clipped RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Returns the original avatar, icon or caption raster error.
esp_err_t draw_wifi_menu(const ContentView &view, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    auto error = draw_pixel_avatar_rows(s_wifi_mascot, kHomeMenuMascot, strip, first_row, first_column);
    if (error == ESP_OK && view.actions_visible) {
        error = UI::draw_text_action(view.action, strip, first_row, first_column);
    }
    if (error == ESP_OK && view.actions_visible) {
        error = UI::draw_text_action(view.alternative, strip, first_row, first_column);
    }
    return error;
}

// control: Retains the full logo and caption touch area.
// label: Static platform name.
// bounds: Existing app download target.
// Exception: Propagates the native caption error.
esp_err_t prepare_platform_choice(CODY2D::CapsuleControl &control, const char *label, CODY2D::Rect bounds)
{
    control = CODY2D::CapsuleControl{bounds};
    control.corner_radius = UI::kKeyboardActionRadius;
    const auto accent = standalone_ui_accent();
    if (!accent) UI::style_raised_button(control, UI::ButtonTone::Primary);
    constexpr uint16_t logo_slot_height = 42;
    return UI::prepare_text(Typography::system(), label,
        {bounds.x, static_cast<uint16_t>(bounds.y + logo_slot_height), bounds.width,
         static_cast<uint16_t>(bounds.height - logo_slot_height - control.lip_height)},
        accent ? UI::ElectricBlue::ink : UI::raised_button_ink(UI::ButtonTone::Primary), control.caption, 8);
}

// view: Prepared iPhone and Android keys.
// strip: Borrowed tile; coordinates and RGB565 byte order remain native to CODY2D.
// first_row: Logical y coordinate of this tile.
// first_column: Logical x coordinate of this tile.
// Exception: Returns the original raster failure.
esp_err_t draw_platform_choices(const ContentView &view, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    auto error = UI::draw_text_action(view.action, strip, first_row, first_column);
    if (error == ESP_OK) error = UI::draw_text_action(view.alternative, strip, first_row, first_column);
    if (error != ESP_OK) return error;
    static constexpr const char *apple[] = {
        "......##....", ".....##.....", "............", "...###.###..", ".##########.",
        "#########...", "########....", "#########...", ".##########.", ".##########.",
        "..########..", "...###.##..."};
    static constexpr const char *android[] = {
        "..#......#..", "...#....#...", "...######...", "..########..", "..##.##.##..",
        "..########..", "............", "#.########.#", "#.########.#", "#.########.#",
        "..########..", "...##..##..."};
    static constexpr uint16_t rainbow[] = {Theme::branding_rainbow_0, Theme::branding_rainbow_1,
        Theme::branding_rainbow_2, Theme::branding_rainbow_3, Theme::branding_rainbow_4, Theme::branding_rainbow_5};
    constexpr int cell = 3;
    constexpr int logo_cells = 12;
    for (int logo = 0; logo < 2; ++logo) {
        const auto &pixels = logo == 0 ? apple : android;
        const auto &bounds = logo == 0 ? view.action.bounds : view.alternative.bounds;
        const int left = bounds.x + (bounds.width - logo_cells * cell) / 2;
        const int top = bounds.y + 6;
        for (int y = 0; y < logo_cells; ++y) for (int x = 0; x < logo_cells; ++x) {
            if (pixels[y][x] != '#') continue;
            const int px = left + x * cell, py = top + y * cell;
            const int x0 = std::max<int>(px, first_column), x1 = std::min<int>(px + cell, first_column + strip.width);
            const int y0 = std::max<int>(py, first_row), y1 = std::min<int>(py + cell, first_row + strip.height);
            if (x0 >= x1 || y0 >= y1) continue;
            error = CODY2D::fill_rect(strip, {static_cast<uint16_t>(x0 - first_column),
                static_cast<uint16_t>(y0 - first_row), static_cast<uint16_t>(x1 - x0),
                static_cast<uint16_t>(y1 - y0)}, logo == 0 ? rainbow[y / 2] : Theme::branding_rainbow_0);
            if (error != ESP_OK) return error;
        }
    }
    return ESP_OK;
}

#if defined(CODY_DEVICE_UI_ONLY)
// strip: Borrowed display tile, clipped to the guide's content rectangle.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Rejects an invalid tile or illustration resource and preserves raster errors.
esp_err_t draw_button_illustration(CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    constexpr CODY2D::Rect bounds{237, 145, 136, 136};
    static_assert(bounds.x >= 93 && bounds.x + bounds.width <= 373 && bounds.y >= 130 && bounds.y + bounds.height <= 382);
    static IndexedImage image{};
    const auto error = prepare_indexed_image(image, cody_onboarding_button_start, cody_onboarding_button_end,
        bounds.width, bounds.height, strip.byte_order);
    return error == ESP_OK ? draw_indexed_image_rows(image, bounds, strip, first_row, first_column) : error;
}
#endif

// state: Immutable content owned by this route through frame retirement.
// strip: Valid content-clipped tile with its original stride and byte order.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Returns the first real QR, capsule or text drawing error.
esp_err_t draw_content(const void *state, CODY2D::Surface strip,
                       uint16_t first_row, uint16_t first_column)
{
    const auto &view = *static_cast<const ContentView *>(state);
    if (view.pc_alert_detail) {
        // The opaque read-only panel keeps the animated character behind text legible.
        const CODY2D::CapsuleControl panel{{73, 191, 320, 159}, {},
            Theme::surface_review_bottom, Theme::surface_review_bottom, true, 12};
        const auto panel_error = CODY2D::draw_capsule_rows(panel, strip, first_row, first_column);
        if (panel_error != ESP_OK) return panel_error;
    }
    esp_err_t error = view.wifi_menu ? draw_wifi_menu(view, strip, first_row, first_column) :
        draw_qr_rows(view.qr, view.qr_bounds, strip, first_row, first_column);
    if (view.qr.side != 0) return error;
    if (error == ESP_OK && (view.restart_mascot || view.startup_mascot)) {
        error = draw_pixel_avatar_rows(s_wifi_mascot, kRestartMascot, strip, first_row, first_column);
    }
    if (error == ESP_OK && view.pc_portrait != PcPortrait::None) {
        error = draw_pixel_avatar_rows(s_wifi_mascot, kPcPortraitBounds, strip, first_row, first_column);
    }
#if defined(CODY_DEVICE_UI_ONLY)
    if (error == ESP_OK && view.button_illustration && view.actions_visible) {
        error = draw_button_illustration(strip, first_row, first_column);
    }
#endif
    if (error == ESP_OK && view.platform_choices && view.actions_visible) {
        error = draw_platform_choices(view, strip, first_row, first_column);
    }
    const bool offline = view.header_icon == CODY2D::ActionIcon::WifiOff;
    const auto &header = offline ? kOfflineDisc : view.header_icon_bounds;
    if (error == ESP_OK && view.header_icon != CODY2D::ActionIcon::None &&
        first_row < header.y + header.height && first_row + strip.height > header.y) {
        if (offline) {
            const CODY2D::CapsuleControl disc{kOfflineDisc, {}, kOfflineDiscColor, kOfflineDiscColor, true};
            error = CODY2D::draw_capsule_rows(disc, strip, first_row, first_column);
        }
        if (error == ESP_OK) {
            const uint16_t color = view.header_icon_color != 0 ? view.header_icon_color :
                offline ? kOfflineAmber : kPairingAccent;
            error = CODY2D::draw_action_icon_rows(view.header_icon, view.header_icon_bounds,
                color, strip, first_row, first_column);
        }
    }
    for (uint8_t index = 0; error == ESP_OK && index < view.line_count; ++index) {
        if (index == 0 && view.chat_waiting && view.visible_characters[index] != 0) {
            error = event_presentation::draw_chat_waiting_dot(view.lines[index], strip, first_row, first_column);
        }
        if (error == ESP_OK) {
            error = CODY2D::draw_text_rows(view.lines[index], view.visible_characters[index],
                strip, first_row, first_column);
        }
    }
    if (error == ESP_OK && !view.wifi_menu && !view.platform_choices && view.actions_visible && view.action_visible &&
        (view.action.caption.valid || view.action.icon != CODY2D::ActionIcon::None) &&
        !(s_home_wifi_flow && s_route == Route::Pairing07)) {
        // Reveal the complete action atomically after the main line finishes.
        const bool settings_footer = s_route == Route::MakeItYours10 && view.action.caption.valid;
        if (view.action.bracket_gap) {
            error = UI::draw_text_action(view.action, strip, first_row, first_column, 16);
        } else if (UI::has_button_face(view.action) || s_route == Route::Lost32 ||
            (s_route == Route::ConnectCodex12 && s_codex_error_visible && view.action_id == OnboardingAction::Retry)) {
            error = CODY2D::draw_capsule_rows(view.action, strip, first_row, first_column);
        } else if (settings_footer) {
            error = draw_gradient_action_caption(view.action.caption, view.action_visible_characters,
                view.action.enabled, view.action.bounds, strip, first_row, first_column);
        } else {
            error = draw_action_visual(view.action, view.action_icon_size, strip, first_row, first_column);
            if (error == ESP_OK && view.action.caption.valid) {
                error = CODY2D::draw_text_rows(view.action.caption, view.action_visible_characters,
                    strip, first_row, first_column);
            }
        }
        if (error == ESP_OK && view.action_second_line.valid) {
            error = CODY2D::draw_text_rows(view.action_second_line, view.action_second_visible,
                strip, first_row, first_column);
        }
    }
    if (error == ESP_OK && !view.wifi_menu && !view.platform_choices && view.actions_visible && view.alternative_id != OnboardingAction::None) {
        if (UI::has_button_face(view.alternative)) {
            error = CODY2D::draw_capsule_rows(view.alternative, strip, first_row, first_column);
        } else {
            error = draw_action_visual(view.alternative, view.action_icon_size, strip, first_row, first_column);
        }
        if (error == ESP_OK && !UI::has_button_face(view.alternative)) {
            error = CODY2D::draw_text_rows(view.alternative.caption, view.alternative_visible_characters,
                strip, first_row, first_column);
        }
        if (error == ESP_OK && view.alternative_second_line.valid) {
            error = CODY2D::draw_text_rows(view.alternative_second_line, view.alternative_second_visible,
                strip, first_row, first_column);
        }
    }
    if (error == ESP_OK && view.actions_visible && view.options.caption.valid) {
        const auto icon_size = view.options_id == OnboardingAction::CheckRelay ? 0 : view.action_icon_size;
        error = draw_action_visual(view.options, icon_size, strip, first_row, first_column);
        if (error == ESP_OK) {
            error = CODY2D::draw_text_rows(view.options.caption, view.options_visible_characters,
                strip, first_row, first_column);
        }
    }
    if (error == ESP_OK) {
        error = FlatMenu::draw_custom(view.preference_count, view.actions_visible, [&](size_t index) {
            const auto &preference = view.preferences[index];
            auto row_error = draw_preference_row(preference, strip, first_row, first_column);
            if (row_error == ESP_OK && preference.theme_swatch) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                constexpr uint16_t swatch_size = 23, swatch_step = 29;
                constexpr uint16_t swatch_inset = (kThemeTileWidth - (3 * swatch_step + swatch_size)) / 2;
                for (size_t swatch = 0; row_error == ESP_OK && swatch < preference.theme_colors.size(); ++swatch) {
                    const CODY2D::Rect bounds{
                        static_cast<uint16_t>(preference.control.bounds.x + swatch_inset + swatch * swatch_step),
                        static_cast<uint16_t>(preference.control.bounds.y + 58), swatch_size, swatch_size};
                    const auto color = preference.theme_colors[swatch];
                    CODY2D::CapsuleControl chip{bounds, {}, color, color};
                    chip.corner_radius = 4;
                    chip.border_color = CODY2D::blend_rgb565(UI::ElectricBlue::ink, color, 48);
                    row_error = CODY2D::draw_capsule_rows(chip, strip, first_row, first_column);
                }
#else
                constexpr int swatch_inset = FlatMenuRow::kTextInset;
                constexpr int swatch_size = 12, swatch_step = 18;
                for (size_t swatch = 0; row_error == ESP_OK && swatch < preference.theme_colors.size(); ++swatch) {
                    const int px = preference.control.bounds.x + swatch_inset + static_cast<int>(swatch) * swatch_step;
                    const int py = preference.control.bounds.y + 34;
                    const int left = std::max<int>(px, first_column);
                    const int right = std::min<int>(px + swatch_size, first_column + strip.width);
                    const int top = std::max<int>(py, first_row);
                    const int bottom = std::min<int>(py + swatch_size, first_row + strip.height);
                    if (left >= right || top >= bottom) continue;
                    row_error = CODY2D::fill_rect(strip, {static_cast<uint16_t>(left - first_column),
                        static_cast<uint16_t>(top - first_row), static_cast<uint16_t>(right - left),
                        static_cast<uint16_t>(bottom - top)}, preference.theme_colors[swatch]);
                }
#endif
            }
            return row_error;
        });
    }
    if (error == ESP_OK && view.actions_visible && view.menu_page != 0)
        error = draw_page_marks(view.menu_page - 1U, view.menu_page_count, strip, first_row, first_column);
    for (uint8_t index = 0; error == ESP_OK && view.actions_visible && index < view.event_choice_count; ++index) {
        const auto &choice = view.event_choices[index];
        error = UI::draw_text_action(choice.control, strip, first_row, first_column);
        if (error == ESP_OK && choice.second.valid) {
            error = CODY2D::draw_text_rows(choice.second, choice.second.text.length,
                strip, first_row, first_column);
        }
    }
    return error;
}

// scene: Valid route whose title and narrative define button admission; event summaries finish in full.
bool actions_ready(const SceneFrame &scene)
{
    const uint16_t title_length = scene.definition->title_visible ? scene.title.text.length : 0;
    if (scene.definition->title_visible && scene.visible_characters < title_length) {
        return false;
    }
    if (s_view.line_count == 0 || on_quick_guide()) {
        return true;
    }
    if (is_codex_event_route(s_route)) {
        uint16_t narrative = title_length;
        for (uint8_t index = 0; index < s_event_plan.line_count; ++index) {
            if (!s_event_plan.lines[index].instant) {
                narrative += static_cast<uint16_t>(std::strlen(s_event_plan.lines[index].text));
            }
        }
        return event_presentation::controls_ready(s_event_plan,
            scene_content_characters(scene, narrative, 0), title_length);
    }
    uint16_t length = 0;
    for (uint8_t index = 0; index < s_view.line_count; ++index) {
        if (!s_view.instant_lines[index]) {
            length += s_view.lines[index].text.length;
        }
    }
    return scene_content_characters(scene, length, title_length) == length;
}

// scene: Valid prepared route with the shared narrative typing clock.
// index: Bounded storage position in the route-owned content lines.
// preceding: Number of earlier narrative characters, excluding instant values.
uint16_t line_visible_characters(const SceneFrame &scene, uint8_t index, uint16_t preceding)
{
    const uint16_t length = s_view.lines[index].text.length;
    if (!s_view.instant_lines[index]) {
        return scene_content_characters(scene, length, preceding);
    }
    // A code is one complete value, revealed after its instruction finishes.
    return scene_content_characters(scene, preceding, 0) == preceding ? length : 0;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// strip: Current RGB565 display tile.
// row: Logical top of the tile.
// column: Logical left of the tile.
// left: Left edge of the palette mark.
// top: Top edge of the palette mark.
// width: Palette mark width.
// height: Palette mark height.
// color: Native RGB565 color for this mark.
// Exception: Propagates the native rectangle error.
static esp_err_t paint_muse_mark(CODY2D::Surface strip, uint16_t row, uint16_t column,
    int left, int top, int width, int height, uint16_t color)
{
    const int x0 = std::max<int>(column, left), x1 = std::min<int>(column + strip.width, left + width);
    const int y0 = std::max<int>(row, top), y1 = std::min<int>(row + strip.height, top + height);
    if (x1 <= x0 || y1 <= y0) return ESP_OK;
    return CODY2D::fill_rect(strip, {static_cast<uint16_t>(x0 - column), static_cast<uint16_t>(y0 - row),
        static_cast<uint16_t>(x1 - x0), static_cast<uint16_t>(y1 - y0)}, color);
}

// state: Display-owned content whose text was prepared before rendering.
// strip: Borrowed tile clipped to one safe circular band.
// row: Logical top of the tile.
// column: Logical left of the tile.
// Exception: Propagates the first native draw error.
static esp_err_t draw_muse_choices(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const ContentView *>(state);
    esp_err_t error = ESP_OK;
    for (uint8_t i = 0; i < view.line_count && error == ESP_OK; ++i) {
        const auto &line = view.lines[i];
        error = CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
    }
    for (const auto &button : s_muse_buttons) {
        if (error == ESP_OK && button.caption.valid) error = UI::draw_text_action(button, strip, row, column, 16);
    }
    if (error != ESP_OK || s_muse_draft.step != MuseSetupStep::Color) return error;
    const auto &look = s_muse_draft.appearance;
    for (size_t i = 0; i < std::size(kMusePresets) && error == ESP_OK; ++i) {
        const auto bounds = muse_preset_bounds(i);
        const auto preset = kMusePresets[i];
        const bool selected = preset == look || (preset.monochrome && look.monochrome);
        auto fill = [&](int inset, int left, int width, uint16_t color) {
            if (error == ESP_OK)
                error = paint_muse_mark(strip, row, column, bounds.x + left, bounds.y + inset,
                    width, bounds.height - 2 * inset, color);
        };
        fill(0, 0, bounds.width, selected ? Theme::text_bright : Theme::text_muted);
        fill(3, 3, bounds.width - 6, kPairingBackground);
        const int inner_width = bounds.width - 10;
        fill(5, 5, inner_width, preset.monochrome ? 0x0000 : s_muse_swatches[i]);
        if (preset.monochrome) fill(5, 5 + inner_width / 2, inner_width / 2, 0xFFFF);
    }
    return error;
}

// scene: Dedicated local setup surface, using the shared Wi-Fi keyboard buffers while Name owns them.
// Exception: Preserves preparation and circular layout errors.
static esp_err_t attach_muse_setup(SceneFrame &scene)
{
    SceneContent content{};
    esp_err_t error = ESP_OK;
    if (s_muse_draft.step == MuseSetupStep::Name) {
        error = prepare_text_entry_view(s_local_wifi.entry, s_muse_hint ? s_muse_hint : "Name your Cody",
            "Next", s_local_wifi.keyboard, content, standalone_ui_accent());
    } else {
        // Disjoint bands fit the circle, including the left Back control and the lower action.
        static constexpr DamageRect bands[] = {{104, 55, 362, 88}, {10, 202, 456, 264},
            {100, 264, 366, 386}, {123, 386, 343, 417}, {151, 417, 315, 436}};
        content.bounds = {10, 55, 456, 436};
        content.body_bands = bands;
        content.body_band_count = std::size(bands);
        content.state = &s_view;
        content.draw_rows = draw_muse_choices;
        s_view.line_count = 0;
        const bool color = s_muse_draft.step == MuseSetupStep::Color;
        s_muse_buttons.fill({});
        auto &heading = s_view.lines[s_view.line_count++];
        error = UI::prepare_text(Typography::system(), s_muse_hint ? s_muse_hint :
            color ? "Cody's color" : "Connect to Wi-Fi", {111, 57, 244, 28}, Theme::text_bright, heading, 32);
        using Tone = UI::ButtonTone;
        const auto button = [&](size_t index, const char *label, CODY2D::Rect bounds, Tone tone) {
            if (error == ESP_OK) error = UI::prepare_choice(s_muse_buttons[index], Typography::system(),
                label, bounds, standalone_ui_accent(), tone == Tone::Positive, true);
        };
        if (color) {
            button(0, s_muse_editing ? "Save" : "Next", kMuseNext, Tone::Positive);
            for (size_t i = 0; i < s_muse_swatches.size(); ++i)
                s_muse_swatches[i] = muse_coat_swatch(kMusePresets[i]);
        } else {
            button(1, "Choose Wi-Fi", kMuseWifi, Tone::Positive);
            button(2, "Later", kMuseSkip, Tone::Secondary);
        }
    }
    if (error != ESP_OK) return error;
    content.revision = ++s_muse_revision;
    content.control_revision = ++s_navigation_revision;
    return set_scene_content(scene, content);
}
#endif

// scene: Valid route receiving the current content revision.
// Exception: Returns scene-content or duplicate-caption validation errors without replacing the frame.
esp_err_t attach_content(SceneFrame &scene)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::OpenAISetup) return attach_openai_setup_view(scene, s_web_view);
    if (s_route == Route::MuseSetup) return attach_muse_setup(scene);
#endif
    uint16_t preceding = scene.definition->title_visible ? scene.title.text.length : 0;
    for (uint8_t index = 0; index < s_view.line_count; ++index) {
        if (is_codex_event_route(s_route) && index < s_event_plan.line_count) {
            s_view.lines[index].color = event_presentation::line_color(s_event_plan.lines[index], scene.text_elapsed_us);
        }
        s_view.visible_characters[index] = line_visible_characters(scene, index, preceding);
        if (!s_view.instant_lines[index]) {
            preceding += s_view.lines[index].text.length;
        }
    }
    uint16_t content_characters = 0;
    for (uint8_t index = 0; index < s_view.line_count; ++index) {
        if (!s_view.instant_lines[index]) {
            content_characters += s_view.visible_characters[index];
        }
    }
    s_view.actions_visible = actions_ready(scene);
    s_view.action_visible_characters = s_view.actions_visible ? s_view.action.caption.text.length : 0;
    s_view.action_second_visible = s_view.actions_visible ? s_view.action_second_line.text.length : 0;
    s_view.alternative_visible_characters = s_view.actions_visible ? s_view.alternative.caption.text.length : 0;
    s_view.alternative_second_visible = s_view.actions_visible ? s_view.alternative_second_line.text.length : 0;
    s_view.options_visible_characters = s_view.actions_visible ? s_view.options.caption.text.length : 0;
    // Button captions never contribute to typewriter cadence or its audio counts.
    const bool choice = s_view.alternative_id != OnboardingAction::None;
    const uint16_t top = s_route == Route::DebugText ? 130 :
        s_route == Route::MakeItYours10 ? kPreferenceTop :
        s_route == Route::Install06 ? kInstallQrBounds.y :
        s_route == Route::Pairing07 ? kSessionCaptionTop :
        kDeviceFirstSetup && (s_route == Route::ConnectCodex12 || s_route == Route::LookingForPc14) ?
            kCodexPairingContentTop :
        s_route == Route::Invitation05 ? 230 : 300;
    SceneContent content;
    content.bottom_action_visible = uses_footer_action() && s_view.action_visible;
    // The debug page uses the wider middle chord; normal setup routes keep the
    // QR/footer union used by their existing controls.
    content.bounds = s_route == Route::DebugText
        ? DamageRect{40, top, 426, 356}
        : choice ? DamageRect{73, 260, 393, 364}
        : DamageRect{113, top, 353, static_cast<uint16_t>(content.bottom_action_visible ? s_view.action.bounds.y : 430)};
    scene.activity_description = s_view.activity_description.length > 0 ? &s_view.activity_description : nullptr;
    scene.activity_description_revision = s_activity_description_revision;
    capture_scene_activity_identity(scene,
        s_view.activity_identity.project_line.valid ? &s_view.activity_identity : nullptr,
        s_activity_identity_revision);
    if (s_route == Route::MakeItYours10) {
        content.bounds.left = kPreferenceLeft;
        content.bounds.right = kPreferenceLeft + kPreferenceWidth;
        if (kDeviceFirstSetup || on_maintenance_page() || on_quick_guide()) {
            // Menu rows and page marks end above the footer even when it is hidden.
            // Extending their full width to y=430 crosses the circular display edge.
            content.bounds.bottom = kOptionsFooterBounds.y;
        }
    }
    if (s_route == Route::SetupMenu) {
        content.bounds = {kSetupCodexBounds.x, kSetupCodexBounds.y,
            static_cast<uint16_t>(kSetupWifiBounds.x + kSetupWifiBounds.width),
            static_cast<uint16_t>(kSetupWifiBounds.y + kSetupWifiBounds.height)};
        if (kDeviceFirstSetup) {
            content.bounds.top = kConnectionsHintTop;
            content.bottom_action_visible = false;
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
            if (s_view.options_id == OnboardingAction::CheckRelay) {
                content.bottom_action_visible = true;
                const auto &bounds = s_view.options.bounds;
                content.bottom_action_bounds = {bounds.x, bounds.y,
                    static_cast<uint16_t>(bounds.x + bounds.width),
                    static_cast<uint16_t>(bounds.y + bounds.height)};
            }
#endif
        } else {
            content.bottom_action_bounds = {kSetupOptionsBounds.x, kSetupOptionsBounds.y,
                static_cast<uint16_t>(kSetupOptionsBounds.x + kSetupOptionsBounds.width),
                static_cast<uint16_t>(kSetupOptionsBounds.y + kSetupOptionsBounds.height)};
        }
    } else if (s_route == Route::CodexChoice) {
        content.bounds = {kCodexChoiceConnectBounds.x, s_view.lines[0].bounds.y,
            static_cast<uint16_t>(kCodexChoiceConnectBounds.x + kCodexChoiceConnectBounds.width),
            static_cast<uint16_t>(kCodexChoiceSkipBounds.y + kCodexChoiceSkipBounds.height)};
        content.bottom_action_visible = false;
    } else if (s_route == Route::CodexReplace) {
        content.bottom_action_bounds = {153, 376, 313, 428};
    } else if (s_route == Route::CodexForget) {
        content.bounds = {73, 213, 393, 364};
        content.bottom_action_visible = false;
    } else if (content.bottom_action_visible && !choice) {
        const auto &bounds = s_view.action.bounds;
        content.bottom_action_bounds = {bounds.x, bounds.y,
            static_cast<uint16_t>(bounds.x + bounds.width), static_cast<uint16_t>(bounds.y + bounds.height)};
    }
    content.state = &s_view;
    content.revision = ++s_revision;
    content.control_revision = s_navigation_revision;
    content.visible_characters = content_characters;
    content.text_generation = s_text_generation;
    if (s_route == Route::DebugText) {
        // Full-screen dismissal belongs to the route owner, not an invisible control.
    } else if (s_route == Route::CodexChoice) {
        content.control_bounds[0] = kBackDamage;
        content.control_bounds[1] = content.bounds;
    } else if (uses_footer_action() && s_view.action_visible) {
        if (s_view.alternative_id != OnboardingAction::None) {
            content.control_bounds[0] = {73, 260, 227, 364};
        }
        if (has_codex_setup_parent() ||
            s_route == Route::SetupMenu || s_route == Route::CodexReplace || s_route == Route::CodexForget ||
            s_route == Route::Lost32 ||
            (kDeviceFirstSetup && s_route == Route::Invitation05) ||
            options_back_available()) {
            content.control_bounds[0] = kBackDamage;
        }
        content.control_bounds[1] = options_next_page_available() ? kNextDamage :
            choice && s_route != Route::SetupMenu ? DamageRect{239, 260, 393, 364} : content.bottom_action_bounds;
    } else {
        content.control_bounds[0] = kBackDamage;
        content.control_bounds[1] = kNextDamage;
    }
    if (onboarding_standalone_tutorial_active()) {
        content.control_bounds[0] = {};
        content.control_bounds[1] = content.bottom_action_bounds;
    }
    if (on_maintenance_page() && maintenance_pending()) {
        content.control_bounds[0] = {};
        content.control_bounds[1] = {};
        if (s_view.restart_mascot) content.bounds = {93, 148, 373, 382};
    }
    if (kDeviceFirstSetup && s_view.header_icon != CODY2D::ActionIcon::None) {
        const auto &icon = s_view.header_icon == CODY2D::ActionIcon::WifiOff ?
            kOfflineDisc : s_view.header_icon_bounds;
        // Connection and More behavior glyphs live under the title in the body slot.
        if (s_route != Route::ConnectCodex12 && s_route != Route::LookingForPc14 &&
            s_route != Route::MakeItYours10) {
            content.leading_caption_bounds = {icon.x, icon.y, static_cast<uint16_t>(icon.x + icon.width),
                static_cast<uint16_t>(icon.y + icon.height)};
        }
        if (s_route == Route::Invitation05) {
            content.bounds = {kGuideDownloadBounds.x, kGuideCaptionTop,
                static_cast<uint16_t>(kGuideDownloadBounds.x + kGuideDownloadBounds.width),
                static_cast<uint16_t>(kGuideDownloadBounds.y + kGuideDownloadBounds.height)};
            content.bottom_action_bounds = {kGuidePairBounds.x, kGuidePairBounds.y,
                static_cast<uint16_t>(kGuidePairBounds.x + kGuidePairBounds.width),
                static_cast<uint16_t>(kGuidePairBounds.y + kGuidePairBounds.height)};
            content.control_bounds[1] = content.bottom_action_bounds;
        } else if (s_route == Route::Install06) {
            content.bounds.top = 139;
            content.control_bounds[0] = kBackDamage;
        } else if (s_route == Route::Hello04) {
            // The saved SSID can occupy two full rows above Tap to pair.
            content.bounds = {83, 223, 383, kSingleActionBounds.y};
        }
    }
    if (kDeviceFirstSetup && s_route == Route::NetworkWait && !s_startup_network_passive) {
        // The animated Muse has its own display layer. These slots belong to the
        // offline caption and its actions even when there is no static header icon.
        content.bounds = {kOfflineSetupBounds.x, kOfflineHintTop,
            static_cast<uint16_t>(kOfflineSetupBounds.x + kOfflineSetupBounds.width),
            static_cast<uint16_t>(kOfflineSetupBounds.y + kOfflineSetupBounds.height)};
        content.bottom_action_bounds = {kOfflineLaterBounds.x, kOfflineLaterBounds.y,
            static_cast<uint16_t>(kOfflineLaterBounds.x + kOfflineLaterBounds.width),
            static_cast<uint16_t>(kOfflineLaterBounds.y + kOfflineLaterBounds.height)};
        content.control_bounds[0] = {kOfflineSetupBounds.x, kOfflineSetupBounds.y,
            content.bounds.right, content.bounds.bottom};
        content.control_bounds[1] = content.bottom_action_bounds;
    }
    if (kDeviceFirstSetup && s_route == Route::Online09) {
        // Both lines, including the changing sync status, must retire above Continue.
        content.bounds = {83, kWifiStatusDetailTop, 383, kSingleActionBounds.y};
    }
    if (s_route == Route::Failed08) content.bounds = {83, 260, 383, 340};
    if (s_first_run_guide && ((s_route == Route::Hello04 && s_first_run_intro != FirstRunIntro::None) ||
        (s_route == Route::Online09 && s_first_run_wifi_pending))) {
        // The greeting and confirmed result use the same avatar and caption
        // slots as the rest of the guide; controls remain in the footer.
        content.bounds = {83, 277, 383, kSingleActionBounds.y};
        if (s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect) {
            content.bottom_action_bounds = {kFooterBounds.x, kFooterBounds.y,
                static_cast<uint16_t>(kFooterBounds.x + kFooterBounds.width),
                static_cast<uint16_t>(kFooterBounds.y + kFooterBounds.height)};
            content.control_bounds[0] = kBackDamage;
            content.control_bounds[1] = {kFirstRunNetworkBounds.x, kFirstRunNetworkBounds.y,
                static_cast<uint16_t>(kFirstRunNetworkBounds.x + kFirstRunNetworkBounds.width),
                static_cast<uint16_t>(kFirstRunNetworkBounds.y + kFirstRunNetworkBounds.height)};
        }
    }
    if (s_view.startup_mascot) {
        content.bounds = {93, 130, 373, 382};
        content.bottom_action_visible = s_view.action_visible;
        content.bottom_action_bounds = {123, 390, 343, 434};
        content.control_bounds[0] = {};
        content.control_bounds[1] = content.bottom_action_bounds;
    }
    if (s_view.pc_portrait != PcPortrait::None) {
        content.bounds = {93, kPcPortraitBounds.y, 373, kSingleActionBounds.y};
    }
    if (kDeviceFirstSetup && s_route == Route::CodexReplace) {
        // All three open actions belong to the body; the lateral Back remains separate.
        content.bounds = {83, 174, 383, 392};
        content.bottom_action_visible = false;
        content.bottom_action_bounds = {};
        content.control_bounds[0] = kBackDamage;
        content.control_bounds[1] = {83, 302, 383, 392};
    }
    if (s_home_wifi_flow && (s_route == Route::Invitation05 || s_route == Route::Install06 || s_route == Route::Pairing07)) {
        content.bounds = s_view.wifi_menu ? kHomeMenuContent : DamageRect{73, 125, 393, 380};
        content.leading_caption_bounds = {};
        content.bottom_action_visible = false;
        content.bottom_action_bounds = {};
        content.control_bounds[0] = kBackDamage;
        content.control_bounds[1] = s_view.wifi_menu ? DamageRect{} : kNextDamage;
        if (s_view.wifi_menu) {
            const auto error = prepare_styled_title(scene.title.text, {73, 83, 320, 21}, content.heading, 3, true);
            if (error != ESP_OK) return error;
        }
    }
    if ((s_route == Route::Install06 || s_route == Route::Pairing07 ||
         (on_quick_guide() && s_options_page == OptionsPage::GuideProject)) && s_view.qr.side != 0) {
        content.bounds = {89, 128, 377, 416};
        content.leading_caption_bounds = {};
        content.bottom_action_visible = false;
        content.bottom_action_bounds = {};
        content.control_bounds[0] = kBackDamage;
        content.control_bounds[1] = {};
    }
    content.draw_rows = draw_content;
    if (is_codex_event_route(s_route)) {
        // The broad narrative/card region ends before the narrower bottom chord.
        content.bounds = {73, 196, 393, 380};
        if (s_view.pc_alert_detail) content.bounds.top = 191;
        content.control_bounds[0] = s_event_plan.back ? kBackDamage : DamageRect{};
        content.control_bounds[1] = {};
        content.bottom_action_bounds = {};
        content.bottom_action_visible = false;
        if (s_view.event_choice_count != 0) {
            // Full-width rows end inside the safe square; the narrow footer hint
            // is independently measured against the lower circular chord.
            content.bounds.bottom = 388;
            content.bottom_action_visible = true;
            content.bottom_action_bounds = {99, 394, 367, 419};
        } else if (s_view.action_visible) {
            content.bounds.bottom = kSingleActionBounds.y;
            content.bottom_action_visible = true;
            content.bottom_action_bounds = {113, 352, 353, 424};
        }
        if (s_route == Route::DecisionQueue || s_route == Route::DecisionChoices27 || s_route == Route::DecisionConfirm27 ||
            s_route == Route::CheckFailures24) {
            content.control_bounds[0] = kBackDamage;
        }
        if (s_route == Route::DecisionConfirm27) {
            content.bounds.top = event_presentation::kReviewPanel.y;
        }
        content.control_bounds[1] = content.bottom_action_bounds;
        if (s_event_plan.back) content.control_bounds[0] = kBackDamage;
    }
    if (s_route == Route::MakeItYours10) {
        // Peer pages can swipe. Damage the lateral slot when their Back affordance changes.
        content.control_bounds[0] = options_back_available() && !maintenance_pending()
            ? kBackDamage : DamageRect{};
        content.control_bounds[1] = content.bottom_action_bounds;
    }
    if (content.control_bounds[1].left == 396 && content.control_bounds[1].top == 203 &&
        content.control_bounds[1].right == 456 && content.control_bounds[1].bottom == 263) {
        content.control_bounds[1] = {};
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (onboarding_theme_grid_active()) content.bounds = kThemeGridBounds;
    if (onboarding_muse_greeting_active()) {
        content.bounds = {83, 365, 383, 402};
        content.control_bounds[0] = {};
        content.control_bounds[1] = {};
    }
#endif
    return set_scene_content(scene, content);
}

#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
// wifi: Canonical station snapshot with up to 32 SSID bytes and a terminator.
// Returns the original name or a printable explanation when Cody cannot display it.
const char *pairing_debug_ssid(const LUNASHELL::WifiSnapshot &wifi)
{
    if (wifi.ssid[0] == '\0') {
        return "SSID unavailable";
    }
    for (const unsigned char byte : wifi.ssid) {
        if (byte == 0) {
            return wifi.ssid;
        }
        if (byte < 0x20 || byte > 0x7E) {
            return "SSID not printable in ASCII";
        }
    }
    return "SSID unavailable";
}

// observation: One coherent canonical Wi-Fi/BLE/pairing snapshot after successful handoff.
// scene: Receives the pairing diagnostics and six immutable text rows.
// Exception: Rejects missing IP/BLE identity, truncation and layout errors.
esp_err_t enter_pairing_debug(const LUNASHELL::ConnectivityObservation &observation, SceneFrame &scene)
{
    const auto &wifi = observation.radios.wifi;
    const auto &ble = observation.radios.ble;
    if (wifi.ip_address[0] == '\0' || ble.device_name[0] == '\0') {
        ESP_LOGE(kTag, "Pairing debug rejected incomplete identities (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    const SceneDefinition *definition = nullptr;
    esp_err_t error = find_scene(SceneId::DebugText, definition);
    SceneFrame prepared;
    if (error == ESP_OK) {
        error = begin_scene(*definition, prepared);
    }
    if (error != ESP_OK) {
        return error;
    }
    wipe(&s_view, sizeof(s_view));
    s_swipe_active = false;
    ++s_navigation_revision;
    ++s_text_generation;
    s_route = Route::DebugText;
    s_view.line_count = kPairingDebugLineCount;
    error = format_debug_line(s_view.debug_text[0], kDebugLineBytes,
        "1. %s", "Wi-Fi connected");
    if (error == ESP_OK) {
        // The numbered row fits all 32 printable SSID bytes at the native font advance.
        error = format_debug_line(s_view.debug_text[1], kDebugLineBytes,
            "2. %s", pairing_debug_ssid(wifi));
    }
    if (error == ESP_OK) {
        error = format_debug_line(s_view.debug_text[2], kDebugLineBytes,
            "3. IP obtained: `%s`", wifi.ip_address);
    }
    if (error == ESP_OK) {
        error = format_debug_line(s_view.debug_text[3], kDebugLineBytes,
            "4. `%s`", "Provisioning stopped");
    }
    if (error == ESP_OK) {
        error = format_debug_line(s_view.debug_text[4], kDebugLineBytes,
            "5. Entered `%s` screen", "online");
    }
    if (error == ESP_OK) {
        error = format_debug_line(s_view.debug_text[5], kDebugLineBytes,
            "6. BLE ready: `%s`", ble.device_name);
    }
    for (uint8_t index = 0; error == ESP_OK && index < s_view.line_count; ++index) {
        error = prepare_debug_caption(s_view.debug_text[index],
            static_cast<uint16_t>(132U + index * 38U), s_view.lines[index]);
    }
    if (error == ESP_OK) {
        error = attach_content(prepared);
    }
    if (error != ESP_OK) {
        return error;
    }
    // A hidden route must not charge its elapsed time to the Home marquee on return.
    s_command_hints.sampled_us = -1;
    scene = prepared;
    ESP_LOGI(kTag, "Reusable debug-text route entered after pairing handoff");
    return ESP_OK;
}
#endif

// visible: Whether the selected-chat presentation can request new semantic cues.
// Exception: Logs optional owner failures without replacing their canonical result.
void set_companion_audio_visible(bool visible)
{
#if defined(CODY_DEVICE_UI_ONLY)
    // Device effects belong to the model. Opening Options must not mute notifications.
    (void)visible;
#else
    if (!visible) {
        s_question_audio_schedule.last_attempt_at_us = -1;
    }
    const esp_err_t error = set_codex_audio_suspended(!visible);
    if (error != ESP_OK) {
        // Audio is optional at this UI orchestration boundary. Its acquisition
        // owner retains the real failure in the canonical playback snapshot.
        ESP_LOGE(kTag, "Optional CCP audio visibility failed (%s)", esp_err_to_name(error));
    }
#endif
}

// previous: Previously presented route, used to recognize real connection recovery.
// destination: Newly accepted presentation; unavailable activity never creates a work cue.
// phase: Authenticated semantic phase from the canonical snapshot.
// chat_id: Bounded authenticated chat identity, used only to suppress duplicate cues.
void notify_companion_transition(Route previous, Route destination,
                                 LUNASHELL::CodexActivityState phase, const char *chat_id)
{
#if defined(CODY_DEVICE_UI_ONLY)
    // The model consumes connection events once, independently of navigation.
    (void)previous;
    (void)destination;
    (void)phase;
    (void)chat_id;
#else
    using Activity = LUNASHELL::CodexActivityState;
    CodexAudioCue cue = CodexAudioCue::None;
    if (destination == Route::Lost32) {
        cue = previous == Route::Lost32 ? CodexAudioCue::None : CodexAudioCue::ConnectionLost;
    } else if (previous == Route::Lost32) {
        cue = CodexAudioCue::ConnectionRestored;
    } else if (destination != Route::ActivityUnavailable && destination != Route::CompanionIdle16) {
        if (phase == s_last_audio_phase && std::strcmp(chat_id, s_last_audio_chat) == 0) {
            return;
        }
        switch (phase) {
        case Activity::Working: cue = CodexAudioCue::Working; break;
        case Activity::Editing: cue = CodexAudioCue::Editing; break;
        case Activity::Running: cue = CodexAudioCue::Running; break;
        case Activity::Paused: cue = CodexAudioCue::Paused; break;
        case Activity::Interrupted: cue = CodexAudioCue::Interrupted; break;
        case Activity::Ended: cue = CodexAudioCue::SessionEnded; break;
        case Activity::None:
        case Activity::Active:
        case Activity::ResponseReady: // The authenticated ReplyReady event owns its sound.
        case Activity::Unavailable:
            break;
        }
    }
    if (destination != Route::Lost32 && destination != Route::ActivityUnavailable) {
        s_last_audio_phase = phase;
        std::memcpy(s_last_audio_chat, chat_id, sizeof(s_last_audio_chat));
    }
    if (cue == CodexAudioCue::None) {
        return;
    }
    CodexAudioStatus status{};
    const esp_err_t error = notify_codex_audio(cue, status);
    if (error != ESP_OK) {
        // The audio component publishes its failure; a missed optional sound
        // must not prevent the user from seeing the original chat state.
        ESP_LOGE(kTag, "Optional CCP transition audio failed: cue=%u (%s)",
            static_cast<unsigned>(cue), esp_err_to_name(error));
    }
#endif
}

// No parameters: resolve the active Options page title from its presentation state.
// Exception: None. All headings have static storage.
const char *options_title()
{
    if (s_preference_error != ESP_OK) return "Save failed";
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::SynthVoice) return "Local voice";
    if (s_options_page == OptionsPage::DisplayRings) return "Display";
    if (onboarding_standalone_tutorial_active()) {
        const auto index = tutorial_index(s_options_page);
        if (index < kTutorialCount) return kTutorial[index].title;
    } else if (on_quick_guide()) {
        if (const auto *heading = standalone_guide_title(s_options_page)) return heading;
    }
    if (s_command_pending && s_command.work == Work::SavePreference &&
        s_command.preference == PreferenceId::CharacterTheme) return "Applying theme...";
#endif
    if (s_options_page == OptionsPage::QuietEdit) return s_quiet_draft.editing_start ? "Start time" : "End time";
    if (s_options_page == OptionsPage::RestartConfirm && s_restart_error != ESP_OK) return "Restart failed";
    if (!kDeviceFirstSetup && s_options_page == OptionsPage::Menu) return "Options 1/2";
    if (!kDeviceFirstSetup && s_options_page == OptionsPage::MenuMore) return "Options 2/2";
    const auto *definition = options_page_definition(s_options_page);
    return definition != nullptr ? definition->title : "Options";
}

// scene: Existing route frame receiving a pure guide presentation.
// Exception: Returns original catalog, caption or footer errors; QR encoding remains owner-controlled.
esp_err_t prepare_quick_guide_content(SceneFrame &scene)
{
    bool qr_available = false;
#if defined(CODY_DEVICE_UI_ONLY)
    qr_available = s_about_project_error == ESP_OK;
#endif
    auto &guide = s_guide_presentation;
    const auto error = prepare_guide_presentation(s_options_page, s_first_run_guide || onboarding_standalone_tutorial_active(),
        qr_available, s_guide_save_error, guide);
    if (error != ESP_OK) return error;
    s_view.menu_page = guide.position;
    if (onboarding_standalone_tutorial_active()) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        s_view.menu_page_count = kTutorialCount;
#endif
    } else {
        s_view.menu_page_count = kOnboardingTourPages;
#if !CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD && !CONFIG_LUNA_SHELL_CODY_STANDALONE
        --s_view.menu_page_count;
        if (s_view.menu_page > 3) --s_view.menu_page;
#endif
    }
    s_view.button_illustration = guide.button_illustration;
    if (guide.title_color != 0) scene.title.color = guide.title_color;
    s_view.line_count = guide.line_count;
    for (uint8_t i = 0; i < guide.line_count; ++i) {
        s_view.lines[i] = guide.lines[i];
        s_view.instant_lines[i] = true;
    }
#if defined(CODY_DEVICE_UI_ONLY)
    if (guide.project_qr) { s_view.qr = s_about_project_qr; s_view.qr_bounds = kLargeQrBounds; }
#endif
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (guide.footer == GuideFooter::Done) {
        // Keep the single exit above the page marks. The tilt vector owns y=400..425.
        auto &close = s_view.preferences[0];
        close = {};
        close.action = OnboardingAction::BackToSettings;
        const auto caption_error = UI::prepare_choice(close.control, Typography::system(), "Close guide",
            {137, 310, 192, 48}, standalone_ui_accent(), true, !s_command_pending);
        if (caption_error != ESP_OK) return caption_error;
        s_view.preference_count = 1;
        return prepare_action(OnboardingAction::None, false);
    }
#endif
    const auto footer = guide.footer == GuideFooter::Skip ? OnboardingAction::SkipTour :
        guide.footer == GuideFooter::Continue ?
            (s_first_run_guide ? OnboardingAction::Continue : OnboardingAction::BackToSettings) :
        guide.footer == GuideFooter::Done ? OnboardingAction::Done : OnboardingAction::None;
    auto action_error = prepare_action(footer, footer != OnboardingAction::None && !s_command_pending);
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (action_error != ESP_OK || s_options_page != OptionsPage::GuideThanks) return action_error;
    auto &replay = s_view.preferences[0];
    replay = {};
    replay.action = OnboardingAction::ReplayTutorial;
    CODY2D::TextLine unused{};
    action_error = prepare_button(replay.action, "Replay tutorial", {123, 330, 220, 42},
        !s_command_pending, false, replay.control, unused);
    if (action_error == ESP_OK) {
        UI::style_themed_button(replay.control, onboarding_button_tone(replay.action), standalone_ui_accent());
        s_view.preference_count = 1;
    }
#endif
    return action_error;
}

// top: Logical top of the retry row, below the current error message.
// Exception: Returns the original control or caption preparation error.
esp_err_t append_retry_row(uint16_t top)
{
    if (s_view.preference_count >= kPreferencesPerPage) return ESP_ERR_INVALID_SIZE;
    auto &row = s_view.preferences[s_view.preference_count];
    row = {};
    row.action = OnboardingAction::Retry;
    CODY2D::TextLine unused{};
    const CODY2D::Rect bounds{kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight};
    auto error = prepare_button(row.action, nullptr, bounds, !s_command_pending, false, row.control, unused);
    if (error == ESP_OK) {
        row.control.icon = CODY2D::ActionIcon::Retry;
        row.control.icon_color = Theme::accent_warm;
        row.control.icon_center = {static_cast<int16_t>(bounds.x + 18U),
            static_cast<int16_t>(bounds.y + bounds.height / 2U)};
        const auto &font = Typography::system();
        error = CODY2D::prepare_text_line(font, {"Try again", 9},
            {static_cast<int16_t>(bounds.x + 48U),
             static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2U)},
            kPairingTitle, row.control.caption);
    }
    if (error == ESP_OK) ++s_view.preference_count;
    return error;
}

// scene: Display-owned maintenance frame, including the restart heading placement.
// Exception: Returns the original native caption or action layout error.
esp_err_t prepare_maintenance_content(SceneFrame &scene)
{
    if (s_options_page == OptionsPage::RestartPending) {
        // Both text roles share the circular display's center, above the existing farewell pose.
        scene.title.origin.y = 104;
        scene.title.bounds.y = 104;
        auto error = UI::prepare_text(HomeFonts::small_font, "Please wait", {93, 148, 280, 28},
            Theme::text_subtitle, s_view.lines[0], 31);
        if (error != ESP_OK) return error;
        s_view.line_count = 1;
        s_view.instant_lines[0] = true;
        refresh_wifi_mascot_theme();
        reset_muse_animation(0);
        s_restart_mascot_started_us = esp_timer_get_time();
        error = compose_restart_mascot(0, scene.definition->background_rgb565);
        if (error != ESP_OK) return error;
        s_view.restart_mascot = true;
        return prepare_action(OnboardingAction::None, false);
    }
    if (s_options_page == OptionsPage::RestartConfirm && s_restart_error != ESP_OK) {
        auto error = set_scene_title(scene, {"Restart failed", 14});
        // Keep one line between Muse's failure pose and the first action.
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        const bool setup_pending = s_birth_intro_scheduled;
#else
        constexpr bool setup_pending = false;
#endif
        std::snprintf(s_view.error_text, sizeof(s_view.error_text),
            setup_pending ? "Setup on next boot (0x%lx)" : "Error: 0x%lx", static_cast<unsigned long>(s_restart_error));
        if (error == ESP_OK) error = UI::prepare_text(Typography::secondary(), s_view.error_text,
            {93, 232, 280, 26}, Theme::text_bright, s_view.lines[0], sizeof(s_view.error_text) - 1U);
        s_view.line_count = 1;
        s_view.instant_lines[0] = true;
        const OnboardingAction actions[]{OnboardingAction::Cancel, OnboardingAction::ConfirmRestart};
        const char *labels[]{setup_pending ? "Later" : "Cancel", "Retry restart"};
        for (size_t i = 0; i < 2 && error == ESP_OK; ++i) {
            auto &row = s_view.preferences[i];
            row = {};
            row.action = actions[i];
            CODY2D::TextLine unused{};
            error = prepare_button(row.action, labels[i], {93, static_cast<uint16_t>(264 + i * 58), 280, 56},
                !s_command_pending, false, row.control, unused, i == 0 ? CODY2D::ActionIcon::Close : CODY2D::ActionIcon::Retry);
            if (error == ESP_OK) {
                UI::style_themed_button(row.control, onboarding_button_tone(row.action), standalone_ui_accent());
                ++s_view.preference_count;
            }
        }
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    const bool restart = s_options_page == OptionsPage::RestartConfirm;
    if (restart || s_options_page == OptionsPage::ResetConfirm) {
        const char *instructions[] = {
            restart ? "Keeps Wi-Fi/settings" : "Clear Wi-Fi, Codex",
            restart ? "Restart Cody" : "link and preferences.",
            restart ? nullptr : "Restart with defaults",
        };
        for (const char *line : instructions) {
            if (line == nullptr) continue;
            const uint16_t top = 155 + 29 * s_view.line_count;
            const auto error = prepare_caption(line, top, s_view.lines[s_view.line_count]);
            if (error != ESP_OK) {
                return error;
            }
            ++s_view.line_count;
        }
        const OnboardingAction actions[]{OnboardingAction::Cancel,
            restart ? OnboardingAction::ConfirmRestart : OnboardingAction::ConfirmFactoryReset};
        const char *labels[]{"Cancel", restart ? "Restart device" : "Factory reset"};
        const CODY2D::Rect bounds[]{kResetCancelBounds, kResetConfirmBounds};
        for (size_t index = 0; index < std::size(actions); ++index) {
            auto &row = s_view.preferences[index];
            row = {};
            row.action = actions[index];
            CODY2D::TextLine unused{};
            auto error = prepare_button(row.action, labels[index], bounds[index], true, false, row.control, unused);
            if (error == ESP_OK) {
                row.control.icon = index == 0 ? CODY2D::ActionIcon::Close : CODY2D::ActionIcon::Check;
                row.control.icon_color = index == 0 ? kPairingCaption :
                    restart ? Theme::accent_cyan : Theme::accent_error_icon;
                row.control.icon_center = {static_cast<int16_t>(bounds[index].x + 18U),
                    static_cast<int16_t>(bounds[index].y + bounds[index].height / 2U)};
                error = CODY2D::prepare_text_line(SceneData::body_font,
                    {labels[index], static_cast<uint16_t>(std::strlen(labels[index]))},
                    {static_cast<int16_t>(bounds[index].x + 48U),
                     static_cast<int16_t>(bounds[index].y + (bounds[index].height - SceneData::body_font.height) / 2U)},
                    kPairingTitle, row.control.caption);
            }
            if (error != ESP_OK) return error;
            UI::style_themed_button(row.control, onboarding_button_tone(row.action), standalone_ui_accent());
            ++s_view.preference_count;
        }
        return prepare_action(OnboardingAction::None, false);
    }
    const bool pending = maintenance_pending();
    const auto error_status = s_options_page == OptionsPage::RestartPending ? ESP_OK : s_factory_reset_error;
    const char *message = pending ? "Please wait" : "Restart did not occur";
    if (pending && error_status != ESP_OK) {
        message = "Status unavailable";
    }
    esp_err_t error = prepare_caption(message, pending ? 155 : 260, s_view.lines[0]);
    if (error != ESP_OK) {
        return error;
    }
    s_view.line_count = 1;
    if (error_status != ESP_OK) {
        std::snprintf(s_view.error_text, sizeof(s_view.error_text), "Error: 0x%lx",
            static_cast<unsigned long>(error_status));
        error = prepare_caption(s_view.error_text, pending ? 184 : 286, s_view.lines[1]);
        if (error != ESP_OK) {
            return error;
        }
        s_view.line_count = 2;
    }
    if (!pending) {
        error = append_retry_row(330);
        if (error != ESP_OK) return error;
    }
    return prepare_action(OnboardingAction::None, false);
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
enum class GreetingAudioPolicy : uint8_t { Ready, Quiet, TimeUnknown, SettingsUnknown, VolumeOff, VoiceOff };
GreetingAudioPolicy s_presented_greeting_audio = GreetingAudioPolicy::SettingsUnknown;

// view: Current local clock policy and applied speaker volume from the snapshot owner.
GreetingAudioPolicy greeting_audio_policy(const SettingsView &view)
{
    if (view.clock_error != ESP_OK) return GreetingAudioPolicy::SettingsUnknown;
    switch (LUNASHELL::clock_cue_policy(view.clock)) {
    case LUNASHELL::ClockCuePolicy::QuietHours: return GreetingAudioPolicy::Quiet;
    case LUNASHELL::ClockCuePolicy::TimeUnavailable: return GreetingAudioPolicy::TimeUnknown;
    case LUNASHELL::ClockCuePolicy::SettingsUnavailable: return GreetingAudioPolicy::SettingsUnknown;
    case LUNASHELL::ClockCuePolicy::Allowed: break;
    }
    const auto volume = project_settings_preference(PreferenceId::PlaybackVolume, view);
    const auto voice = project_settings_preference(PreferenceId::LocalVoiceLevel, view);
    if (!volume.available || !voice.available || !project_settings_preference(PreferenceId::SpeechRate, view).available)
        return GreetingAudioPolicy::SettingsUnknown;
    if (!voice.value) return GreetingAudioPolicy::VoiceOff;
    return volume.value == 0 ? GreetingAudioPolicy::VolumeOff : GreetingAudioPolicy::Ready;
}
#endif

// observation: New bounded settings capture; compare with the values actually shown.
bool options_presentation_changed(const SettingsView &observation)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::SynthVoice && greeting_audio_policy(observation) != s_presented_greeting_audio)
        return true;
#endif
    if (s_options_page == OptionsPage::QuietHours || s_options_page == OptionsPage::QuietEdit)
        return !same_quiet_hours_presentation(s_presented_quiet, project_quiet_hours(observation));
    for (uint8_t index = 0; index < s_view.preference_count; ++index) {
        const auto &row = s_view.preferences[index];
        if (row.action != OnboardingAction::None) continue;
        if (!same_preference_presentation(row.presented, project_settings_preference(row.identity, observation))) return true;
    }
    return false;
}

// page: Visible Options page, whose sources are captured once before preparation or refresh.
SettingsDomains options_settings_domains(OptionsPage page)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (page == OptionsPage::SynthVoice)
        return settings_domain(SettingsDomain::Clock) | settings_domain(SettingsDomain::Options) |
            settings_domain(SettingsDomain::Mix);
    if (page == OptionsPage::SoundOptions)
        return settings_domain(SettingsDomain::Options) | settings_domain(SettingsDomain::Mix);
    if (page == OptionsPage::VoiceMix || page == OptionsPage::EffectsMix || page == OptionsPage::ListenFilters)
        return settings_domain(SettingsDomain::Mix);
    if (page == OptionsPage::Time)
        return settings_domain(SettingsDomain::Clock) | settings_domain(SettingsDomain::Options);
#endif
    if (page == OptionsPage::QuietHours || page == OptionsPage::QuietEdit) return settings_domain(SettingsDomain::Clock);
    if (page == OptionsPage::IdleOptions) return settings_domain(SettingsDomain::Idle) |
        settings_domain(SettingsDomain::Events) | settings_domain(SettingsDomain::Parallax);
    if (page == OptionsPage::ThemesFirst || page == OptionsPage::ThemesSecond) return settings_domain(SettingsDomain::Theme);
    return settings_domain(SettingsDomain::Options);
}

struct MenuAppearance {
    CODY2D::ActionIcon icon;
    uint16_t color;
};

// action: Stable Options destination, independent of its current page or label.
MenuAppearance menu_appearance(OnboardingAction action)
{
    using Icon = CODY2D::ActionIcon;
    switch (action) {
    case OnboardingAction::NetworkSetup: return {Icon::Wifi, Theme::secondary_default};
    case OnboardingAction::Connections: return {Icon::Link, Theme::primary_muted};
    case OnboardingAction::CodexStatistics: return {Icon::Statistics, Theme::secondary_default};
    case OnboardingAction::AudioLevels: return {Icon::Microphone, Theme::accent_cyan};
    case OnboardingAction::DisplayOptions: return {Icon::Orientation, Theme::accent_warm};
    case OnboardingAction::BehaviorOptions: return {Icon::Motion, Theme::primary_muted};
    case OnboardingAction::RestartDevice: return {Icon::Retry, Theme::accent_cyan};
    case OnboardingAction::FactoryReset: return {Icon::Close, Theme::accent_error_icon};
    case OnboardingAction::QuickGuide: return {Icon::PlanEducation, Theme::secondary_default};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case OnboardingAction::OpenSetupReset: return {Icon::Retry, Theme::secondary_default};
    case OnboardingAction::ReplayTour: return {Icon::PlanEducation, Theme::secondary_default};
    case OnboardingAction::WebSetup: return {Icon::Link, Theme::accent_cyan};
    case OnboardingAction::PersonalizeMuse: return {Icon::Gear, Theme::accent_warm};
#endif
    case OnboardingAction::OpenAbout: return {Icon::PlanAccount, Theme::primary_muted};
    case OnboardingAction::ThirdParty: return {Icon::PlanPro, Theme::accent_cyan};
    case OnboardingAction::Prices: return {Icon::Statistics, Theme::accent_cyan};
    case OnboardingAction::CodyOptions: return {Icon::PlanAccount, Theme::primary_muted};
    case OnboardingAction::CharacterThemes: return {Icon::PlanPro, Theme::accent_cyan};
    case OnboardingAction::MoreDisplay: return {Icon::Orientation, Theme::accent_cyan};
    case OnboardingAction::MoreBehavior: return {Icon::Motion, Theme::primary_muted};
    case OnboardingAction::MoreBehaviorSettings: return {Icon::Motion, Theme::primary_muted};
    case OnboardingAction::OpenTime:
    case OnboardingAction::Alarms: return {Icon::Clock, Theme::accent_warm};
    case OnboardingAction::IdleOptions: return {Icon::Clock, Theme::accent_cyan};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case OnboardingAction::PowerOptions: return {Icon::Motion, Theme::accent_warm};
    case OnboardingAction::OpenAudio: return {Icon::Sound, Theme::accent_warm};
    case OnboardingAction::OpenMixer: return {Icon::Statistics, Theme::secondary_default};
    case OnboardingAction::OpenSounds: return {Icon::Clock, Theme::primary_muted};
#endif
    case OnboardingAction::QuietHours: return {Icon::Clock, Theme::accent_warm};
    case OnboardingAction::SynthOptions: return {Icon::Sound, Theme::accent_warm};
    case OnboardingAction::TestSynthVoice: return {Icon::Sound, Theme::accent_warm};
    case OnboardingAction::ScheduleBirthIntro: return {Icon::Retry, Theme::secondary_default};
    default: return {Icon::None, kPairingCaption};
    }
}

// label: Complete destination title.
// appearance: Semantic icon and color.
// control: Receives the flat row and its shared raster/touch rectangle.
// detail: Cleared; destination labels occupy a single line.
// storage: Display-owned caption buffer retained until frame retirement.
// Exception: Returns the original glyph or label-layout error.
esp_err_t prepare_menu_row(const char *label, const MenuAppearance &appearance,
    CODY2D::CapsuleControl &control, CODY2D::TextLine &detail, char (&storage)[48])
{
    detail = {};
    const auto accent = standalone_ui_accent();
    FlatMenuRow::prepare_icon(control, appearance.icon, accent ? accent : appearance.color);
    return FlatMenuRow::prepare_title(control, Typography::system(), label, storage, sizeof(storage), false);
}

// action: Stable destination or explicit settings action.
// enabled: Whether a complete released touch may activate this row.
// Exception: Preserves the original action-label and row-layout errors.
esp_err_t append_options_action(OnboardingAction action, bool enabled)
{
    if (s_view.preference_count >= kPreferencesPerPage) return ESP_ERR_INVALID_SIZE;
    auto &target = s_view.preferences[s_view.preference_count];
    target = {};
    target.action = action;
    const auto top = static_cast<uint16_t>(kPreferenceTop + s_view.preference_count * kPreferenceStep);
    const char *label = nullptr;
    auto error = action_label(action, label);
    CODY2D::TextLine unused{};
    if (error == ESP_OK) error = prepare_button(action, kDeviceFirstSetup ? nullptr : label,
        {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight}, enabled, false, target.control, unused);
    if (error == ESP_OK) error = prepare_menu_row(label, menu_appearance(action), target.control, target.value, target.label_text);
    if (error == ESP_OK) ++s_view.preference_count;
    return error;
}

// minute: Validated local minute in the day.
// value: Receives a terminated HH:MM label.
void format_quiet_time(uint16_t minute, char (&value)[6])
{
    const auto hour = minute / 60U;
    const auto within_hour = minute % 60U;
    value[0] = static_cast<char>('0' + hour / 10U);
    value[1] = static_cast<char>('0' + hour % 10U);
    value[2] = ':';
    value[3] = static_cast<char>('0' + within_hour / 10U);
    value[4] = static_cast<char>('0' + within_hour % 10U);
    value[5] = '\0';
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// row: Display-owned controls with enabled state and row bounds already assigned.
// label: Retained name.
// text: Formatted value.
// down: The lower value is available.
// up: The higher value is available.
// Exception: Preserves native text layout failures.
esp_err_t prepare_adjustment_row(PreferenceControl &row, const char *label, const char *text, bool down, bool up)
{
    auto &control = row.control;
    const auto top = control.bounds.y;
    constexpr uint16_t inset = 56;
    auto error = UI::prepare_text(Typography::system(), label,
        {kPreferenceLeft + inset, top, kPreferenceWidth - 2 * inset, 28},
        Theme::text_bright, control.caption, 14);
    const auto accent = standalone_ui_accent();
    if (error == ESP_OK) error = UI::prepare_text(Typography::secondary(), text,
        {kPreferenceLeft + inset, static_cast<uint16_t>(top + 26U), kPreferenceWidth - 2 * inset, 24},
        CODY2D::blend_rgb565(UI::ElectricBlue::ink, accent, 72), row.value, 11);
    for (unsigned i = 0; i < 2; ++i) {
        const auto x = static_cast<uint16_t>(kPreferenceLeft + i * (kPreferenceWidth - 50U));
        row.adjust[i] = UI::adjustment_button({x, static_cast<uint16_t>(top + 2U), 50, 50},
            accent, control.enabled && (i ? up : down));
    }
    return error;
}
#endif

// action: Stable local quiet-hours control.
// value: Two-digit editor component or short status copied into display-owned storage.
// enabled: Whether the row admits a released touch.
// Exception: Returns the original control or text preparation error.
esp_err_t append_quiet_row(OnboardingAction action, const char *value, bool enabled)
{
    if (s_view.preference_count >= kPreferencesPerPage) return ESP_ERR_INVALID_SIZE;
    auto &row = s_view.preferences[s_view.preference_count];
    row = {};
    row.action = action;
    const auto top = static_cast<uint16_t>(kPreferenceTop + s_view.preference_count * kPreferenceStep);
    const char *label = nullptr;
    auto error = action_label(action, label);
    CODY2D::TextLine unused{};
    if (error == ESP_OK) error = prepare_button(action, kDeviceFirstSetup ? nullptr : label,
        {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight}, enabled, false, row.control, unused);
    if (error != ESP_OK) return error;
    FlatMenuRow::prepare_icon(row.control, CODY2D::ActionIcon::Clock, Theme::accent_warm);
    const auto value_color = enabled ? Theme::secondary_default : kPairingCaption;
    if (action == OnboardingAction::QuietHour || action == OnboardingAction::QuietMinute) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        std::snprintf(row.value_text, sizeof(row.value_text), "%s", value);
        error = prepare_adjustment_row(row, label, row.value_text, true, true);
#else
        // Fixed-width signs flank the value in the same halves that receive the touch.
        std::snprintf(row.label_text, sizeof(row.label_text), "-     %s     +", value);
        error = UI::prepare_text(Typography::system(), label,
            {kPreferenceLeft, top, kPreferenceWidth, Typography::system().height},
            kPairingTitle, row.control.caption, 6);
        if (error == ESP_OK) error = UI::prepare_text(SceneData::body_font, row.label_text,
            {kPreferenceLeft, static_cast<uint16_t>(top + 26U), kPreferenceWidth, SceneData::body_font.height},
            value_color, row.value, sizeof(row.label_text) - 1U);
#endif
    } else {
        error = FlatMenuRow::prepare_title(row.control, Typography::system(), label,
            row.label_text, sizeof(row.label_text), true);
        std::snprintf(row.value_text, sizeof(row.value_text), "%s", value);
        if (error == ESP_OK) error = FlatMenuRow::prepare_detail(row.control, Typography::secondary(),
            row.value_text, value_color, row.value);
    }
    if (error == ESP_OK) ++s_view.preference_count;
    return error;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// row: Display-owned projection including bounded storage for numeric text.
// label: Immutable short setting name.
// top: Y origin shared with the actual touch row.
// Exception: Returns the original text or button preparation failure.
esp_err_t prepare_mix_row(PreferenceControl &row, const char *label, uint16_t top)
{
    static constexpr const char *choices[][4]{
        {"Off", "2x max", "4x max", "8x max"},
        {"Off", "80 Hz", "120 Hz", "180 Hz"},
        {"Off", "+2 dB", "+4 dB", "+6 dB"},
        {"Off", "6 kHz", "4.5 kHz", "3.2 kHz"},
    };
    const auto id = row.identity;
    const auto value = row.presented.value;
    const char *text = "N/A";
    if (row.presented.available) {
        if (id >= PreferenceId::ListenBoost && id <= PreferenceId::ListenHighCut) {
            text = choices[audio_mix_index(id) - audio_mix_index(PreferenceId::ListenBoost)][value];
        } else {
            const char *unit = id == PreferenceId::SpeechRate ? " wpm" :
                id == PreferenceId::SpeechPitch || id == PreferenceId::SpeechRange ? "" : "%";
            std::snprintf(row.value_text, sizeof(row.value_text), "%u%s", static_cast<unsigned>(value), unit);
            text = row.value_text;
        }
    }
    auto &control = row.control;
    control.bounds = {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight};
    control.enabled = row.presented.available && !s_command_pending;
    return prepare_adjustment_row(row, label, text, value > audio_mix_min(id), value < audio_mix_max(id));
}
#endif

// scene: Screen 10 receiving actual canonical values or a visible write failure.
// captured: Optional observation already read by this update; avoids a second snapshot lock/copy.
// Exception: Returns the original snapshot or text preparation failure.
esp_err_t prepare_options_content(SceneFrame &scene,
                                  const SettingsView *captured = nullptr)
{
    s_options_failure_visible = false;
    s_view.line_count = 0;
    s_view.button_illustration = false;
    s_view.restart_mascot = false;
    wipe(&s_view.qr, sizeof(s_view.qr));
    s_view.qr_bounds = {};
    s_view.preference_count = 0;
    s_view.menu_page = 0;
    s_view.menu_page_count = 3;
    if (kDeviceFirstSetup) {
        if (s_options_page == OptionsPage::Display || s_options_page == OptionsPage::Behavior) s_view.menu_page = 1;
        if (s_options_page == OptionsPage::DisplayRings || s_options_page == OptionsPage::BehaviorMore) s_view.menu_page = 2;
        if (s_options_page == OptionsPage::Time || s_options_page == OptionsPage::BehaviorMoreSettings) s_view.menu_page = 3;
        if (s_options_page == OptionsPage::ThemesFirst || s_options_page == OptionsPage::ThemesSecond) {
            s_view.menu_page = s_options_page == OptionsPage::ThemesFirst ? 1 : 2;
            s_view.menu_page_count = 2;
        }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (s_options_page == OptionsPage::DisplayRings) s_view.menu_page = 0;
#endif
    }
    s_view.header_icon = CODY2D::ActionIcon::None;
    s_view.header_icon_bounds = {};
    s_view.header_icon_color = 0;
    std::fill_n(s_view.instant_lines, kContentLineCapacity, false);
    const char *title = options_title();
    const uint16_t title_length = static_cast<uint16_t>(std::strlen(title));
    esp_err_t error = ESP_OK;
    if (scene.title.text.length != title_length ||
        std::memcmp(scene.title.text.characters, title, title_length) != 0) {
        ++s_text_generation;
        error = set_scene_title(scene, {title, title_length});
    }
    if (error != ESP_OK) {
        return error;
    }
    scene.title.color = scene.definition->title_color;
    if (on_maintenance_page()) {
        s_options_failure_visible = s_options_page == OptionsPage::ResetFailed ||
            (s_options_page == OptionsPage::RestartConfirm && s_restart_error != ESP_OK);
        return prepare_maintenance_content(scene);
    }
    if (on_quick_guide()) {
        return prepare_quick_guide_content(scene);
    }
    if (s_preference_error != ESP_OK) {
        s_options_failure_visible = true;
        std::snprintf(s_view.error_text, sizeof(s_view.error_text), "Error: 0x%lx",
            static_cast<unsigned long>(s_preference_error));
        error = set_scene_title(scene, {"Could not save", 14});
        if (error == ESP_OK) error = prepare_caption("Settings not saved", 260, s_view.lines[0]);
        if (error == ESP_OK) error = prepare_caption(s_view.error_text, 286, s_view.lines[1]);
        s_view.line_count = 2;
        if (error == ESP_OK) error = append_retry_row(330);
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    if (on_options_menu()) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        constexpr OnboardingAction actions[] = {
            OnboardingAction::CodyOptions, OnboardingAction::NetworkSetup, OnboardingAction::WebSetup,
            OnboardingAction::OpenAudio, OnboardingAction::OpenSetupReset, OnboardingAction::QuickGuide,
            OnboardingAction::OpenAbout, OnboardingAction::PowerOptions
        };
        s_view.menu_page = s_options_page == OptionsPage::Menu ? 1 : 2;
        s_view.menu_page_count = 2;
        const size_t first = s_options_page == OptionsPage::Menu ? 0 : kPreferencesPerPage;
        for (size_t i = first; i < std::size(actions) && i < first + kPreferencesPerPage; ++i) {
            error = append_options_action(actions[i], !s_command_pending);
            if (error != ESP_OK) return error;
        }
        return prepare_action(OnboardingAction::None, false);
#else
        constexpr OnboardingAction legacy_actions[] = {
            OnboardingAction::Connections, OnboardingAction::CodexStatistics,
            OnboardingAction::DisplayOptions, OnboardingAction::BehaviorOptions,
        };
        constexpr OnboardingAction device_actions[] = {
            OnboardingAction::Connections, OnboardingAction::DisplayOptions,
            OnboardingAction::BehaviorOptions, OnboardingAction::CodyOptions,
            OnboardingAction::RestartDevice, OnboardingAction::FactoryReset, OnboardingAction::QuickGuide,
            OnboardingAction::OpenAbout, OnboardingAction::ThirdParty, OnboardingAction::Prices,
        };
        static_assert(std::size(device_actions) <= 3U * kPreferencesPerPage);
        const auto *actions = kDeviceFirstSetup ? device_actions : legacy_actions;
        const size_t count = kDeviceFirstSetup ? std::size(device_actions) : std::size(legacy_actions);
        size_t first = 0;
        if (s_options_page == OptionsPage::MenuMore) first = kDeviceFirstSetup ? 4U : 2U;
        if (s_options_page == OptionsPage::MenuMaintenance) first = 8U;
        if (kDeviceFirstSetup) s_view.menu_page_count = 3;
        if (kDeviceFirstSetup) s_view.menu_page =
            (s_options_page == OptionsPage::MenuMaintenance) ? 3U :
            s_options_page == OptionsPage::MenuMore ? 2U : 1U;
        const size_t page_capacity = kDeviceFirstSetup ? kPreferencesPerPage : 2U;
        const size_t end = std::min(first + page_capacity, count);
        for (size_t index = first; index < end; ++index) {
            const auto action = actions[index];
            auto &target = s_view.preferences[s_view.preference_count];
            target = {};
            target.action = action;
            const uint16_t top = kPreferenceTop + s_view.preference_count * kPreferenceStep;
            const char *label = nullptr;
            error = action_label(action, label);
            if (error == ESP_OK) {
                CODY2D::TextLine unused;
                error = prepare_button(action, kDeviceFirstSetup ? nullptr : label, {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight},
                    true, false, target.control, unused);
                if (error == ESP_OK && kDeviceFirstSetup) {
                    error = prepare_menu_row(label, menu_appearance(action), target.control, target.value, target.label_text);
                }
            }
            if (error != ESP_OK) {
                return error;
            }
            ++s_view.preference_count;
        }
        if (kDeviceFirstSetup) {
            s_view.action = {};
            s_view.action_id = OnboardingAction::None;
            s_view.action_visible = false;
            ++s_navigation_revision;
            return ESP_OK;
        }
        return prepare_action(OnboardingAction::Done, true);
#endif
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::SetupReset) {
        error = append_options_action(OnboardingAction::ReplayTour, !s_command_pending);
        if (error == ESP_OK) error = append_options_action(s_birth_intro_scheduled ?
            OnboardingAction::RestartDevice : OnboardingAction::ScheduleBirthIntro, !s_command_pending);
        constexpr const char *hints[] = {"Restart to set up Cody again.", "Your Wi-Fi, Codex link", "and settings are kept."};
        for (const auto *hint : hints) {
            if (error != ESP_OK) return error;
            const auto i = s_view.line_count++;
            error = UI::prepare_text(Typography::secondary(), hint,
                {93, static_cast<uint16_t>(266 + i * 23), 280, 23}, Theme::text_secondary, s_view.lines[i], 32);
            s_view.instant_lines[i] = true;
        }
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    if (s_options_page == OptionsPage::Audio) {
        for (const auto action : {OnboardingAction::AudioLevels, OnboardingAction::OpenMixer,
                OnboardingAction::SynthOptions, OnboardingAction::OpenSounds}) {
            error = append_options_action(action, !s_command_pending);
            if (error != ESP_OK) return error;
        }
        return prepare_action(OnboardingAction::None, false);
    }
#endif
    if (s_options_page == OptionsPage::CodyOptions) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        error = append_options_action(OnboardingAction::PersonalizeMuse, !s_command_pending);
        if (error != ESP_OK) return error;
#endif
        error = append_options_action(OnboardingAction::CharacterThemes, !s_command_pending);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (error == ESP_OK) error = append_options_action(OnboardingAction::MoreDisplay, !s_command_pending);
        if (error == ESP_OK) error = append_options_action(OnboardingAction::OpenTime, !s_command_pending);
#endif
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    if (captured == nullptr) {
        capture_settings_view(s_settings_capture, options_settings_domains(s_options_page));
        captured = &s_settings_capture;
    }
    if (s_options_page == OptionsPage::QuietHours || s_options_page == OptionsPage::QuietEdit) {
        const auto quiet = project_quiet_hours(*captured);
        const bool available = quiet.available;
        s_presented_quiet = quiet;
        char value[6]{};
        if (s_options_page == OptionsPage::QuietHours) {
            const bool equal_disabled = available && !quiet.enabled &&
                quiet.start_minute == quiet.end_minute;
            error = append_quiet_row(OnboardingAction::QuietToggle,
                available ? (quiet.enabled ? "On" : "Off") : "N/A",
                available && !equal_disabled && !s_command_pending);
            if (error == ESP_OK) {
                if (available) format_quiet_time(quiet.start_minute, value);
                error = append_quiet_row(OnboardingAction::QuietStart, available ? value : "N/A", available && !s_command_pending);
            }
            if (error == ESP_OK) {
                if (available) format_quiet_time(quiet.end_minute, value);
                error = append_quiet_row(OnboardingAction::QuietEnd, available ? value : "N/A", available && !s_command_pending);
            }
            if (error == ESP_OK && equal_disabled) {
                error = prepare_caption("Times must differ", 320, s_view.lines[s_view.line_count]);
                if (error == ESP_OK) { s_view.instant_lines[s_view.line_count] = true; ++s_view.line_count; }
            }
        } else {
            format_quiet_time(s_quiet_draft.minute, value);
            const char hour[] = {value[0], value[1], '\0'};
            error = append_quiet_row(OnboardingAction::QuietHour, available ? hour : "--", available && !s_command_pending);
            if (error == ESP_OK) error = append_quiet_row(OnboardingAction::QuietMinute,
                available ? value + 3 : "--", available && !s_command_pending);
            const bool equal = available && quiet.enabled && s_quiet_draft.minute ==
                (s_quiet_draft.editing_start ? quiet.end_minute : quiet.start_minute);
            if (error == ESP_OK) error = append_quiet_row(OnboardingAction::QuietSave, available ? value : "N/A",
                available && !equal && !s_command_pending);
            if (error == ESP_OK && equal) {
                error = prepare_caption("Times must differ", 320, s_view.lines[s_view.line_count]);
                if (error == ESP_OK) { s_view.instant_lines[s_view.line_count] = true; ++s_view.line_count; }
            }
        }
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    const auto &observation = *captured;
    const bool voice_test_page = s_options_page == OptionsPage::SynthVoice;
    const auto sounds = voice_test_page ? project_settings_preference(PreferenceId::Sounds, observation)
                                       : PreferencePresentation{};
    const bool sounds_on = sounds.available && sounds.active;
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS && !CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (voice_test_page && sounds_on &&
        (s_speech_test_state == LUNASHELL::SpeechState::Failed ||
         s_speech_test_state == LUNASHELL::SpeechState::Unavailable)) {
        s_options_failure_visible = true;
        error = set_scene_title(scene, {"Voice unavailable", 17});
        std::snprintf(s_view.error_text, sizeof(s_view.error_text), "Error: 0x%lx",
            static_cast<unsigned long>(s_speech_test_error));
        if (error == ESP_OK) error = prepare_caption("Could not play voice", 260, s_view.lines[0]);
        if (error == ESP_OK) error = prepare_caption(s_view.error_text, 286, s_view.lines[1]);
        s_view.line_count = 2;
        auto &row = s_view.preferences[0];
        row = {};
        row.action = OnboardingAction::TestSynthVoice;
        CODY2D::TextLine unused{};
        if (error == ESP_OK) error = prepare_button(row.action, "Try voice again", {93, 330, 280, 56},
            !s_command_pending, false, row.control, unused);
        if (error == ESP_OK) s_view.preference_count = 1;
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
#endif
    struct Row {
        PreferenceId identity;
        const char *label;
        CODY2D::ActionIcon icon;
        uint16_t color;
    };
    using Icon = CODY2D::ActionIcon;
    static constexpr Row display_rows[] = {
        {PreferenceId::Brightness, "Brightness", Icon::PlanPro, Theme::accent_warm},
        {PreferenceId::AutoRotate, "Auto-rotate", Icon::Rotate, Theme::secondary_default},
        {PreferenceId::Orientation, "Orientation", Icon::Orientation, Theme::accent_cyan},
    };
    static constexpr Row ring_rows[] = {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        {PreferenceId::BatteryRing, "Battery ring", Icon::PlanPro, UI::ElectricBlue::rgb565(0x72db80)},
        {PreferenceId::AssistantQuotaRing, "Codex reset", Icon::Clock, UI::ElectricBlue::rgb565(0xa498ff)},
        {PreferenceId::SideButtons, "Side buttons", Icon::Orientation, UI::ElectricBlue::icon},
#else
        {PreferenceId::AssistantQuotaRing, "Usage ring", Icon::Statistics, Theme::secondary_default},
        {PreferenceId::BatteryRing, "Battery ring", Icon::PlanPro, Theme::accent_cyan},
#endif
    };
    static constexpr Row time_rows[] = {
        {PreferenceId::AutoTime, "Auto time", Icon::Clock, Theme::accent_warm},
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        {PreferenceId::TimeZone, "Time zone", Icon::Clock, Theme::accent_cyan},
#endif
    };
    static constexpr Row synth_rows[] = {
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
        {PreferenceId::SynthEnabled, "Read aloud", Icon::Sound, Theme::accent_warm},
        {PreferenceId::Sounds, ScreenText::kSoundsLabel, Icon::Sound, Theme::accent_warm},
#else
        {PreferenceId::SpeechRate, "Speed", Icon::None, 0},
        {PreferenceId::SpeechPitch, "Pitch", Icon::None, 0},
#if !CONFIG_LUNASHELL_TTS_ENGINE_PICO
        {PreferenceId::SpeechRange, "Pitch range", Icon::None, 0},
#endif
#endif
    };
    static constexpr Row more_behavior_rows[] = {
        {PreferenceId::Sofia, "Sofia", Icon::Microphone, Theme::accent_cyan},
        {PreferenceId::Screensaver, "Screensaver", Icon::Motion, Theme::primary_muted},
    };
    static constexpr Row more_settings_rows[] = {
        {PreferenceId::CounterMode, "Counter mode", Icon::Statistics, Theme::accent_cyan},
    };
    static constexpr Row alarm_rows[] = {
        {PreferenceId::WeeklyAlarm, "Weekly limit alerts", Icon::Clock, Theme::accent_warm},
    };
    static constexpr Row idle_rows[] = {
        {PreferenceId::IdleMode, "After inactivity", Icon::Motion, Theme::primary_muted},
        {PreferenceId::IdleDelay, "Delay", Icon::Clock, Theme::accent_warm},
        {PreferenceId::EventCody, "Cody on events", Icon::Motion, Theme::accent_cyan},
        {PreferenceId::Parallax, "Parallax", Icon::Motion, Theme::accent_cyan},
    };
    static constexpr Row theme_rows[] = {
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[0].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[1].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[2].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[3].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[4].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[5].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[6].name, Icon::Check, Theme::secondary_default},
        {PreferenceId::CharacterTheme, kMuseCharacterThemes[7].name, Icon::Check, Theme::secondary_default},
    };
    static constexpr Row behavior_rows[] = {
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        {PreferenceId::Dictation, "Dictation", Icon::Microphone, Theme::primary_muted},
#endif
        {PreferenceId::ShakeWake, "Shake sleep/wake", Icon::Motion, Theme::secondary_default},
        {PreferenceId::Sounds, ScreenText::kSoundsLabel, Icon::Sound, Theme::accent_warm},
    };
    static_assert(std::size(display_rows) + 1U <= kPreferencesPerPage);
    static_assert(std::size(synth_rows) + 1U <= kPreferencesPerPage);
    static_assert(std::size(behavior_rows) + 1U <= kPreferencesPerPage);
    static_assert(std::size(more_behavior_rows) + 2U <= kPreferencesPerPage);
    static_assert(std::size(more_settings_rows) + 3U <= kPreferencesPerPage);
    const Row *rows = behavior_rows;
    size_t row_count = std::size(behavior_rows);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::VoiceMix || s_options_page == OptionsPage::EffectsMix ||
        s_options_page == OptionsPage::ListenFilters) {
        static constexpr Row mixer[][kPreferencesPerPage]{
            {{PreferenceId::LocalVoiceLevel, "Local voice", Icon::None, 0},
             {PreferenceId::ReplyLevel, "Replies", Icon::None, 0},
             {PreferenceId::LiveLevel, "Live", Icon::None, 0},
             {PreferenceId::ListenLevel, "Listen", Icon::None, 0}},
            {{PreferenceId::MuseLevel, "Muse", Icon::None, 0},
             {PreferenceId::AlertLevel, "Alerts", Icon::None, 0},
             {PreferenceId::TouchLevel, "Touch", Icon::None, 0},
             {PreferenceId::KeyLevel, "Keyboard", Icon::None, 0}},
            {{PreferenceId::ListenBoost, "Auto boost", Icon::None, 0},
             {PreferenceId::ListenLowCut, "Low cut", Icon::None, 0},
             {PreferenceId::ListenPresence, "Presence", Icon::None, 0},
             {PreferenceId::ListenHighCut, "High cut", Icon::None, 0}},
        };
        s_view.menu_page = s_options_page == OptionsPage::VoiceMix ? 1 : s_options_page == OptionsPage::EffectsMix ? 2 : 3;
        s_view.menu_page_count = std::size(mixer);
        rows = mixer[s_view.menu_page - 1];
        row_count = kPreferencesPerPage;
    } else if (s_options_page == OptionsPage::SoundOptions) {
        static constexpr Row sound_rows[]{
            {PreferenceId::Sounds, ScreenText::kSoundsLabel, Icon::Sound, Theme::accent_warm},
            {PreferenceId::TourLevel, "Tour music", Icon::None, 0},
        };
        rows = sound_rows;
        row_count = std::size(sound_rows);
    } else if (s_options_page == OptionsPage::Power) {
        static constexpr Row power_rows[]{
            {PreferenceId::DeskMode, "Desk mode", Icon::Motion, Theme::accent_cyan},
            {PreferenceId::Screensaver, "Screensaver", Icon::Motion, Theme::primary_muted},
            {PreferenceId::BatteryDim, "Dim on battery", Icon::Orientation, Theme::accent_warm},
        };
        rows = power_rows;
        row_count = std::size(power_rows);
    } else
#endif
    if (s_options_page == OptionsPage::Display) {
        rows = display_rows;
        row_count = std::size(display_rows);
    } else if (s_options_page == OptionsPage::DisplayRings) {
        rows = ring_rows;
        row_count = std::size(ring_rows);
    } else if (s_options_page == OptionsPage::Time) {
        rows = time_rows;
        row_count = std::size(time_rows);
    } else if (s_options_page == OptionsPage::SynthVoice) {
        rows = synth_rows;
        row_count = std::size(synth_rows);
    } else if (s_options_page == OptionsPage::BehaviorMore) {
        rows = more_behavior_rows;
        row_count = std::size(more_behavior_rows);
    } else if (s_options_page == OptionsPage::BehaviorMoreSettings) {
        rows = more_settings_rows;
        row_count = std::size(more_settings_rows);
    } else if (s_options_page == OptionsPage::Alarms) {
        rows = alarm_rows;
        row_count = std::size(alarm_rows);
    } else if (s_options_page == OptionsPage::IdleOptions) {
        rows = idle_rows;
        row_count = std::size(idle_rows);
    } else if (s_options_page == OptionsPage::ThemesFirst || s_options_page == OptionsPage::ThemesSecond) {
        rows = theme_rows + (s_options_page == OptionsPage::ThemesFirst ? 0U : 4U);
        row_count = 4U;
    }
    const uint16_t first_row_top = kPreferenceTop;
    const auto &font = SceneData::body_font;
    const auto &label_font = kDeviceFirstSetup ? Typography::system() : font;
    const auto &value_font = kDeviceFirstSetup ? Typography::secondary() : font;
    for (size_t index = 0; index < row_count; ++index) {
        const auto &row = rows[index];
        auto &target = s_view.preferences[s_view.preference_count];
        target = {};
        target.identity = row.identity;
        const uint16_t top = first_row_top + s_view.preference_count * kPreferenceStep;
        const auto projected = project_settings_preference(row.identity, observation);
        target.presented = projected;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (is_audio_mix(row.identity)) {
            error = prepare_mix_row(target, row.label, top);
            if (error != ESP_OK) return error;
            ++s_view.preference_count;
            continue;
        }
#endif
        const bool available = projected.available;
        const bool theme_row = row.identity == PreferenceId::CharacterTheme;
        const uint32_t theme_id = static_cast<uint32_t>(index + (s_options_page == OptionsPage::ThemesSecond ? 4U : 0U));
        const bool active = theme_row ? available && projected.value == theme_id : projected.active;
        const char *value = "N/A";
        target.requested_value = active ? 0U : 1U;
        if (theme_row) {
            target.requested_value = theme_id;
            target.theme_swatch = true;
            namespace Colors = UI::ElectricBlue;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            const auto accent = Colors::accent(static_cast<uint8_t>(theme_id));
            target.theme_colors = {Colors::tint(accent, 47), Colors::tint(accent, 163), accent,
                CODY2D::blend_rgb565(Colors::ink, accent, 172)};
            const auto bounds = theme_tile_bounds(index);
            target.control = Colors::menu_tile(bounds, accent, active);
            target.control.enabled = available && !s_command_pending;
            if (active) {
                target.control.icon = Icon::Check;
                target.control.icon_color = Colors::ink;
                target.control.icon_center = {static_cast<int16_t>(bounds.x + bounds.width - 20),
                    static_cast<int16_t>(bounds.y + 31)};
            }
            error = UI::prepare_text(Typography::system(), row.label,
                {static_cast<uint16_t>(bounds.x + 8), static_cast<uint16_t>(bounds.y + 17),
                    static_cast<uint16_t>(bounds.width - 32), 28},
                available ? Colors::ink : Colors::muted, target.control.caption, sizeof(target.label_text) - 1U);
            if (error != ESP_OK) return error;
            ++s_view.preference_count;
            continue;
#else
            const auto &theme = muse_character_theme(static_cast<uint8_t>(theme_id));
            target.theme_colors = {Colors::rgb565(theme.fur_rgb), Colors::rgb565(theme.face_rgb),
                Colors::rgb565(theme.outline_rgb), Colors::rgb565(theme.accent_rgb)};
#endif
        }
        if (available) {
            value = active ? "On" : "Off";
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (row.identity == PreferenceId::TimeZone) {
                const int offset = static_cast<int>(projected.value) - 840;
                value = "Other";
                target.requested_value = 0;
                for (size_t i = 0; i < std::size(kLocalTimeZoneOffsets); ++i) {
                    if (kLocalTimeZoneOffsets[i] != offset) continue;
                    value = kLocalTimeZoneLabels[i];
                    target.requested_value = (i + 1U) % std::size(kLocalTimeZoneOffsets);
                    break;
                }
            }
#endif
            if (row.identity == PreferenceId::IdleMode) value = active ? "Cody" : "Counters";
            if (row.identity == PreferenceId::Parallax) {
                constexpr const char *levels[] = {"Off", "Low", "Medium", "High"};
                value = levels[projected.value];
                target.requested_value = (projected.value + 1U) % std::size(levels);
            }
            if (row.identity == PreferenceId::IdleDelay) {
                constexpr uint16_t durations[] = {15, 30, 60, 120, 300};
                std::snprintf(target.value_text, sizeof(target.value_text), "%lus",
                    static_cast<unsigned long>(projected.value));
                value = target.value_text;
                target.requested_value = durations[0];
                for (size_t i = 0; i < std::size(durations); ++i) {
                    if (durations[i] == projected.value) {
                        target.requested_value = durations[(i + 1U) % std::size(durations)];
                        break;
                    }
                }
            }
            if (row.identity == PreferenceId::Orientation) {
                if (active) {
                    value = "Auto";
                } else {
                    std::snprintf(target.value_text, sizeof(target.value_text), "%u",
                        static_cast<unsigned>(projected.value));
                    value = target.value_text;
                }
                target.requested_value = projected.value == 0U ? 180U : 0U;
            }
            if (row.identity == PreferenceId::Brightness) {
                const uint32_t percent = projected.value;
                std::snprintf(target.value_text, sizeof(target.value_text), "%lu%%",
                    static_cast<unsigned long>(percent));
                value = target.value_text;
                target.requested_value = percent == 10U ? 100U : std::max<uint32_t>(10U, percent - 10U);
            }
        }
        const bool manual_locked = row.identity == PreferenceId::Orientation && active;
        target.control = {{kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight}, {},
            static_cast<uint16_t>(active && available ? Theme::controls_primary_top : Theme::controls_secondary_top),
            static_cast<uint16_t>(active && available ? Theme::controls_primary_bottom : Theme::controls_secondary_bottom),
            available && !manual_locked && !s_command_pending};
        target.control.corner_radius = 12;
        target.control.border_color = active && available ? Theme::controls_primary_border : Theme::controls_secondary_border;
        const auto theme_accent = theme_row ? standalone_ui_accent() : 0;
        FlatMenuRow::prepare_icon(target.control, kDeviceFirstSetup && (!theme_row || active) ? row.icon : Icon::None,
            available ? (theme_accent ? theme_accent : row.color) : kPairingCaption);
        const uint16_t value_color = available && active ? Theme::secondary_default : kPairingCaption;
        if (kDeviceFirstSetup) {
            error = FlatMenuRow::prepare_title(target.control, label_font, row.label,
                target.label_text, sizeof(target.label_text), true);
            if (error == ESP_OK) error = FlatMenuRow::prepare_detail(target.control, value_font,
                theme_row ? nullptr : value, value_color, target.value);
        } else {
            const auto text_top = static_cast<uint16_t>(top + (kPreferenceHeight - font.height) / 2U);
            error = FlatMenuRow::prepare_label(label_font, row.label,
                {static_cast<uint16_t>(kPreferenceLeft + 12U), text_top,
                 static_cast<uint16_t>(kPreferenceWidth - 22U), label_font.height},
                kPairingTitle, target.label_text, sizeof(target.label_text), target.control.caption);
            if (error == ESP_OK && !theme_row) {
                const auto count = static_cast<uint16_t>(std::strlen(value));
                const uint16_t value_width = (count - 1U) * font.advance + font.width;
                error = CODY2D::prepare_text_line(value_font, {value, count},
                    {static_cast<int16_t>(kPreferenceLeft + kPreferenceWidth - 8U - value_width),
                     static_cast<int16_t>(text_top)}, value_color, target.value);
            }
        }
        if (error != ESP_OK) {
            return error;
        }
        ++s_view.preference_count;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::SoundOptions) {
        error = append_options_action(OnboardingAction::QuietHours, !s_command_pending);
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    if (s_options_page == OptionsPage::VoiceMix || s_options_page == OptionsPage::EffectsMix ||
        s_options_page == OptionsPage::ListenFilters) return prepare_action(OnboardingAction::None, false);
#endif
    if (s_options_page == OptionsPage::BehaviorMoreSettings) {
        error = append_options_action(OnboardingAction::QuietHours, !s_command_pending);
        if (error == ESP_OK) error = append_options_action(OnboardingAction::SynthOptions, !s_command_pending);
        if (error == ESP_OK) error = append_options_action(OnboardingAction::Alarms, !s_command_pending);
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    if (s_options_page == OptionsPage::Display && kDeviceFirstSetup) {
        return prepare_action(OnboardingAction::None, false);
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::DisplayRings) return prepare_action(OnboardingAction::None, false);
#endif
    if (s_options_page == OptionsPage::DisplayRings && kDeviceFirstSetup) {
        auto &target = s_view.preferences[s_view.preference_count];
        target = {};
        target.action = OnboardingAction::OpenTime;
        CODY2D::TextLine unused{};
        const uint16_t top = kPreferenceTop + s_view.preference_count * kPreferenceStep;
        error = prepare_button(target.action, "Time", {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight},
            !s_command_pending, false, target.control, unused);
        if (error == ESP_OK) error = prepare_menu_row("Time", {Icon::Clock, Theme::accent_warm},
            target.control, target.value, target.label_text);
        if (error != ESP_OK) return error;
        ++s_view.preference_count;
    }
    if (s_options_page == OptionsPage::Time && kDeviceFirstSetup) {
        const auto snapshot_error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(s_network_time_observation);
        const auto &wifi = s_network_time_observation.wifi;
        const bool connected = snapshot_error == ESP_OK && wifi.data_valid && !wifi.data_stale &&
            wifi.last_error == ESP_OK && wifi.connection_state_valid && wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
        s_presented_network_time_connected = connected;
        s_presented_network_time_state = snapshot_error == ESP_OK ? s_network_time_observation.clock.network_sync_state : LUNASHELL::NetworkTimeSyncState::Failed;
        s_presented_network_time_error = snapshot_error == ESP_OK ? s_network_time_observation.clock.network_sync_error : snapshot_error;
        s_presented_network_auto_error = snapshot_error == ESP_OK ? s_network_time_observation.clock.network_auto_error : ESP_OK;
        const auto state = s_presented_network_time_state;
        const auto failure = s_manual_network_time_error != ESP_OK ? s_manual_network_time_error : s_presented_network_time_error;
        const char *status = snapshot_error != ESP_OK ? "Unavailable" : !connected ? "Connect Wi-Fi" :
            (state == LUNASHELL::NetworkTimeSyncState::Pending || s_command_pending) ? "Syncing..." :
            failure != ESP_OK && s_presented_network_auto_error != ESP_OK ? "Sync and auto failed" :
            failure == ESP_ERR_NOT_SUPPORTED ? "Not supported" : failure == ESP_ERR_TIMEOUT ? "Timed out" :
            failure != ESP_OK || state == LUNASHELL::NetworkTimeSyncState::Failed ? "Sync failed" :
            s_presented_network_auto_error != ESP_OK ? "Auto time failed" :
            state == LUNASHELL::NetworkTimeSyncState::Applied ? "Synchronized" : "Ready";
        if (state != LUNASHELL::NetworkTimeSyncState::Pending && !s_command_pending &&
            (failure != ESP_OK || state == LUNASHELL::NetworkTimeSyncState::Failed ||
             s_presented_network_auto_error != ESP_OK)) {
            s_options_failure_visible = true;
            s_view.preference_count = 0;
            error = set_scene_title(scene, {"Time sync failed", 16});
            if (error == ESP_OK) error = prepare_caption(status, 260, s_view.lines[0]);
            const auto cause = failure != ESP_OK ? failure : s_presented_network_auto_error;
            std::snprintf(s_view.error_text, sizeof(s_view.error_text), "Error: 0x%lx",
                static_cast<unsigned long>(cause));
            if (error == ESP_OK) error = prepare_caption(s_view.error_text, 286, s_view.lines[1]);
            s_view.line_count = 2;
            auto &retry = s_view.preferences[0];
            retry = {};
            retry.action = OnboardingAction::SyncNetworkTime;
            CODY2D::TextLine unused{};
            if (error == ESP_OK) error = prepare_button(retry.action, "Sync time", {93, 330, 280, 56},
                connected, false, retry.control, unused);
            if (error == ESP_OK) s_view.preference_count = 1;
            return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
        }
        auto &target = s_view.preferences[s_view.preference_count];
        target = {};
        target.action = OnboardingAction::SyncNetworkTime;
        const uint16_t top = kPreferenceTop + s_view.preference_count * kPreferenceStep;
        CODY2D::TextLine unused{};
        error = prepare_button(target.action, "Sync time", {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight},
            connected && state != LUNASHELL::NetworkTimeSyncState::Pending && !s_command_pending, false, target.control, unused);
        if (error == ESP_OK) {
            FlatMenuRow::prepare_icon(target.control, Icon::Retry, Theme::accent_warm);
            error = FlatMenuRow::prepare_title(target.control, label_font, "Sync time",
                target.label_text, sizeof(target.label_text), true);
        }
        if (error == ESP_OK) error = FlatMenuRow::prepare_detail(target.control, value_font,
            status, kPairingCaption, target.value);
        if (error != ESP_OK) return error;
        ++s_view.preference_count;
    }
    if (s_options_page == OptionsPage::DisplayRings) {
        error = append_options_action(OnboardingAction::ScheduleBirthIntro, !s_command_pending && !s_birth_intro_scheduled);
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
    if (s_options_page == OptionsPage::Alarms && kDeviceFirstSetup) {
        error = UI::prepare_text(Typography::secondary(), "When your allowance drops to",
            {kPreferenceLeft, 221, kPreferenceWidth, 28}, Theme::text_secondary, s_view.lines[0], 32);
        if (error == ESP_OK) error = UI::prepare_text_with_fallback(Typography::system(), "70%, 50%, 20%, 10% or 5%",
            {kPreferenceLeft, 250, kPreferenceWidth, 32}, Theme::text_bright, s_view.lines[1], 32, &Typography::secondary());
        if (error != ESP_OK) return error;
        s_view.line_count = 2;
        s_view.instant_lines[0] = true;
        s_view.instant_lines[1] = true;
    }
    if (s_options_page == OptionsPage::Time || s_options_page == OptionsPage::Alarms ||
        s_options_page == OptionsPage::IdleOptions || s_options_page == OptionsPage::ThemesFirst ||
        s_options_page == OptionsPage::ThemesSecond)
        return prepare_action(OnboardingAction::None, false);
    if (s_options_page == OptionsPage::Behavior) {
        if (!kDeviceFirstSetup) return prepare_action(OnboardingAction::MoreBehavior, !s_command_pending);
        return prepare_action(OnboardingAction::None, false);
    }
    if (s_options_page == OptionsPage::BehaviorMore) {
        if (kDeviceFirstSetup) {
            auto &target = s_view.preferences[s_view.preference_count];
            target = {};
            target.action = OnboardingAction::AudioLevels;
            const uint16_t top = kPreferenceTop + s_view.preference_count * kPreferenceStep;
            CODY2D::TextLine unused;
            error = prepare_button(target.action, "Audio", {kPreferenceLeft, top, kPreferenceWidth, kPreferenceHeight},
                !s_command_pending, false, target.control, unused);
            if (error == ESP_OK) {
                error = prepare_menu_row("Audio", menu_appearance(target.action), target.control, target.value, target.label_text);
            }
            if (error != ESP_OK) return error;
            ++s_view.preference_count;
        }
        error = append_options_action(OnboardingAction::IdleOptions, !s_command_pending);
        if (error != ESP_OK) return error;
        if (!kDeviceFirstSetup) return prepare_action(OnboardingAction::MoreBehaviorSettings, !s_command_pending);
        return prepare_action(OnboardingAction::None, false);
    }
    if (voice_test_page) {
        const char *hint = !sounds.available ? ScreenText::kVoiceTestSoundsUnknown :
            !sounds_on ? ScreenText::kVoiceTestEnableSounds : nullptr;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        s_presented_greeting_audio = greeting_audio_policy(observation);
        if (sounds_on) {
            switch (s_presented_greeting_audio) {
            case GreetingAudioPolicy::Quiet: hint = "Quiet hours are active"; break;
            case GreetingAudioPolicy::TimeUnknown: hint = "Quiet hours need local time"; break;
            case GreetingAudioPolicy::SettingsUnknown: hint = "Audio settings unavailable"; break;
            case GreetingAudioPolicy::VolumeOff: hint = "Raise the speaker volume"; break;
            case GreetingAudioPolicy::VoiceOff: hint = "Raise Local voice in Mixer"; break;
            case GreetingAudioPolicy::Ready: break;
            }
        }
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        bool can_test = hint == nullptr && !s_command_pending;
        if (hint == nullptr) {
            using State = LUNASHELL::SpeechState;
            switch (s_speech_test_state) {
            case State::Queued: case State::Preparing: case State::WaitingForStorage: case State::Synthesizing:
                hint = "Preparing voice"; can_test = false; break;
            case State::Playing: hint = "Cody is speaking"; can_test = false; break;
            case State::Suppressed: hint = "Voice paused"; break;
            case State::Failed: case State::Unavailable:
                if (s_speech_test_error == ESP_ERR_NOT_FINISHED) hint = "Speaker busy";
                else if (s_speech_test_error == ESP_ERR_NO_MEM) hint = "Low memory";
                else if (s_speech_test_error == ESP_ERR_TIMEOUT) hint = "Voice test timed out";
                else if (s_speech_test_error == ESP_ERR_NOT_SUPPORTED) hint = "Voice unavailable";
                else hint = "Could not play voice";
                break;
            default: break;
            }
        }
#else
        constexpr bool can_test = false;
        if (sounds_on) hint = ScreenText::kVoiceTestUnavailable;
#endif
#elif CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        const bool can_test = sounds_on && !s_command_pending && (s_speech_test_id == 0 ||
            s_speech_test_state == LUNASHELL::SpeechState::Completed ||
            s_speech_test_state == LUNASHELL::SpeechState::Cancelled ||
            s_speech_test_state == LUNASHELL::SpeechState::Suppressed);
#else
        constexpr bool can_test = false;
        if (sounds_on) hint = ScreenText::kVoiceTestUnavailable;
#endif
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        // Use the fourth row for the policy or playback status while the test is unavailable.
        if (hint == nullptr || can_test) {
            error = append_options_action(OnboardingAction::TestSynthVoice, can_test);
            if (hint && error == ESP_OK) {
                auto &test = s_view.preferences[s_view.preference_count - 1U];
                error = FlatMenuRow::prepare_title(test.control, Typography::system(), "Retry voice",
                    test.label_text, sizeof(test.label_text), true);
                if (error == ESP_OK) error = FlatMenuRow::prepare_detail(test.control, Typography::secondary(),
                    hint, kPairingCaption, test.value);
                hint = nullptr;
            }
        }
#else
        error = append_options_action(OnboardingAction::TestSynthVoice, can_test);
#endif
        if (error == ESP_OK && hint != nullptr) {
            const auto y = static_cast<uint16_t>(kPreferenceTop + s_view.preference_count * kPreferenceStep + 10U);
            error = UI::prepare_text(Typography::secondary(), hint, {kPreferenceLeft, y, kPreferenceWidth, 24},
                Theme::text_secondary, s_view.lines[0], 31);
            s_view.instant_lines[0] = true;
            s_view.line_count = 1;
        }
        return error == ESP_OK ? prepare_action(OnboardingAction::None, false) : error;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::MenuMore) return prepare_action(OnboardingAction::None, false);
#endif
    return prepare_action(OnboardingAction::Done, !s_command_pending);
}

// scene: Active Options frame, with the existing intro and shared control bounds.
// page: Explicit options menu or settings category to present.
// Exception: Returns the original settings, layout or scene-content error.
esp_err_t show_options_page(SceneFrame &scene, OptionsPage page)
{
    if (options_page_definition(page) == nullptr) return ESP_ERR_INVALID_ARG;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (!is_guide_page(page)) s_first_run_guide_replay = false;
#endif
    s_options_page = page;
    ++s_navigation_revision;
    const esp_err_t error = prepare_options_content(scene);
    return error == ESP_OK ? attach_content(scene) : error;
}

// step: Validated guide page 0..4 or 6; 5 remains the completion sentinel.
// Exception: Invalid values are rejected by the settings owner before this mapping is used.
OptionsPage tour_page(uint32_t step)
{
    OnboardingTourStep decoded{};
    if (!decode_onboarding_tour_step(step, decoded)) return OptionsPage::None;
    const auto *page = onboarding_tour_page(decoded);
    return page != nullptr ? page->identity : OptionsPage::None;
}

// scene: Existing guide frame, unchanged until a first-run page write is confirmed.
// page: Explicit destination within the guide.
// Exception: Returns the original mailbox or layout error.
esp_err_t navigate_guide_page(SceneFrame &scene, OptionsPage page)
{
    if (!s_first_run_guide || s_first_run_guide_replay) return show_options_page(scene, page);
    const auto *definition = options_page_definition(page);
    if (definition == nullptr || definition->tour_position == 0) return ESP_ERR_INVALID_ARG;
    s_guide_save_error = ESP_OK;
    return enqueue(Work::SaveTourStep, static_cast<uint32_t>(definition->tour_step));
}

// scene: Visible factory reset confirmation with a completed explicit touch.
// Exception: Presents the original admission failure or returns a layout error.
esp_err_t confirm_factory_reset(SceneFrame &scene)
{
    s_factory_reset_request_id = 0;
    s_factory_reset_error = LUNASHELL_power_manager_request_factory_reset(&s_factory_reset_request_id);
    if (s_factory_reset_error != ESP_OK) {
        ESP_LOGE(kTag, "Factory reset request rejected (%s)", esp_err_to_name(s_factory_reset_error));
        return show_options_page(scene, OptionsPage::ResetFailed);
    }
    return show_options_page(scene, OptionsPage::ResetPending);
}

// scene: Active reset progress screen, with no enabled destructive actions.
// changed: Receives whether a new reset result or status error needs a frame.
// Exception: Returns an original native layout error.
esp_err_t update_factory_reset(SceneFrame &scene, bool &changed)
{
    LUNASHELL::PowerManagementSnapshot power{};
    const esp_err_t error = LUNASHELL::DeviceSnapshotService::instance().readPowerState(power);
    if (error == ESP_OK && power.factory_reset.request_id == s_factory_reset_request_id &&
        !power.factory_reset.pending) {
        // Successful reset restarts the device. Only a failed result should reach this screen.
        s_factory_reset_error = power.factory_reset.error != ESP_OK ? power.factory_reset.error
            : ESP_ERR_INVALID_RESPONSE;
        ESP_LOGE(kTag, "Factory reset finished without restart (%s)", esp_err_to_name(s_factory_reset_error));
        s_factory_reset_request_id = 0;
        changed = true;
        return show_options_page(scene, OptionsPage::ResetFailed);
    }
    if (error == s_factory_reset_error) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        ESP_LOGW(kTag, "Factory reset status unavailable (%s)", esp_err_to_name(error));
    }
    s_factory_reset_error = error;
    changed = true;
    return show_options_page(scene, OptionsPage::ResetPending);
}

// line: Fully wrapped shared-plan line, copied into presentation-owned storage before drawing.
// Exception: Returns exact native text/capacity/geometry errors without changing the shared plan.
esp_err_t append_event_line(const event_presentation::Line &line)
{
    const size_t count = std::strlen(line.text);
    if (count == 0 || count >= kDebugLineBytes || s_view.line_count >= kContentLineCapacity) {
        ESP_LOGE(kTag, "Shared event line bounds rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const uint8_t index = s_view.line_count;
    auto &buffer = s_view.debug_text[index];
    std::memcpy(buffer, line.text, count + 1U);
    const esp_err_t error = event_presentation::prepare_line(line, {buffer, static_cast<uint16_t>(count)},
        0, s_view.lines[index]);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Shared event line geometry failed (%s)", esp_err_to_name(error));
        return error;
    }
    s_view.instant_lines[index] = line.instant;
    if (line.chat_waiting) { s_view.chat_waiting = true; }
    ++s_view.line_count;
    return ESP_OK;
}

// No parameters: returns reversible navigation without transport or sensor access.
event_presentation::Navigation event_navigation()
{
    event_presentation::Navigation navigation;
    navigation.stage = s_event_stage;
    std::memcpy(navigation.selected_id, s_event_selected_id, sizeof(navigation.selected_id));
    navigation.failure_page = s_event_failure_page;
    navigation.choice_page = s_event_choice_page;
    navigation.detail_page = s_event_detail_page;
    return navigation;
}

// No parameters: projects actual canonical observation and previous owner admissions.
event_presentation::Context event_context()
{
    return {s_event_online, s_event_reply_admitted, s_event_dismiss_admitted,
        s_event_observation_error, s_event_ui_error, s_event_retry,
        s_event_selection_target[0] != '\0' || s_presented_event.selection_request_id[0] != '\0'};
}

// navigation: Local reversible presentation state accepted by the shared model.
// effect: Accepted model intent; reversible navigation clears only local review errors.
void retain_event_navigation(const event_presentation::Navigation &navigation,
                             event_presentation::Effect effect = event_presentation::Effect::None)
{
    s_event_stage = navigation.stage;
    std::memcpy(s_event_selected_id, navigation.selected_id, sizeof(s_event_selected_id));
    s_event_failure_page = navigation.failure_page;
    s_event_choice_page = navigation.choice_page;
    s_event_detail_page = navigation.detail_page;
    auto context = event_context();
    event_presentation::accept_navigation(context, effect);
    s_event_ui_error = context.ui_error;
    s_event_retry = context.retry;
}

// id: Shared semantic action identity independent of label or card ordering.
OnboardingAction event_action_identity(event_presentation::ActionId id)
{
    using Id = event_presentation::ActionId;
    switch (id) {
    case Id::Open: return OnboardingAction::OpenEvent;
    case Id::Send: return OnboardingAction::SendReply;
    case Id::Dismiss: return OnboardingAction::DismissEvent;
    case Id::Retry: return OnboardingAction::RetryEvent;
    case Id::Failures: return OnboardingAction::ViewFailures;
    default: return OnboardingAction::None;
    }
}

// capacity: Real body-font capacity of the shared detail viewport.
// Exception: Returns original text-page or footer geometry errors.
esp_err_t prepare_local_notification_plan(size_t capacity)
{
    s_event_plan = {};
    s_event_plan.route = Route::CodexNotice;
    s_event_plan.back = true;
    std::strcpy(s_event_plan.title, "Notification");
    char error_label[48]{};
    const char *error_message = "";
    if (s_local_notification_error != ESP_OK) {
        error_message = s_local_notification_error == ESP_ERR_NOT_FOUND ?
            "Notification no longer retained" : "Notification unavailable";
        std::snprintf(error_label, sizeof(error_label), "Error: 0x%08lX",
            static_cast<unsigned long>(s_local_notification_error));
    } else if (s_event_ui_error != ESP_OK) {
        std::snprintf(error_label, sizeof(error_label), "Read state not updated: 0x%08lX",
            static_cast<unsigned long>(s_event_ui_error));
    }
    const bool available = s_local_notification_error == ESP_OK;
    const char *sources[]{available ? s_local_notification.source : "Local notification",
        available ? s_local_notification.title : error_message,
        available ? s_local_notification.body : "Back to Notifications",
        available ? (s_local_notification.read ? "Read - local notification" : "Unread - local notification") : "",
        error_label};
    auto error = event_presentation::prepare_text_page(s_event_plan, sources, std::size(sources),
        s_event_detail_page, capacity);
    if (error != ESP_OK) return error;
    if (s_event_plan.scrollable) {
        char hint[24]{};
        std::snprintf(hint, sizeof(hint), "Swipe %u/%u", unsigned(s_event_plan.page_index + 1U),
            unsigned(s_event_plan.page_count));
        uint16_t top = 326;
        error = event_presentation::append_lines(s_event_plan, hint, top, capacity, 26, true);
    }
    if (error == ESP_OK && available) {
        event_presentation::add_action(s_event_plan, event_presentation::ActionId::Dismiss,
            s_local_notification.read ? "Read" : "Mark as read", !s_local_notification.read);
        event_presentation::style(s_event_plan.actions[0]);
    }
    return error;
}

// scene: Event-owned frame drawing the same bounded semantic plan, title and accent as the native host.
// Exception: Returns original shared data/layout or native preparation failure.
esp_err_t prepare_event_content(SceneFrame &scene)
{
    s_view.pc_alert_detail = s_route == Route::CodexNotice && s_event_origin != EventOrigin::Local &&
        s_presented_event.kind == LUNASHELL::CodexEventKind::Notice &&
        s_presented_event.severity != LUNASHELL::CodexEventSeverity::None;
    const auto &font = SceneData::body_font;
    const size_t capacity = (kEventCaptionWidth - font.width) / font.advance + 1U;
    esp_err_t error = s_event_origin == EventOrigin::Local ? prepare_local_notification_plan(capacity) :
        event_presentation::prepare(s_presented_event, event_navigation(), event_context(), capacity, s_event_plan);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Shared event presentation rejected (%s)", esp_err_to_name(error));
        return error;
    }
    for (uint8_t index = 0; error == ESP_OK && index < s_event_plan.line_count; ++index) {
        error = append_event_line(s_event_plan.lines[index]);
    }
    s_view.action_visible = false;
    for (uint8_t index = 0; error == ESP_OK && index < s_event_plan.action_count; ++index) {
        const auto &action = s_event_plan.actions[index];
        if (action.id == event_presentation::ActionId::Choose ||
            action.id == event_presentation::ActionId::SelectQuestion) {
            auto &choice = s_view.event_choices[s_view.event_choice_count];
            std::memcpy(choice.id, action.choice_id, sizeof(choice.id));
            error = event_presentation::prepare_control(action, font, choice.control, choice.second);
            if (error == ESP_OK) { ++s_view.event_choice_count; }
        } else {
            const auto action_id = event_action_identity(action.id);
            if (s_view.action_id != action_id || s_view.action.enabled != action.enabled) { ++s_navigation_revision; }
            if (s_view.action_id != action_id) { ++s_text_generation; }
            s_view.action_id = action_id;
            s_view.action_visible = true;
            error = event_presentation::prepare_control(action, font, s_view.action, s_view.action_second_line);
        }
        if (error != ESP_OK) {
            ESP_LOGE(kTag, "Shared event action geometry failed (%s)", esp_err_to_name(error));
        }
    }
    if (error == ESP_OK && s_event_plan.title[0] != '\0') {
        error = set_scene_title(scene, {s_event_plan.title,
            static_cast<uint16_t>(std::strlen(s_event_plan.title))});
        if (error == ESP_OK) {
            scene.title.color = s_event_plan.title_color;
            if (s_view.pc_alert_detail) {
                // Reserve the band between the title and the read-only panel for Cody.
                scene.title.origin.y = 72;
                scene.title.bounds.y = 72;
            }
        }
    }
    return error;
}

// base: Registered scene whose identity and standby policy are retained.
// title_top: Heading position leaving clearance for the route's outline glyph.
SceneDefinition with_pairing_theme(SceneDefinition base, uint16_t title_top)
{
    base.background_rgb565 = kPairingBackground;
    base.title_color = kPairingTitle;
    base.title_top = title_top;
    return base;
}

// route: Device-first setup or Options identity.
// base: Registered definition with static lifetime.
// Exception: None. Each themed definition retains its original scene identity.
const SceneDefinition &device_scene_definition(Route route, const SceneDefinition &base)
{
    switch (route) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case Route::OpenAISetup:
    case Route::MuseSetup:
    case Route::MuseGreeting: {
        static const auto greeting = [&base] {
            auto definition = with_pairing_theme(base, 82);
            definition.title_visible = false;
            definition.navigation_visible = false;
            definition.readout_visible = false;
            return definition;
        }();
        return greeting;
    }
#endif
    case Route::Lost32: {
        static const auto definition = with_pairing_theme(base, 82);
        return definition;
    }
    case Route::SetupMenu: {
        static const auto definition = [&base] {
            auto connections = with_pairing_theme(base, kOptionsTitleTop);
            connections.title = {"Connections", 11};
            connections.title_visible = true;
            return connections;
        }();
        return definition;
    }
    case Route::Hello04: {
        if (s_first_run_intro != FirstRunIntro::None) {
            static const auto intro_definition = with_pairing_theme(base, 82);
            return intro_definition;
        }
        static const auto definition = with_pairing_theme(base, 180);
        return definition;
    }
    case Route::CodexChoice: {
        static const auto definition = with_pairing_theme(base, kCodexChoiceTitleTop);
        return definition;
    }
    case Route::CodexReplace: {
        static const auto definition = with_pairing_theme(base, 126);
        return definition;
    }
    case Route::CodexForget: {
        static const auto definition = with_pairing_theme(base, 140);
        return definition;
    }
    case Route::Online09: {
        static const auto definition = with_pairing_theme(base, kWifiStatusTitleTop);
        static const auto first_run_definition = with_pairing_theme(base, 82);
        if (s_first_run_wifi_pending || CONFIG_LUNA_SHELL_CODY_STANDALONE) return first_run_definition;
        return definition;
    }
    case Route::Invitation05: {
        static const auto definition = with_pairing_theme(base, kGuideTitleTop);
        static const auto home_definition = with_pairing_theme(base, 82);
        static const auto menu_definition = [&base] {
            auto menu = with_pairing_theme(base, 82);
            menu.title_visible = false; // The menu content owns the heading viewport.
            return menu;
        }();
        if (s_home_wifi_flow && !s_home_wifi_intro) return menu_definition;
        return s_home_wifi_flow ? home_definition : definition;
    }
    case Route::Install06: {
        static const auto definition = with_pairing_theme(base, 82);
        static const auto home_definition = with_pairing_theme(base, 82);
        return s_home_wifi_flow ? home_definition : definition;
    }
    case Route::Pairing07: {
        static const auto definition = [&base] {
            auto pairing = with_pairing_theme(base, 82);
            // Keep the device active through the service deadline, with time
            // for radio startup and teardown before automatic standby.
            pairing.standby_override_seconds = LUNASHELL_PAIRING_SESSION_TIMEOUT_SECONDS + 30U;
            return pairing;
        }();
        static const auto home_definition = [&base] {
            auto pairing = with_pairing_theme(base, 82);
            pairing.standby_override_seconds = LUNASHELL_PAIRING_SESSION_TIMEOUT_SECONDS + 30U;
            return pairing;
        }();
        return s_home_wifi_flow ? home_definition : definition;
    }
    case Route::Failed08: {
        static const auto definition = with_pairing_theme(base, 82);
        return definition;
    }
    case Route::ConnectCodex12: {
        static const auto definition = with_pairing_theme(base, kCodexPairingTitleTop);
        return definition;
    }
    case Route::LookingForPc14: {
        static const auto definition = with_pairing_theme(base, kPcPortraitTitleTop);
        return definition;
    }
    case Route::Connected15: {
        static const auto definition = with_pairing_theme(base, kPcPortraitTitleTop);
        return definition;
    }
    case Route::MakeItYours10: {
        static const auto definition = [&base] {
            auto options = base;
            options.title_top = kOptionsTitleTop;
            return options;
        }();
        return definition;
    }
    case Route::NetworkWait: {
        if (base.id == SceneId::NetworkWait) {
            // The close-up's visible silhouette sits between the heading and recovery hint.
            static const auto definition = with_pairing_theme(base, 67);
            return definition;
        }
        static const auto passive_definition = [&base] {
            auto startup = with_pairing_theme(base, kOptionsTitleTop);
            startup.standby_override_seconds = 35;
            return startup;
        }();
        return passive_definition;
    }
    default:
        return base;
    }
}

// wifi: Canonical radio state for the provisioning result.
bool wifi_online_for_pairing(const LUNASHELL::WifiSnapshot &wifi)
{
    return wifi.data_valid && !wifi.data_stale && wifi.health == LUNASHELL::DeviceHealth::Ready &&
        wifi.connection_state_valid && wifi.last_error == ESP_OK && wifi.connected && wifi.ip_acquired &&
        wifi.ip_address[0] != '\0';
}

// wifi: Current radio observation, independent of optional RSSI sampling.
// Exception: None. Only an active association can be waiting for a lease.
bool wifi_waiting_for_ip(const LUNASHELL::WifiSnapshot &wifi)
{
    return wifi.data_valid && !wifi.data_stale && wifi.connection_state_valid && wifi.last_error == ESP_OK &&
        wifi.connected && !wifi.ip_acquired;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// status: One coherent clock and radio snapshot. Never reuse a result from an earlier association.
// Exception: None. An unknown result leaves the second line empty until the time owner publishes.
LUNASHELL::WifiTimeState wifi_clock_status(const LUNASHELL::HardwareStatus &status)
{
    using State = LUNASHELL::WifiTimeState;
    const auto &clock = status.clock;
    if (clock.wifi_time_association_count != status.wifi.association_count) return State::Unknown;
    if (clock.wifi_time_state == State::Applied && (!clock.data_valid || clock.data_stale))
        return State::Unknown;
    return clock.wifi_time_state;
}

// state: Time owner outcome for the current connection, separate from the IP and Continue action.
// Exception: Returns the actual native text preparation error.
esp_err_t prepare_wifi_time_status(LUNASHELL::WifiTimeState state)
{
    using State = LUNASHELL::WifiTimeState;
    const char *caption = nullptr;
    uint16_t color = kPairingCaption;
    switch (state) {
    case State::Pending: caption = "Syncing time..."; color = kPairingTitle; break;
    case State::Delayed: caption = "Time sync delayed"; color = kOfflineAmber; break;
    case State::Applied: caption = "Time synced"; color = kWifiReadyMint; break;
    case State::Failed: caption = "Time sync failed"; color = kOfflineAmber; break;
    case State::Disabled: caption = "Auto time off"; break;
    case State::Unknown: break;
    }
    s_view.lines[1] = {};
    if (caption != nullptr) {
        const auto error = UI::prepare_text(Typography::secondary(), caption, {89, 323, 288, 24},
            color, s_view.lines[1], 25);
        if (error != ESP_OK) return error;
    }
    s_view.instant_lines[1] = true;
    s_view.line_count = caption ? 2 : 1;
    s_view.wifi_time_state = state;
    return ESP_OK;
}
#endif

// wifi: Canonical observation used for status and network identity.
// scene: Prepared route receiving the provisioning result.
// Exception: Returns the original native title, caption or action preparation error.
esp_err_t prepare_wifi_result(const LUNASHELL::WifiSnapshot &wifi, SceneFrame &scene)
{
    const bool observed = wifi.data_valid && !wifi.data_stale && wifi.connection_state_valid;
    const bool online = wifi_online_for_pairing(wifi);
    const char *title = online ? "Wi-Fi connected" : observed ? "Wi-Fi offline" : "Wi-Fi unavailable";
    auto error = set_scene_title(scene, {title, static_cast<uint16_t>(std::strlen(title))});
    if (error != ESP_OK) { return error; }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    s_view.wifi_result_online = online;
    if (online) {
        const int length = std::snprintf(s_view.error_text, sizeof(s_view.error_text), "IP: %s", wifi.ip_address);
        if (length < 0 || static_cast<size_t>(length) >= sizeof(s_view.error_text)) return ESP_ERR_INVALID_SIZE;
        error = UI::prepare_text(Typography::secondary(), s_view.error_text, {89, 299, 288, 24},
            UI::ElectricBlue::ink, s_view.lines[0], 25);
        if (error != ESP_OK) return error;
        s_view.instant_lines[0] = true;
        error = prepare_wifi_time_status(&wifi == &s_connection_status.wifi ?
            wifi_clock_status(s_connection_status) : LUNASHELL::WifiTimeState::Unknown);
        return error == ESP_OK ? prepare_action(OnboardingAction::Continue, true) : error;
    }
#endif
    if (s_first_run_wifi_pending) {
        error = prepare_caption(online ? "Ready for the next step" : "Check Wi-Fi setup", 277, s_view.lines[0], 300);
        if (error != ESP_OK) return error;
        s_view.line_count = 1;
        s_view.instant_lines[0] = true;
        return prepare_action(OnboardingAction::Continue, true);
    }
    s_view.header_icon = online ? CODY2D::ActionIcon::Wifi : CODY2D::ActionIcon::WifiOff;
    s_view.header_icon_bounds = online ? kWifiConnectingGlyph : kOfflineGlyph;
    s_view.header_icon_color = online ? kWifiReadyMint : kOfflineAmber;
    const char *detail = online ? "Ready for the next step" : "Check Wi-Fi setup";
    error = prepare_caption(detail, kWifiStatusDetailTop, s_view.lines[0], 300);
    if (error != ESP_OK) { return error; }
    s_view.lines[0].color = kPairingCaption;
    error = prepare_network_name(wifi, kWifiStatusNetworkTop, 1);
    return error == ESP_OK ? prepare_action(OnboardingAction::Continue, true) : error;
}

// scene: Current bounded startup scene; all captions derive from its canonical phase projection.
// Exception: Preserves original caption/avatar errors; radio errors stay visible without stopping the display.
esp_err_t prepare_startup_content(SceneFrame &scene)
{
    using Phase = StartupConnectionPhase;
    const auto &status = s_startup_connection.presented;
    const bool reconnecting = status.phase == Phase::WifiRetry || status.phase == Phase::PcReconnecting ||
        status.phase == Phase::PcWaiting || status.phase == Phase::PcUnavailable;
    const char *title = s_startup_success_presented ? "Wi-Fi ready" : reconnecting ? "Reconnecting" : "Connecting";
    auto error = set_scene_title(scene, {title, static_cast<uint16_t>(std::strlen(title))});
    const char *caption = "Connection unavailable";
    switch (status.phase) {
    case Phase::WifiStarting: caption = "Starting Wi-Fi"; break;
    case Phase::WifiJoining: caption = "Joining saved Wi-Fi"; break;
    case Phase::WifiAddress: caption = "Waiting for IP address"; break;
    case Phase::WifiRetry: caption = "Trying Wi-Fi again"; break;
    case Phase::WifiUnavailable: caption = "Wi-Fi unavailable"; break;
    case Phase::PcReconnecting: caption = "Looking for your PC"; break;
    case Phase::PcWaiting: caption = "Waiting for your PC"; break;
    case Phase::PcUnavailable: caption = "PC connection unavailable"; break;
    case Phase::Ready: caption = kCodexIntegrationEnabled ? "PC connected" : "Ready to go"; break;
    default: break;
    }
    if (error == ESP_OK) error = UI::prepare_text(HomeFonts::small_font, caption, {93, 130, 280, 28},
        Theme::text_subtitle, s_view.lines[0], 31);
    if (error != ESP_OK) return error;
    s_view.line_count = 1;
    s_view.instant_lines[0] = true;
    if (status.phase != Phase::Ready && (status.error != ESP_OK || status.disconnect_reason != 0)) {
        error = UI::prepare_text(HomeFonts::small_font, "You can continue offline", {93, 158, 280, 28},
            Theme::accent_warm, s_view.lines[1], 31);
        if (error != ESP_OK) return error;
        s_view.instant_lines[1] = true;
        s_view.line_count = 2;
    }
    const auto elapsed = std::max<int64_t>(0, esp_timer_get_time() - s_startup_connection.started_us);
    const auto frame_ms = static_cast<uint32_t>(elapsed / 1000 / kPixelAvatarFrameMs * kPixelAvatarFrameMs);
    error = compose_startup_mascot(frame_ms, scene.definition->background_rgb565);
    if (error != ESP_OK) return error;
    s_view.startup_mascot = true;
    return prepare_action(OnboardingAction::Later, true);
}

// wifi: Canonical association and address state. An absent observation makes no Wi-Fi claim.
// Exception: None.
RecoveryCause connection_recovery_cause(const LUNASHELL::WifiSnapshot *wifi)
{
    if (wifi == nullptr || !wifi->data_valid || wifi->data_stale || !wifi->connection_state_valid ||
        !wifi->started) return RecoveryCause::WifiUnavailable;
    if (!wifi->connected) return RecoveryCause::WifiDisconnected;
    if (!wifi->ip_acquired || wifi->ip_address[0] == '\0') return RecoveryCause::WifiReconnecting;
    return RecoveryCause::Pc;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// No parameters. Retire the display's borrowed session details and send any blocking shutdown to its worker.
void retire_openai_page()
{
    s_web_visit.fetch_add(1, std::memory_order_acq_rel);
    if (s_web_start_pending || s_web_has_session) {
        s_web_cleanup_pending.store(true, std::memory_order_release);
        wake_settings_worker();
    }
    clear_openai_setup_view();
    wipe(&s_web_view, sizeof(s_web_view));
    s_web_retired_revision = 0;
    s_web_start_pending = false;
    s_web_has_session = false;
    s_web_watch = false;
    s_web_next_poll_us = 0;
    s_web_contact = OpenAISetupControl::None;
}
#endif

// route: Explicit atlas identity; no navigation is inferred from array position.
// scene: Receives a fully validated immutable layout and caller-owned content.
// wifi: Coherent radio observation required by device-first connection status and optional for recovery.
// Exception: Returns the real scene, catalog, text or content preparation error.
esp_err_t enter_route(Route route, SceneFrame &scene, const LUNASHELL::WifiSnapshot *wifi = nullptr)
{
    const bool needs_wifi = route == Route::Online09 || route == Route::CodexReplace;
    if (kDeviceFirstSetup && needs_wifi && wifi == nullptr) {
        ESP_LOGE(kTag, "Connection route %u requires a Wi-Fi observation", to_index(route));
        return ESP_ERR_INVALID_ARG;
    }
    SceneId identity;
    switch (route) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case Route::OpenAISetup:
    case Route::MuseSetup:
    case Route::MuseGreeting: identity = SceneId::Greeting; break;
#endif
    case Route::Hello04:
        identity = kDeviceFirstSetup && s_first_run_intro == FirstRunIntro::None ?
            SceneId::ConnectionLost : SceneId::Greeting;
        break;
    case Route::Invitation05:
        identity = SceneId::PairInvitation;
        break;
    case Route::Install06:
        identity = SceneId::InstallApp;
        break;
    case Route::Pairing07:
        identity = SceneId::Pairing;
        break;
    case Route::Failed08:
        identity = SceneId::PairingFailed;
        break;
    case Route::Online09:
        identity = SceneId::Online;
        break;
    case Route::MakeItYours10:
        identity = SceneId::MakeItYours;
        break;
    case Route::ConnectCodex12:
    case Route::CodexCleanup:
        identity = SceneId::ConnectCodex;
        break;
    case Route::SetupComplete13:
    case Route::CodexForgotten:
        identity = SceneId::SetupComplete;
        break;
    case Route::LookingForPc14:
        identity = SceneId::LookingForPc;
        break;
    case Route::Connected15:
        identity = SceneId::Connected;
        break;
    case Route::Project17: identity = SceneId::ProjectActive; break;
    case Route::Working18: identity = SceneId::Working; break;
    case Route::Response19: identity = SceneId::ResponseReady; break;
    case Route::Paused20: identity = SceneId::SessionPaused; break;
    case Route::Ended20: identity = SceneId::SessionEnded; break;
    case Route::Lost32: identity = SceneId::ConnectionLost; break;
    case Route::CompanionIdle16: identity = SceneId::CompanionIdle; break;
    case Route::ActivityUnavailable: identity = SceneId::ActivityUnavailable; break;
    case Route::PrPending21: identity = SceneId::PrPending; break;
    case Route::ChecksRunning22: identity = SceneId::ChecksRunning; break;
    case Route::ChecksFailed23: identity = SceneId::ChecksFailed; break;
    case Route::CheckFailures24: identity = SceneId::CheckFailures; break;
    case Route::DecisionNotice26: identity = SceneId::DecisionNotice; break;
    case Route::DecisionQueue:
    case Route::DecisionChoices27: identity = SceneId::DecisionChoices; break;
    case Route::DecisionConfirm27: identity = SceneId::DecisionConfirm; break;
    case Route::DecisionWaiting: identity = SceneId::DecisionWaiting; break;
    case Route::ReplySent31: identity = SceneId::ReplySent; break;
    case Route::CodexNotice: identity = SceneId::CodexNotice; break;
    case Route::ApprovalOnPc: identity = SceneId::ApprovalOnPc; break;
    case Route::EventUnavailable: identity = SceneId::EventUnavailable; break;
    case Route::CodexChoice:
    case Route::CodexReplace:
    case Route::CodexForget:
        identity = SceneId::CodexChoice;
        break;
    case Route::SetupMenu:
        identity = SceneId::SetupMenu;
        break;
    case Route::NetworkWait:
        // Reuse the connection scene for passive startup,
        // while logical routing and backend admission remain NetworkWait.
        identity = s_startup_network_passive ? SceneId::LookingForPc : SceneId::NetworkWait;
        break;
    default:
        ESP_LOGE(kTag, "Unknown content route %u (%s)", to_index(route), esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    const SceneDefinition *definition = nullptr;
    esp_err_t error = find_scene(identity, definition);
    SceneFrame prepared;
    if (error == ESP_OK) {
        if (kDeviceFirstSetup || route == Route::CodexChoice || route == Route::Install06 || route == Route::Pairing07 ||
            (s_home_wifi_flow && route == Route::Invitation05 && !s_home_wifi_intro)) {
            definition = &device_scene_definition(route, *definition);
        }
        error = begin_scene(*definition, prepared);
    }
    if (error != ESP_OK) {
        return error;
    }
    if (route != Route::NetworkWait && s_startup_connection.started_us >= 0 && !s_startup_connection.retired) {
        s_startup_connection.retired = true;
        s_startup_pending = false;
        s_startup_network_passive = false;
        s_startup_network_presented = false;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::OpenAISetup && route != Route::OpenAISetup) retire_openai_page();
#endif
    // QR state is retired on every departure, including cancellation and failure.
    wipe(&s_view, sizeof(s_view));
    s_pc_greeting_started_us = -1;
    s_pc_portrait_attempt = route == Route::LookingForPc14 && s_codex_owned ? s_codex_attempt : 0;
    s_swipe_active = false;
    ++s_navigation_revision;
    ++s_text_generation;
    if (route == Route::MakeItYours10) {
        s_options_page = OptionsPage::Menu;
        s_connections_from_options = false;
    }
    s_route = route;
    if (route == Route::SetupMenu) {
        if (kDeviceFirstSetup) {
            s_view.action_icon_size = kConnectionIconSize;
        }
        if (!s_connections_from_options) {
            s_options_from_setup = false;
        }
    }
    if (route == Route::Hello04 && !kDeviceFirstSetup) {
        s_hello_completed_at_us = -1;
        scene = prepared;
        ESP_LOGI(kTag, "Atlas route entered: %s", definition->name);
        return ESP_OK;
    }
    s_hello_waits_for_touch = false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (route == Route::OpenAISetup) {
        s_web_view.page = OpenAISetupPage::Starting;
        s_web_view.revision = ++s_web_revision;
        s_web_retired_revision = 0;
    } else if (route == Route::MuseSetup) {
        s_local_wifi.keyboard_touch = {};
        s_muse_contact = MuseControl::None;
        s_muse_retired_revision = 0;
        if (s_muse_draft.step == MuseSetupStep::Name) {
            error = begin_text_entry(s_local_wifi.entry, kMuseNameCapacity);
            if (error == ESP_OK) error = set_text_entry_text(s_local_wifi.entry, s_muse_draft.name);
        }
    } else if (route == Route::MuseGreeting) {
        s_view.line_count = 1;
        s_view.instant_lines[0] = true;
        error = prepare_caption("Touch Muse", 371, s_view.lines[0], 260);
        if (error == ESP_OK) ESP_LOGI(kTag, "Standalone first meeting: Touch Muse");
    } else
#endif
    if (route == Route::Hello04) {
        static constexpr char title[] = "Not connected";
        static constexpr char welcome[] = "Welcome!";
        static constexpr char connect[] = "Let's connect";
        const char *heading = s_first_run_intro == FirstRunIntro::Welcome ? welcome :
            s_first_run_intro == FirstRunIntro::Connect ? connect : title;
        error = set_scene_title(prepared, {heading, static_cast<uint16_t>(std::strlen(heading))});
        if (error == ESP_OK && s_first_run_intro != FirstRunIntro::None) {
            error = prepare_caption(s_first_run_intro == FirstRunIntro::Welcome ? "I'm Cody" : "Let's get you online",
                277, s_view.lines[0], 300);
            s_view.line_count = 1;
            s_view.instant_lines[0] = true;
        } else if (error == ESP_OK && kDeviceFirstSetup) {
            const bool saved = wifi != nullptr && wifi->credentials_configured;
            error = prepare_caption(saved ? "Previous Wi-Fi" : "Connect Cody to Wi-Fi", 223, s_view.lines[0]);
            s_view.lines[0].color = kPairingCaption;
            s_view.line_count = 1;
            if (error == ESP_OK && saved) {
                error = prepare_network_name(*wifi, 252, 1);
            }
        }
        if (error == ESP_OK) {
            error = prepare_action(s_first_run_intro == FirstRunIntro::Welcome ? OnboardingAction::Next :
                s_first_run_intro == FirstRunIntro::Connect ? OnboardingAction::NetworkSetup :
                OnboardingAction::OpenPairingGuide, true);
        }
        if (error == ESP_OK && s_first_run_intro == FirstRunIntro::Connect)
            error = prepare_alternative(OnboardingAction::Later, true);
    } else if (is_codex_event_route(route)) {
        error = prepare_event_content(prepared);
    } else if (s_home_wifi_flow && route == Route::Invitation05 && !s_home_wifi_intro) {
        refresh_wifi_mascot_theme();
        error = set_scene_title(prepared, {wifi_menu_art::kHeadingText, sizeof(wifi_menu_art::kHeadingText) - 1U});
        if (error == ESP_OK) error = LUNASHELL::DeviceSnapshotService::instance()
            .readHardwareStatus(s_connection_status);
        if (error == ESP_OK) {
            s_view.wifi_menu = true;
            update_wifi_menu_name(s_view, s_connection_status.ble);
            error = wifi_menu_art::prepare_identity(s_view.wifi_menu_name, s_view.lines[0]);
            if (error == ESP_OK) {
                s_view.line_count = 1;
                s_view.instant_lines[0] = true;
                error = prepare_action(OnboardingAction::PairCody, true);
            }
        }
        if (error == ESP_OK) error = prepare_alternative(OnboardingAction::LocalWifi, true);
    } else if (s_home_wifi_flow && route == Route::Invitation05) {
        static constexpr char title[] = "Bluetooth setup";
        error = set_scene_title(prepared, {title, sizeof(title) - 1U});
        if (error == ESP_OK) {
            const char *steps[] = {"1. Get Espressif app", "2. Scan Cody QR in app", "3. Choose your Wi-Fi", "Get the app"};
            const uint16_t tops[] = {140, 180, 220, 270};
            for (uint8_t index = 0; index < 4; ++index) {
                error = index == 3 ? UI::prepare_text(Typography::secondary(), steps[index],
                    {83, tops[index], 300, 25}, Theme::text_secondary, s_view.lines[index], 31) :
                    prepare_caption(steps[index], tops[index], s_view.lines[index], 300);
                if (error != ESP_OK) break;
                ++s_view.line_count;
            }
        }
        if (error == ESP_OK) {
            s_view.platform_choices = true;
            s_view.action_id = OnboardingAction::AppleApp;
            s_view.action_visible = true;
            s_view.alternative_id = OnboardingAction::AndroidApp;
            error = prepare_platform_choice(s_view.action, "iPhone", kIntroApple);
            if (error == ESP_OK) error = prepare_platform_choice(s_view.alternative, "Android", kIntroAndroid);
        }
    } else if (s_home_wifi_flow && route == Route::Install06) {
        static constexpr char title[] = "Get the app";
        error = set_scene_title(prepared, {title, sizeof(title) - 1U});
        s_view.qr_bounds = kLargeQrBounds;
    } else if (route == Route::Invitation05) {
        static constexpr const char *title = kDeviceFirstSetup ? "Wi-Fi setup" : "Get your phone";
        error = set_scene_title(prepared, {title, static_cast<uint16_t>(std::strlen(title))});
        if (error != ESP_OK) {
            return error;
        }
        if (kDeviceFirstSetup) {
            s_view.header_icon = CODY2D::ActionIcon::DownloadPhone;
            s_view.header_icon_bounds = kGuideGlyph;
        }
        constexpr const char *captions[] = {
            kDeviceFirstSetup ? "Get the Espressif app" : "Scan next QR for app.",
            kDeviceFirstSetup ? "Then open it and scan" : "Then scan pairing QR",
            kDeviceFirstSetup ? "the pairing QR." : "in the Espressif app.",
        };
        const uint16_t caption_top = kDeviceFirstSetup ? kGuideCaptionTop : 242;
        for (const char *text : captions) {
            error = prepare_caption(text, caption_top + s_view.line_count * 26U, s_view.lines[s_view.line_count]);
            if (error != ESP_OK) {
                return error;
            }
            if (kDeviceFirstSetup) {
                s_view.lines[s_view.line_count].color = kPairingCaption;
            }
            ++s_view.line_count;
        }
        error = prepare_action(kDeviceFirstSetup ? OnboardingAction::PairCody : OnboardingAction::ShowQr, true);
        if (error == ESP_OK && kDeviceFirstSetup) {
            error = prepare_alternative(OnboardingAction::ShowQr, true);
        }
    } else if (route == Route::Install06) {
        // The old decorative glyph occupied the common status band's space.
        s_view.qr_bounds = kLargeQrBounds;
    } else if (route == Route::Pairing07) {
        if (s_home_wifi_flow) {
            static constexpr char title[] = "Pair Cody";
            error = set_scene_title(prepared, {title, sizeof(title) - 1U});
        }
        s_view.qr_bounds = kSessionQrBounds;
        if (error == ESP_OK) error = prepare_caption("Starting Bluetooth",
            222, s_view.lines[0]);
        s_view.lines[0].color = prepared.definition->title_color;
        s_view.line_count = 1;
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::Cancel, s_pairing_owned && !s_command_pending);
        }
    } else if (route == Route::Failed08) {
        if (s_local_failure) {
            static constexpr char title[] = "Something went wrong";
            error = set_scene_title(prepared, {title, sizeof(title) - 1U});
            if (error != ESP_OK) return error;
        }
        std::snprintf(s_view.error_text, sizeof(s_view.error_text), "Error: 0x%lx",
            static_cast<unsigned long>(s_visible_error));
        error = prepare_caption(s_view.error_text, 300, s_view.lines[0]);
        s_view.line_count = 1;
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::Retry, false); // The current observation gates retry or cleanup.
        }
    } else if (route == Route::Online09) {
        // Returning from a child must re-evaluate the canonical connection,
        // even if it was already offline before the child was opened.
        s_online_presentation_current = false;
        if (kDeviceFirstSetup) {
            error = prepare_wifi_result(*wifi, prepared);
        } else {
            error = prepare_caption("Wi-Fi connected", 300, s_view.lines[0]);
            s_view.line_count = 1;
            if (error == ESP_OK) {
                error = prepare_action(OnboardingAction::Continue, true);
            }
        }
    } else if (route == Route::MakeItYours10) {
        s_preference_error = ESP_OK;
        error = prepare_options_content(prepared);
    } else if (route == Route::CodexReplace) {
        const char *title = s_codex_manage_repair ? "Pairing error" :
            s_codex_manage_pending ? "Pairing pending" : "Saved PC";
        error = set_scene_title(prepared, {title, static_cast<uint16_t>(std::strlen(title))});
        if (error == ESP_OK && kDeviceFirstSetup) {
            s_view.header_icon = CODY2D::ActionIcon::Link;
            s_view.header_icon_bounds = {209, 66, 48, 48};
            s_view.header_icon_color = s_codex_manage_repair ? kOfflineAmber : Theme::primary_muted;
            s_view.action_icon_size = 36;
            const char *detail = s_codex_manage_repair ? "Forget to repair pairing" :
                s_codex_manage_pending ? "Finish pairing or re-pair" : "PC name unavailable";
            error = prepare_caption(detail, 174, s_view.lines[0], 300);
            if (error == ESP_OK) {
                s_view.lines[0].color = kPairingCaption;
                error = prepare_caption("Wi-Fi network", 205, s_view.lines[1], 300);
                s_view.lines[1].color = kPairingCaption;
            }
            if (error == ESP_OK) { error = prepare_network_name(*wifi, 235, 2); }
        }
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::ReplacePairing, !s_codex_manage_repair);
        }
        if (error == ESP_OK) {
            error = prepare_alternative(OnboardingAction::KeepPairing, !s_codex_manage_repair);
        }
        if (error == ESP_OK) {
            CODY2D::TextLine unused;
            s_view.options_id = OnboardingAction::ForgetPairing;
            error = kDeviceFirstSetup
                ? prepare_saved_pc_action(s_view.options_id, true, s_view.options, unused)
                : prepare_button(s_view.options_id, "Forget", kOptionsBounds, true, false, s_view.options, unused);
        }
    } else if (route == Route::CodexForget) {
        static constexpr char title[] = "Forget this PC?";
        error = set_scene_title(prepared, {title, sizeof(title) - 1U});
        if (error == ESP_OK) {
            error = UI::prepare_text(Typography::system(), "Your Wi-Fi stays saved",
                {83, 213, 300, 32}, kPairingCaption, s_view.lines[0], 31);
            s_view.line_count = 1;
        }
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::ConfirmForget, true);
            s_view.action.caption.color = Theme::accent_error_icon;
        }
        if (error == ESP_OK) {
            error = prepare_alternative(OnboardingAction::KeepSaved, true);
        }
    } else if (route == Route::NetworkWait && s_startup_network_passive) {
        error = prepare_startup_content(prepared);
    } else if (route == Route::CodexChoice || route == Route::SetupMenu || route == Route::NetworkWait) {
        const auto primary = route == Route::CodexChoice ? OnboardingAction::AcceptCodex :
            route == Route::SetupMenu ? OnboardingAction::NetworkSetup : OnboardingAction::Later;
        const auto alternative = route == Route::CodexChoice ? OnboardingAction::DeclineCodex :
            route == Route::SetupMenu ? OnboardingAction::ConnectCodex : OnboardingAction::NetworkSetup;
        if (route == Route::CodexChoice) {
            const auto hint_top = static_cast<uint16_t>(prepared.title.bounds.y + prepared.title.bounds.height);
            if (hint_top >= kCodexChoiceConnectBounds.y) return ESP_ERR_INVALID_SIZE;
            const auto hint_height = static_cast<uint16_t>(kCodexChoiceConnectBounds.y - hint_top);
            error = UI::prepare_text(Typography::secondary(), "Use the same Wi-Fi as your PC",
                {kCodexChoiceConnectBounds.x, hint_top, kCodexChoiceConnectBounds.width, hint_height},
                kPairingCaption, s_view.lines[0], 31);
            if (error == ESP_OK) {
                s_view.line_count = 1;
                s_view.instant_lines[0] = true;
            }
        } else if (kDeviceFirstSetup && route == Route::SetupMenu) {
            error = prepare_caption("Choose what to connect", kConnectionsHintTop, s_view.lines[0], 300);
            s_view.lines[0].color = kPairingCaption;
            s_view.line_count = 1;
        } else if (kDeviceFirstSetup && route == Route::NetworkWait) {
            const char *heading = s_startup_wifi_error == ESP_OK ? "Offline" : "Connection unavailable";
            error = set_scene_title(prepared, {heading, static_cast<uint16_t>(std::strlen(heading))});
            if (error == ESP_OK) error = UI::prepare_text(Typography::secondary(), "Connect Cody to Wi-Fi",
                {93, kOfflineHintTop, 280, 25}, kPairingCaption, s_view.lines[0], 31);
            s_view.line_count = 1;
        }
        if (error == ESP_OK) {
            error = prepare_action(primary, true);
        }
        if (error == ESP_OK) {
            error = prepare_alternative(alternative,
                alternative != OnboardingAction::ConnectCodex || kCodexIntegrationEnabled);
        }
        if (error == ESP_OK && route == Route::SetupMenu && !kDeviceFirstSetup) {
            CODY2D::TextLine unused;
            s_view.options_id = OnboardingAction::Options;
            error = prepare_button(OnboardingAction::Options, "Options", kSetupOptionsBounds,
                true, false, s_view.options, unused);
        }
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
        if (error == ESP_OK && route == Route::SetupMenu && kDeviceFirstSetup) {
            s_relay_attempted = false;
            s_relay_result = {};
            error = prepare_relay_footer();
        }
#endif
    } else if (route == Route::ConnectCodex12) {
        static constexpr char title[] = "Pair Codex";
        error = set_scene_title(prepared, {title, sizeof(title) - 1U});
        const bool code_ready = s_codex_code[0] != '\0';
        if (error == ESP_OK && kDeviceFirstSetup) {
            error = prepare_device_pairing_content(code_ready);
        } else if (error == ESP_OK) {
            error = prepare_caption(code_ready ? "Share code in Codex" : "Creating pairing code",
                300, s_view.lines[0]);
            s_view.line_count = 1;
        }
        if (error == ESP_OK && !kDeviceFirstSetup && code_ready) {
            error = prepare_codex_code(s_view.lines[1]);
            s_view.instant_lines[1] = true;
            s_view.line_count = 2;
        } else if (error == ESP_OK && !kDeviceFirstSetup) {
            error = prepare_caption("One moment", 327, s_view.lines[1]);
            if (error == ESP_OK) {
                error = prepare_caption("About 30 seconds", 354, s_view.lines[2]);
            }
            s_view.line_count = 3;
        }
        if (error == ESP_OK) {
            error = prepare_action(code_ready ? OnboardingAction::Cancel : OnboardingAction::None, code_ready);
        }
    } else if (route == Route::CodexCleanup || route == Route::CodexForgotten) {
        const bool forgotten = route == Route::CodexForgotten;
        const bool forgetting = s_codex_cleanup == CodexCleanup::Forget;
        const char *title = forgotten ? "PC forgotten" : forgetting ? "Forgetting PC" : "Closing pairing";
        error = set_scene_title(prepared, {title, static_cast<uint16_t>(std::strlen(title))});
        if (error == ESP_OK) {
            const char *message = forgotten ? "Ready to pair again" : forgetting ? "Keeping your Wi-Fi" : "Please wait";
            error = UI::prepare_text(Typography::secondary(), message,
                {113, 300, 240, 28}, kPairingCaption, s_view.lines[0], 31);
            s_view.line_count = 1;
        }
        if (error == ESP_OK) {
            error = prepare_action(route == Route::CodexForgotten ? OnboardingAction::Done : OnboardingAction::None,
                                   route == Route::CodexForgotten);
        }
    } else if (route == Route::SetupComplete13) {
        error = prepare_caption("Your setup is saved", 300, s_view.lines[0]);
        s_view.line_count = 1;
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::LetsGo, true);
        }
    } else if (route == Route::Lost32) {
        if (wifi == nullptr) {
            const auto status = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(s_connection_status);
            if (status == ESP_OK) wifi = &s_connection_status.wifi;
            else ESP_LOGW(kTag, "Connection recovery Wi-Fi observation unavailable (%s)", esp_err_to_name(status));
        }
        s_view.recovery_cause = connection_recovery_cause(wifi);
        const char *title = ScreenText::kCodexConnectionLost;
        const char *hint = ScreenText::kCodexReconnectHint;
        auto action = OnboardingAction::Retry;
        switch (s_view.recovery_cause) {
        case RecoveryCause::WifiDisconnected:
            title = ScreenText::kWifiDisconnected;
            hint = ScreenText::kWifiRecoveryHint;
            action = OnboardingAction::LocalWifi;
            break;
        case RecoveryCause::WifiReconnecting:
            title = ScreenText::kWifiReconnecting;
            hint = ScreenText::kWifiReconnectingHint;
            action = OnboardingAction::LocalWifi;
            break;
        case RecoveryCause::WifiUnavailable:
            hint = ScreenText::kWifiStatusUnavailable;
            break;
        case RecoveryCause::Pc:
            break;
        }
        error = set_scene_title(prepared, {title, static_cast<uint16_t>(std::strlen(title))});
        if (error == ESP_OK) {
            error = prepare_caption(hint, ScreenLayout::kConnectionRecoveryCaptionTop, s_view.lines[0]);
            s_view.line_count = 1;
            s_view.instant_lines[0] = true;
        }
        if (error == ESP_OK) {
            error = prepare_action(action, true);
            UI::style_themed_button(s_view.action, onboarding_button_tone(OnboardingAction::Retry), standalone_ui_accent());
        }
    } else if (route == Route::LookingForPc14) {
        static constexpr char title[] = "Waiting for PC";
        error = set_scene_title(prepared, {title, sizeof(title) - 1U});
        if (error == ESP_OK && kDeviceFirstSetup) {
            refresh_wifi_mascot_theme();
            error = prepare_pc_portrait(PcPortrait::Looking, definition->background_rgb565);
        }
        s_view.line_count = 1;
        if (error == ESP_OK) {
            error = prepare_caption(ScreenText::kCodexReconnectHint, kDeviceFirstSetup ? kPcPortraitCaptionTop : kPcWaitCaptionTop,
                s_view.lines[0]);
        }
        if (error == ESP_OK) {
            error = prepare_caption("Pairing stays saved", kDeviceFirstSetup ? kPcPortraitDetailTop : kPcWaitDetailTop,
                s_view.lines[1]);
            if (kDeviceFirstSetup) {
                s_view.lines[1].color = kPairingCaption;
            }
            s_view.line_count = 2;
        }
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::Later, true);
        }
    } else if (route == Route::Connected15) {
        if (kDeviceFirstSetup) {
            static constexpr char title[] = "PC connected";
            error = set_scene_title(prepared, {title, sizeof(title) - 1U});
            if (error == ESP_OK) {
                refresh_wifi_mascot_theme();
                error = prepare_pc_portrait(PcPortrait::Resting, definition->background_rgb565);
            }
            if (error == ESP_OK) error = prepare_caption("Start a chat in Codex", kPcPortraitCaptionTop, s_view.lines[0]);
            s_view.line_count = 1;
        } else {
            error = prepare_caption(kCodexConnectedCaption, 300, s_view.lines[0]);
            if (error == ESP_OK) error = prepare_caption("Start a chat in Codex", 327, s_view.lines[1]);
            s_view.line_count = 2;
        }
        if (error == ESP_OK) {
            error = prepare_action(OnboardingAction::None, false);
        }
    }
    if (error == ESP_OK) {
        error = attach_content(prepared);
    }
    if (error != ESP_OK) {
        return error;
    }
    // Preserve the scroll position while discarding time spent on a preempting route.
    s_command_hints.sampled_us = -1;
    scene = prepared;
    ESP_LOGI(kTag, "Atlas route entered: %s", definition->name);
    return ESP_OK;
}

// scene: Receives the installation page while the action worker prepares its public QR.
// Exception: Returns the original scene or QR work admission error.
esp_err_t open_installation_qr(SceneFrame &scene)
{
    const auto error = enter_route(Route::Install06, scene);
    return error == ESP_OK ? enqueue(s_home_wifi_flow && s_home_wifi_apple ? Work::InstallQrApple : Work::InstallQr, 0) : error;
}

// route: Semantic route whose content follows the selected chat or its connection.
bool is_companion_route(Route route)
{
    return route == Route::Connected15 || route == Route::LookingForPc14 ||
        route == Route::Project17 || route == Route::Working18 || route == Route::Response19 ||
        route == Route::Paused20 || route == Route::Ended20 || route == Route::Lost32 ||
        route == Route::CompanionIdle16 || route == Route::ActivityUnavailable || is_codex_event_route(route);
}

// No parameters: local navigation only; no cancellation, dismissal or automatic reply is sent.
void reset_event_presentation()
{
    s_event_origin = EventOrigin::None;
    s_local_notification_id = 0;
    s_local_notification = {};
    s_local_notification_error = ESP_OK;
    s_local_notification_dirty = false;
    s_presented_event = {};
    s_event_stage = EventStage::Notice;
    s_event_retry = EventRetry::None;
    s_event_ui_error = ESP_OK;
    s_event_observation_error = ESP_OK;
    s_event_online = false;
    s_event_reply_admitted = false;
    s_event_dismiss_admitted = false;
    s_event_selected_id[0] = '\0';
    s_event_selection_target[0] = '\0';
    s_event_failure_page = s_event_choice_page = s_event_detail_page = 0;
}

// No parameters: projects the retained owner snapshot and reversible navigation into a route.
Route codex_event_destination()
{
    if (s_event_origin == EventOrigin::Local) return Route::CodexNotice;
    return event_presentation::destination(s_presented_event, s_event_stage,
                                           s_event_reply_admitted, s_event_observation_error);
}

// scene: Display-owned frame rebuilt from the retained canonical event, never from transport I/O.
// preserve_timing: Keeps the reading and scrolling clocks on the same route.
// Exception: Returns original route/layout errors.
esp_err_t render_codex_event(SceneFrame &scene, bool preserve_timing = false)
{
    // A real question/notification owns this view; its dwell cannot be charged as observed work.
    pause_activity_observation(s_activity_observation);
    s_swipe_active = false;
    const Route destination = codex_event_destination();
    const bool keep_time = preserve_timing && destination == s_route;
    const uint64_t previous_text_elapsed_us = scene.text_elapsed_us;
    const uint32_t previous_text_generation = scene.content.text_generation;
    esp_err_t error = enter_route(destination, scene);
    if (error == ESP_OK && keep_time) {
        scene.text_elapsed_us = previous_text_elapsed_us;
        s_text_generation = previous_text_generation;
        error = attach_content(scene);
    }
    if (error == ESP_OK && s_event_origin != EventOrigin::Local) {
        set_companion_audio_visible(true);
    }
    return error;
}

// scene: Display-owned frame for the selected local record, independent of CCP.
// changed: Receives whether record state or reveal timing rebuilt the scene.
// Exception: Returns only rendering errors; source failures remain visible.
esp_err_t update_local_notification(SceneFrame &scene, bool &changed)
{
    const auto previous_error = s_local_notification_error;
    const bool previous_read = s_local_notification.read;
    if (s_local_notification_error != ESP_ERR_NOT_FOUND) {
        s_local_notification_error = read_notification(s_local_notification_id, s_local_notification);
    }
    if (s_local_notification_error != previous_error || s_local_notification.read != previous_read) {
        s_event_detail_page = 0;
        s_local_notification_dirty = true;
    }
    if (s_local_notification_dirty || s_route != Route::CodexNotice) {
        s_local_notification_dirty = false;
        changed = true;
        return render_codex_event(scene, true);
    }
    if (!scene.valid || scene.definition == nullptr) return ESP_ERR_INVALID_STATE;
    uint16_t preceding = scene.definition->title_visible ? scene.title.text.length : 0;
    bool refresh = actions_ready(scene) != s_view.actions_visible;
    for (uint8_t index = 0; index < s_view.line_count; ++index) {
        refresh = refresh || line_visible_characters(scene, index, preceding) != s_view.visible_characters[index];
        if (!s_view.instant_lines[index]) preceding += s_view.lines[index].text.length;
    }
    if (refresh) {
        changed = true;
        return attach_content(scene);
    }
    return ESP_OK;
}

#if !defined(CODY_DEVICE_UI_ONLY)
// cue: Existing semantic sound governed by the shared master/quiet/standby audio owner.
// Exception: Logs optional audio failures; the owner retains their canonical playback result.
void notify_event_audio(CodexAudioCue cue)
{
    CodexAudioStatus status;
    const esp_err_t error = notify_codex_audio(cue, status);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Optional Codex event cue failed (%s)", esp_err_to_name(error));
    }
}
#endif

// awake_time_us: Existing awake clock; standby cannot accumulate overdue reminders.
// Exception: Logs optional playback failures; their real outcome remains owned by shared audio.
void advance_question_audio(int64_t awake_time_us)
{
    if (s_event_origin == EventOrigin::Local) return;
#if defined(CODY_DEVICE_UI_ONLY)
    // The effects controller owns reminders even while another page is visible.
    (void)awake_time_us;
#else
    const auto alert = question_audio_due(s_presented_event,
        s_event_online && s_event_observation_error == ESP_OK && is_codex_event_route(s_route),
        s_event_reply_admitted || s_event_dismiss_admitted, awake_time_us, s_question_audio_schedule);
    if (alert == QuestionAudioAlert::None) {
        return;
    }
    CodexAudioStatus status;
    const esp_err_t error = notify_question_audio(alert, status);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Optional question alert failed: kind=%u (%s)",
            static_cast<unsigned>(alert), esp_err_to_name(error));
    }
#endif
}

// link: Canonical connection validity used only to gate an explicit new Send.
// scene: Current companion frame, retained through disconnects and activity/battery transitions.
// awake_time_us: Awake route clock for question reminders, independent of animation pause.
// changed: Receives whether the event presentation needs rendering.
// handled: True while an event or explicit event-read error owns the current screen.
// Exception: Returns presentation errors; an optional snapshot failure has a visible Retry path.
esp_err_t present_codex_event(const LUNASHELL::CodexLinkSnapshot &link, SceneFrame &scene,
                             int64_t awake_time_us, bool &changed, bool &handled)
{
    handled = false;
    if (s_event_origin == EventOrigin::Local) {
        handled = true;
        return update_local_notification(scene, changed);
    }
    const bool in_options = s_route == Route::MakeItYours10;
    if (!in_options && s_event_observation_error != ESP_OK) {
        s_question_audio_schedule.last_attempt_at_us = -1;
        handled = true; // Only the visible Retry requests another failed observation.
        return ESP_OK;
    }
    auto &observed = s_observed_event;
    const esp_err_t read_error =
        LUNASHELL::DeviceSnapshotService::instance().readCodexEventObservation(observed);
    // The scene needs event metadata only; private response text belongs to the speech owner.
    wipe(observed.reply_speech, sizeof(observed.reply_speech));
    if (read_error != ESP_OK) {
        s_question_audio_schedule.last_attempt_at_us = -1;
        if (in_options) {
            // A failed optional read supplies no event that may interrupt settings.
            return ESP_OK;
        }
        s_event_observation_error = read_error;
        s_event_online = false;
        handled = true;
        changed = true;
        ESP_LOGE(kTag, "Optional Codex event observation failed; explicit Retry available (%s)",
            esp_err_to_name(read_error));
        return render_codex_event(scene);
    }
    if (in_options) {
        s_event_observation_error = ESP_OK;
    }
    using Kind = LUNASHELL::CodexEventKind;
    using State = LUNASHELL::CodexEventState;
    const bool have_event = observed.kind != Kind::None && observed.request_id[0] != '\0';
    const bool selected_notification = s_inbox_available &&
        std::strcmp(s_open_notification, observed.request_id) == 0;
    if (s_inbox_available && !selected_notification &&
        observed.state != State::Sending && observed.state != State::Received) {
        if (is_codex_event_route(s_route)) {
            // A refresh never replaces the exact detail the user is reading.
            if (s_open_notification[0] != '\0' && !s_event_dismiss_admitted) {
                handled = true;
                if (s_event_online) {
                    s_event_online = false;
                    changed = true;
                    return render_codex_event(scene, true);
                }
                return ESP_OK;
            }
            s_open_notification[0] = '\0';
            reset_event_presentation();
            changed = true;
            return enter_route(Route::Connected15, scene);
        }
        return ESP_OK;
    }
    if (!have_event) {
        s_question_audio_schedule.last_attempt_at_us = -1;
        const bool retained_detail = s_presented_event.request_id[0] != '\0' && !s_event_dismiss_admitted;
        if (retained_detail) {
            // EVENT none cannot answer, cancel or acknowledge a question, including
            // a terminal outcome the user has not dismissed. Keep it explicitly stale.
            handled = true;
            if (s_event_online) {
                s_event_online = false;
                changed = true;
                return render_codex_event(scene, true);
            }
            return ESP_OK;
        }
        if (is_codex_event_route(s_route)) {
            s_open_notification[0] = '\0';
            reset_event_presentation();
            changed = true;
            return enter_route(Route::Connected15, scene);
        }
        return ESP_OK;
    }
    handled = true;
    const bool same_request = std::strcmp(observed.request_id, s_presented_event.request_id) == 0;
    const bool online = link.data_valid && !link.data_stale && link.state == CodexState::Connected &&
        observed.data_valid && !observed.data_stale;
    if (same_request && observed.revision == s_presented_event.revision &&
        online == s_event_online && s_route == codex_event_destination()) {
        advance_question_audio(awake_time_us);
        return ESP_OK;
    }
    const bool selected_question = !same_request &&
        ((s_event_selection_target[0] != '\0' && std::strcmp(observed.request_id, s_event_selection_target) == 0) ||
         (s_presented_event.selection_request_id[0] != '\0' &&
          std::strcmp(observed.request_id, s_presented_event.selection_request_id) == 0));
    const State previous_state = s_presented_event.state;
    if (same_request && s_event_stage == EventStage::Notice && observed.revision != s_presented_event.revision) {
        // An owner update can reduce the number of read-only detail pages.
        s_event_detail_page = 0;
    }
    if (!same_request) {
        reset_event_presentation();
    }
    s_presented_event = observed;
    s_event_origin = EventOrigin::Codex;
    s_event_online = online;
    if (selected_question || (selected_notification && !same_request)) s_event_stage = EventStage::Notice;
    if (!online || observed.last_error != ESP_OK || observed.selection_request_id[0] == '\0') {
        s_event_selection_target[0] = '\0';
    }
    s_companion_seen_selection = true;
    if (!same_request || (observed.state != previous_state && LUNASHELL::codexEventIsTerminal(observed.state))) {
        // A terminal owner result retires any failed local admission; Retry must
        // never resurrect an expired/rejected response or replace OK with Send.
        s_event_ui_error = ESP_OK;
        s_event_retry = EventRetry::None;
        s_event_dismiss_admitted = false;
    }
    if (observed.state == State::Sending || observed.state == State::Received) {
        s_event_reply_admitted = true;
        s_event_stage = EventStage::Waiting;
        s_event_ui_error = ESP_OK;
        s_event_retry = EventRetry::None;
        std::memcpy(s_event_selected_id, observed.selected_id, sizeof(s_event_selected_id));
    }
    changed = true;
    const esp_err_t error = render_codex_event(scene, same_request);
    if (error != ESP_OK) {
        return error;
    }
#if !defined(CODY_DEVICE_UI_ONLY)
    if (s_route == Route::ReplySent31) {
        if (std::strcmp(s_last_delivered_audio_request, observed.request_id) != 0) {
            std::memcpy(s_last_delivered_audio_request, observed.request_id, sizeof(s_last_delivered_audio_request));
            notify_event_audio(CodexAudioCue::AnswerReceived);
        }
        std::memcpy(s_last_event_audio_request, observed.request_id, sizeof(s_last_event_audio_request));
    } else if (std::strcmp(s_last_event_audio_request, observed.request_id) != 0) {
        std::memcpy(s_last_event_audio_request, observed.request_id, sizeof(s_last_event_audio_request));
        // Each sound names an observed event. A completed response is not proof
        // of passed checks, and a permission request is still handled on the PC.
        switch (observed.kind) {
        case Kind::Question: break; // Pending-question cadence owns both initial and reminder alerts.
        case Kind::ApprovalOnPc: notify_event_audio(CodexAudioCue::ApprovalRequired); break;
        case Kind::ChecksFailed: notify_event_audio(CodexAudioCue::ChecksFailed); break;
        case Kind::ChecksPassed: notify_event_audio(CodexAudioCue::ChecksPassed); break;
        case Kind::ChecksRunning: notify_event_audio(CodexAudioCue::Running); break;
        case Kind::PrPending:
        case Kind::ReplyReady:
        case Kind::Notice: notify_event_audio(CodexAudioCue::ResponseReady); break;
        case Kind::None: break;
        }
    }
#endif
    advance_question_audio(awake_time_us);
    return ESP_OK;
}

// scene: Current event view; source selection and replies retain their distinct owners.
// selected: Explicit control from the retained plan whose gesture has completed.
// Exception: Returns layout errors; owner admission failures remain visible and logged.
esp_err_t activate_event_action(SceneFrame &scene, const event_presentation::Action &selected)
{
    if (s_event_origin == EventOrigin::Local) {
        if (!selected.enabled) return ESP_OK;
        if (selected.id == event_presentation::ActionId::Back) {
            reset_event_presentation();
            return enter_route(Route::Connected15, scene);
        }
        if (selected.id != event_presentation::ActionId::Dismiss || s_local_notification_error != ESP_OK)
            return ESP_ERR_INVALID_STATE;
        s_event_ui_error = mark_notification_read(s_local_notification_id);
        s_local_notification_error = read_notification(s_local_notification_id, s_local_notification);
        s_event_detail_page = 0;
        return render_codex_event(scene, true);
    }
    if (s_inbox_available && s_open_notification[0] != '\0' &&
        selected.id == event_presentation::ActionId::Back && selected.enabled &&
        (s_event_stage == EventStage::Choices || s_event_stage == EventStage::Questions ||
         s_event_stage == EventStage::Failures || s_event_stage == EventStage::Notice)) {
        s_open_notification[0] = '\0';
        reset_event_presentation();
        return enter_route(Route::Connected15, scene);
    }
    auto navigation = event_navigation();
    event_presentation::Effect effect;
    const esp_err_t decision_error = event_presentation::activate(s_presented_event,
        event_context(), selected, navigation, effect);
    if (decision_error != ESP_OK) {
        ESP_LOGE(kTag, "Event admission rejected (%s)", esp_err_to_name(decision_error));
        return decision_error;
    }
    retain_event_navigation(navigation, effect);
    if (effect == event_presentation::Effect::Render) { return render_codex_event(scene); }
    if (effect == event_presentation::Effect::Observe) {
        s_event_observation_error = ESP_OK;
        s_view.action.enabled = false;
        ++s_navigation_revision;
        return attach_content(scene);
    }
    if (effect == event_presentation::Effect::SelectQuestion) {
        const esp_err_t error = LUNASHELL_codex_event_select(selected.request_id);
        s_event_ui_error = error;
        if (error == ESP_OK) {
            // This is local admission, not an assumed source change. Full choices
            // remain those of the current event until the canonical EVENT arrives.
            std::memcpy(s_event_selection_target, selected.request_id, sizeof(s_event_selection_target));
        } else {
            ESP_LOGE(kTag, "Question selection admission failed (%s)", esp_err_to_name(error));
        }
        return render_codex_event(scene, true);
    }
    const bool reply = effect == event_presentation::Effect::Reply;
    if (!reply && effect != event_presentation::Effect::Dismiss) { return ESP_ERR_INVALID_STATE; }
    const esp_err_t error = reply
        ? LUNASHELL_codex_event_reply(s_presented_event.request_id, s_event_selected_id)
        : LUNASHELL_codex_event_dismiss(s_presented_event.request_id);
    s_event_ui_error = error;
    s_event_retry = reply ? EventRetry::Reply : EventRetry::Dismiss;
    if (error == ESP_OK) {
        if (reply) {
            s_event_reply_admitted = true;
            s_event_stage = EventStage::Waiting;
        } else {
            s_event_dismiss_admitted = true;
        }
    } else {
        ESP_LOGE(kTag, "Codex event %s admission failed; explicit Retry available (%s)",
            reply ? "reply" : "dismiss", esp_err_to_name(error));
    }
    return render_codex_event(scene, true);
}

// message: Genuine hook phase caption used when no current explicit purpose is available.
// description: Bounded authenticated ASCII purpose, empty when absent or expired.
// active_time_us: Pausable scene clock used only for local readable marquee dwell.
// Exception: Returns rejected metadata size or the original native text layout error.
esp_err_t prepare_activity_detail(const char *message, const char *description, int64_t active_time_us)
{
    // Purpose and fallback captions share the real 320-pixel native viewport.
    // Reusing unchanged text retains its marquee clock across admitted phase changes.
    const char *effective_description = description[0] == '\0' ? message : description;
    const bool text_changed = std::strcmp(s_view.activity_description.text, effective_description) != 0;
    s_view.line_count = 0;
    const esp_err_t description_error = prepare_activity_description(
        s_view.activity_description, SceneData::body_font, effective_description, active_time_us);
    if (description_error != ESP_OK) {
        return description_error;
    }
    if (text_changed) {
        ++s_activity_description_revision;
    }
    return ESP_OK;
}

// active_time_us: Pausable scene clock; this animation never extends real activity freshness.
// scene: Current frame whose description-only damage is refreshed at each visible pixel step.
// changed: Receives a native render request only when the measured text offset changes.
// Exception: Returns the original native text or content preparation error.
esp_err_t advance_activity_description(int64_t active_time_us, SceneFrame &scene, bool &changed)
{
    bool moved = false;
    const esp_err_t error = CODY::advance_activity_description(
        s_view.activity_description, SceneData::body_font, active_time_us, moved);
    if (error != ESP_OK) {
        return error;
    }
    if (moved) {
        ++s_activity_description_revision;
        scene.activity_description_revision = s_activity_description_revision;
        changed = true;
    }
    return ESP_OK;
}

// active_time_us: Pausable UI clock used solely for description scrolling.
// scene: Persistent companion frame with no invented Codex activity or model.
// changed: Receives whether visible content or marquee position changed.
// Exception: Returns original native title, overlay and content preparation failures.
esp_err_t present_local_companion(int64_t active_time_us, SceneFrame &scene, bool &changed)
{
    if (s_local_presentation_valid && !s_home_codex && s_route == Route::CompanionIdle16) {
        return advance_activity_description(active_time_us, scene, changed);
    }
    s_local_presentation_valid = false;
    const char *title = "Local mode";
    esp_err_t error = enter_route(Route::CompanionIdle16, scene);
    if (error == ESP_OK) {
        const size_t title_length = std::strlen(title);
        if (scene.title.text.length != title_length ||
            std::strncmp(scene.title.text.characters, title, title_length) != 0) {
            ++s_text_generation;
            error = set_scene_title(scene, {title, static_cast<uint16_t>(title_length)});
        }
    }
    if (error == ESP_OK) {
        error = set_scene_activity_overlay(scene, ActivityOverlayState::Hidden);
    }
    if (error == ESP_OK) {
        error = prepare_activity_detail("Device ready", "", active_time_us);
    }
    if (error == ESP_OK) {
        error = attach_content(scene);
    }
    if (error != ESP_OK) {
        return error;
    }
    // Transport heartbeats never restart the local companion route.
    s_home_codex = false;
    s_local_presentation_valid = true;
    set_companion_audio_visible(false);
    changed = true;
    return ESP_OK;
}

// active_time_us: Pausable UI clock used only for session dwell and description scrolling.
// scene: Current frame replaced only when visible state or selected identity changes.
// changed: Receives whether scene content needs a new native render.
// wifi: Current canonical association and address observation from the same display tick.
// Exception: Returns the original layout/text error without disguising it as connection success.
esp_err_t present_companion_activity_content(int64_t active_time_us, SceneFrame &scene, bool &changed,
    const LUNASHELL::WifiSnapshot *wifi)
{
    if (!is_companion_route(s_route)) {
        return ESP_OK;
    }
    const esp_err_t technical_error = LUNASHELL::DeviceSnapshotService::instance().readCodexTechnicalObservation(
        s_technical_observation);
    if (technical_error != ESP_OK) {
        ESP_LOGE(kTag, "Companion technical observation failed (%s)", esp_err_to_name(technical_error));
        return technical_error;
    }
    // Both activity and lifecycle now come from the same canonical mutex acquisition.
    const auto &link = s_technical_observation.link;
    const auto &technical = s_technical_observation.technical;
    const int64_t now_us = esp_timer_get_time();
    const bool transport_ready = LUNASHELL::codex_presence::ready_current(link, now_us);
    const auto cause = connection_recovery_cause(wifi);
    const bool wifi_needs_recovery = cause == RecoveryCause::WifiDisconnected ||
        (s_route == Route::Lost32 && cause == RecoveryCause::WifiReconnecting);
    // A current LAN loss takes priority over the old READY lease. Otherwise only
    // the retained transport can establish a disconnect; chat hooks cannot.
    const bool transport_lost = !transport_ready && link.data_valid && !link.data_stale && link.retained_link_present &&
        ((home_is_reconnecting(link) && link.last_error != ESP_OK) ||
            (link.state == CodexState::Connected && link.ready_at_us > 0 && now_us >= link.ready_at_us));
    if (s_home_codex && (wifi_needs_recovery || transport_lost)) {
        if (s_route == Route::Lost32 && s_view.recovery_cause == cause) return ESP_OK;
        const Route previous = s_route;
        const auto error = enter_route(Route::Lost32, scene, wifi);
        if (error == ESP_OK) {
            notify_companion_transition(previous, Route::Lost32, link.activity.state, link.activity.chat_id);
            changed = true;
        }
        return error;
    }
    if (!transport_ready || !LUNASHELL::codex_presence::is_open(link.app_presence, now_us)) {
        return present_local_companion(active_time_us, scene, changed);
    }
    const bool restoring_codex = !s_home_codex || s_local_presentation_valid || s_route == Route::Lost32;
    if (restoring_codex) {
        // Source restoration is a visible transition even before the first ACTIVITY.
        s_local_presentation_valid = false;
        s_presented_activity = {};
        s_presented_compaction = LUNASHELL::CodexCompactionState::None;
        s_presented_compaction_feedback = false;
        s_home_ready_dwell = {};
        s_home_reply_dwell = {};
        s_activity_observation = {};
        s_companion_seen_selection = false;
        s_home_codex = true;
    }
    using Activity = LUNASHELL::CodexActivityState;
    using Compaction = LUNASHELL::CodexCompactionState;
    const auto &activity = link.activity;
    const bool current_link = link.data_valid && !link.data_stale && link.state == CodexState::Connected;
    const bool reconnecting = home_is_reconnecting(link);
    const bool technical_owner = technical.data_valid && technical.compaction_valid && technical.chat_id[0] != '\0' &&
        std::strcmp(technical.chat_id, activity.chat_id) == 0;
    // ACTIVITY and TECH can arrive separately. A known lifecycle remains explicitly
    // stale until the matching revision arrives; it cannot become a current new-turn fact.
    const bool coherent_technical = technical_owner && activity.data_valid && !activity.data_stale &&
        technical.revision == activity.revision;
    Compaction compaction = technical_owner ? technical.compaction : Compaction::None;
    if ((!current_link || technical.data_stale || !coherent_technical) && compaction == Compaction::Active) { compaction = Compaction::Stale; }
    const bool compacting = compaction == Compaction::Active && current_link && !technical.data_stale;
    const uint64_t receipt_age_us = technical.received_at_us > 0 && now_us >= technical.received_at_us ?
        static_cast<uint64_t>(now_us - technical.received_at_us) : 0;
    const bool refreshed_feedback = current_link && coherent_technical && compaction == Compaction::Refreshed && !technical.data_stale &&
        technical.compaction_age_valid && technical.compaction_age_at_receive_us < 3000000 &&
        receipt_age_us < 3000000 - technical.compaction_age_at_receive_us;
    const bool compaction_changed = compaction != s_presented_compaction || refreshed_feedback != s_presented_compaction_feedback;
    const bool current_work = current_link && activity.data_valid && !activity.data_stale &&
        (activity.state == Activity::Working || activity.state == Activity::Editing || activity.state == Activity::Running);
    const bool native_attention = current_link && activity.data_valid && !activity.data_stale &&
        activity.state == Activity::Paused;
    const char *description = current_work && link.state == LUNASHELL::CodexLinkState::Connected ?
        activity.description : "";
    if (native_attention) { description = "Approve on your PC"; }
    else if (compacting) { description = "Compacting context; please wait"; }
    else if (refreshed_feedback) { description = technical.context_valid && !technical.context_stale ?
        "Context refreshed" : "Context refreshed; counters pending"; }
    else if (compaction == Compaction::Orphaned) { description = "Compaction not fully observed"; }
    else if (compaction == Compaction::Interrupted) { description = "Compaction interrupted"; }
    else if (compaction == Compaction::Stale) { description = "Compaction updates are STALE"; }
    bool reply_introduction = false;
    const esp_err_t reply_error = advance_home_reply_dwell(s_home_reply_dwell,
        current_link && activity.data_valid && !activity.data_stale && activity.state == Activity::ResponseReady,
        activity.chat_id, active_time_us, reply_introduction);
    if (reply_error != ESP_OK) {
        return reply_error;
    }
    ActivityOverlayState overlay = ActivityOverlayState::Hidden;
    if (current_link && activity.data_valid && !activity.data_stale) {
        if (current_work) {
            overlay = ActivityOverlayState::Working;
        } else if (activity.state == Activity::Paused) {
            overlay = ActivityOverlayState::Waiting;
        } else if (activity.state == Activity::ResponseReady && reply_introduction) {
            overlay = ActivityOverlayState::ResponseReady;
        }
    }
    if (compacting) { overlay = ActivityOverlayState::Compacting; }
    const bool overlay_changed = scene.activity_overlay.state != overlay;
    const esp_err_t overlay_error = set_scene_activity_overlay(scene, overlay);
    if (overlay_error != ESP_OK) {
        return overlay_error;
    }
    changed = changed || overlay_changed;
    const bool same_chat = std::strcmp(activity.chat_id, s_presented_activity.chat_id) == 0;
    const bool attention = compacting || (current_link && activity.data_valid && !activity.data_stale && activity.state == Activity::Paused);
    const esp_err_t observation_error = advance_activity_observation(s_activity_observation, activity.state,
        current_link && activity.data_valid && !activity.data_stale, activity.chat_id, active_time_us);
    if (observation_error != ESP_OK) {
        return observation_error;
    }
    const Activity work_phase = s_activity_observation.presented_phase;
    // Canonical Active compaction already passed source/receipt TTLs, so its elapsed sum is bounded.
    const int64_t displayed_elapsed_us = compacting && technical.compaction_age_valid ?
        static_cast<int64_t>(technical.compaction_age_at_receive_us + receipt_age_us) :
        current_work ? s_activity_observation.operation_elapsed_us : -1;
    s_view.activity_identity.compaction_timer = compacting;
    Route destination = Route::Connected15;
    const char *message = kCodexConnectedCaption;
    if (!link.data_valid || link.data_stale || link.state != CodexState::Connected) {
        if (!s_companion_seen_selection && !reconnecting) {
            return ESP_OK;
        }
        destination = reconnecting ? Route::LookingForPc14 : Route::Lost32;
        message = reconnecting ? "Retrying PC connection" : "PC connection unavailable";
    } else if (!activity.data_valid || activity.data_stale) {
        // The initial READY can precede ACTIVITY. Until the first activity reply,
        // screen 15 claims PC presence only and never invents a chat state.
        if (activity.last_attempt_at_us == 0 && !s_companion_seen_selection) {
            if (restoring_codex) {
                changed = true;
                return enter_route(Route::Connected15, scene);
            }
            return ESP_OK;
        }
        destination = Route::ActivityUnavailable;
        message = "Activity unavailable";
    } else {
        switch (activity.state) {
        case Activity::None:
            destination = s_companion_seen_selection ? Route::CompanionIdle16 : Route::Connected15;
            break;
        case Activity::Active:
            destination = Route::Project17;
            message = "Codex active";
            break;
        case Activity::Working:
            destination = Route::Working18;
            message = "Processing your request";
            break;
        case Activity::Editing:
            destination = Route::Working18;
            message = work_phase == Activity::Editing ? "Editing your code" : "Processing your request";
            break;
        case Activity::Running:
            destination = Route::Working18;
            message = work_phase == Activity::Running ? "Running a command" : "Processing your request";
            break;
        case Activity::ResponseReady:
            destination = reply_introduction ? Route::Response19 : Route::CompanionIdle16;
            message = reply_introduction ? "Open Codex to review" : kCodexConnectedCaption;
            break;
        case Activity::Paused:
            destination = Route::Paused20;
            message = "Approve on your PC";
            break;
        case Activity::Interrupted:
            destination = Route::Paused20;
            message = "Paused in Codex";
            break;
        case Activity::Ended:
            if (!same_chat || s_session_ended_at_us < 0) {
                s_session_ended_at_us = active_time_us;
            }
            destination = active_time_us - s_session_ended_at_us < 5LL * 1000000LL
                ? Route::Ended20 : Route::CompanionIdle16;
            message = kCodexConnectedCaption;
            break;
        case Activity::Unavailable:
            destination = Route::ActivityUnavailable;
            message = "Activity unavailable";
            break;
        }
        if (activity.state != Activity::Ended) {
            s_session_ended_at_us = -1;
        }
        if (activity.state != Activity::None) {
            s_companion_seen_selection = true;
        }
    }
    if (compacting && !native_attention) {
        destination = Route::Working18;
        message = "Compacting context";
    }
    // Model/cost changes update Home without re-entering the route or replaying speech/title reveal.
    const auto model_cost = observed_model_cost(link, technical);
    const bool home_identity = destination != Route::Connected15 && destination != Route::LookingForPc14;
    const char *home_model = home_identity ? model_cost.model : "";
    const auto home_cost = home_identity ? model_cost.band : LUNASHELL::CodexCostBand::Unknown;
    bool model_cost_changed = false;
    const esp_err_t model_error = set_activity_model_cost(s_view.activity_identity, SceneData::body_font,
        home_model, home_cost, active_time_us, model_cost_changed);
    if (model_error != ESP_OK) { return model_error; }
    if (model_cost_changed) { ++s_activity_identity_revision; }
    if (!compaction_changed && s_route == destination && same_chat && activity.state == s_presented_activity.state &&
        std::strcmp(activity.project, s_presented_activity.project) == 0 &&
        std::strcmp(activity.branch, s_presented_activity.branch) == 0 &&
        std::strcmp(activity.description, s_presented_activity.description) == 0 &&
        work_phase == s_presented_work_phase &&
        activity.data_valid == s_presented_activity.data_valid &&
        activity.data_stale == s_presented_activity.data_stale) {
        esp_err_t error = advance_activity_description(active_time_us, scene, changed);
        bool identity_changed = false;
        if (error == ESP_OK) {
            error = advance_activity_identity(s_view.activity_identity, SceneData::body_font, active_time_us,
                attention, displayed_elapsed_us, identity_changed);
        }
        if (identity_changed || model_cost_changed) {
            capture_scene_activity_identity(scene, &s_view.activity_identity, s_activity_identity_revision);
            changed = true;
        }
        return error;
    }
    const bool work_route_unchanged = s_route == Route::Working18 && destination == s_route;
    const bool work_identity_unchanged =
        std::strcmp(activity.project, s_presented_activity.project) == 0 &&
        std::strcmp(activity.branch, s_presented_activity.branch) == 0;
    const bool work_observations_current =
        activity.data_valid && !activity.data_stale &&
        s_presented_activity.data_valid && !s_presented_activity.data_stale;

    // Keep reveal and scroll clocks when only a current work detail changes.
    const bool only_work_detail_changed =
        work_route_unchanged && same_chat && work_identity_unchanged &&
        work_observations_current && s_view.activity_identity.project_line.valid;
    const Route previous_route = s_route;
    const bool headline_changed = work_phase != s_presented_work_phase || compaction_changed;
    const char *headline = nullptr;
    // Attention/compaction/connection take priority over the ordinary work caption.
    if (native_attention) {
        headline = "Waiting for you";
    } else if (compacting) {
        headline = "Compacting";
    } else if (reconnecting) {
        headline = "Connecting";
    } else if (!current_link) {
        headline = "Disconnected";
    } else if (activity.data_valid && !activity.data_stale) {
        if (current_work) {
            switch (work_phase) {
            case Activity::Editing:
                headline = "Editing code";
                break;
            case Activity::Running:
                headline = "Running command";
                break;
            default:
                headline = "Working";
                break;
            }
        } else if (activity.state == Activity::Paused) {
            headline = "Waiting for you";
        } else if (activity.state == Activity::ResponseReady && reply_introduction) {
            headline = "Chat waiting";
        } else if (activity.state == Activity::Interrupted) {
            headline = "Interrupted";
        }
    }
    s_presented_activity = activity;
    s_presented_work_phase = work_phase;
    s_presented_compaction = compaction;
    s_presented_compaction_feedback = refreshed_feedback;
    if (only_work_detail_changed) {
        // Only an admitted subtype changes the headline; purpose updates preserve its reveal clock.
        esp_err_t error = prepare_activity_detail(message, description, active_time_us);
        if (error == ESP_OK) {
            bool identity_changed = false;
            error = advance_activity_identity(s_view.activity_identity, SceneData::body_font, active_time_us,
                attention, displayed_elapsed_us, identity_changed);
        }
        if (error == ESP_OK && headline_changed && headline != nullptr) {
            ++s_text_generation;
            error = set_scene_title(scene, {headline, static_cast<uint16_t>(std::strlen(headline))});
        }
        changed = true;
        if (error == ESP_OK) {
            error = attach_content(scene);
        }
        if (error == ESP_OK && (!compacting || native_attention) && (!compaction_changed || native_attention)) {
            notify_companion_transition(previous_route, destination, activity.state, activity.chat_id);
        }
        return error;
    }
    esp_err_t error = enter_route(destination, scene);
    if (error != ESP_OK) {
        changed = true;
        return error;
    }
    error = set_scene_activity_overlay(scene, overlay);
    if (error != ESP_OK) {
        return error;
    }
    if (headline != nullptr) {
        ++s_text_generation;
        error = set_scene_title(scene, {headline, static_cast<uint16_t>(std::strlen(headline))});
        if (error != ESP_OK) {
            return error;
        }
    }
    if (destination == Route::Connected15) {
        changed = true;
        return error;
    }
    // The shared native identity layer measures long labels and owns project/branch/model rotation.
    // Its fixed row replaces both legacy project-copy slots and their small debug buffers.
    const char *project = current_link && activity.data_valid && !activity.data_stale ? activity.project : "";
    const char *branch = current_link && activity.data_valid && !activity.data_stale ? activity.branch : "";
    error = prepare_activity_identity(s_view.activity_identity, SceneData::body_font,
        project, branch, active_time_us);
    if (error == ESP_OK) {
        error = set_activity_model_cost(s_view.activity_identity, SceneData::body_font,
            home_model, home_cost, active_time_us, model_cost_changed);
    }
    if (error == ESP_OK) {
        bool identity_changed = false;
        s_view.activity_identity.compaction_timer = compacting;
        error = advance_activity_identity(s_view.activity_identity, SceneData::body_font, active_time_us,
            attention, displayed_elapsed_us, identity_changed);
        ++s_activity_identity_revision;
    }
    s_view.line_count = 0;
    if (error == ESP_OK) {
        error = prepare_activity_detail(message, description, active_time_us);
    }
    if (error == ESP_OK) {
        error = attach_content(scene);
    }
    if (error == ESP_OK) {
        set_companion_audio_visible(true);
        if ((!compacting || native_attention) && (!compaction_changed || native_attention)) {
            notify_companion_transition(previous_route, destination, activity.state, activity.chat_id);
        }
    }
    changed = true;
    return error;
}

// active_time_us: Existing pausable display clock, never a new periodic worker.
// scene: Home frame borrowing stable owner captions until retirement.
// changed: Accumulates native scene damage and finite-footer motion or retirement.
// wifi: Current canonical observation if one was acquired by the caller.
// Exception: Returns original content, token or native glyph preparation failures.
esp_err_t present_companion_activity(int64_t active_time_us, SceneFrame &scene, bool &changed,
    const LUNASHELL::WifiSnapshot *wifi = nullptr)
{
    esp_err_t error = present_companion_activity_content(active_time_us, scene, changed, wifi);
    if (error != ESP_OK) {
        s_command_hints.sampled_us = -1;
        return error;
    }
    if (!s_home_codex || s_route == Route::Lost32) {
        // Pause the finite footer lifetime without replaying its completed passes.
        s_command_hints.sampled_us = -1;
        changed = changed || scene.command_hints != nullptr;
        scene.command_hints = nullptr;
        return ESP_OK;
    }
    const auto &link = s_technical_observation.link;
    const auto &technical = s_technical_observation.technical;
    const bool connected = link.data_valid && !link.data_stale &&
        link.health == LUNASHELL::DeviceHealth::Ready && link.last_error == ESP_OK &&
        link.state == CodexState::Connected;
    bool calm_ready = false;
    error = advance_home_ready_dwell(s_home_ready_dwell,
        connected && s_route == Route::CompanionIdle16, link.activity.chat_id,
        link.activity.revision, active_time_us, calm_ready);
    if (error != ESP_OK) { return error; }
    if (connected && s_route == Route::CompanionIdle16) {
        // Keep the idle route and canonical completion phase; only the introductory title settles.
        const char *title = calm_ready ? "Ready to team up" : "Ready for more";
        const size_t length = std::strlen(title);
        if (scene.title.text.length != length || std::strncmp(scene.title.text.characters, title, length) != 0) {
            error = set_scene_title(scene, {title, static_cast<uint16_t>(length)});
            if (error != ESP_OK) { return error; }
            ++s_text_generation;
            changed = true;
        }
    }
    bool tokens_changed = false;
    error = update_home_tokens(s_view.activity_identity, SceneData::body_font,
        link, technical, tokens_changed);
    if (error != ESP_OK) { return error; }
    if (tokens_changed) {
        ++s_activity_identity_revision;
        scene.activity_identity_revision = s_activity_identity_revision;
        changed = true;
    }
    if (!connected && scene.activity_identity != nullptr) {
        scene.activity_identity = nullptr;
        changed = true;
    }
    const uint16_t title_color = s_view.activity_identity.compaction_timer &&
        !s_technical_observation.link.activity.data_stale &&
        link.activity.state != LUNASHELL::CodexActivityState::Paused
        ? Theme::dashboard_attention : scene.home_dashboard &&
            link.activity.state != LUNASHELL::CodexActivityState::Paused &&
            link.activity.state != LUNASHELL::CodexActivityState::Interrupted
        ? Theme::firmware_home_dashboard_mint : scene.definition->title_color;
    changed = changed || scene.title.color != title_color;
    scene.title.color = title_color;
    const uint16_t detail_color = title_color == Theme::dashboard_attention && s_view.activity_identity.compaction_timer
        ? Theme::dashboard_attention : Theme::text_bright;
    if (s_view.activity_description.window.valid && s_view.activity_description.window.color != detail_color) {
        s_view.activity_description.window.color = detail_color;
        scene.activity_description_revision = ++s_activity_description_revision;
        changed = true;
    }
    ScenePresentation presentation{};
    error = prepare_scene_presentation(scene, presentation);
    if (error != ESP_OK) {
        s_command_hints.sampled_us = -1;
        return error;
    }
    const bool eligible = presentation.content_visible && scene.visible_characters == scene.title.text.length &&
        is_companion_route(s_route) &&
        !s_view.activity_identity.attention_active && !s_view.activity_identity.compaction_timer &&
        (s_presented_compaction == LUNASHELL::CodexCompactionState::None ||
         (s_presented_compaction == LUNASHELL::CodexCompactionState::Refreshed && !s_presented_compaction_feedback)) &&
        link.activity.state != LUNASHELL::CodexActivityState::Paused;
    bool hints_changed = false;
    error = update_command_hints(s_command_hints, SceneData::body_font, connected, eligible,
        active_time_us, hints_changed);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Home command hints failed: %s", esp_err_to_name(error));
        return error;
    }
    const auto *hints = s_command_hints.visible ? &s_command_hints : nullptr;
    changed = changed || hints_changed || scene.command_hints != hints;
    scene.command_hints = hints;
    scene.command_hints_revision = s_command_hints.revision;
    return ESP_OK;
}

// scene: Current screen replaced by a truthful retry view on screen 12.
// error: Original CCP1 operation or canonical-state failure.
// wifi_required: A fresh Wi-Fi observation identified a missing LAN prerequisite.
// Exception: Returns content preparation errors without replacing the real CCP1 error.
esp_err_t show_codex_error(SceneFrame &scene, esp_err_t error, bool wifi_required = false)
{
    const esp_err_t cause = error == ESP_OK ? ESP_ERR_INVALID_STATE : error;
    // Repeated observations must leave an already revealed Retry and Back actionable.
    if (s_route == Route::ConnectCodex12 && s_codex_error_visible &&
        s_view.action_id == OnboardingAction::Retry && s_codex_visible_error == cause &&
        s_codex_wifi_required == wifi_required) return ESP_OK;
    s_codex_error_visible = true;
    s_codex_wifi_required = wifi_required;
    s_codex_visible_error = cause;
    wipe(s_codex_code, sizeof(s_codex_code));
    esp_err_t presentation_error = enter_route(Route::ConnectCodex12, scene);
    if (presentation_error != ESP_OK) {
        return presentation_error;
    }
    static constexpr char title[] = "Connection failed";
    presentation_error = set_scene_title(scene, {title, sizeof(title) - 1U});
    if (presentation_error != ESP_OK) {
        return presentation_error;
    }
    wipe(&s_view, sizeof(s_view));
    std::snprintf(
        s_view.error_text,
        sizeof(s_view.error_text),
        "Error: 0x%lx",
        static_cast<unsigned long>(s_codex_visible_error)
    );
    if (wifi_required) {
        presentation_error = prepare_caption("Connect Wi-Fi first", kPcWaitCaptionTop, s_view.lines[0]);
        if (presentation_error == ESP_OK) {
            presentation_error = prepare_caption(s_view.error_text, kPcWaitDetailTop, s_view.lines[1]);
            s_view.lines[1].color = kPairingCaption;
        }
        s_view.line_count = 2;
    } else {
        presentation_error = prepare_caption(s_view.error_text, kPcWaitCaptionTop, s_view.lines[0]);
        s_view.line_count = 1;
    }
    if (presentation_error == ESP_OK) {
        presentation_error = prepare_action(OnboardingAction::Retry, true);
        UI::style_themed_button(s_view.action, onboarding_button_tone(OnboardingAction::Retry), standalone_ui_accent());
    }
    return presentation_error == ESP_OK ? attach_content(scene) : presentation_error;
}

// link: Canonical observation of the current retained PC association.
bool retained_codex_ready(const LUNASHELL::CodexLinkSnapshot &link)
{
    return link.retained_link_present && !link.pairing_repair_required && link.last_error == ESP_OK &&
        LUNASHELL::codex_presence::ready_current(link, esp_timer_get_time());
}

// scene: Current frame receiving the authenticated connection or recovery view.
// link: Fresh canonical retained association, already checked by the caller.
// Exception: Returns presentation and discovery-admission errors through the retry view.
esp_err_t resume_codex_connection(SceneFrame &scene, const LUNASHELL::CodexLinkSnapshot &link)
{
    s_codex_retry_intent = CodexConnectionIntent::Retry;
    s_codex_attempt = link.attempt_id;
    s_codex_owned = true;
    s_codex_error_visible = false;
    s_codex_error_allows_setup = false;
    s_last_codex_change_us = -1;
    s_codex_discovery_presented = false;
    // A current READY or an already running discovery needs no restart.
    const bool connected = LUNASHELL::codex_presence::ready_current(link, esp_timer_get_time());
    if (connected && s_first_run_guide) {
        s_codex_owned = false;
        return navigate_guide_page(scene, OptionsPage::GuideThanks);
    }
    esp_err_t error = enter_route(connected ? Route::Connected15 : Route::LookingForPc14, scene);
    if (error == ESP_OK && !connected && link.state != CodexState::Discovering) {
        error = enqueue(Work::CodexDiscover, link.attempt_id);
    }
    return error == ESP_OK ? ESP_OK : show_codex_error(scene, error);
}

// scene: Host frame for pairing, explicit replacement confirmation or retained-link recovery.
// intent: User setup, connection retry, or confirmation bound to the displayed association.
// Exception: Returns canonical snapshot, mailbox or presentation errors unchanged.
esp_err_t begin_codex_connection(SceneFrame &scene, CodexConnectionIntent intent)
{
    s_codex_retry_cleanup = CodexCleanup::None;
    if (s_route == Route::CodexChoice || s_route == Route::SetupMenu) s_codex_parent = s_route;
    // A replacement that previously failed must be reviewed again before rotating the saved PC.
    s_codex_retry_intent = intent == CodexConnectionIntent::ConfirmReplacement ? CodexConnectionIntent::Setup : intent;
    LUNASHELL::ConnectivityObservation observation{};
    esp_err_t error = LUNASHELL::DeviceSnapshotService::instance()
        .readConnectivityObservation(observation);
    if (error != ESP_OK) {
        return show_codex_error(scene, error);
    }
    const auto &codex_link = observation.radios.codex_link;
    if (!codex_link.data_valid || codex_link.data_stale) {
        return show_codex_error(
            scene,
            codex_link.last_error != ESP_OK ? codex_link.last_error : ESP_ERR_INVALID_STATE
        );
    }
    const auto &wifi = observation.radios.wifi;
    const bool wifi_known = wifi.data_valid && !wifi.data_stale;
    const bool wifi_ready = wifi_known && wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
    if (s_route == Route::ConnectCodex12 && s_codex_error_visible && !codex_link.command_pending) {
        if (s_codex_owned && codex_link.attempt_id == s_codex_attempt &&
            codex_link.state == CodexState::Pairing && codex_link.pairing_window_active) {
            // A failed code read must reuse its own live window, without opening another.
            s_codex_error_visible = false;
            error = enter_route(Route::ConnectCodex12, scene);
            if (error == ESP_OK) error = enqueue(Work::CodexCopyCode, s_codex_attempt);
            return error == ESP_OK ? ESP_OK : show_codex_error(scene, error);
        }
        if (wifi_known && !wifi_ready && !codex_link.pairing_window_active) {
            const auto opened = open_wifi_setup_from_home(scene);
            if (opened == ESP_OK) s_codex_owned = false;
            return opened;
        }
    }
    if (intent == CodexConnectionIntent::ConfirmReplacement &&
        (s_route != Route::CodexReplace ||
         (!codex_link.retained_link_present && !codex_link.pending_pairing_present) ||
         codex_link.attempt_id != s_codex_replacement_attempt)) {
        ESP_LOGE(kTag, "CCP replacement confirmation no longer matches the saved association (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return show_codex_error(scene, ESP_ERR_INVALID_STATE);
    }
    const bool first_run_resume = intent == CodexConnectionIntent::Setup && s_route == Route::CodexChoice &&
        s_first_run_guide && codex_link.retained_link_present && !codex_link.pairing_repair_required;
    if (first_run_resume) s_codex_retry_intent = CodexConnectionIntent::Retry;
    if (intent == CodexConnectionIntent::Setup && !first_run_resume &&
        (codex_link.retained_link_present || codex_link.pending_pairing_present || codex_link.pairing_repair_required)) {
        // Saved identity can be managed even while the LAN or PC is unavailable.
        s_codex_owned = false;
        s_codex_replacement_attempt = codex_link.attempt_id;
        s_codex_manage_pending = codex_link.pending_pairing_present;
        s_codex_manage_repair = codex_link.pairing_repair_required;
        wipe(s_codex_code, sizeof(s_codex_code));
        return enter_route(Route::CodexReplace, scene, &observation.radios.wifi);
    }
    s_codex_error_visible = false;
    s_codex_error_allows_setup = false;
    wipe(s_codex_code, sizeof(s_codex_code));
    if (!wifi_ready) {
        return show_codex_error(scene, wifi.last_error != ESP_OK ? wifi.last_error : ESP_ERR_INVALID_STATE, wifi_known);
    }
    if ((codex_link.retained_link_present || codex_link.pending_pairing_present) &&
        !codex_link.pairing_repair_required && (intent == CodexConnectionIntent::Retry || first_run_resume)) {
        // Retry never rotates a retained identity or opens another code window.
        return resume_codex_connection(scene, codex_link);
    }
    error = enter_route(Route::ConnectCodex12, scene);
    if (error == ESP_OK) {
        const Work work = intent == CodexConnectionIntent::ConfirmReplacement
            ? Work::CodexReplace : Work::CodexStart;
        error = enqueue(work, codex_link.attempt_id);
    }
    return error == ESP_OK ? ESP_OK : show_codex_error(scene, error);
}

// scene: Current code or explicit Forget-confirmation view.
// cleanup: Explicit cancellation or confirmed removal of the CCP records only.
// Exception: Returns canonical/admission failures; completion is observed separately.
esp_err_t begin_codex_cleanup(SceneFrame &scene, CodexCleanup cleanup)
{
    s_codex_retry_cleanup = cleanup;
    LUNASHELL::ConnectivityObservation observation{};
    esp_err_t error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    if (error != ESP_OK) {
        return show_codex_error(scene, error);
    }
    const auto &link = observation.radios.codex_link;
    if (!link.data_valid || link.data_stale || link.command_pending ||
        (cleanup == CodexCleanup::Cancel && s_codex_attempt != link.attempt_id) ||
        (cleanup == CodexCleanup::Forget &&
         (s_route != Route::CodexForget || link.attempt_id != s_codex_replacement_attempt))) {
        ESP_LOGE(kTag, "CCP cleanup rejected: state or confirmation changed (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return show_codex_error(scene, ESP_ERR_INVALID_STATE);
    }
    s_codex_cleanup = cleanup;
    s_codex_cleanup_admitted = false;
    s_codex_attempt = link.attempt_id;
    s_codex_error_visible = false;
    wipe(s_codex_code, sizeof(s_codex_code));
    error = enter_route(Route::CodexCleanup, scene);
    if (error == ESP_OK) {
        error = enqueue(cleanup == CodexCleanup::Forget ? Work::CodexForget : Work::CodexCancel, link.attempt_id);
    }
    if (error != ESP_OK) {
        s_codex_cleanup = CodexCleanup::None;
        return show_codex_error(scene, error);
    }
    return ESP_OK;
}

// scene: Current route that displays a real local action/preparation error.
// error: Original operation error, not substituted by a successful presentation.
esp_err_t show_error(SceneFrame &scene, esp_err_t error)
{
    s_visible_error = error;
    return enter_route(Route::Failed08, scene);
}

// scene: Display-owned frame for a device provisioning QR.
// pairing: Current canonical pairing attempt, including terminal failures eligible for Retry.
esp_err_t start_wifi_pairing(SceneFrame &scene, const LUNASHELL::PairingSessionSnapshot &pairing)
{
    esp_err_t error;
    if (!pairing.data_valid || pairing.data_stale) {
        error = pairing.last_error != ESP_OK ? pairing.last_error : ESP_ERR_INVALID_STATE;
    } else {
        const Work work = pairing.state == PairState::Failed || pairing.state == PairState::TimedOut
            ? Work::Retry : Work::Start;
        s_session = 0;
        s_cancel_to_install = false;
        s_pairing_from_guide = s_route == Route::Invitation05 && (kDeviceFirstSetup || s_home_wifi_flow);
        error = enter_route(Route::Pairing07, scene);
        if (error == ESP_OK) {
            error = enqueue(work, pairing.attempt_id);
        }
    }
    if (error == ESP_OK) {
        return ESP_OK;
    }
    const esp_err_t presentation_error = show_error(scene, error);
    if (presentation_error != ESP_OK) {
        return presentation_error;
    }
    const esp_err_t action_error = prepare_action(OnboardingAction::Retry, true);
    return action_error == ESP_OK ? attach_content(scene) : action_error;
}

// Keep the real snapshot error on the direct pairing route and offer another attempt.
// Existing work/cleanup ownership remains untouched until a fresh snapshot is available.
esp_err_t show_home_wifi_snapshot_error(SceneFrame &scene, esp_err_t error)
{
    const auto presentation_error = show_error(scene, error);
    if (presentation_error != ESP_OK) return presentation_error;
    const auto action_error = prepare_action(OnboardingAction::Retry, true);
    return action_error == ESP_OK ? attach_content(scene) : action_error;
}

// scene: Current choice or retry frame, replaced by the persistent companion Home.
// Exception: Returns native presentation failures; write/admission failures stay visible with Retry.
esp_err_t choose_local_companion(SceneFrame &scene)
{
    reset_onboarding();
    esp_err_t error = enter_route(Route::CompanionIdle16, scene);
    if (error == ESP_OK) {
        bool changed = false;
        error = present_companion_activity(0, scene, changed);
    }
    if (error == ESP_OK) {
        error = enqueue(Work::UseCompanion, 0);
    }
    if (error == ESP_OK) {
        return ESP_OK;
    }
    s_failed_work = Work::UseCompanion;
    s_local_failure = true;
    ESP_LOGE(kTag, "Local companion choice failed (%s)", esp_err_to_name(error));
    const esp_err_t presentation_error = show_error(scene, error);
    if (presentation_error != ESP_OK) {
        return presentation_error;
    }
    const esp_err_t action_error = prepare_action(OnboardingAction::Retry, true);
    return action_error == ESP_OK ? attach_content(scene) : action_error;
}

// scene: Current first-run choice or its explicit retry page.
// Exception: Presents the original admission failure with Retry; the guide is
// entered only after the storage worker confirms the offline choice.
esp_err_t choose_first_run_offline(SceneFrame &scene)
{
    s_first_run_offline_pending = true;
    const auto error = enqueue(Work::UseCompanion, 0);
    if (error == ESP_OK) return ESP_OK;
    s_failed_work = Work::UseCompanion;
    s_local_failure = true;
    ESP_LOGE(kTag, "First-run offline choice failed (%s)", esp_err_to_name(error));
    const auto presentation_error = show_error(scene, error);
    if (presentation_error != ESP_OK) return presentation_error;
    const auto action_error = prepare_action(OnboardingAction::Retry, true);
    return action_error == ESP_OK ? attach_content(scene) : action_error;
}

// scene: Screen 07 remains active while its real backend state changes.
// message: Flash-owned status text, retained through complete frame retirement.
// Exception: Returns the original title, caption or content preparation error.
esp_err_t show_pairing_progress(SceneFrame &scene, const char *message)
{
    static constexpr char title[] = "Pairing...";
    ++s_text_generation;
    wipe(&s_view.qr, sizeof(s_view.qr));
    s_view.qr_bounds = kSessionQrBounds;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    s_view.wifi_pairing_progress = true;
#endif
    esp_err_t error = set_scene_title(scene, {title, sizeof(title) - 1U});
    if (error == ESP_OK) {
        error = prepare_caption(message, CONFIG_LUNA_SHELL_CODY_STANDALONE ? 326 : 222, s_view.lines[0]);
        s_view.lines[0].color = scene.definition->title_color;
        s_view.line_count = 1;
    }
    return error == ESP_OK ? attach_content(scene) : error;
}

// policy: Bounded route policy selecting the actual Welcome scene as destination.
// scene: Current display-owned frame, replaced without restarting the runtime.
// Exception: Returns the real destination preparation error; cancellation remains owned.
esp_err_t begin_inactivity_return(const ScreenInactivityPolicy &policy, SceneFrame &scene)
{
    const bool pending_start = s_command_pending && s_command.generation == s_generation &&
        (s_command.work == Work::Start || s_command.work == Work::Retry);
    s_timeout_cleanup = {};
    s_timeout_cleanup.pending = s_pairing_owned || pending_start;
    s_timeout_cleanup.awaiting_start_result = pending_start;
    s_timeout_cleanup.retired_generation = s_generation;
    s_timeout_cleanup.attempt = pending_start ? s_command.attempt : s_attempt;
    // Retire presentation work immediately. Only its admitted attempt identity may
    // be recovered for cancellation; no old result may restore QR or success UI.
    ++s_generation;
    s_presentation_generation.store(s_generation, std::memory_order_release);
    s_command_pending = false;
    s_pairing_owned = false;
    s_cancel_to_install = false;
    s_retry_to_invitation = false;
    s_session = 0;
    s_last_pairing_change_us = -1;
    s_local_failure = false;
    s_hello_waits_for_touch = policy.destination == Route::Hello04;
    s_activity_touch_pressed = false;
    const esp_err_t error = enter_route(policy.destination, scene);
    if (error != ESP_OK) {
        return error;
    }
    ESP_LOGI(kTag, "Screen inactivity returned to the setup entry; pairing cleanup pending=%u",
        s_timeout_cleanup.pending);
    return ESP_OK;
}

// scene: Current frame replaced by an explicit error view if cleanup cannot finish.
// error: Original cancellation admission or canonical cleanup error.
// changed: Receives the visible error transition; no successful closure is fabricated.
// Exception: Returns the real error-view preparation error while preserving the cause.
esp_err_t show_timeout_cleanup_error(SceneFrame &scene, esp_err_t error, bool &changed)
{
    s_attempt = s_timeout_cleanup.attempt;
    s_pairing_owned = true;
    s_timeout_cleanup.pending = false;
    s_command_pending = false;
    s_local_failure = true;
    s_failed_work = Work::Cancel;
    ESP_LOGE(kTag, "Inactivity pairing cleanup failed: attempt=%lu (%s)",
        static_cast<unsigned long>(s_attempt), esp_err_to_name(error));
    changed = true;
    esp_err_t presentation_error = show_error(scene, error);
    if (presentation_error == ESP_OK) {
        presentation_error = prepare_action(OnboardingAction::Retry, true);
    }
    return presentation_error == ESP_OK ? attach_content(scene) : presentation_error;
}

// scene: Retained Welcome or a user-selected route; clean closure never promotes it.
// observation: One coherent canonical backend observation for the owned old attempt.
// result: Acquired action result, wiped once detached cleanup consumes it.
// have_result: Cleared only when cleanup consumes the result instead of route presentation.
// changed: Receives only an actual cleanup-error presentation change.
// Exception: Returns canonical identity or presentation errors; cleanup failures remain visible.
esp_err_t update_timeout_cleanup(SceneFrame &scene,
                                 const LUNASHELL::ConnectivityObservation &observation,
                                 Result &result, bool &have_result, bool &changed)
{
    if (!s_timeout_cleanup.pending) {
        return ESP_OK;
    }
    if (have_result && result.command.generation == s_timeout_cleanup.retired_generation &&
        (result.command.work == Work::Start || result.command.work == Work::Retry)) {
        s_timeout_cleanup.awaiting_start_result = false;
        if (result.error == ESP_OK) {
            s_timeout_cleanup.attempt = result.command.attempt + 1U;
        } else {
            // The rejected start acquired no attempt. Its real error was logged
            // by the worker; the retired presentation must remain on Welcome.
            s_timeout_cleanup.pending = false;
        }
        wipe(&result, sizeof(result));
        have_result = false;
    }
    if (have_result && result.command.generation == s_generation &&
        result.command.work == Work::Cancel) {
        s_command_pending = false;
        const esp_err_t cancellation_error = result.error;
        wipe(&result, sizeof(result));
        have_result = false;
        if (cancellation_error != ESP_OK) {
            return show_timeout_cleanup_error(scene, cancellation_error, changed);
        }
    }
    if (!s_timeout_cleanup.pending || s_timeout_cleanup.awaiting_start_result) {
        return ESP_OK;
    }
    const auto &pairing = observation.radios.pairing;
    if (!pairing.data_valid || pairing.data_stale ||
        pairing.attempt_id != s_timeout_cleanup.attempt) {
        const esp_err_t error = pairing.last_error != ESP_OK ? pairing.last_error : ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "Inactivity cleanup observation rejected: valid=%u stale=%u attempt=%lu/%lu (%s)",
            pairing.data_valid, pairing.data_stale,
            static_cast<unsigned long>(pairing.attempt_id),
            static_cast<unsigned long>(s_timeout_cleanup.attempt), esp_err_to_name(error));
        return error;
    }
    const bool clean_terminal = pairing.state == PairState::Idle || pairing.state == PairState::Cancelled ||
        pairing.state == PairState::Failed || pairing.state == PairState::TimedOut || pairing.state == PairState::Online;
    if (clean_terminal && pairing.cleanup_error == ESP_OK && !pairing.command_pending) {
        s_timeout_cleanup.pending = false;
        s_command_pending = false;
        ESP_LOGI(kTag, "Inactivity pairing cleanup confirmed: attempt=%lu state=%u",
            static_cast<unsigned long>(pairing.attempt_id), to_index(pairing.state));
        return ESP_OK;
    }
    if (s_timeout_cleanup.cancel_requested && pairing.state == PairState::Failed &&
        pairing.cleanup_error != ESP_OK) {
        return show_timeout_cleanup_error(scene, pairing.cleanup_error, changed);
    }
    if (pairing.state == PairState::Cancelling || s_timeout_cleanup.cancel_requested ||
        s_work_busy.load(std::memory_order_acquire)) {
        return ESP_OK;
    }
    const bool cancellable = pairing.state == PairState::Starting || pairing.state == PairState::ReadyToScan ||
        pairing.state == PairState::Connecting || pairing.state == PairState::Completing ||
        (pairing.state == PairState::Failed && pairing.cleanup_error != ESP_OK);
    if (!cancellable) {
        const esp_err_t error = pairing.cleanup_error != ESP_OK ? pairing.cleanup_error : ESP_ERR_INVALID_STATE;
        return show_timeout_cleanup_error(scene, error, changed);
    }
    const esp_err_t error = enqueue(Work::Cancel, pairing.attempt_id);
    if (error != ESP_OK) {
        return show_timeout_cleanup_error(scene, error, changed);
    }
    s_timeout_cleanup.cancel_requested = true;
    return ESP_OK;
}

} // namespace

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// bounds: Logical QR viewport. strip, row and column identify the newly drawn tile.
esp_err_t draw_openai_setup_qr(CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    return draw_qr_rows(s_view.qr, bounds, strip, row, column);
}

// No parameters. Exception: Return the startup encoder result before starting an authorization.
esp_err_t codex_pairing_qr_status()
{
    return s_device_login_error;
}

// bounds: Logical QR viewport.
// strip: Borrowed panel tile.
// row: First logical row.
// column: First logical column.
// Exception: Returns the original QR encoding or rasterization error.
esp_err_t draw_codex_pairing_qr(CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    if (s_device_login_error != ESP_OK) return s_device_login_error;
    const auto &qr = s_device_login_qr;
    const uint16_t modules = qr.side + 2U * kQrQuietModules;
    const uint16_t used_side = (bounds.width / modules) * modules;
    const uint16_t inset = (bounds.width - used_side) / 2U;
    return draw_qr_rows(qr, {static_cast<uint16_t>(bounds.x + inset), static_cast<uint16_t>(bounds.y + inset),
        used_side, used_side}, strip, row, column);
}
#endif

// No parameters. The display worker calls this before any live animation or Studio request.
// Exception: Logs and returns any fixed-pose composition failure.
esp_err_t initialize_empty_inbox_cody()
{
    PixelAvatarInput portrait{PixelAvatarPose::Idle, 1000, 1000, kPixelAvatarReactionMs};
    portrait.style.particles.count = 0;
    portrait.style.pose.motion = 0;
    portrait.style.face.left_eye = portrait.style.face.right_eye = MuseEyeStyle::Normal;
    portrait.style.face.mouth = MuseMouthStyle::Smile;
    reset_muse_animation(0);
    const auto portrait_status = compose_muse_frame(s_menu_portrait, portrait);
    reset_muse_animation(0);
    if (portrait_status != PixelAvatarComposeStatus::Ok) {
        ESP_LOGE(kTag, "Empty inbox Cody composition failed: %u", static_cast<unsigned>(portrait_status));
        return ESP_ERR_INVALID_STATE;
    }
    s_menu_portrait.palette[0] = s_menu_portrait.dim_palette[0] = Theme::surface_canvas;
    s_menu_portrait_classic = s_menu_portrait.palette;
    s_menu_portrait_classic_dim = s_menu_portrait.dim_palette;
    s_menu_portrait_theme = 0;
    return ESP_OK;
}

// No parameters. The single display owner changes only the palette of its cached idle pose.
// Exception: An unavailable theme retains the last confirmed palette.
void prepare_empty_inbox_cody_theme()
{
    LUNASHELL::CodyCharacterThemeObservation theme{};
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyCharacterThemeObservation(theme);
    if (error != ESP_OK || !theme.valid || theme.last_error != ESP_OK ||
        theme.theme >= kMuseCharacterThemes.size() || theme.theme == s_menu_portrait_theme) return;
    s_menu_portrait.palette = s_menu_portrait_classic;
    s_menu_portrait.dim_palette = s_menu_portrait_classic_dim;
    apply_muse_character_theme(s_menu_portrait, theme.theme);
    s_menu_portrait_theme = theme.theme;
}

// No parameters. The display worker retains this complete character frame across native tiles.
// Exception: None.
const PixelAvatarFrame &empty_inbox_cody()
{
    return s_menu_portrait;
}

// text: Complete immutable speech text copied to worker-owned bounded storage.
// text_bytes: Exact nonzero byte count, at most kSpeechMaximumTextBytes.
// event_id: Authenticated event identity, at most 32 bytes.
// event_revision: Exact canonical revision used to derive the speech.
// kind: Question event category.
// state: Pending question or delivered selected answer.
// selected_id: Stable answer identity, or empty for a pending event.
// Exception: Returns invalid data, unavailable speech, a busy worker or failed notification.
esp_err_t request_event_speech(const char *text, size_t text_bytes, const char *event_id,
    uint64_t event_revision, LUNASHELL::CodexEventKind kind, LUNASHELL::CodexEventState state,
    const char *selected_id)
{
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    const bool valid_state = (kind == LUNASHELL::CodexEventKind::Question &&
        (state == LUNASHELL::CodexEventState::Pending || state == LUNASHELL::CodexEventState::Delivered)) ||
        (kind == LUNASHELL::CodexEventKind::ReplyReady && state == LUNASHELL::CodexEventState::Pending);
    if (text == nullptr || text_bytes == 0 || text_bytes > LUNASHELL::kSpeechMaximumTextBytes || event_id == nullptr || selected_id == nullptr ||
        strnlen(event_id, 33) == 0 || strnlen(event_id, 33) >= 33 || strnlen(selected_id, 13) >= 13 ||
        event_revision == 0 || !valid_state || memchr(text, '\0', text_bytes) != nullptr) return ESP_ERR_INVALID_ARG;
    if (s_worker == nullptr) return ESP_ERR_INVALID_STATE;
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire) ||
        s_event_speech_result_ready.load(std::memory_order_acquire)) return ESP_ERR_NOT_FINISHED;
    s_event_speech = {};
    std::memcpy(s_event_speech.text, text, text_bytes);
    std::memcpy(s_event_speech.event_id, event_id, std::strlen(event_id) + 1U);
    std::memcpy(s_event_speech.selected_id, selected_id, std::strlen(selected_id) + 1U);
    s_event_speech.text_bytes = text_bytes;
    s_event_speech.revision = event_revision;
    s_event_speech.kind = kind;
    s_event_speech.state = state;
    s_command = {};
    s_command.work = Work::EventSpeech;
    s_work_busy.store(true, std::memory_order_release);
    if (notify_action_worker() != pdPASS) {
        wipe(&s_event_speech, sizeof(s_event_speech));
        s_work_busy.store(false, std::memory_order_release);
        ESP_LOGE(kTag, "Event speech worker notification failed (%s)", esp_err_to_name(ESP_FAIL));
        return ESP_FAIL;
    }
    return ESP_OK;
#else
    (void)text; (void)text_bytes; (void)event_id; (void)event_revision;
    (void)kind; (void)state; (void)selected_id;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

// result: Receives one copied result; no speech text is retained in this receipt.
// Exception: None; false means no new receipt is available.
bool take_event_speech_result(EventSpeechResult &result)
{
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    if (!s_event_speech_result_ready.load(std::memory_order_acquire)) return false;
    result = s_event_speech_result;
    s_event_speech_result_ready.store(false, std::memory_order_release);
    return true;
#else
    (void)result;
    return false;
#endif
}

// No parameters: all action storage is static; no framebuffer or per-frame allocation.
esp_err_t onboarding_service_init()
{
    if (s_worker != nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    // Run the encoder before the action worker takes ownership of the QR callback.
    s_device_login_error = encode_qr("https://auth.openai.com/codex/device", s_device_login_qr);
    if (s_device_login_error != ESP_OK)
        ESP_LOGW(kTag, "Codex login QR unavailable (%s)", esp_err_to_name(s_device_login_error));
    else ESP_LOGI(kTag, "Codex login QR ready: %u modules", unsigned(s_device_login_qr.side));
#elif defined(CODY_DEVICE_UI_ONLY)
    s_about_project_error = encode_qr(kAboutProjectUrl, s_about_project_qr);
    if (s_about_project_error != ESP_OK) {
        ESP_LOGW(kTag, "About project QR unavailable (%s)", esp_err_to_name(s_about_project_error));
    }
#endif
    s_worker = xTaskCreateStatic(action_worker, "CODY_actions", sizeof(s_worker_stack), nullptr,
        3, s_worker_stack, &s_worker_control);
    if (s_worker == nullptr) {
        ESP_LOGE(kTag, "Action worker creation failed (%s)", esp_err_to_name(ESP_ERR_NO_MEM));
        return ESP_ERR_NO_MEM;
    }
    const auto registration = register_settings_lifecycle_worker(wake_settings_worker);
    if (registration != ESP_OK) ESP_LOGE(kTag, "Settings lifecycle worker registration failed (%s)", esp_err_to_name(registration));
    return registration;
}

#if defined(CODY_DEVICE_UI_ONLY)
// content: Borrows the immutable About heading and static project QR.
// Exception: Returns the original optional About QR preparation error.
esp_err_t prepare_about_project_link(SceneContent &content)
{
    if (s_about_project_error != ESP_OK) return s_about_project_error;
    content = {};
    const auto error = prepare_styled_title({kAboutProjectHeading, sizeof(kAboutProjectHeading) - 1U},
        {89, 89, 288, 25}, content.heading, 3, true);
    if (error != ESP_OK) return error;
    content.bounds = {89, 89, 377, 416};
    content.revision = 1;
    content.state = &s_about_project_qr;
    content.draw_rows = draw_about_project_rows;
    return ESP_OK;
}
#endif

// No parameters: cancel gesture recognition without synthesizing an acquired release.
void cancel_onboarding_touch()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    s_muse_contact = MuseControl::None;
#endif
    s_swipe_active = false;
    s_local_wifi.keyboard_touch = {};
    s_local_wifi.touch_control = LocalWifiControl::None;
    s_activity_touch_pressed = false;
}

// No parameters: retain scroll position without charging hidden time to its next sample.
void suspend_onboarding_command_hints()
{
    s_command_hints.sampled_us = -1;
}

// No parameters: retire routes and QR state without erasing saved settings or replaying the boot footer.
void reset_onboarding()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::OpenAISetup) retire_openai_page();
#endif
    s_pc_greeting_started_us = -1;
    s_pc_portrait_attempt = 0;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    s_studio_maintenance_inspection = false;
    s_studio_event_inspection = false;
    s_studio_provisioning_debug_inspection = false;
#endif
    clear_text_entry(s_local_wifi.entry);
    clear_text_entry_view(s_local_wifi.keyboard);
    s_local_wifi.page = LocalWifiPage::None;
    set_companion_audio_visible(false);
    reset_event_presentation();
    s_options_from_setup = false;
    s_connections_from_options = false;
    s_widget_open_request = WidgetOpenRequest::None;
    s_options_page = OptionsPage::Menu;
    s_preference_error = ESP_OK;
    s_retry_birth_intro = false;
    s_factory_reset_request_id = 0;
    s_factory_reset_error = ESP_OK;
    s_setup_return = Route::None;
    s_pairing_guide_return = Route::Hello04;
    s_home_wifi_flow = false;
    s_home_wifi_pairing_direct = false;
    s_home_wifi_intro = false;
    s_home_wifi_exit_pending = false;
    s_companion_seen_selection = false;
    s_session_ended_at_us = -1;
    s_presented_activity = {};
    s_home_codex = false;
    s_local_presentation_valid = false;
    // This owner survives setup, route and connection restarts until the display-owner boot ends.
    s_command_hints.sampled_us = -1;
    s_home_ready_dwell = {};
    s_home_reply_dwell = {};
    s_activity_observation = {};
    s_presented_work_phase = LUNASHELL::CodexActivityState::Working;
    ++s_generation;
    s_presentation_generation.store(s_generation, std::memory_order_release);
    s_route = Route::None;
    s_startup_pending = false;
    s_startup_pair_missing = false;
    s_startup_wifi_error = ESP_OK;
    if (s_startup_connection.started_us >= 0) s_startup_connection.retired = true;
    s_startup_offline_home = false;
    s_startup_network_passive = false;
    s_startup_network_presented = false;
    s_command_pending = false;
    s_pairing_owned = false;
    s_cancel_to_install = false;
    s_pairing_from_guide = false;
    s_retry_to_invitation = false;
    s_attempt = 0;
    s_session = 0;
    s_last_pairing_change_us = -1;
    s_screen_activity = {};
    s_pairing_progress = {};
    s_timeout_cleanup = {};
    s_hello_waits_for_touch = false;
    s_activity_touch_pressed = false;
    s_activity_touch_point = {};
    s_codex_attempt = 0;
    s_last_codex_change_us = -1;
    s_codex_discovery_presented = false;
    s_codex_owned = false;
    s_codex_error_visible = false;
    s_codex_replacement_attempt = 0;
    s_codex_manage_pending = false;
    s_codex_manage_repair = false;
    s_codex_cleanup = CodexCleanup::None;
    s_codex_defer_after_cleanup = false;
    s_codex_cleanup_admitted = false;
    s_codex_retry_cleanup = CodexCleanup::None;
    s_codex_error_allows_setup = false;
    s_codex_visible_error = ESP_OK;
    s_codex_wifi_required = false;
    s_codex_retry_intent = CodexConnectionIntent::Setup;
    s_codex_parent = Route::SetupMenu;
    s_codex_choice_guide_parent = OptionsPage::GuideOffline;
    wipe(s_codex_code, sizeof(s_codex_code));
    s_hello_completed_at_us = -1;
    s_local_failure = false;
    s_online_link = false;
    s_online_presentation_current = false;
    s_first_boot_persisted = false;
    s_first_run_guide = false;
    s_first_run_guide_replay = false;
    s_first_run_intro = FirstRunIntro::None;
    s_first_run_offline_pending = false;
    s_first_run_wifi_result_pending = false;
    s_first_run_wifi_pending = false;
    s_guide_save_error = ESP_OK;
    // Release builds never admit the temporary diagnostic route.
    s_pairing_debug_dismissed = !kPairingDebugEnabled;
    s_swipe_active = false;
    s_swipe_route = Route::None;
    s_swipe_axis = GestureAxis::Undecided;
    wipe(&s_view, sizeof(s_view));
}

// No parameters: this is first setup, not a clock routine greeting.
void begin_onboarding()
{
    reset_onboarding();
    s_route = Route::Hello04;
}

// No parameters: the display owner reads only a consumed successful worker result, never NVS.
bool onboarding_first_boot_completed()
{
    return s_first_boot_persisted;
}

// No parameters: returning devices still need a saved-link decision after startup.
void request_saved_setup_startup()
{
    s_startup_pending = true;
    s_startup_pair_missing = false;
    // A user route or completed window cannot silently restart the boot experience.
    begin_startup_connection(s_startup_connection, esp_timer_get_time());
    s_startup_offline_home = false;
    s_startup_network_passive = false;
    s_startup_network_presented = false;
}

// scene: First network route, chosen from the already running service owners.
// first_boot: True while Wi-Fi or an explicit local choice still owes first-boot persistence.
// tour_step: Independent first-run page or completion loaded from persistent settings.
// Exception: Returns the original composition, scene, or startup observation failure.
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
static esp_err_t resume_standalone_profile(SceneFrame &scene)
{
    s_first_run_guide = s_muse_draft.step != MuseSetupStep::Complete;
    if (!s_first_run_guide) return enter_route(Route::CompanionIdle16, scene);
    ESP_LOGI(kTag, "Muse setup resumes: %s", s_muse_draft.step == MuseSetupStep::Greeting ? "greeting" :
        s_muse_draft.step == MuseSetupStep::Name ? "name" : s_muse_draft.step == MuseSetupStep::Color ? "color" : "pairing");
    return enter_route(s_muse_draft.step == MuseSetupStep::Greeting ? Route::MuseGreeting : Route::MuseSetup, scene);
}

static OptionsPage standalone_tutorial_page(uint8_t step)
{
    const auto page = tour_page(step);
    if (page == OptionsPage::GuideProject) return OptionsPage::GuideThanks;
    return page;
}
#endif

esp_err_t start_device_setup(SceneFrame &scene, bool first_boot, uint8_t tour_step)
{
    reset_onboarding();
    // Cache the menu pose before Home starts advancing the shared renderer.
    const auto status = compose_muse_frame(s_wifi_mascot,
        {PixelAvatarPose::Idle, 1000, 1000, kPixelAvatarReactionMs});
    if (status != PixelAvatarComposeStatus::Ok) {
        ESP_LOGE(kTag, "Wi-Fi menu mascot composition failed: %u", static_cast<unsigned>(status));
        return ESP_ERR_INVALID_STATE;
    }
    s_wifi_mascot.palette[0] = s_wifi_mascot.dim_palette[0] = kPairingBackground;
    s_wifi_mascot_theme = 0;
    s_wifi_mascot_static = true;
    reset_muse_animation(0);
    s_first_boot_persisted = !first_boot;
    s_pairing_debug_dismissed = true;
    OnboardingTourStep decoded{};
    if (!decode_onboarding_tour_step(tour_step, decoded)) return ESP_ERR_INVALID_ARG;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto profile_error = read_standalone_profile(s_muse_draft);
    if (profile_error != ESP_OK) return profile_error;
    s_muse_editing = false;
    s_muse_hint = nullptr;
    if (decoded == OnboardingTourStep::Completed) return resume_standalone_profile(scene);
    s_first_run_guide = true;
    const auto guide_error = enter_route(Route::MakeItYours10, scene);
    return guide_error == ESP_OK ? show_options_page(scene, standalone_tutorial_page(tour_step)) : guide_error;
#endif
    if (kDeviceFirstSetup && decoded != OnboardingTourStep::Completed) {
        s_first_run_guide = true;
        if (first_boot && decoded == OnboardingTourStep::Buttons) {
            s_first_run_wifi_pending = true;
            s_first_run_intro = FirstRunIntro::Welcome;
            const auto error = enter_route(Route::Hello04, scene);
            if (error != ESP_OK) {
                s_first_run_wifi_pending = false;
                s_first_run_intro = FirstRunIntro::None;
            }
            return error;
        }
        // Project is the durable handoff to the optional Codex connection on
        // first run. Manual replay keeps the ordinary project QR page.
        if (decoded == OnboardingTourStep::Project) {
            if (kCodexIntegrationEnabled) return enter_route(Route::CodexChoice, scene);
            return enqueue(Work::SaveTourStep, static_cast<uint32_t>(OnboardingTourStep::Thanks));
        }
        auto error = enter_route(Route::MakeItYours10, scene);
        if (error == ESP_OK) {
#if !CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
            if (decoded == OnboardingTourStep::Sofia) return navigate_guide_page(scene, OptionsPage::GuideOffline);
#endif
            error = show_options_page(scene, tour_page(tour_step));
        }
        return error;
    }
    request_saved_setup_startup();
    s_startup_pair_missing = true;
    bool changed = false;
    return evaluate_saved_setup(scene, changed);
}

// No parameters: only the visible startup scene owns priority over the retained Home intent.
bool onboarding_startup_active()
{
    return s_route == Route::NetworkWait && s_startup_network_passive && s_startup_network_presented &&
        !s_startup_connection.retired;
}

// bounds: Exact existing avatar viewport; captions and footer have already retired fully.
bool onboarding_startup_animation_damage(DamageRect &bounds)
{
    if (!s_startup_avatar_only || !onboarding_startup_active() || !s_view.startup_mascot) return false;
    bounds = {kRestartMascot.x, kRestartMascot.y,
        static_cast<uint16_t>(kRestartMascot.x + kRestartMascot.width),
        static_cast<uint16_t>(kRestartMascot.y + kRestartMascot.height)};
    return true;
}

// completed_scene: Successfully retired frame; content ownership and revision must still match.
// Returns None when the prepared avatar has not reached the display or the startup route has left.
MuseSymbol onboarding_startup_retired_symbol(const SceneFrame &completed_scene)
{
    if (!onboarding_startup_active() || !s_view.startup_mascot || !completed_scene.valid ||
        completed_scene.content.state != &s_view || completed_scene.content.revision != s_revision)
        return MuseSymbol::None;
    ScenePresentation presentation{};
    if (prepare_scene_presentation(completed_scene, presentation) != ESP_OK ||
        !presentation.content_visible || presentation.opacity == 0)
        return MuseSymbol::None;
    return s_startup_rendered_symbol;
}

// now_us: Monotonic time used to recognize the completed bounded startup window.
bool onboarding_saved_wifi_startup_offline(int64_t now_us)
{
    if (!kDeviceFirstSetup || s_startup_wifi_error == ESP_OK || s_startup_connection.started_us < 0 ||
        now_us < s_startup_connection.started_us ||
        now_us - s_startup_connection.started_us < StartupConnectionModel::kWindowUs) return false;
    const bool recovery = s_route == Route::NetworkWait && s_startup_network_presented && !s_startup_network_passive;
    const bool local_dashboard = s_route == Route::CompanionIdle16 && !s_startup_pending;
    return recovery || local_dashboard;
}

// No parameters: keep setup, connection attempts and attention screens in their own routes.
bool onboarding_codex_tools_active()
{
    return kDeviceFirstSetup && s_route == Route::MakeItYours10 && s_options_page == OptionsPage::Menu &&
        !maintenance_pending() && !s_command_pending;
}

// No parameters. The standalone welcome is distinct from setup and the ordinary Home.
// Exception: None.
bool onboarding_muse_greeting_active()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    return s_route == Route::MuseGreeting;
#else
    return false;
#endif
}

// No parameters. Other firmware profiles have no standalone first meeting.
bool onboarding_muse_setup_active()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    return s_route == Route::MuseSetup || s_route == Route::MuseGreeting || s_route == Route::OpenAISetup;
#else
    return false;
#endif
}

uint16_t standalone_ui_accent()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    LUNASHELL::CodyCharacterThemeObservation theme{};
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyCharacterThemeObservation(theme);
    return UI::ElectricBlue::accent(error == ESP_OK && theme.valid && theme.last_error == ESP_OK ? theme.theme : 0);
#else
    return 0;
#endif
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// scene: Successfully retired display scene; revision protects hidden controls during transitions.
void onboarding_muse_frame_presented(const SceneFrame &scene)
{
    const bool web = s_route == Route::OpenAISetup;
    if ((!web && s_route != Route::MuseSetup) ||
        scene.content.revision != (web ? s_web_view.revision : s_muse_revision)) return;
    ScenePresentation presentation{};
    if (prepare_scene_presentation(scene, presentation) == ESP_OK && presentation.content_visible &&
        presentation.opacity != 0) {
        if (web) s_web_retired_revision = s_web_view.revision;
        else s_muse_retired_revision = s_muse_revision;
    }
}

// appearance: Receives the draft for the display task only.
bool onboarding_muse_appearance_preview(MuseAppearance &appearance)
{
    if (s_route != Route::MuseSetup ||
        (s_muse_draft.step != MuseSetupStep::Color && s_muse_draft.step != MuseSetupStep::Pairing)) return false;
    appearance = s_muse_draft.appearance;
    return true;
}
#endif

// No parameters: true on the existing connected dashboard route.
bool onboarding_dashboard_active()
{
    if (s_pc_greeting_started_us >= 0) return false;
    switch (s_route) {
    case Route::Connected15:
    case Route::Project17:
    case Route::Working18:
    case Route::Response19:
    case Route::Paused20:
    case Route::Ended20:
    case Route::Lost32:
    case Route::CompanionIdle16:
    case Route::ActivityUnavailable:
        return true;
    default:
        return false;
    }
}

bool onboarding_connection_lost_active()
{
    return s_route == Route::Lost32;
}

// No parameters: the display worker uses the retained route rather than event text.
bool onboarding_pc_alert_detail_active()
{
    return s_route == Route::CodexNotice && s_view.pc_alert_detail;
}

// No parameters: the first-run guide owns the complete setup journey until its
// confirmed completion, including temporary Wi-Fi and Codex routes.
bool onboarding_first_run_active()
{
    return s_first_run_guide;
}

// No parameters: decorative pose follows the visible guide, never a sensor claim.
// Exception: None. Illustrated slides and actual QR pages own their entire background.
uint8_t onboarding_guide_visual()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (onboarding_standalone_tutorial_active()) return 0;
    if (s_route == Route::MuseSetup) {
        if (s_muse_draft.step == MuseSetupStep::Color) return 1;
        if (s_muse_draft.step == MuseSetupStep::Pairing) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
            if (s_speech_test_id && s_speech_test_state == LUNASHELL::SpeechState::Playing) return 3;
#endif
            return 1;
        }
        return 0;
    }
#endif
    if (onboarding_muse_greeting_active()) return 1;
    if (s_first_run_guide && ((s_route == Route::Hello04 && s_first_run_intro != FirstRunIntro::None) ||
        (s_route == Route::Online09 && s_first_run_wifi_pending))) return 3;
    if (!on_quick_guide()) return 0;
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_options_page == OptionsPage::GuideProject) return 0;
    if (s_options_page == OptionsPage::GuideSofia) return 2;
#endif
    if (s_options_page == OptionsPage::GuideThanks) return 3;
    return 1;
}

// No parameters: show the waiting animation only while an admitted scan or
// submitted connection is pending, never as a progress estimate.
bool onboarding_wifi_wait_mascot()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::Pairing07 && s_view.qr.side == 0 && s_view.wifi_pairing_progress) return true;
#endif
    return ((s_local_wifi.page == LocalWifiPage::Networks && s_local_wifi.scanning_requested) ||
         (s_local_wifi.page == LocalWifiPage::Connecting && s_local_wifi.connect_submitted));
}

// No parameters: observed failures and admitted waits share the same visual
// on first run and later recovery; QR and pairing codes remain untouched.
uint8_t onboarding_connection_mascot()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::Online09) return s_view.wifi_result_online ? 3 : 2;
#endif
    if (s_route == Route::MakeItYours10 && s_options_failure_visible) return 2;
    if (s_route == Route::CodexChoice || (s_route == Route::NetworkWait && !s_view.startup_mascot)) return 3;
    if (s_route == Route::Failed08 || (s_route == Route::ConnectCodex12 && s_codex_error_visible)) return 2;
    if (s_local_wifi.page == LocalWifiPage::Networks &&
        !s_local_wifi.scanning_requested && (s_local_wifi.failure_visible || s_local_wifi.scan_observation.count == 0) &&
        s_local_wifi.detail_text[0] != '\0') return 2;
    const bool pairing_start = s_command_pending && s_command.generation == s_generation &&
        (s_command.work == Work::Start || s_command.work == Work::Retry);
    if (s_route == Route::Pairing07 && s_view.qr.side == 0 && s_command_pending &&
        (s_pairing_owned || pairing_start)) return 1;
    if (!kDeviceFirstSetup && s_route == Route::LookingForPc14 && s_codex_owned && s_codex_discovery_presented &&
        s_view.header_icon == CODY2D::ActionIcon::None) return 1;
    return 0;
}

// No parameters: expose only top-level Settings menus to the display decoration owner.
bool onboarding_main_menu_active()
{
    return s_route == Route::MakeItYours10 && on_options_menu();
}

// No parameters. Keeps incidental motion away from active audio settings.
bool onboarding_standalone_audio_active()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route != Route::MakeItYours10) return false;
    switch (s_options_page) {
    case OptionsPage::Audio:
    case OptionsPage::VoiceMix:
    case OptionsPage::EffectsMix:
    case OptionsPage::ListenFilters:
    case OptionsPage::SoundOptions:
    case OptionsPage::SynthVoice:
    case OptionsPage::QuietHours:
    case OptionsPage::QuietEdit:
        return true;
    default:
        return false;
    }
#else
    return false;
#endif
}

// No parameters: prevent physical menu intents from covering the admitted restart farewell.
bool onboarding_restart_pending()
{
    return s_route == Route::MakeItYours10 && s_options_page == OptionsPage::RestartPending;
}

// x, y: Caller-validated decorative offset; original controls retain their hit geometry.
void set_onboarding_menu_parallax(int8_t x, int8_t y)
{
    s_menu_artwork_x = x;
    s_menu_artwork_y = y;
}

// now_us: Monotonic time used for the current connection route's animation.
uint8_t onboarding_connection_activity_phase(int64_t now_us)
{
    if (!kDeviceFirstSetup) {
        return 0;
    }
    const bool preparing_code = s_route == Route::ConnectCodex12 && !s_codex_error_visible && s_codex_code[0] == '\0';
    const bool waiting_for_pc = s_route == Route::LookingForPc14 && s_view.pc_portrait == PcPortrait::None &&
        s_view.header_icon == CODY2D::ActionIcon::None;
    if (preparing_code || waiting_for_pc) {
        const auto step = std::max<int64_t>(now_us, 0) / kCodexWaitingStepUs % std::size(kCodexWaitingColors);
        return static_cast<uint8_t>(std::size(kWifiConnectingHighlightTop) + step + 1U);
    }
    return 0;
}

// phase: Zero hides the icon, followed by the Wi-Fi steps and then the Codex pulse steps.
// strip: Renderer-owned RGB565 tile, already cleared to the scene background.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns an invalid phase or the first original raster error.
esp_err_t draw_connection_activity_rows(uint8_t phase, CODY2D::Surface strip,
                                       uint16_t first_row, uint16_t first_column)
{
    if (phase == 0) return ESP_OK;
    constexpr auto wifi_steps = std::size(kWifiConnectingHighlightTop);
    if (phase > wifi_steps + std::size(kCodexWaitingColors)) return ESP_ERR_INVALID_ARG;
    if (first_row >= kConnectionActivityBounds.bottom || first_row + strip.height <= kConnectionActivityBounds.top ||
        first_column >= kConnectionActivityBounds.right || first_column + strip.width <= kConnectionActivityBounds.left) {
        return ESP_OK;
    }
    if (phase > wifi_steps) {
        const auto color = kCodexWaitingColors[phase - wifi_steps - 1U];
        return CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Link, kCodexPairingGlyph,
            color, strip, first_row, first_column);
    }

    // Paint two disjoint tile segments using the same glyph and coverage mask.
    const auto highlight_top = kWifiConnectingHighlightTop[phase - 1U];
    const auto muted_rows = static_cast<uint16_t>(std::clamp<int>(highlight_top - first_row, 0, strip.height));
    if (muted_rows != 0) {
        auto muted = strip;
        muted.height = muted_rows;
        const auto error = CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Wifi, kWifiConnectingGlyph,
            kWifiConnectingMuted, muted, first_row, first_column);
        if (error != ESP_OK || muted_rows == strip.height) return error;
        const auto offset = static_cast<uint32_t>(muted_rows) * strip.stride;
        if (offset >= strip.pixel_capacity) return ESP_ERR_INVALID_SIZE;
        strip.pixels += offset;
        strip.pixel_capacity -= offset;
        strip.height -= muted_rows;
    }
    return CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Wifi, kWifiConnectingGlyph,
        kWifiReadyMint, strip, static_cast<uint16_t>(first_row + muted_rows), first_column);
}

// No parameters: keep paging controls easy to find while reading the guide.
bool onboarding_quick_guide_active()
{
    return on_quick_guide();
}

// No parameters: resting setup pages may reopen choices without retiring live work.
bool can_open_setup_menu()
{
    const bool offline_recovery = s_route == Route::NetworkWait && !s_startup_network_passive;
    const bool offline_home = kDeviceFirstSetup && s_route == Route::Hello04;
    const bool startup = onboarding_startup_active();
    return (!s_startup_pending || offline_recovery || offline_home || startup) &&
        !s_timeout_cleanup.pending && !s_command_pending &&
        !s_work_busy.load(std::memory_order_acquire) && !s_pairing_owned &&
        (offline_recovery || startup || s_route == Route::None || s_route == Route::LookingForPc14 || s_route == Route::Failed08 ||
         (s_route == Route::Hello04 && (kDeviceFirstSetup || s_hello_waits_for_touch)) ||
         s_route == Route::Invitation05 || s_route == Route::Install06 ||
         is_companion_route(s_route) ||
         (s_route == Route::ConnectCodex12 && s_codex_error_visible && s_codex_error_allows_setup));
}

// No parameters: never replace an active pairing operation or its cleanup.
bool can_open_wifi_setup_from_home()
{
    return !s_timeout_cleanup.pending && !s_command_pending &&
        !s_work_busy.load(std::memory_order_acquire) && !s_pairing_owned;
}

// scene: An explicit setup request enters the existing choices without starting Bluetooth.
// Exception: Returns the original route admission or presentation error.
esp_err_t open_wifi_setup_from_home(SceneFrame &scene)
{
    if (!can_open_wifi_setup_from_home()) return ESP_ERR_INVALID_STATE;
    const Route return_route = s_route == Route::SetupMenu || s_route == Route::NetworkWait || s_route == Route::Lost32 ||
        (s_route == Route::ConnectCodex12 && s_codex_error_visible) ||
        (kDeviceFirstSetup && s_route == Route::Hello04) ? s_route : Route::None;
    s_home_wifi_flow = true;
    s_home_wifi_pairing_direct = false;
    s_home_wifi_intro = false;
    s_home_wifi_apple = false;
    s_home_wifi_exit_pending = false;
    s_pairing_guide_return = return_route;
    s_startup_pending = false;
    s_startup_pair_missing = false;
    const auto error = enter_route(Route::Invitation05, scene);
    if (error != ESP_OK) s_home_wifi_flow = false;
    return error;
}

// scene: Home enters the Bluetooth setup introduction before starting provisioning.
// Exception: Returns the original admission or presentation error.
esp_err_t open_wifi_pairing_from_home(SceneFrame &scene)
{
    if (!can_open_wifi_setup_from_home()) return ESP_ERR_INVALID_STATE;
    s_home_wifi_flow = true;
    s_home_wifi_pairing_direct = true;
    s_home_wifi_intro = true;
    s_home_wifi_apple = false;
    s_home_wifi_exit_pending = false;
    s_pairing_guide_return = Route::None;
    s_startup_pending = false;
    s_startup_pair_missing = false;
    const auto start_error = enter_route(Route::Invitation05, scene);
    if (start_error != ESP_OK) {
        s_home_wifi_flow = false;
        s_home_wifi_pairing_direct = false;
    }
    return start_error;
}

// strip: Borrowed RGB565 tile for the completely displayed local Wi-Fi scene.
// first_row: Logical y coordinate of the tile.
// first_column: Logical x coordinate of the tile.
// frame: Small looping animation phase; it does not imply scan progress.
// Exception: Returns the original raster error.
esp_err_t draw_wifi_hourglass(CODY2D::Surface strip, uint16_t first_row, uint16_t first_column, uint8_t frame)
{
    constexpr int left = 205, top = 174, scale = 4;
    for (int y = 0; y < 21; ++y) {
        for (int x = 0; x < 14; ++x) {
            const bool cap = (y <= 1 || y >= 19) && x >= 1 && x <= 12;
            const int distance = y <= 10 ? y : 20 - y;
            const int edge = 2 + distance / 2;
            const bool glass = y >= 2 && y <= 18 && (x == edge || x == 13 - edge);
            const bool upper_sand = y >= 5 + frame / 2 && y <= 8 && x > edge && x < 13 - edge;
            const bool lower_sand = y >= 17 - frame / 2 && y <= 17 && x > edge && x < 13 - edge;
            const bool falling = x == 6 + (y + frame) % 2 && y >= 9 && y <= 15 && (y + frame) % 3 == 0;
            if (!cap && !glass && !upper_sand && !lower_sand && !falling) continue;
            const int px = left + x * scale, py = top + y * scale;
            const int x0 = std::max<int>(px, first_column), x1 = std::min<int>(px + scale, first_column + strip.width);
            const int y0 = std::max<int>(py, first_row), y1 = std::min<int>(py + scale, first_row + strip.height);
            if (x0 >= x1 || y0 >= y1) continue;
            const auto error = CODY2D::fill_rect(strip, {static_cast<uint16_t>(x0 - first_column),
                static_cast<uint16_t>(y0 - first_row), static_cast<uint16_t>(x1 - x0),
                static_cast<uint16_t>(y1 - y0)}, cap ? Theme::wifi_hourglass_cap :
                    glass ? Theme::wifi_hourglass_glass : Theme::wifi_hourglass_sand);
            if (error != ESP_OK) return error;
        }
    }
    return ESP_OK;
}

// source: Security reported for this access point by the scan owner.
// selection: Receives the equivalent security accepted by the station connection API.
bool local_wifi_security(LUNASHELL::WifiNetworkSecurity source, LUNASHELL_wifi_selected_security_t &selection)
{
    using Security = LUNASHELL::WifiNetworkSecurity;
    switch (source) {
    case Security::Open: selection = LUNASHELL_WIFI_SELECTED_OPEN; return true;
    case Security::Wpa2Personal: selection = LUNASHELL_WIFI_SELECTED_WPA2; return true;
    case Security::Wpa3Personal: selection = LUNASHELL_WIFI_SELECTED_WPA3; return true;
    case Security::Wpa2Wpa3Personal: selection = LUNASHELL_WIFI_SELECTED_WPA2_WPA3; return true;
    default: return false;
    }
}

// view: Retained scanned AP identity from the selected row.
// scan: Canonical scan to compare, including its completed generation and BSSID.
bool local_wifi_selection_matches(const LocalWifiView &view, const LUNASHELL::WifiScanSnapshot &scan)
{
    if (scan.state != LUNASHELL::WifiScanState::Complete || scan.generation != view.selected_scan_generation ||
        view.selected_network < 0 || view.selected_network >= scan.count) return false;
    const auto &network = scan.networks[view.selected_network];
    LUNASHELL_wifi_selected_security_t security{};
    return local_wifi_security(network.security, security) && security == view.selected_ap.security &&
        std::memcmp(network.bssid, view.selected_ap.bssid, sizeof(network.bssid)) == 0 &&
        std::strncmp(network.ssid, view.selected_ssid, sizeof(network.ssid)) == 0;
}

// view: Retained selection and current attempt outcome. The password itself was already wiped.
// Exception: None. A newer scan revokes the shortcut until the user selects the AP again.
bool local_wifi_password_retry(const LocalWifiView &view)
{
    return view.failure_visible && view.selected_ap.security != LUNASHELL_WIFI_SELECTED_OPEN &&
        (view.phase == LocalWifiPhase::AuthenticationFailed || view.phase == LocalWifiPhase::HandshakeTimeout) &&
        local_wifi_selection_matches(view, view.scan_observation);
}

// state: Retained local Wi-Fi view, including selected-label scrolling state.
// strip: Borrowed RGB565 tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns the original text, icon, keyboard or control drawing error.
// These screens retain their own complete title and input view below the shared status bar.
esp_err_t draw_local_wifi_rows(const void *state, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    const auto &view = *static_cast<const LocalWifiView *>(state);
    // Keep the original SSID in its measured row during the starting hold.
    // The full security and BSSID remain available as the selected label scrolls.
    const bool show_selected_details = view.selected_label.line.valid &&
        (view.selected_label.offset != 0 || view.selected_label.width <= view.selected_label.bounds.width);
    esp_err_t error = ESP_OK;
    if (view.page == LocalWifiPage::Password) {
        error = view.keyboard_content.draw_rows(&view.keyboard, strip, first_row, first_column);
    } else {
        if (error == ESP_OK && view.subtitle.valid) {
            const bool descriptive = !view.failure_visible &&
                (view.page == LocalWifiPage::Networks || view.page == LocalWifiPage::ConfirmOpen);
            error = descriptive ? draw_styled_subtitle_line(view.subtitle, strip, first_row, first_column,
                view.subtitle.text.length) : CODY2D::draw_text_rows(view.subtitle, view.subtitle.text.length,
                strip, first_row, first_column);
        }
        if (error == ESP_OK && view.detail.valid)
            error = CODY2D::draw_text_rows(view.detail, view.detail.text.length, strip, first_row, first_column);
        if (error == ESP_OK && view.page == LocalWifiPage::Networks && view.scanning_requested &&
            !onboarding_wifi_wait_mascot()) {
            error = draw_wifi_hourglass(strip, first_row, first_column, view.hourglass_frame);
        }
        const auto draw = [&](const CODY2D::CapsuleControl &control) {
            return control.caption.valid ? UI::draw_text_action(control, strip, first_row, first_column, 16) : ESP_OK;
        };
        for (size_t i = 0; i < std::size(view.rows) && error == ESP_OK; ++i) {
            const auto &row = view.rows[i];
            if (view.page == LocalWifiPage::Networks && row.caption.valid) {
                const bool show_caption = !show_selected_details ||
                    view.selected_network != view.offset + static_cast<int>(i);
                error = FlatMenuRow::draw(row, FlatMenuRow::kIconSize, strip, first_row, first_column,
                    view.network_signals[i], show_caption);
            }
        }
        if (error == ESP_OK && view.page == LocalWifiPage::Networks && !view.failure_visible && !view.scanning_requested &&
            view.scan_observation.count > WifiLayout::kRowsPerPage) {
            const auto pages = static_cast<uint8_t>((view.scan_observation.count + WifiLayout::kRowsPerPage - 1U) /
                WifiLayout::kRowsPerPage);
            const auto selected = static_cast<uint8_t>(view.offset / WifiLayout::kRowsPerPage);
            error = draw_page_marks(selected, pages, strip, first_row, first_column, WifiLayout::kPageMarksY);
        }
        if (error == ESP_OK) error = draw(view.scan);
        if (error == ESP_OK) error = draw(view.confirm);
    }
    if (error == ESP_OK && show_selected_details) {
        error = draw_selected_label(view.selected_label, strip, first_row, first_column);
    }
    return error;
}

// label: Native Wi-Fi caption.
// bounds: Full target.
// enabled: Route-owned admission.
// control: Prepared action.
// tone: Priority of the choice.
// Exception: Propagates text layout failure.
esp_err_t prepare_local_wifi_button(const char *label, CODY2D::Rect bounds, bool enabled,
    CODY2D::CapsuleControl &control, UI::ButtonTone tone = UI::ButtonTone::Secondary)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool paired = s_local_wifi.failure_visible && local_wifi_password_retry(s_local_wifi);
    return UI::prepare_choice(control, Typography::system(), label, bounds, standalone_ui_accent(),
        tone == UI::ButtonTone::Positive || (!paired && !s_local_wifi.confirm.caption.valid),
        enabled);
#else
    const auto error = UI::prepare_keyboard_action(control, Typography::system(), label, bounds, tone, 32);
    if (error == ESP_OK) control.enabled = enabled;
    return error;
#endif
}

// scene: Receives the retained Wi-Fi view and its complete control bounds.
// Exception: Preserves the original selected-label, layout or control error.
esp_err_t attach_local_wifi(SceneFrame &scene)
{
    auto &view = s_local_wifi;
    static const SceneDefinition definition = [&scene]() {
        auto copy = *scene.definition;
        copy.title_visible = false;
        return copy;
    }();
    scene.definition = &definition;
    view.subtitle = {};
    view.detail = {};
    for (auto &row : view.rows) row = {};
    for (auto &signal : view.network_signals) signal = {};
    view.scan = {};
    view.confirm = {};
    esp_err_t error = ESP_OK;
    const bool show_selection = view.page == LocalWifiPage::Networks && !view.failure_visible &&
        !view.scanning_requested && view.selected_network >= view.offset &&
        view.selected_network < view.offset + WifiLayout::kRowsPerPage &&
        local_wifi_selection_matches(view, view.scan_observation);
    if (show_selection) {
        char selected_caption[65]{};
        error = format_wifi_selection_caption(view.selected_ssid, view.selected_ap, selected_caption);
        if (error != ESP_OK) return error;
        const auto row = static_cast<unsigned>(view.selected_network - view.offset);
        const auto &font = Typography::system();
        error = set_selected_label(view.selected_label, selected_caption, font,
            FlatMenuRow::title_slot(WifiLayout::network_row(row), font, true));
    } else {
        view.selected_label = {};
    }
    StyledTitle heading{};
    if (view.page == LocalWifiPage::Password) {
        const char *title = view.detail_text[0] == '\0' ? ScreenText::kWifiPassword : view.detail_text;
        if (error == ESP_OK) error = prepare_text_entry_view(view.entry, title, ScreenText::kConnect,
            view.keyboard, view.keyboard_content, standalone_ui_accent());
    } else {
        const bool password_retry = local_wifi_password_retry(view);
        const char *heading_text = password_retry ?
            (view.phase == LocalWifiPhase::AuthenticationFailed ? "Login failed" : "Login timed out") :
            view.failure_visible ? "Wi-Fi setup" :
            view.page == LocalWifiPage::Networks ? ScreenText::kWifiNetworks :
            view.page == LocalWifiPage::ConfirmOpen ? ScreenText::kOpenNetwork : ScreenText::kConnecting;
        if (error == ESP_OK) error = prepare_styled_title(
            {heading_text, static_cast<uint16_t>(std::strlen(heading_text))}, WifiLayout::kHeading, heading, 3, true);
        if (error == ESP_OK) {
            const char *subtitle = view.phase == LocalWifiPhase::WaitingForIp ? "Waiting for IP address" :
                view.connect_submitted ? "Joining network..." : "Saving setup";
            if (view.page == LocalWifiPage::Networks) {
                subtitle = view.scanning_requested ? ScreenText::kNearbyWifiNetworks :
                    view.detail_text[0] != '\0' ? view.detail_text : ScreenText::kSelectWifiNetwork;
            } else if (view.page == LocalWifiPage::ConfirmOpen) {
                subtitle = ScreenText::kOpenWifiHelp;
            }
            if (view.failure_visible || view.page == LocalWifiPage::Connecting) {
                const uint16_t top = view.failure_visible ? 256 : 106;
                error = UI::prepare_text(Typography::secondary(), subtitle, {83, top, 300, 26},
                    view.failure_visible ? kOfflineAmber : UI::ElectricBlue::ink, view.subtitle, 31);
            } else {
                error = prepare_caption(subtitle, 106, view.subtitle, 300);
            }
        }
        if (error == ESP_OK && view.page == LocalWifiPage::Networks && view.scanning_requested) {
            error = prepare_caption("Searching...", CONFIG_LUNA_SHELL_CODY_STANDALONE ? 376 : 270, view.detail, 300);
        } else if (error == ESP_OK && view.page == LocalWifiPage::ConfirmOpen && view.detail_text[0] != '\0') {
            error = prepare_caption(view.detail_text, 132, view.detail, 300);
        }
        if (error == ESP_OK && view.page == LocalWifiPage::Networks && !view.scanning_requested) {
            for (uint8_t i = 0; !view.failure_visible && i < std::size(view.rows) &&
                 view.offset + i < view.scan_observation.count; ++i) {
                const auto &network = view.scan_observation.networks[view.offset + i];
                auto &row = view.rows[i];
                row.bounds = WifiLayout::network_row(i);
                row.corner_radius = WifiLayout::kRowCornerRadius;
                const bool selected = show_selection && view.selected_network == view.offset + i;
                error = prepare_wifi_network_row(network, row, view.labels[i], view.network_signals[i], selected);
                if (error != ESP_OK) break;
            }
            if (error == ESP_OK && view.failure_visible && view.scan_observation.count > 0)
                error = prepare_local_wifi_button(password_retry ? "Re-enter password" : ScreenText::kShowNetworks,
                    WifiLayout::kShowNetworks, true, view.confirm,
                    password_retry ? UI::ButtonTone::Positive : UI::ButtonTone::Secondary);
            if (error == ESP_OK && show_selection)
                error = prepare_local_wifi_button(view.selected_ap.security == LUNASHELL_WIFI_SELECTED_OPEN ?
                    ScreenText::kConnect : ScreenText::kEnterPassword, WifiLayout::kSelectionAction, true,
                    view.confirm, UI::ButtonTone::Positive);
            const char *scan_label = CONFIG_LUNA_SHELL_CODY_STANDALONE ? "Rescan" : ScreenText::kScanForNetworks;
            if (error == ESP_OK) error = prepare_local_wifi_button(password_retry ?
                ScreenText::kShowNetworks : scan_label,
                show_selection ? WifiLayout::kSelectedScan : WifiLayout::kScan,
                !s_command_pending, view.scan);
        } else if (error == ESP_OK && view.page == LocalWifiPage::ConfirmOpen) {
            error = prepare_local_wifi_button(ScreenText::kConnect, WifiLayout::kOpenConfirmation, true,
                view.confirm, UI::ButtonTone::Positive);
        }
    }
    if (error != ESP_OK) return error;
    SceneContent content{};
    if (view.page == LocalWifiPage::Password) {
        content.bounds = view.keyboard_content.bounds;
        content.body_bands = view.keyboard_content.body_bands;
        content.body_band_count = view.keyboard_content.body_band_count;
    } else {
        constexpr auto &bounds = WifiLayout::kContent;
        constexpr auto &scan = WifiLayout::kSelectedScan;
        constexpr auto right = static_cast<uint16_t>(bounds.x + bounds.width);
        constexpr auto scan_bottom = static_cast<uint16_t>(scan.y + scan.height);
        content.bounds = {bounds.x, bounds.y, right,
            show_selection ? scan_bottom : static_cast<uint16_t>(bounds.y + bounds.height)};
        if (show_selection) {
            // The lower Scan key uses a narrower chord than the list and the Connect action.
            static constexpr DamageRect bands[] = {{bounds.x, bounds.y, right, scan.y},
                {scan.x, scan.y, static_cast<uint16_t>(scan.x + scan.width), scan_bottom}};
            content.body_bands = bands;
            content.body_band_count = std::size(bands);
        }
    }
    content.bottom_action_visible = false;
    content.bottom_action_bounds = {};
    if (view.page != LocalWifiPage::Password) content.control_bounds[0] = kBackDamage;
    content.state = &view;
    content.revision = ++view.revision;
    content.control_revision = ++s_navigation_revision;
    content.draw_rows = draw_local_wifi_rows;
    content.heading = heading;
    return set_scene_content(scene, content);
}

// scene: Parent of the displayed editor, restored on BOOT or a Back key.
// closed: True when this request dismissed an active keyboard.
// Exception: Returns the parent scene preparation error.
esp_err_t close_onboarding_keyboard(SceneFrame &scene, bool &closed)
{
    closed = onboarding_keyboard_active();
    if (!closed) return ESP_OK;
    auto &view = s_local_wifi;
    clear_text_entry(view.entry);
    clear_text_entry_view(view.keyboard);
    view.keyboard_touch = {};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::MuseSetup) {
        const auto parent = s_muse_editing ? Route::MakeItYours10 : Route::MuseGreeting;
        s_muse_editing = false;
        s_muse_hint = nullptr;
        return enter_route(parent, scene);
    }
#endif
    view.page = LocalWifiPage::Networks;
    view.selected_network = -1;
    view.failure_visible = false;
    view.detail_text[0] = '\0';
    return attach_local_wifi(scene);
}

// scene: The active Wi-Fi setup scene, which supplies the return route and background.
// Exception: Returns the original scan observation or native layout error.
esp_err_t open_local_wifi(SceneFrame &scene)
{
    clear_text_entry(s_local_wifi.entry);
    clear_text_entry_view(s_local_wifi.keyboard);
    wipe(&s_local_wifi, sizeof(s_local_wifi));
    s_local_wifi.touch_control = LocalWifiControl::None;
    s_local_wifi.selected_network = -1;
    s_local_wifi.page = LocalWifiPage::Networks;
    auto error = LUNASHELL::DeviceSnapshotService::instance().readWifiScanObservation(s_local_wifi.scan_observation);
    if (error != ESP_OK) {
        std::snprintf(s_local_wifi.detail_text, sizeof(s_local_wifi.detail_text), "Scan unavailable");
        wipe(&s_local_wifi.scan_observation, sizeof(s_local_wifi.scan_observation));
        s_local_wifi.presented_revision = std::numeric_limits<uint64_t>::max();
    } else {
        if (s_local_wifi.scan_observation.count > 16) return ESP_ERR_INVALID_RESPONSE;
        s_local_wifi.presented_revision = s_local_wifi.scan_observation.revision;
        if (s_local_wifi.scan_observation.state == LUNASHELL::WifiScanState::Scanning) {
            s_local_wifi.scanning_requested = true;
            s_local_wifi.scan_baseline_generation = s_local_wifi.scan_observation.generation - 1U;
            std::snprintf(s_local_wifi.detail_text, sizeof(s_local_wifi.detail_text), "Scanning...");
        } else {
            s_local_wifi.scan_baseline_generation = s_local_wifi.scan_observation.generation;
            const auto start = enqueue(Work::LocalWifiScan, 0);
            if (start == ESP_OK) {
                s_local_wifi.scanning_requested = true;
            } else {
                ESP_LOGE(kTag, "Wi-Fi scan request failed (%s)", esp_err_to_name(start));
                std::snprintf(s_local_wifi.detail_text, sizeof(s_local_wifi.detail_text), "Scan error 0x%lx",
                    static_cast<unsigned long>(start));
            }
        }
    }
    return attach_local_wifi(scene);
}

// scene: Current local Wi-Fi screen.
// open_network: True only when the selected AP requires no password.
// Exception: Propagates presentation errors and shows rejected requests without retaining the secret.
esp_err_t submit_local_wifi(SceneFrame &scene, bool open_network)
{
    auto &view = s_local_wifi;
    if (!open_network) {
        const auto length = view.entry.length;
        bool valid = length >= 8 && length <= 64 &&
            (view.selected_ap.security != LUNASHELL_WIFI_SELECTED_WPA3 || length <= 63);
        if (length == 64) {
            for (size_t i = 0; i < length; ++i) {
                const char c = view.entry.text[i];
                valid = valid && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
            }
        }
        if (!valid) {
            const char *hint = length < 8 ? "Use at least 8 characters" :
                view.selected_ap.security == LUNASHELL_WIFI_SELECTED_WPA3 ? "Use at most 63 characters" : "Use 64 hex characters";
            std::snprintf(view.detail_text, sizeof(view.detail_text), "%s", hint);
            return attach_local_wifi(scene);
        }
    }
    auto &observation = view.connectivity_scratch;
    const auto read_error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    const auto &current_wifi = observation.radios.wifi;
    // A failed station operation can still provide valid event counters for a new attempt.
    if (read_error != ESP_OK || !current_wifi.connection_state_valid || current_wifi.data_stale ||
        (!current_wifi.data_valid && (!current_wifi.started || current_wifi.connected ||
            current_wifi.last_disconnect_reason == 0))) {
        clear_text_entry(view.entry);
        clear_text_entry_view(view.keyboard);
        view.page = LocalWifiPage::Networks;
        std::snprintf(view.detail_text, sizeof(view.detail_text), "Wi-Fi status unavailable");
        return attach_local_wifi(scene);
    }
    view.connection_attempt_baseline = current_wifi.connect_attempt_count;
    view.association_baseline = current_wifi.association_count;
    view.disconnect_baseline = current_wifi.disconnect_count;
    view.phase = LocalWifiPhase::Joining;
    wipe(&s_local_wifi_credentials, sizeof(s_local_wifi_credentials));
    std::memcpy(s_local_wifi_credentials.ssid, view.selected_ssid, sizeof(view.selected_ssid));
    s_local_wifi_credentials.selection = view.selected_ap;
    if (!open_network) std::memcpy(s_local_wifi_credentials.password, view.entry.text, view.entry.length + 1U);
    view.connect_started_us = esp_timer_get_time();
    const auto error = enqueue(Work::LocalWifiConnect, 0);
    clear_text_entry(view.entry);
    clear_text_entry_view(view.keyboard);
    if (error != ESP_OK) {
        wipe(&s_local_wifi_credentials, sizeof(s_local_wifi_credentials));
        view.page = LocalWifiPage::Networks;
        std::snprintf(view.detail_text, sizeof(view.detail_text), "Connection request failed");
    } else {
        view.page = LocalWifiPage::Connecting;
        view.connect_submitted = true;
        view.detail_text[0] = '\0';
        view.failure_visible = false;
    }
    return attach_local_wifi(scene);
}

// scene: Wi-Fi is committed; the next route uses the current CCP association.
// changed: Receives whether setup navigation replaced the current presentation.
// Exception: Returns the original saved-link evaluation or scene error.
esp_err_t finish_wifi_setup(SceneFrame &scene, bool &changed);

// view: Display owner of the single admitted station attempt.
// phase: Specific terminal failure for the current attempt only.
// message: Printable hint copied into the view, never containing the submitted password.
// Exception: None. The caller prepares the new frame after this transition.
void fail_local_wifi(LocalWifiView &view, LocalWifiPhase phase, const char *message)
{
    view.connect_submitted = false;
    view.page = LocalWifiPage::Networks;
    view.phase = phase;
    view.failure_visible = true;
    std::snprintf(view.detail_text, sizeof(view.detail_text), "%s", message);
}

// wifi: Fresh event from the selected station request, including an operation error.
// view: Display owner retaining the attempt baselines and selected AP.
// Exception: None. Return true only when the status visible to the user changes.
bool update_local_wifi_progress(const LUNASHELL::WifiSnapshot &wifi, LocalWifiView &view)
{
    using Cause = LUNASHELL::WifiDisconnectCause;
    using Phase = LocalWifiPhase;
    if (!wifi.connection_state_valid || wifi.data_stale || !wifi.connect_requested ||
        wifi.connect_attempt_count == view.connection_attempt_baseline ||
        std::strcmp(wifi.ssid, view.selected_ssid) != 0) return false;

    // Disconnection is an event even when the operation failed and data_valid is false.
    if (!wifi.connected && wifi.disconnect_count != view.disconnect_baseline &&
        wifi.last_attempt_at_us >= view.connect_started_us) {
        if (wifi.disconnect_cause == Cause::NetworkMissing) {
            fail_local_wifi(view, Phase::NetworkMissing, "Network not found");
            return true;
        }
        if (view.selected_ap.security != LUNASHELL_WIFI_SELECTED_OPEN) {
            if (wifi.disconnect_cause == Cause::Authentication) {
                fail_local_wifi(view, Phase::AuthenticationFailed, "Check your password");
                return true;
            }
            if (wifi.disconnect_cause == Cause::HandshakeTimeout) {
                fail_local_wifi(view, Phase::HandshakeTimeout, "Check signal or password");
                return true;
            }
        }
    }
    const bool waiting = wifi_waiting_for_ip(wifi) && wifi.association_count != view.association_baseline &&
        wifi.bssid_valid && std::memcmp(wifi.bssid, view.selected_ap.bssid, sizeof(wifi.bssid)) == 0;
    const auto phase = waiting ? Phase::WaitingForIp : Phase::Joining;
    if (phase == view.phase) return false;
    view.phase = phase;
    return true;
}

// scene: Current local Wi-Fi route, retaining its borrowed presentation.
// active_time_us: Awake display clock, excluding standby.
// scene_presented: Whether this route owned the last fully displayed frame.
// changed: Receives whether the scene needs another frame.
// Exception: Preserves snapshot, caption and scene preparation errors.
esp_err_t update_local_wifi(SceneFrame &scene, int64_t active_time_us, bool scene_presented, bool &changed)
{
    auto &view = s_local_wifi;
    bool redraw = false;
    bool animation_changed = false;
    if (view.page == LocalWifiPage::Networks && view.scanning_requested && scene_presented && active_time_us >= 0) {
        const auto frame = static_cast<uint8_t>((active_time_us / 200000) % 8);
        if (frame != view.hourglass_frame) {
            view.hourglass_frame = frame;
            animation_changed = true;
        }
    }
    if (s_result_ready.load(std::memory_order_acquire) &&
        (s_result.command.work == Work::LocalWifiScan || s_result.command.work == Work::LocalWifiConnect ||
         s_result.command.work == Work::CompleteLocalWifiFirstBoot)) {
        const Work work = s_result.command.work;
        const esp_err_t result = s_result.error;
        wipe(&s_result, sizeof(s_result));
        s_result_ready.store(false, std::memory_order_release);
        s_work_busy.store(false, std::memory_order_release);
        s_command_pending = false;
        if (work == Work::CompleteLocalWifiFirstBoot && result == ESP_OK) {
            s_first_boot_persisted = true;
            view.page = LocalWifiPage::None;
            s_home_wifi_flow = false;
            s_home_wifi_pairing_direct = false;
            changed = true;
            return finish_wifi_setup(scene, changed);
        }
        if (result != ESP_OK) {
            view.scanning_requested = false;
            view.connect_submitted = false;
            view.selected_network = -1;
            view.page = LocalWifiPage::Networks;
            view.failure_visible = true;
            std::snprintf(view.detail_text, sizeof(view.detail_text), "%s 0x%lx",
                work == Work::LocalWifiScan ? "Scan error" :
                work == Work::CompleteLocalWifiFirstBoot ? "Setup save error" : "Connect error",
                static_cast<unsigned long>(result));
        }
        redraw = true;
    }
    auto &scan = view.scan_scratch;
    const auto scan_error = LUNASHELL::DeviceSnapshotService::instance().readWifiScanObservation(scan);
    if (scan_error == ESP_OK && scan.revision != view.presented_revision) {
        if (scan.count > 16) return ESP_ERR_INVALID_RESPONSE;
        if (view.selected_network >= 0 && !local_wifi_selection_matches(view, scan)) view.selected_network = -1;
        if (scan.generation != view.scan_observation.generation || view.offset >= scan.count) view.offset = 0;
        view.scan_observation = scan;
        view.presented_revision = scan.revision;
        if (scan.state == LUNASHELL::WifiScanState::Scanning && !view.scanning_requested) {
            view.scanning_requested = true;
            view.failure_visible = false;
            view.scan_baseline_generation = scan.generation - 1U;
            std::snprintf(view.detail_text, sizeof(view.detail_text), "Scanning...");
        }
        if (view.scanning_requested && scan.generation != view.scan_baseline_generation &&
            scan.state != LUNASHELL::WifiScanState::Scanning) {
            view.scanning_requested = false;
            view.offset = 0;
            if (scan.state == LUNASHELL::WifiScanState::Complete) {
                std::snprintf(view.detail_text, sizeof(view.detail_text), "%s", scan.count ? "" : "No networks found");
            } else {
                view.failure_visible = true;
                std::snprintf(view.detail_text, sizeof(view.detail_text), "Scan error 0x%lx", static_cast<unsigned long>(scan.error));
            }
        }
        redraw = redraw || view.page == LocalWifiPage::Networks;
    } else if (scan_error != ESP_OK && view.page == LocalWifiPage::Networks && !s_command_pending) {
        view.selected_network = -1;
        view.scanning_requested = false;
        view.scan_observation.count = 0;
        view.presented_revision = std::numeric_limits<uint64_t>::max();
        if (std::strcmp(view.detail_text, "Scan unavailable") != 0) {
            view.failure_visible = true;
            std::snprintf(view.detail_text, sizeof(view.detail_text), "Scan unavailable");
            redraw = true;
        }
    }
    if (view.page == LocalWifiPage::Connecting && view.connect_submitted && !s_command_pending) {
        auto &observation = view.connectivity_scratch;
        if (LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation) == ESP_OK) {
            const auto &wifi = observation.radios.wifi;
            if (update_local_wifi_progress(wifi, view)) redraw = true;
            if (wifi.data_valid && wifi.connection_state_valid && !wifi.data_stale && wifi.last_error == ESP_OK &&
                std::strcmp(wifi.ssid, view.selected_ssid) == 0) {
                if (wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0' && wifi.bssid_valid &&
                    std::memcmp(wifi.bssid, view.selected_ap.bssid, sizeof(wifi.bssid)) == 0 &&
                    wifi.connect_attempt_count != view.connection_attempt_baseline &&
                    wifi.association_count != view.association_baseline) {
                    view.connect_submitted = false;
                    if (!s_first_boot_persisted) {
                        std::memcpy(s_local_wifi_first_boot.ssid, view.selected_ssid, sizeof(view.selected_ssid));
                        std::memcpy(s_local_wifi_first_boot.bssid, view.selected_ap.bssid,
                            sizeof(s_local_wifi_first_boot.bssid));
                        s_local_wifi_first_boot.connection_attempt_baseline = view.connection_attempt_baseline;
                        s_local_wifi_first_boot.association_baseline = view.association_baseline;
                        s_local_wifi_first_boot.connect_started_us = view.connect_started_us;
                        const auto save_error = enqueue(Work::CompleteLocalWifiFirstBoot, 0);
                        if (save_error != ESP_OK) {
                            wipe(&s_local_wifi_first_boot, sizeof(s_local_wifi_first_boot));
                            view.page = LocalWifiPage::Networks;
                            view.failure_visible = true;
                            std::snprintf(view.detail_text, sizeof(view.detail_text), "Setup save error 0x%lx",
                                static_cast<unsigned long>(save_error));
                        }
                        redraw = true;
                    } else if (CONFIG_LUNA_SHELL_CODY_STANDALONE || s_pairing_guide_return == Route::ConnectCodex12 ||
                               s_pairing_guide_return == Route::Hello04 ||
                               s_pairing_guide_return == Route::NetworkWait) {
                        view.page = LocalWifiPage::None;
                        s_home_wifi_flow = false;
                        s_home_wifi_pairing_direct = false;
                        changed = true;
                        return finish_wifi_setup(scene, changed);
                    } else {
                        view.page = LocalWifiPage::None;
                        s_widget_open_request = WidgetOpenRequest::Home;
                    }
                }
            }
        }
        if (view.connect_submitted && esp_timer_get_time() - view.connect_started_us >= 20LL * 1000000LL) {
            if (view.phase == LocalWifiPhase::WaitingForIp)
                fail_local_wifi(view, LocalWifiPhase::IpTimeout, "No IP address received");
            else
                fail_local_wifi(view, LocalWifiPhase::Joining, "Connection timed out");
            redraw = true;
        }
    }
    if (view.page == LocalWifiPage::Networks && !view.failure_visible && view.selected_network >= 0 &&
        view.selected_network >= view.offset && view.selected_network < view.offset + 3) {
        bool moved = false;
        const auto error = advance_selected_label(view.selected_label, Typography::system(),
            active_time_us, scene_presented, moved);
        if (error != ESP_OK) return error;
        // Offset changes have their own narrow display damage; route changes
        // still use the ordinary scene revision and complete redraw.
    }
    if (redraw) {
        changed = true;
        return attach_local_wifi(scene);
    }
    if (animation_changed && view.scanning_requested) {
        // Update artwork only; preserve the retired touch-control generation.
        scene.content.revision = ++view.revision;
        changed = true;
    }
    return ESP_OK;
}

// bounds: Receives the selected row's text viewport for narrow repainting.
// offset: Receives the text's current pixel offset.
// Returns false when the local network list has no selected, visible row.
bool onboarding_selected_label_damage(DamageRect &bounds, uint16_t &offset)
{
    const auto &view = s_local_wifi;
    if (view.page != LocalWifiPage::Networks || view.selected_network < 0 ||
        !view.selected_label.line.valid) return false;
    const auto &rect = view.selected_label.bounds;
    bounds = {rect.x, rect.y, static_cast<uint16_t>(rect.x + rect.width),
        static_cast<uint16_t>(rect.y + rect.height)};
    offset = view.selected_label.offset;
    return true;
}

// scene: Current local Wi-Fi page retained by the display owner.
// point: Acquired touch position in the current logical display rotation.
// pressed: Whether a valid contact sample is available.
// pressed_edge: True on the first valid sample of a new touch.
// rotation: Rotation retained from the same input and rendering owner.
// consumed: Whether the Wi-Fi view owns this gesture.
// Exception: Preserves the original editor, presentation and connection errors.
esp_err_t handle_local_wifi_touch(SceneFrame &scene, CODY2D::Point point, bool pressed,
    bool pressed_edge, uint16_t rotation, bool &consumed)
{
    auto &view = s_local_wifi;
    consumed = false;
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire)) return ESP_OK;
    if (view.page == LocalWifiPage::Password) {
        TextEntryResult result = TextEntryResult::None;
        const auto error = handle_text_entry_touch(view.keyboard_touch, view.entry, point, pressed,
            pressed_edge, rotation, result, consumed);
        if (error != ESP_OK) return error;
        if (result == TextEntryResult::Submit) return submit_local_wifi(scene, false);
        if (result == TextEntryResult::Cancel) {
            bool closed = false;
            return close_onboarding_keyboard(scene, closed);
        } else if (result == TextEntryResult::Full) {
            std::snprintf(view.detail_text, sizeof(view.detail_text), "64 characters maximum");
        } else if (result == TextEntryResult::Changed) {
            view.detail_text[0] = '\0';
        } else {
            return ESP_OK;
        }
        return attach_local_wifi(scene);
    }
    const auto back = UI::lateral_navigation_button(NavigationDirection::Previous);
    const auto hit = [&](CODY2D::Point p) -> LocalWifiControl {
        if (back.contains(p)) return LocalWifiControl::Back;
        if (view.page == LocalWifiPage::Networks) {
            for (size_t i = 0; i < std::size(view.rows); ++i) {
                if (FlatMenuRow::contains(view.rows[i], p)) return static_cast<LocalWifiControl>(i);
            }
            if (view.scan.caption.valid && CODY2D::capsule_contains(view.scan, p)) return LocalWifiControl::Scan;
        }
        if (view.confirm.caption.valid && CODY2D::capsule_contains(view.confirm, p)) {
            return view.page == LocalWifiPage::Networks && !view.failure_visible ?
                LocalWifiControl::Continue : LocalWifiControl::Confirm;
        }
        return LocalWifiControl::None;
    };
    if (pressed_edge) {
        view.touch_control = hit(point);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (view.touch_control == LocalWifiControl::None) view.touch_control = LocalWifiControl::Swipe;
#endif
        const auto &pager = WifiLayout::kPagingGesture;
        if (view.page == LocalWifiPage::Networks && !view.failure_visible && !view.scanning_requested &&
            view.touch_control == LocalWifiControl::None && point.x >= pager.x && point.x < pager.x + pager.width &&
            point.y >= pager.y && point.y < pager.y + pager.height) view.touch_control = LocalWifiControl::Swipe;
        view.touch_start = point;
        view.touch_last = point;
        view.touch_rotation = rotation;
        view.touch_scan_revision = view.presented_revision;
        view.touch_moved = false;
    }
    if (view.touch_control == LocalWifiControl::None) return ESP_OK;
    consumed = true;
    if (pressed) {
        view.touch_last = point;
        const int dx = point.x - view.touch_start.x;
        const int dy = point.y - view.touch_start.y;
        if (rotation != view.touch_rotation || dx * dx + dy * dy > 144 || hit(point) != view.touch_control)
            view.touch_moved = true;
        return ESP_OK;
    }
    const LocalWifiControl control = view.touch_control;
    view.touch_control = LocalWifiControl::None;
    const bool row_touched = control >= LocalWifiControl::FirstRow && control <= LocalWifiControl::ThirdRow;
    const int swipe_x = view.touch_last.x - view.touch_start.x;
    const int swipe_y = view.touch_last.y - view.touch_start.y;
    const bool horizontal = rotation == view.touch_rotation && std::abs(swipe_x) >= 48 &&
        std::abs(swipe_x) * 2 > std::abs(swipe_y) * 3;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool swipe_back = horizontal && swipe_x > 0 &&
        (view.page != LocalWifiPage::Networks || view.offset == 0 || view.failure_visible || view.scanning_requested);
#else
    constexpr bool swipe_back = false;
#endif
    if (!swipe_back && horizontal && view.page == LocalWifiPage::Networks && !view.failure_visible &&
        !view.scanning_requested && (control == LocalWifiControl::Swipe || row_touched)) {
        if (swipe_x > 0 && view.offset > 0) view.offset = static_cast<uint8_t>(view.offset - WifiLayout::kRowsPerPage);
        else if (swipe_x < 0 && view.offset + WifiLayout::kRowsPerPage < view.scan_observation.count)
            view.offset = static_cast<uint8_t>(view.offset + WifiLayout::kRowsPerPage);
        else return ESP_OK;
        view.selected_network = -1;
        view.detail_text[0] = '\0';
        return attach_local_wifi(scene);
    }
    if (!swipe_back && (view.touch_moved || rotation != view.touch_rotation || hit(view.touch_last) != control))
        return ESP_OK;
    if (swipe_back || control == LocalWifiControl::Back) {
        clear_text_entry(view.entry);
        clear_text_entry_view(view.keyboard);
        if (view.page == LocalWifiPage::Networks) {
            view.page = LocalWifiPage::None;
            if (s_pairing_guide_return == Route::Lost32) {
                const auto error = enter_route(Route::Lost32, scene);
                if (error == ESP_OK) {
                    s_home_wifi_flow = false;
                    s_pairing_guide_return = Route::None;
                }
                return error;
            }
            return enter_route(Route::Invitation05, scene);
        }
        view.page = LocalWifiPage::Networks;
        view.connect_submitted = false;
        view.detail_text[0] = '\0';
        view.failure_visible = false;
        return attach_local_wifi(scene);
    }
    if (control == LocalWifiControl::Scan) {
        const bool show_networks = local_wifi_password_retry(view);
        view.selected_network = -1;
        if (show_networks) {
            view.failure_visible = false;
            view.detail_text[0] = '\0';
            return attach_local_wifi(scene);
        }
        view.scan_baseline_generation = view.scan_observation.generation;
        const auto error = enqueue(Work::LocalWifiScan, 0);
        if (error == ESP_OK) {
            view.scanning_requested = true;
            view.failure_visible = false;
            std::snprintf(view.detail_text, sizeof(view.detail_text), "Scanning...");
        } else {
            view.failure_visible = true;
            std::snprintf(view.detail_text, sizeof(view.detail_text), "Scan request failed");
        }
        return attach_local_wifi(scene);
    }
    if (control == LocalWifiControl::Confirm) {
        if (view.page == LocalWifiPage::Networks && view.failure_visible) {
            if (!local_wifi_password_retry(view)) {
                view.failure_visible = false;
                view.selected_network = -1;
                view.detail_text[0] = '\0';
                return attach_local_wifi(scene);
            }
        } else {
            return view.page == LocalWifiPage::ConfirmOpen ? submit_local_wifi(scene, true) : ESP_OK;
        }
    }
    // The access point visible when the finger went down must still be current
    // on release. The station also owns exact BSSID/security when connecting.
    if (view.page != LocalWifiPage::Networks ||
        view.presented_revision != view.touch_scan_revision ||
        LUNASHELL::DeviceSnapshotService::instance().readWifiScanObservation(view.scan_scratch) != ESP_OK ||
        view.scan_scratch.revision != view.touch_scan_revision ||
        view.scan_scratch.state != LUNASHELL::WifiScanState::Complete) return ESP_OK;
    if (control == LocalWifiControl::Continue || (control == LocalWifiControl::Confirm && local_wifi_password_retry(view))) {
        if (!local_wifi_selection_matches(view, view.scan_scratch)) return ESP_OK;
        view.failure_visible = false;
        view.phase = LocalWifiPhase::Joining;
        if (view.selected_ap.security == LUNASHELL_WIFI_SELECTED_OPEN) {
            view.page = LocalWifiPage::ConfirmOpen;
            std::snprintf(view.detail_text, sizeof(view.detail_text), "%s", ScreenText::kUnsecuredNetwork);
        } else {
            const auto error = begin_text_entry(view.entry, 64);
            if (error != ESP_OK) return error;
            view.keyboard_touch = {};
            view.detail_text[0] = '\0';
            view.page = LocalWifiPage::Password;
        }
        // Retain the scan identity for a secure retry, never the credential.
        if (view.page != LocalWifiPage::Password) view.selected_network = -1;
        return attach_local_wifi(scene);
    }
    if (!row_touched) return ESP_OK;
    const size_t index = view.offset + static_cast<uint8_t>(control);
    if (index >= view.scan_observation.count || view.scan_observation.state != LUNASHELL::WifiScanState::Complete)
        return ESP_OK;
    const auto &network = view.scan_observation.networks[index];
    bool printable_ssid = true;
    for (size_t i = 0; i < sizeof(network.ssid) && network.ssid[i] != '\0'; ++i) {
        const auto byte = static_cast<unsigned char>(network.ssid[i]);
        if (byte < 32 || byte > 126) { printable_ssid = false; break; }
    }
    LUNASHELL_wifi_selected_security_t security{};
    if (network.ssid[0] == '\0' || !printable_ssid || !local_wifi_security(network.security, security)) {
        view.selected_network = -1;
        std::snprintf(view.detail_text, sizeof(view.detail_text), "%s",
            network.ssid[0] == '\0' ? "Hidden network unsupported" :
            !printable_ssid ? "Network name unsupported" : "Security unsupported");
        return attach_local_wifi(scene);
    }
    if (view.selected_network == static_cast<int8_t>(index) &&
        local_wifi_selection_matches(view, view.scan_scratch)) return ESP_OK;
    std::memcpy(view.selected_ssid, network.ssid, sizeof(view.selected_ssid));
    view.selected_ssid[sizeof(view.selected_ssid) - 1] = '\0';
    std::memcpy(view.selected_ap.bssid, network.bssid, sizeof(view.selected_ap.bssid));
    view.selected_ap.security = security;
    view.selected_network = static_cast<int8_t>(index);
    view.selected_scan_generation = view.scan_observation.generation;
    view.detail_text[0] = '\0';
    return attach_local_wifi(scene);
}

// No parameters: the keyboard is a local presentation, independent of password content.
bool onboarding_keyboard_active()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::MuseSetup && s_muse_draft.step == MuseSetupStep::Name) return true;
#endif
    return s_local_wifi.page == LocalWifiPage::Password;
}

// No parameters: QR visibility follows the current scene and its prepared modules.
bool onboarding_qr_visible()
{
    return (s_route == Route::Install06 || s_route == Route::Pairing07 ||
        (on_quick_guide() && s_options_page == OptionsPage::GuideProject)) && s_view.qr.side != 0;
}

// No parameters: exported selection used by the display owner before drawing text.
OnboardingArtwork onboarding_artwork()
{
    return onboarding_artwork_for_page();
}

// No parameters. A manual replay borrows the artwork and music without owning first-run progress.
// Exception: None. The regular controls guide remains independent of the illustrated tour.
bool onboarding_standalone_tutorial_active()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    return (s_first_run_guide || s_first_run_guide_replay) && on_quick_guide();
#else
    return false;
#endif
}

// No parameters: true only while the Home-launched Wi-Fi journey owns the scene.
bool home_wifi_setup_active()
{
    return s_home_wifi_flow && (s_route == Route::Invitation05 ||
        s_route == Route::Install06 || s_route == Route::Pairing07 ||
        (s_home_wifi_pairing_direct && s_route == Route::Failed08));
}

// scene: Stable frame whose previous journey has no pending UI-owned work.
// Exception: Rejects busy routes and preserves presentation errors.
esp_err_t open_setup_menu(SceneFrame &scene)
{
    if (!can_open_setup_menu()) {
        ESP_LOGE(kTag, "Setup menu rejected while route busy (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    // The backend keeps its retained association; opening this view starts no radio work.
    if (s_event_origin == EventOrigin::Local) {
        reset_event_presentation();
        s_setup_return = Route::Connected15;
    } else {
        s_setup_return = s_route;
    }
    s_connections_from_options = false;
    s_startup_pending = false;
    s_startup_pair_missing = false;
    set_companion_audio_visible(false);
    s_codex_owned = false;
    wipe(s_codex_code, sizeof(s_codex_code));
    return enter_route(Route::SetupMenu, scene);
}

// scene: Worker-owned scene receiving Options from the physical button.
// Exception: Returns NOT_FINISHED while a device route is busy, or the original preparation failure.
esp_err_t open_companion_options(SceneFrame &scene)
{
    if (maintenance_pending() || s_command_pending ||
        s_work_busy.load(std::memory_order_acquire)) {
        return kDeviceFirstSetup ? ESP_ERR_NOT_FINISHED : ESP_OK;
    }
    if (s_route == Route::MakeItYours10) {
        return s_options_page == OptionsPage::Menu ? ESP_OK : show_options_page(scene, OptionsPage::Menu);
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (!can_open_setup_menu()) return ESP_ERR_NOT_FINISHED;
    s_setup_return = Route::CompanionIdle16;
    s_options_from_setup = false;
    return enter_route(Route::MakeItYours10, scene);
#else
    const bool entered_from_setup = s_route == Route::SetupMenu;
    if (!entered_from_setup) {
        if (!can_open_setup_menu()) {
            return kDeviceFirstSetup ? ESP_ERR_NOT_FINISHED : ESP_OK;
        }
        const esp_err_t error = open_setup_menu(scene);
        if (error != ESP_OK) {
            return error;
        }
    }
    s_options_from_setup = !kDeviceFirstSetup || entered_from_setup;
    return enter_route(Route::MakeItYours10, scene);
#endif
}

// scene: Restores Tools without losing the route retained by the original Options entry.
// Exception: Returns the original route or presentation error.
esp_err_t return_to_options_tools(SceneFrame &scene)
{
    const bool from_setup = s_options_from_setup;
    const auto setup_return = s_setup_return;
    const auto error = open_companion_options(scene);
    if (error == ESP_OK) {
        s_options_from_setup = from_setup;
        s_setup_return = setup_return;
    }
    return error;
}

// No parameters: page identity retained only for the temporary BOOT menu overlay.
uint8_t onboarding_options_page_token()
{
    return static_cast<uint8_t>(s_options_page);
}

// scene: Receives the restored Settings page.
// token: Page identity captured before entering a temporary overlay.
// Exception: Returns invalid tokens or the original route or rendering error.
esp_err_t return_to_options_page(SceneFrame &scene, uint8_t token)
{
    if (options_page_definition(static_cast<OptionsPage>(token)) == nullptr) return ESP_ERR_INVALID_ARG;
    const auto error = return_to_options_tools(scene);
    if (error != ESP_OK) return error;
    return s_route == Route::MakeItYours10 ? show_options_page(scene, static_cast<OptionsPage>(token)) :
        ESP_ERR_INVALID_STATE;
}

// scene: Restores the Device section that opened About.
// Exception: Returns the original route or presentation error.
esp_err_t return_to_options_device(SceneFrame &scene)
{
    const auto error = return_to_options_tools(scene);
    if (error != ESP_OK) return error;
    return s_route == Route::MakeItYours10 ? show_options_page(scene,
        kDeviceFirstSetup ? OptionsPage::MenuMore : OptionsPage::MenuMaintenance) :
        ESP_ERR_INVALID_STATE;
}

#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
// target: Explicit host-only guide identity; Sofia follows the compiled feature profile.
// Exception: Unknown or excluded targets return None without changing the scene.
static OptionsPage studio_guide_page(const char *target)
{
    if (std::strcmp(target, "cody.guide.buttons") == 0) return OptionsPage::GuideButtons;
    if (std::strcmp(target, "cody.guide.touch") == 0) return OptionsPage::GuideTouch;
#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
    if (std::strcmp(target, "cody.guide.sofia") == 0) return OptionsPage::GuideSofia;
#endif
    if (std::strcmp(target, "cody.guide.offline") == 0) return OptionsPage::GuideOffline;
    if (std::strcmp(target, "cody.guide.project") == 0) return OptionsPage::GuideProject;
    if (std::strcmp(target, "cody.guide.thanks") == 0) return OptionsPage::GuideThanks;
    return OptionsPage::None;
}

// target: Explicit stable host settings identity, never a firmware enum ordinal.
// Exception: Unsupported identities return None without changing native owner state.
static OptionsPage studio_options_page(const char *target)
{
    struct NamedPage { const char *target; OptionsPage page; };
    static constexpr NamedPage pages[]{
        {"cody.settings.menu", OptionsPage::Menu},
        {"cody.settings.preferences", OptionsPage::MenuMore},
        {"cody.settings.device", OptionsPage::MenuMaintenance},
        {"cody.settings.third-party", OptionsPage::MenuMaintenance},
        {"cody.settings.model-prices", OptionsPage::MenuMaintenance},
        {"cody.settings.display", OptionsPage::Display},
        {"cody.settings.display-rings", OptionsPage::DisplayRings},
        {"cody.settings.time", OptionsPage::Time},
        {"cody.settings.behavior", OptionsPage::Behavior},
        {"cody.settings.behavior-more", OptionsPage::BehaviorMore},
        {"cody.settings.behavior-settings", OptionsPage::BehaviorMoreSettings},
        {"cody.settings.alarms", OptionsPage::Alarms},
        {"cody.settings.idle", OptionsPage::IdleOptions},
        {"cody.settings.personalization", OptionsPage::CodyOptions},
        {"cody.settings.themes-first", OptionsPage::ThemesFirst},
        {"cody.settings.themes-second", OptionsPage::ThemesSecond},
        {"cody.settings.quiet-hours", OptionsPage::QuietHours},
        {"cody.settings.synth-voice", OptionsPage::SynthVoice},
        {"cody.settings.restart-confirm", OptionsPage::RestartConfirm},
        {"cody.settings.reset-confirm", OptionsPage::ResetConfirm},
        {"cody.settings.restart-pending", OptionsPage::RestartPending},
        {"cody.settings.reset-pending", OptionsPage::ResetPending},
        {"cody.settings.reset-failed", OptionsPage::ResetFailed},
    };
    for (const auto &page : pages) if (std::strcmp(page.target, target) == 0) return page.page;
    return OptionsPage::None;
}

// target: Explicit static setup identity with no radio command implied by entry.
// Exception: Unsupported identities return None without mutating setup context.
static Route studio_setup_route(const char *target)
{
    struct NamedRoute { const char *target; Route route; };
    static constexpr NamedRoute routes[]{
        {"cody.setup.welcome", Route::Hello04}, {"cody.setup.connect", Route::Hello04},
        {"cody.setup.wifi-guide", Route::Invitation05}, {"cody.setup.app-qr", Route::Install06},
        {"cody.setup.bluetooth-instructions", Route::Invitation05},
        {"cody.setup.online", Route::Online09}, {"cody.setup.codex-choice", Route::CodexChoice},
        {"cody.setup.connections", Route::SetupMenu}, {"cody.setup.network-wait", Route::NetworkWait},
    };
    for (const auto &route : routes) if (std::strcmp(route.target, target) == 0) return route.route;
    return Route::None;
}

// target: Exact static local Wi-Fi view, distinct from its retained setup scene.
// Exception: No exceptions; unknown identities never select a local Wi-Fi page.
static bool studio_local_wifi_target(const char *target)
{
    static constexpr const char *targets[]{"cody.wifi.networks", "cody.wifi.scan-unavailable",
        "cody.wifi.password", "cody.wifi.open-confirm", "cody.wifi.connecting", "cody.wifi.connection-error"};
    for (const auto *candidate : targets) if (std::strcmp(target, candidate) == 0) return true;
    return false;
}

// target: Explicit simulated provisioning phase, not a request to start BLE.
// Exception: No exceptions; unsupported phases remain unavailable.
static bool studio_provisioning_target(const char *target)
{
    static constexpr const char *targets[]{"cody.provisioning.starting", "cody.provisioning.connecting",
        "cody.provisioning.completing", "cody.provisioning.qr"};
    for (const auto *candidate : targets) if (std::strcmp(target, candidate) == 0) return true;
    return false;
}

// target: Exact static pairing, retained-link confirmation or lifecycle observation.
// Exception: Unsupported names return None without requesting a link operation.
static Route studio_link_route(const char *target)
{
    struct NamedRoute { const char *target; Route route; };
    static constexpr NamedRoute routes[]{
        {"cody.codex.retained-pc", Route::CodexReplace}, {"cody.codex.forget-pc", Route::CodexForget},
        {"cody.codex.cleanup", Route::CodexCleanup}, {"cody.codex.forgotten", Route::CodexForgotten},
        {"cody.codex.pair-pc", Route::ConnectCodex12}, {"cody.codex.committed", Route::SetupComplete13},
        {"cody.codex.discovering", Route::LookingForPc14}, {"cody.codex.connected", Route::Connected15},
    };
    for (const auto &route : routes) if (std::strcmp(route.target, target) == 0) return route.route;
    return Route::None;
}

// scene: Display-owner destination whose native link presenter retains its content.
// route: One exact static pairing, committed, discovery or retained connected route.
// Exception: Preserves canonical observation/code errors and rejects incoherent service phases.
static esp_err_t prepare_studio_codex_link(SceneFrame &scene, Route route)
{
    LUNASHELL::ConnectivityObservation observation{};
    auto error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    if (error != ESP_OK) return error;
    const auto &link = observation.radios.codex_link;
    if (link.last_error != ESP_OK) return link.last_error;
    if (!link.data_valid || link.data_stale || link.attempt_id == 0 || link.command_pending ||
        link.pending_pairing_present || link.pairing_repair_required) return ESP_ERR_INVALID_STATE;
    const bool pairing = route == Route::ConnectCodex12;
    const bool committed = route == Route::SetupComplete13;
    const bool discovering = route == Route::LookingForPc14;
    const bool connected = route == Route::Connected15;
    if ((!pairing && !committed && !discovering && !connected) ||
        (pairing && (link.state != CodexState::Pairing || !link.pairing_window_active ||
            link.retained_link_present || link.deadline_at_us <= esp_timer_get_time())) ||
        (committed && link.state != CodexState::Paired) ||
        (discovering && link.state != CodexState::Discovering) ||
        (connected && !LUNASHELL::codex_presence::ready_current(link, esp_timer_get_time())) ||
        (!pairing && (!link.retained_link_present || link.pairing_window_active))) return ESP_ERR_INVALID_STATE;
    s_codex_attempt = link.attempt_id;
    s_codex_owned = pairing || committed || discovering;
    s_codex_error_visible = false;
    s_last_codex_change_us = link.changed_at_us;
    // Consume the observed discovery phase exactly as update_onboarding does;
    // this enables its existing pending Muse renderer without starting discovery.
    s_codex_discovery_presented = discovering;
    if (pairing) {
        error = LUNASHELL_codex_link_copy_pairing_code(s_codex_code, sizeof(s_codex_code), s_codex_attempt);
        if (error != ESP_OK) return error;
    }
    return enter_route(route, scene);
}

// scene: Display-owned setup underlay whose title is owned by the local Wi-Fi content.
// target: Exact local page backed by the previously published synthetic scan/station owner.
// Exception: Preserves missing scan, invalid selection, keyboard and content errors.
static esp_err_t prepare_studio_local_wifi(SceneFrame &scene, const char *target)
{
    if (std::strcmp(target, "cody.wifi.scan-unavailable") == 0) return open_local_wifi(scene);
    clear_text_entry(s_local_wifi.entry);
    clear_text_entry_view(s_local_wifi.keyboard);
    wipe(&s_local_wifi, sizeof(s_local_wifi));
    auto &view = s_local_wifi;
    view.page = LocalWifiPage::Networks;
    view.touch_control = LocalWifiControl::None;
    view.selected_network = -1;
    auto error = LUNASHELL::DeviceSnapshotService::instance().readWifiScanObservation(view.scan_observation);
    if (error != ESP_OK) return error;
    if (view.scan_observation.state != LUNASHELL::WifiScanState::Complete || view.scan_observation.count < 2 ||
        view.scan_observation.count > LUNASHELL::kWifiScanMaxNetworks) return ESP_ERR_INVALID_STATE;
    view.presented_revision = view.scan_observation.revision;
    view.scan_baseline_generation = view.scan_observation.generation;
    if (std::strcmp(target, "cody.wifi.networks") == 0) return attach_local_wifi(scene);
    const bool open = std::strcmp(target, "cody.wifi.open-confirm") == 0;
    const auto &selected = view.scan_observation.networks[open ? 1U : 0U];
    if ((open && selected.security != LUNASHELL::WifiNetworkSecurity::Open) ||
        (!open && selected.security != LUNASHELL::WifiNetworkSecurity::Wpa2Personal)) return ESP_ERR_INVALID_STATE;
    std::memcpy(view.selected_ssid, selected.ssid, sizeof(view.selected_ssid));
    std::memcpy(view.selected_ap.bssid, selected.bssid, sizeof(view.selected_ap.bssid));
    view.selected_ap.security = open ? LUNASHELL_WIFI_SELECTED_OPEN : LUNASHELL_WIFI_SELECTED_WPA2;
    view.selected_scan_generation = view.scan_observation.generation;
    if (open) {
        view.page = LocalWifiPage::ConfirmOpen;
        std::snprintf(view.detail_text, sizeof(view.detail_text), "%s", ScreenText::kUnsecuredNetwork);
    } else if (std::strcmp(target, "cody.wifi.password") == 0) {
        error = begin_text_entry(view.entry, 64);
        view.detail_text[0] = '\0';
        if (error == ESP_OK) view.page = LocalWifiPage::Password;
    } else {
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(view.connectivity_scratch);
        if (error != ESP_OK) return error;
        const auto &wifi = view.connectivity_scratch.radios.wifi;
        view.connection_attempt_baseline = wifi.connect_attempt_count;
        view.association_baseline = wifi.association_count;
        view.connect_started_us = esp_timer_get_time();
        view.page = LocalWifiPage::Connecting;
        view.connect_submitted = true;
        if (std::strcmp(target, "cody.wifi.connection-error") == 0) {
            if (wifi.last_error == ESP_OK) return ESP_ERR_INVALID_STATE;
            // Consume the same typed terminal receipt as the existing worker path.
            // No worker is started and no credential is written by preparation.
            Result &result = *new (&s_result) Result{};
            result.command.work = Work::LocalWifiConnect;
            result.error = wifi.last_error;
            s_result_ready.store(true, std::memory_order_release);
            bool changed = false;
            error = update_local_wifi(scene, 0, false, changed);
        }
    }
    return error == ESP_OK ? attach_local_wifi(scene) : error;
}

// target: Explicit display-owned destination presented above the dashboard.
// Exception: No exceptions; only known identities admit the dashboard underlay.
static bool studio_dashboard_target(const char *target)
{
    static constexpr const char *targets[]{"cody.dashboard.reset", "cody.dashboard.limits", "cody.dashboard.device",
        "cody.info.system", "cody.info.memory", "cody.info.firmware", "cody.info.vibeware", "cody.info.project",
        "cody.diagnostics.overview", "cody.diagnostics.memory", "cody.settings.audio",
        "cody.dashboard.today", "cody.dashboard.seven-days", "cody.dashboard.token-history",
        "cody.dashboard.credits", "cody.dashboard.account", "cody.dashboard.context",
        "cody.home.muse", "cody.home.screensaver", "cody.home.standby", "cody.home.wake",
        "cody.home.boot-menu", "cody.dashboard.about",
        "cody.activity.events", "cody.activity.current-turn", "cody.activity.cody-now",
        "cody.notifications.reaction", "cody.notifications.detail",
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        "cody.voice.preparing", "cody.voice.listening", "cody.voice.sending",
        "cody.voice.delivered", "cody.voice.failed",
#endif
    };
    for (const auto *candidate : targets) if (std::strcmp(target, candidate) == 0) return true;
    return false;
}

// target: Explicit presenter-isolated browser identity with a Settings parent scene.
// Exception: No exceptions; unrecognized browser names are not accepted as a family wildcard.
static bool studio_browser_target(const char *target)
{
    static constexpr const char *targets[]{"cody.codex.hub", "cody.codex.chats", "cody.codex.turns",
        "cody.codex.calls", "cody.codex.active", "cody.codex.questions"};
    for (const auto *candidate : targets) if (std::strcmp(target, candidate) == 0) return true;
    return false;
}

// event: Canonical synthetic event retained by the display owner for this frame.
// Exception: No exceptions; rejects a selected or terminal question in the pending queue.
static bool studio_event_pending_matches(const LUNASHELL::CodexEventSnapshot &event)
{
    if (event.kind != LUNASHELL::CodexEventKind::Question)
        return event.pending_question_count == 0 && event.pending_entry_count == 0;
    if (event.choice_count != 2 || std::strcmp(event.choices[0].id, "approve") != 0 ||
        std::strcmp(event.choices[1].id, "decline") != 0) return false;
    const auto state = event.state;
    if (state == LUNASHELL::CodexEventState::Pending)
        return event.pending_question_count == 2 && event.pending_entry_count == 2 &&
            event.selected_id[0] == '\0' &&
            std::strcmp(event.pending_questions[0].request_id, event.request_id) == 0 &&
            std::strcmp(event.pending_questions[1].request_id, "22222222222222222222222222222222") == 0;
    if (state == LUNASHELL::CodexEventState::Sending || state == LUNASHELL::CodexEventState::Delivered)
        return event.pending_question_count == (state == LUNASHELL::CodexEventState::Sending ? 2 : 1) &&
            event.pending_entry_count == 1 && std::strcmp(event.selected_id, "approve") == 0 &&
            std::strcmp(event.pending_questions[0].request_id, "22222222222222222222222222222222") == 0 &&
            event.pending_questions[1].request_id[0] == '\0';
    return false;
}

// target: Stable host semantic destination, including the current compiled guide profile.
// Exception: No exceptions; unsupported targets cannot enter the display mailbox.
bool studio_scene_supported(const char *target)
{
    return target != nullptr && (studio_options_page(target) != OptionsPage::None ||
        studio_guide_page(target) != OptionsPage::None || studio_setup_route(target) != Route::None ||
        studio_dashboard_target(target) || studio_browser_target(target) || studio_local_wifi_target(target) ||
        studio_provisioning_target(target) || studio_link_route(target) != Route::None ||
        CODY::host_studio_events::is_target(target) ||
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
        std::strcmp(target, "cody.provisioning.debug") == 0 ||
#endif
        std::strcmp(target, "cody.setup.startup-reconnect") == 0 ||
        std::strcmp(target, "cody.settings.quiet-edit") == 0 ||
        std::strcmp(target, "cody.provisioning.error") == 0);
}

// scene: Display-owner recovery scene.
// error: Actual connection-read result, or ESP_OK for an observed disconnection.
// changed: Receives whether the recovery presentation changed.
// Exception: Returns the original native presentation failure.
esp_err_t present_network_wait(SceneFrame &scene, esp_err_t error, bool &changed);

// scene: Startup scene owned by the native display thread.
// status: Current Wi-Fi and retained PC observation projected by the startup model.
// wifi_success: True only during the separate Wi-Fi success greeting.
// changed: Receives whether the native scene was rebuilt.
// Exception: Preserves native presentation errors.
esp_err_t present_startup_wait(SceneFrame &scene, const StartupConnectionStatus &status, bool wifi_success, bool &changed);

// scene: Exclusive display-owner frame, with no live route or service work to discard.
// request: Validated named destination, local draft and previously published synthetic response.
// Exception: Returns busy ownership, unsupported targets or original source preparation errors.
esp_err_t prepare_studio_scene(SceneFrame &scene, const CodyHostStudioCase &request)
{
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire) ||
        (maintenance_pending() && !s_studio_maintenance_inspection)) return ESP_ERR_NOT_FINISHED;
    // Only the static host worker invokes this reset. It has no active radio
    // operation; synthetic failures are observations, not discarded live work.
    reset_onboarding();
    // A new static case has no failed action admitted by its previous caller.
    // These local outcomes belong to the controller, not a cached service observation.
    s_restart_error = ESP_OK;
    s_manual_network_time_error = ESP_OK;
    s_setup_return = Route::CompanionIdle16;
    s_options_from_setup = false;
    auto error = enter_route(Route::MakeItYours10, scene);
    if (error != ESP_OK) return error;
    const char *target = request.identity.target;
    const auto guide_page = studio_guide_page(target);
    const auto options_page = studio_options_page(target);
    const auto setup_route = studio_setup_route(target);
    const auto link_route = studio_link_route(target);
    if (options_page != OptionsPage::None) {
        // These are frozen presenter samples, never admitted power operations.
        s_studio_maintenance_inspection = options_page == OptionsPage::RestartPending ||
            options_page == OptionsPage::ResetPending || options_page == OptionsPage::ResetFailed;
        if (options_page == OptionsPage::ResetFailed) s_factory_reset_error = ESP_ERR_TIMEOUT;
        error = show_options_page(scene, options_page);
    } else if (std::strcmp(target, "cody.settings.quiet-edit") == 0) {
        // Initialize the caller and saved projection before opening its edit draft,
        // just like Quiet start/end through the existing Settings controller.
        error = show_options_page(scene, OptionsPage::QuietHours);
        s_quiet_draft.editing_start = request.quiet_edit_start != 0;
        s_quiet_draft.minute = static_cast<uint16_t>(request.quiet_draft_minute);
        if (error == ESP_OK) error = show_options_page(scene, OptionsPage::QuietEdit);
    } else if (guide_page != OptionsPage::None) {
        s_first_run_guide = false;
        s_first_run_guide_replay = false;
        error = show_options_page(scene, guide_page);
    } else if (CODY::host_studio_events::is_target(target)) {
        // Read the canonical host owner once, then initialize only the
        // display-owned presenter; no inbox selection or reply is submitted.
        EventStage requested_stage{};
        Route expected_route{};
        if (!CODY::host_studio_events::describe(target, requested_stage, expected_route))
            return ESP_ERR_NOT_SUPPORTED;
        error = LUNASHELL::DeviceSnapshotService::instance().readCodexTechnicalObservation(s_technical_observation);
        const auto &link = s_technical_observation.link;
        if (error == ESP_OK && (!link.data_valid || link.data_stale || link.last_error != ESP_OK ||
                                link.state != LUNASHELL::CodexLinkState::Connected)) error = ESP_ERR_INVALID_STATE;
        const auto *expected = CODY::host_studio_events::definition(target);
        bool expected_read_failure = false;
        if (error == ESP_OK) {
            error = LUNASHELL::DeviceSnapshotService::instance().readCodexEventObservation(s_observed_event);
            expected_read_failure = expected && expected->observation_error != ESP_OK &&
                error == expected->observation_error;
            if (error == ESP_OK && expected && expected->observation_error != ESP_OK)
                error = ESP_ERR_INVALID_STATE;
        }
        if (error == ESP_OK && (!expected || !s_observed_event.data_valid || s_observed_event.data_stale ||
            s_observed_event.last_error != ESP_OK || s_observed_event.request_id[0] == '\0' ||
            s_observed_event.revision != 1 || std::strcmp(s_observed_event.request_id,
                "11111111111111111111111111111111") != 0 ||
            s_observed_event.last_success_at_us != esp_timer_get_time() ||
            s_observed_event.kind != expected->kind || s_observed_event.state != expected->state ||
            !studio_event_pending_matches(s_observed_event)))
            error = ESP_ERR_INVALID_STATE;
        if (expected_read_failure) {
            // Preserve the real owner read failure and the production unavailable
            // presenter. No event observation was received or synthesized.
            s_studio_event_inspection = true;
            s_presented_event = {};
            s_event_origin = EventOrigin::Codex;
            s_event_online = false;
            s_event_stage = requested_stage;
            s_event_observation_error = error;
            if (codex_event_destination() != expected_route) return ESP_ERR_INVALID_STATE;
            error = render_codex_event(scene);
        } else if (error == ESP_OK) {
            // From this point even a renderer failure must not admit side effects.
            s_studio_event_inspection = true;
            s_presented_event = s_observed_event;
            wipe(s_presented_event.reply_speech, sizeof(s_presented_event.reply_speech));
            s_event_origin = EventOrigin::Codex;
            s_event_online = true;
            s_event_stage = requested_stage;
            s_event_reply_admitted = s_presented_event.state == LUNASHELL::CodexEventState::Sending ||
                                     s_presented_event.state == LUNASHELL::CodexEventState::Received;
            std::memcpy(s_event_selected_id, s_presented_event.selected_id, sizeof(s_event_selected_id));
            if (requested_stage == EventStage::Confirm) {
                // The selection belongs to the display's reversible navigation, not
                // the pending event or the transport owner; no reply is admitted.
                std::memcpy(s_event_selected_id, s_presented_event.choices[0].id, sizeof(s_event_selected_id));
            }
            if (codex_event_destination() != expected_route) return ESP_ERR_INVALID_STATE;
            error = render_codex_event(scene);
        }
        if (error == ESP_OK && s_route != expected_route) error = ESP_ERR_INVALID_STATE;
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
    } else if (std::strcmp(target, "cody.provisioning.debug") == 0) {
        // This display-owned sample reads one coherent host observation; it does
        // not start provisioning, write credentials, or replay pairing handoff.
        LUNASHELL::ConnectivityObservation observation{};
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        const auto &wifi = observation.radios.wifi;
        const auto &ble = observation.radios.ble;
        const auto &pairing = observation.radios.pairing;
        const auto &provisioning = observation.radios.provisioning;
        if (error == ESP_OK && (!wifi.data_valid || wifi.data_stale || wifi.last_error != ESP_OK ||
                !wifi.connection_state_valid || !wifi.connected || !wifi.ip_acquired ||
                !ble.data_valid || ble.data_stale || ble.last_error != ESP_OK || !ble.advertising ||
                !pairing.data_valid || pairing.data_stale || pairing.last_error != ESP_OK ||
                pairing.state != LUNASHELL::PairingSessionState::Online ||
                !provisioning.data_valid || provisioning.data_stale || provisioning.last_error != ESP_OK ||
                provisioning.running || provisioning.state != LUNASHELL::ProvisioningState::Stopped))
            error = ESP_ERR_INVALID_STATE;
        if (error == ESP_OK) {
            s_studio_provisioning_debug_inspection = true;
            error = enter_pairing_debug(observation, scene);
        }
#endif
    } else if (studio_local_wifi_target(target)) {
        s_home_wifi_flow = true;
        s_home_wifi_intro = false;
        s_pairing_guide_return = Route::SetupMenu;
        error = enter_route(Route::Invitation05, scene);
        if (error == ESP_OK) error = prepare_studio_local_wifi(scene, target);
    } else if (link_route != Route::None) {
        if (link_route == Route::ConnectCodex12 || link_route == Route::SetupComplete13 ||
            link_route == Route::LookingForPc14 || link_route == Route::Connected15) {
            // These pure observations do not admit Start/Discover/Commit or
            // pretend a Cancel/Later/Continue journey has been replayed.
            error = prepare_studio_codex_link(scene, link_route);
        } else if (link_route == Route::CodexReplace || link_route == Route::CodexForget) {
            // This retained association was opened from Options > Connections.
            // Its eventual Back must retain that controller's real parent too.
            s_connections_from_options = true;
            error = begin_codex_connection(scene, CodexConnectionIntent::Setup);
            if (error == ESP_OK && s_route != Route::CodexReplace) error = ESP_ERR_INVALID_STATE;
            if (error == ESP_OK && link_route == Route::CodexForget) error = enter_route(link_route, scene);
        } else {
            LUNASHELL::ConnectivityObservation observation{};
            error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
            if (error == ESP_OK && (!observation.radios.codex_link.data_valid ||
                observation.radios.codex_link.data_stale)) error = ESP_ERR_INVALID_STATE;
            if (error == ESP_OK) {
                s_codex_attempt = observation.radios.codex_link.attempt_id;
                s_codex_cleanup = link_route == Route::CodexCleanup ? CodexCleanup::Forget : CodexCleanup::None;
                error = enter_route(link_route, scene);
            }
        }
    } else if (studio_provisioning_target(target)) {
        LUNASHELL::ConnectivityObservation observation{};
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        const auto &pairing = observation.radios.pairing;
        if (error == ESP_OK && (!pairing.data_valid || pairing.data_stale || pairing.attempt_id == 0))
            error = ESP_ERR_INVALID_STATE;
        if (error == ESP_OK) {
            s_pairing_owned = true;
            s_pairing_from_guide = true;
            s_attempt = pairing.attempt_id;
            s_last_pairing_change_us = -1;
            error = enter_route(Route::Pairing07, scene);
        }
        if (error == ESP_OK && std::strcmp(target, "cody.provisioning.qr") == 0) {
            if (pairing.state != PairState::ReadyToScan || pairing.provisioning_session_id == 0)
                return ESP_ERR_INVALID_STATE;
            char payload[192]{};
            error = LUNASHELL_provisioning_copy_qr(payload, sizeof(payload), pairing.provisioning_session_id);
            if (error == ESP_OK) error = encode_qr(payload, s_view.qr);
            wipe(payload, sizeof(payload));
            if (error == ESP_OK) {
                static constexpr char title[] = "Scan to pair";
                ++s_text_generation;
                error = set_scene_title(scene, {title, sizeof(title) - 1U});
                s_view.qr_bounds = kSessionQrBounds;
                s_view.line_count = 0;
                s_session = pairing.provisioning_session_id;
                s_last_pairing_change_us = pairing.changed_at_us;
                if (error == ESP_OK) error = prepare_action(OnboardingAction::Cancel, true);
            }
        } else if (error == ESP_OK) {
            bool changed = false;
            const SceneFrame completed{};
            error = update_onboarding(scene, completed, 0, 0, changed, false);
        }
    } else if (setup_route == Route::NetworkWait) {
        LUNASHELL::ConnectivityObservation observation{};
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (error != ESP_OK) return error;
        const auto &wifi = observation.radios.wifi;
        if (wifi.last_error != ESP_OK) return wifi.last_error;
        if (!wifi.data_valid || wifi.data_stale || !wifi.connection_state_valid || wifi.connected)
            return ESP_ERR_INVALID_STATE;
        bool changed = false;
        error = present_network_wait(scene, ESP_OK, changed);
    } else if (setup_route != Route::None) {
        if (setup_route == Route::Hello04) {
            s_first_run_guide = true;
            s_first_run_wifi_pending = true;
            s_first_run_intro = std::strcmp(target, "cody.setup.welcome") == 0 ?
                FirstRunIntro::Welcome : FirstRunIntro::Connect;
        }
        if (setup_route == Route::Invitation05 || setup_route == Route::Install06) {
            s_home_wifi_flow = true;
            s_home_wifi_intro = std::strcmp(target, "cody.setup.bluetooth-instructions") == 0;
            s_pairing_guide_return = Route::SetupMenu;
            // Normal onboarding composes this borrowed artwork before its first
            // menu. Direct host entry must establish the same owner dependency.
            const auto composed = compose_muse_frame(s_wifi_mascot,
                {PixelAvatarPose::Idle, 1000, 1000, kPixelAvatarReactionMs});
            if (composed != PixelAvatarComposeStatus::Ok) return ESP_ERR_INVALID_STATE;
            s_wifi_mascot.palette[0] = s_wifi_mascot.dim_palette[0] = kPairingBackground;
            s_wifi_mascot_theme = 0;
            s_wifi_mascot_static = true;
            reset_muse_animation(0);
        }
        if (setup_route == Route::SetupMenu) s_connections_from_options = true;
        LUNASHELL::ConnectivityObservation observation{};
        if (setup_route == Route::Online09) {
            error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
            if (error == ESP_OK && (!observation.radios.wifi.data_valid || !observation.radios.wifi.connected))
                error = ESP_ERR_INVALID_STATE;
        }
        if (error == ESP_OK) error = enter_route(setup_route, scene,
            setup_route == Route::Online09 ? &observation.radios.wifi : nullptr);
        if (error == ESP_OK && setup_route == Route::Install06) {
            // This is the same pure producer used by Work::InstallQr. It neither
            // fetches the URL nor starts provisioning; the display owner retains
            // the complete QR before the common frame/content barrier.
            error = encode_qr(kInstallUrl, s_view.qr);
        }
    } else if (std::strcmp(target, "cody.setup.startup-reconnect") == 0) {
        LUNASHELL::ConnectivityObservation observation{};
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (error != ESP_OK) return error;
        const auto status = project_startup_connection(observation, ESP_OK, kCodexIntegrationEnabled, esp_timer_get_time());
        if (status.phase != StartupConnectionPhase::PcReconnecting) return ESP_ERR_INVALID_STATE;
        // Each Studio case owns a fresh boot window. Inspect the retained PC
        // search itself, independently of the short preceding Wi-Fi greeting.
        s_startup_connection = {};
        request_saved_setup_startup();
        bool changed = false;
        error = present_startup_wait(scene, status, false, changed);
    } else if (studio_dashboard_target(target)) {
        error = open_device_dashboard(scene);
    } else if (std::strcmp(target, "cody.provisioning.error") == 0) {
        LUNASHELL::ConnectivityObservation observation{};
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (error == ESP_OK) {
            s_pairing_owned = true;
            s_attempt = observation.radios.pairing.attempt_id;
            s_last_pairing_change_us = -1;
            error = enter_route(Route::Pairing07, scene);
        }
        bool changed = false;
        const SceneFrame completed{}; // The intermediate pairing route was never displayed.
        if (error == ESP_OK) error = update_onboarding(scene, completed, 0, 0, changed, false);
        if (error == ESP_OK && s_route != Route::Failed08) return ESP_ERR_INVALID_STATE;
    } else if (!studio_browser_target(target)) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    // Static time zero means the settled page. No worker time is advanced.
    if (error == ESP_OK) error = advance_scene(scene, 10000000);
    return error == ESP_OK ? (s_local_wifi.page != LocalWifiPage::None ? attach_local_wifi(scene) : attach_content(scene)) : error;
}

// No parameters. The title and contents of this detail are projected from s_presented_event.
// Exception: None. Rejects unrelated, consumed or stale observations and isolated presenter samples.
const char *studio_open_notice_id()
{
    if (s_studio_event_inspection || s_route != Route::CodexNotice || s_event_origin != EventOrigin::Codex ||
        !s_event_online || s_event_stage != EventStage::Notice ||
        s_presented_event.kind != LUNASHELL::CodexEventKind::Notice ||
        s_presented_event.state != LUNASHELL::CodexEventState::Pending || !s_open_notification[0] ||
        std::strcmp(s_open_notification, s_presented_event.request_id) != 0) return nullptr;
    return s_presented_event.request_id;
}

// target: Semantic identity checked against the same route/page used by drawing.
// Exception: No exceptions; a missing or different target is false.
bool studio_scene_active(const char *target)
{
    if (!target) return false;
    if (CODY::host_studio_events::is_target(target)) {
        EventStage expected_stage{};
        Route expected_route{};
        const auto *expected = CODY::host_studio_events::definition(target);
        if (expected && expected->observation_error != ESP_OK) {
            return CODY::host_studio_events::describe(target, expected_stage, expected_route) &&
                s_studio_event_inspection && s_event_origin == EventOrigin::Codex && !s_event_online &&
                s_event_stage == expected_stage && s_route == expected_route &&
                s_event_observation_error == expected->observation_error &&
                codex_event_destination() == expected_route && !s_presented_event.data_valid &&
                s_presented_event.request_id[0] == '\0';
        }
        return expected && CODY::host_studio_events::describe(target, expected_stage, expected_route) &&
            s_studio_event_inspection && s_event_origin == EventOrigin::Codex && s_event_online &&
            s_event_stage == expected_stage && s_route == expected_route &&
            (expected_stage != EventStage::Confirm ||
             std::strcmp(s_event_selected_id, s_presented_event.choices[0].id) == 0) &&
            codex_event_destination() == expected_route && s_presented_event.data_valid &&
            !s_presented_event.data_stale && s_presented_event.last_error == ESP_OK &&
            s_presented_event.kind == expected->kind && s_presented_event.state == expected->state &&
            s_presented_event.revision == 1 && std::strcmp(s_presented_event.request_id,
                "11111111111111111111111111111111") == 0 &&
            s_presented_event.last_success_at_us == esp_timer_get_time() &&
            studio_event_pending_matches(s_presented_event);
    }
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
    if (std::strcmp(target, "cody.provisioning.debug") == 0)
        return s_studio_provisioning_debug_inspection && s_route == Route::DebugText &&
            s_view.line_count == kPairingDebugLineCount;
#endif
    if (std::strcmp(target, "cody.provisioning.error") == 0) return s_route == Route::Failed08;
    if (std::strcmp(target, "cody.setup.startup-reconnect") == 0) return onboarding_startup_active() &&
        s_startup_connection.presented.phase == StartupConnectionPhase::PcReconnecting &&
        !s_startup_success_presented && s_view.startup_mascot;
    if (studio_dashboard_target(target)) return onboarding_dashboard_active();
    if (studio_local_wifi_target(target)) {
        if (s_route != Route::Invitation05 || !s_home_wifi_flow) return false;
        if (std::strcmp(target, "cody.wifi.password") == 0) return s_local_wifi.page == LocalWifiPage::Password;
        if (std::strcmp(target, "cody.wifi.open-confirm") == 0) return s_local_wifi.page == LocalWifiPage::ConfirmOpen;
        if (std::strcmp(target, "cody.wifi.connecting") == 0)
            return s_local_wifi.page == LocalWifiPage::Connecting && s_local_wifi.connect_submitted;
        if (s_local_wifi.page != LocalWifiPage::Networks) return false;
        if (std::strcmp(target, "cody.wifi.connection-error") == 0) return s_local_wifi.failure_visible;
        if (std::strcmp(target, "cody.wifi.scan-unavailable") == 0)
            return s_local_wifi.presented_revision == std::numeric_limits<uint64_t>::max();
        return !s_local_wifi.failure_visible && s_local_wifi.scan_observation.state == LUNASHELL::WifiScanState::Complete;
    }
    const auto link_route = studio_link_route(target);
    if (link_route != Route::None) return s_route == link_route;
    if (studio_provisioning_target(target)) return s_route == Route::Pairing07 &&
        (std::strcmp(target, "cody.provisioning.qr") != 0 || (s_session != 0 && s_view.qr.side != 0));
    const auto setup_route = studio_setup_route(target);
    if (setup_route == Route::NetworkWait) return s_route == setup_route && s_startup_network_presented &&
        !s_startup_network_passive && s_startup_wifi_error == ESP_OK;
    if (setup_route == Route::Invitation05) return s_route == setup_route && s_home_wifi_flow &&
        s_local_wifi.page == LocalWifiPage::None && s_home_wifi_intro ==
            (std::strcmp(target, "cody.setup.bluetooth-instructions") == 0);
    if (setup_route != Route::None) return s_route == setup_route &&
        (setup_route != Route::Hello04 || s_first_run_intro ==
            (std::strcmp(target, "cody.setup.welcome") == 0 ? FirstRunIntro::Welcome : FirstRunIntro::Connect));
    if (s_route != Route::MakeItYours10) return false;
    const auto options_page = studio_options_page(target);
    if (options_page != OptionsPage::None) return s_options_page == options_page;
    if (studio_browser_target(target)) return s_options_page == OptionsPage::Menu;
    if (std::strcmp(target, "cody.settings.quiet-edit") == 0) return s_options_page == OptionsPage::QuietEdit;
    const auto guide_page = studio_guide_page(target);
    return guide_page != OptionsPage::None && s_options_page == guide_page;
}

// scene: Actual destination already selected by the native input handler.
// Exception: Preserves scene/content errors without changing the selected route.
esp_err_t settle_studio_scene(SceneFrame &scene)
{
    const auto error = advance_scene(scene, 10000000);
    return error == ESP_OK ? (s_local_wifi.page != LocalWifiPage::None ? attach_local_wifi(scene) : attach_content(scene)) : error;
}
#endif

// scene: Options has admitted a deliberate return to the dashboard.
esp_err_t open_device_dashboard(SceneFrame &scene)
{
    if ((!s_home_wifi_flow && s_route != Route::MakeItYours10) || maintenance_pending() ||
        s_pairing_owned || s_command_pending || s_work_busy.load(std::memory_order_acquire)) {
        return ESP_ERR_NOT_FINISHED;
    }
    const auto error = enter_route(Route::CompanionIdle16, scene);
    if (error == ESP_OK) {
        s_home_wifi_flow = false;
        s_home_wifi_pairing_direct = false;
        clear_text_entry(s_local_wifi.entry);
        clear_text_entry_view(s_local_wifi.keyboard);
        s_local_wifi.page = LocalWifiPage::None;
    }
    return error;
}

// scene: Display-owned route; active pairing is closed by its existing owner first.
// Exception: Returns NOT_FINISHED while cleanup runs or the original admission error.
esp_err_t open_device_home(SceneFrame &scene)
{
    if (onboarding_muse_setup_active()) return ESP_ERR_NOT_FINISHED;
    if ((s_local_failure && s_failed_work == Work::Cancel) ||
        (s_home_closing_codex && s_codex_error_visible)) {
        s_home_closing_codex = false;
        return ESP_ERR_INVALID_STATE; // Keep the actual cleanup failure on screen.
    }
    if (maintenance_pending() || s_command_pending || s_work_busy.load(std::memory_order_acquire) ||
        s_codex_cleanup != CodexCleanup::None) return ESP_ERR_NOT_FINISHED;
    if (s_pairing_owned) {
        if (s_cancel_to_install) return ESP_ERR_NOT_FINISHED;
        LUNASHELL::ConnectivityObservation observation{};
        auto error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
        if (error != ESP_OK) return error;
        const auto &pairing = observation.radios.pairing;
        if (!pairing.data_valid || pairing.data_stale || pairing.attempt_id != s_attempt) {
            return pairing.last_error != ESP_OK ? pairing.last_error : ESP_ERR_INVALID_STATE;
        }
        error = enqueue(Work::Cancel, pairing.attempt_id);
        if (error != ESP_OK) return error;
        s_home_wifi_exit_pending = s_home_wifi_flow;
        s_cancel_to_install = true;
        error = prepare_action(OnboardingAction::Cancel, false);
        if (error == ESP_OK) error = show_pairing_progress(scene, "Closing pairing");
        return error == ESP_OK ? ESP_ERR_NOT_FINISHED : error;
    }
    if (s_codex_owned) {
        s_home_closing_codex = true;
        const auto error = begin_codex_cleanup(scene, CodexCleanup::Cancel);
        if (error != ESP_OK) return error;
        return s_codex_cleanup != CodexCleanup::None ? ESP_ERR_NOT_FINISHED : ESP_ERR_INVALID_STATE;
    }
    const auto error = enter_route(Route::CompanionIdle16, scene);
    if (error == ESP_OK) {
        if (s_event_origin == EventOrigin::Local) reset_event_presentation();
        s_home_closing_codex = false;
        s_home_wifi_flow = false;
        s_home_wifi_pairing_direct = false;
        clear_text_entry(s_local_wifi.entry);
        clear_text_entry_view(s_local_wifi.keyboard);
        s_local_wifi.page = LocalWifiPage::None;
    }
    return error;
}

// available: True after an authenticated Events page has been observed.
void set_onboarding_inbox_available(bool available)
{
    s_inbox_available = available;
    if (!available) s_open_notification[0] = '\0';
}

// request_id: Exact identity of a visible queue row.
// Exception: Returns the original selection admission failure.
esp_err_t open_onboarding_notification(const char *request_id)
{
    if (!s_inbox_available) return ESP_ERR_INVALID_STATE;
    const auto error = LUNASHELL_codex_event_select(request_id);
    if (error == ESP_OK) {
        if (s_event_origin == EventOrigin::Local) reset_event_presentation();
        s_event_origin = EventOrigin::Codex;
        std::memcpy(s_open_notification, request_id, sizeof(s_open_notification));
    }
    return error;
}

// id: Exact local record chosen from the last displayed Notifications page.
// Exception: Returns invalid zero IDs or a busy route; source errors are shown
// in the detail without substituting another record or contacting the PC.
esp_err_t open_onboarding_local_notification(uint32_t id)
{
    if (id == 0) return ESP_ERR_INVALID_ARG;
    if (maintenance_pending() || s_command_pending || s_work_busy.load(std::memory_order_acquire) ||
        s_timeout_cleanup.pending || s_pairing_owned || s_codex_owned || s_codex_cleanup != CodexCleanup::None)
        return ESP_ERR_NOT_FINISHED;
    reset_event_presentation();
    s_open_notification[0] = '\0';
    s_event_origin = EventOrigin::Local;
    s_local_notification_id = id;
    s_local_notification_error = read_notification(id, s_local_notification);
    s_local_notification_dirty = true;
    return ESP_OK;
}

// No parameters: consume only a released widget selection admitted by Options.
WidgetOpenRequest take_widget_open_request()
{
    const auto request = s_widget_open_request;
    s_widget_open_request = WidgetOpenRequest::None;
    return request;
}

// No parameters: consume the confirmed local preference change exactly once.
bool take_preference_confirmation()
{
    const bool confirmed = s_preference_confirmation;
    s_preference_confirmation = false;
    return confirmed;
}

// No parameters: request worker reconciliation without blocking the display task.
// Exception: Returns NOT_FINISHED if the shared mailbox is occupied.
esp_err_t request_audio_preferences_refresh()
{
    if (s_worker == nullptr) {
        ESP_LOGE(kTag, "Audio preference refresh worker unavailable (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire)) return ESP_ERR_NOT_FINISHED;
    s_command = {};
    s_command.work = Work::RefreshAudioPreferences;
    s_command.generation = s_generation;
    s_command_pending = true;
    ++s_navigation_revision;
    s_work_busy.store(true, std::memory_order_release);
    if (notify_action_worker() != pdPASS) {
        s_command_pending = false;
        s_work_busy.store(false, std::memory_order_release);
        ESP_LOGE(kTag, "Audio preference refresh notification failed (%s)", esp_err_to_name(ESP_FAIL));
        return ESP_FAIL;
    }
    return ESP_OK;
}

// preference: Stable output or input control identity.
// value: Explicit bounded setting chosen by the user.
// Exception: Returns invalid input, unavailable Options route or busy worker without starting a write.
esp_err_t request_audio_preference(PreferenceId preference, uint32_t value)
{
    const bool valid = preference == PreferenceId::PlaybackVolume ? value <= 100U :
        preference == PreferenceId::MicrophoneGain && value <= 30U && value % 3U == 0;
    if (!valid) {
        ESP_LOGE(kTag, "Audio preference request rejected: id=%u value=%lu (%s)",
            static_cast<unsigned>(preference), static_cast<unsigned long>(value), esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    if (s_route != Route::MakeItYours10 || s_worker == nullptr) {
        ESP_LOGE(kTag, "Audio preference route/worker unavailable (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire)) return ESP_ERR_NOT_FINISHED;
    s_command = {};
    s_command.work = Work::SaveAudioPreference;
    s_command.generation = s_generation;
    s_command.preference = preference;
    s_command.preference_value = value;
    s_command_pending = true;
    ++s_navigation_revision;
    s_work_busy.store(true, std::memory_order_release);
    if (notify_action_worker() != pdPASS) {
        s_command_pending = false;
        s_work_busy.store(false, std::memory_order_release);
        ESP_LOGE(kTag, "Audio preference save notification failed (%s)", esp_err_to_name(ESP_FAIL));
        return ESP_FAIL;
    }
    return ESP_OK;
}

// refresh: Receives whether this is the two-control reconciliation result.
// preference: Receives the explicit identity for a save result.
// error: Receives the original worker result, even after a route change.
bool take_audio_preference_result(bool &refresh, PreferenceId &preference, esp_err_t &error)
{
    if (!s_result_ready.load(std::memory_order_acquire) ||
        (s_result.command.work != Work::RefreshAudioPreferences && s_result.command.work != Work::SaveAudioPreference)) {
        return false;
    }
    refresh = s_result.command.work == Work::RefreshAudioPreferences;
    preference = s_result.command.preference;
    error = s_result.error;
    if (s_result.command.generation == s_generation) {
        s_command_pending = false;
        ++s_navigation_revision;
    }
    wipe(&s_result, sizeof(s_result));
    s_result_ready.store(false, std::memory_order_release);
    s_work_busy.store(false, std::memory_order_release);
    return true;
}

// page: Stable preference selected by a completed Counter double tap.
// Exception: Returns the original argument or worker admission error.
esp_err_t request_counter_pin(LUNASHELL::CodyCounterPin page)
{
    if (page > LUNASHELL::CodyCounterPin::Model) return ESP_ERR_INVALID_ARG;
    return enqueue(Work::SaveCounterPin, 0, 0, static_cast<uint32_t>(page));
}

// error: Actual persistence result, consumed even after the user leaves Counters.
bool take_counter_pin_result(esp_err_t &error)
{
    if (!s_result_ready.load(std::memory_order_acquire) || s_result.command.work != Work::SaveCounterPin) {
        return false;
    }
    error = s_result.error;
    if (s_result.command.generation == s_generation) {
        s_command_pending = false;
        ++s_navigation_revision;
    }
    wipe(&s_result, sizeof(s_result));
    s_result_ready.store(false, std::memory_order_release);
    s_work_busy.store(false, std::memory_order_release);
    return true;
}

// scene: Startup scene whose phase and bounded avatar frame are display-owned.
// status: Truthful canonical phase, including any original read or owner error.
// wifi_success: Brief reaction to observed Wi-Fi with an IP; never implies a PC connection.
// changed: Receives whether a new semantic phase requires content preparation.
// Exception: Returns only presentation failures; connection faults remain visible and recoverable.
esp_err_t present_startup_wait(SceneFrame &scene, const StartupConnectionStatus &status, bool wifi_success, bool &changed)
{
    const bool same_view = onboarding_startup_active() &&
        same_startup_connection_status(s_startup_connection.presented, status) &&
        s_startup_success_presented == wifi_success;
    if (!same_startup_connection_status(s_startup_connection.presented, status) &&
        (status.error != ESP_OK || status.disconnect_reason != 0))
        ESP_LOGW(kTag, "Startup connection unavailable: phase=%u reason=%u (%s)", static_cast<unsigned>(status.phase),
            status.disconnect_reason, esp_err_to_name(status.error));
    s_startup_connection.presented = status;
    s_startup_success_presented = wifi_success;
    if (same_view) return ESP_OK;
    const bool first_view = !s_startup_network_presented || !s_startup_network_passive;
    if (first_view) {
        refresh_wifi_mascot_theme();
        reset_muse_animation(0);
        s_startup_mascot_frame_ms = UINT32_MAX;
    }
    s_startup_network_passive = true;
    s_startup_network_presented = false;
    changed = true;
    const auto error = enter_route(Route::NetworkWait, scene);
    s_startup_network_presented = error == ESP_OK;
    return error;
}

// scene: Existing offline recovery route, without assuming unavailable data means missing credentials.
// error: Original canonical connection-read failure, or ESP_OK for a known disconnected state.
// changed: Receives whether recovery content changed.
// Exception: Returns only presentation failures; the actual connection error is retained.
esp_err_t present_network_wait(SceneFrame &scene, esp_err_t error, bool &changed)
{
    const bool same_view = s_startup_network_presented && s_route == Route::NetworkWait &&
        !s_startup_network_passive && s_startup_wifi_error == error;
    s_startup_wifi_error = error;
    if (same_view) return ESP_OK;
    s_startup_network_presented = false;
    s_startup_network_passive = false;
    changed = true;
    auto presentation_error = enter_route(Route::NetworkWait, scene);
    if (presentation_error == ESP_OK && !kDeviceFirstSetup) {
        static constexpr char title[] = "Connection unavailable";
        presentation_error = set_scene_title(scene, {title, sizeof(title) - 1U});
        if (presentation_error == ESP_OK) presentation_error = attach_content(scene);
    }
    s_startup_network_presented = presentation_error == ESP_OK;
    if (!s_startup_network_presented) s_view.actions_visible = false;
    return presentation_error;
}

// scene: Startup destination, chosen only from the coherent canonical radio snapshot.
// changed: Receives whether a new route requires rendering.
// Exception: Returns presentation failures; boot/recovery read errors stay visible without stopping the display.
esp_err_t evaluate_saved_setup(SceneFrame &scene, bool &changed)
{
    auto &observation = s_startup_observation;
    esp_err_t error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    const auto now_us = esp_timer_get_time();
    const auto status = project_startup_connection(observation, error, kCodexIntegrationEnabled, now_us);
    const bool waiting = status.phase != StartupConnectionPhase::Ready && status.phase != StartupConnectionPhase::NeedsSetup;
    const bool wifi_success = update_startup_wifi_success(s_startup_connection, status, now_us);
    if (wifi_success || startup_connection_should_wait(s_startup_connection, status, now_us)) {
        s_startup_pending = true;
        return present_startup_wait(scene, status, wifi_success, changed);
    }
    const bool ending_window = !s_startup_connection.retired && s_startup_connection.started_us >= 0;
    if (ending_window) {
        s_startup_connection.retired = true;
        s_startup_pending = false;
        s_startup_network_passive = false;
        s_startup_network_presented = false;
        if (waiting && error != ESP_OK) return present_network_wait(scene, error, changed);
        if (waiting && (status.phase == StartupConnectionPhase::PcReconnecting ||
            status.phase == StartupConnectionPhase::PcWaiting || status.phase == StartupConnectionPhase::PcUnavailable)) {
            s_startup_pair_missing = false;
            changed = true;
            return enter_route(Route::CompanionIdle16, scene);
        }
    }
    if (error != ESP_OK) {
        if (s_startup_connection.started_us >= 0 && s_startup_connection.retired &&
            (s_route == Route::Hello04 || s_route == Route::NetworkWait)) {
            s_startup_pending = false;
            return present_network_wait(scene, error, changed);
        }
        return error;
    }
    const auto &wifi = observation.radios.wifi;
    const bool wifi_ready = wifi.data_valid && !wifi.data_stale && wifi.connection_state_valid && wifi.credentials_configured &&
        wifi.health == LUNASHELL::DeviceHealth::Ready && wifi.last_error == ESP_OK &&
        wifi.started && wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
    if (kDeviceFirstSetup && s_route == Route::Hello04) {
        s_startup_offline_home = true;
    }
    const bool pair_missing = s_startup_pair_missing || s_startup_offline_home;
    if (!wifi_ready) {
        error = wifi.last_error != ESP_OK ? wifi.last_error :
            !wifi.data_valid || wifi.data_stale || !wifi.connection_state_valid ? ESP_ERR_INVALID_STATE : ESP_OK;
        if (kDeviceFirstSetup && (s_startup_offline_home || (pair_missing && wifi.credentials_configured))) {
            s_startup_offline_home = true;
            s_startup_pending = false;
            s_startup_wifi_error = error;
            s_startup_network_passive = false;
            s_startup_network_presented = false;
            // A direct Back or Later entry is refreshed from this canonical observation.
            const bool has_saved_caption = s_route == Route::Hello04 && s_view.line_count > 1;
            if (s_route == Route::Hello04 && has_saved_caption == wifi.credentials_configured) {
                return ESP_OK;
            }
            changed = true;
            return enter_route(Route::Hello04, scene, &wifi);
        }
        if (pair_missing) {
            if (wifi.data_valid && !wifi.data_stale && wifi.connection_state_valid &&
                !wifi.credentials_configured) {
                s_startup_pending = false;
                s_startup_pair_missing = false;
                changed = true;
                return kDeviceFirstSetup ? enter_route(Route::Hello04, scene) :
                    start_wifi_pairing(scene, observation.radios.pairing);
            }
            return present_network_wait(scene, error, changed);
        }
        if (error != ESP_OK) {
            ESP_LOGE(kTag, "Companion startup retains Wi-Fi failure (%s)", esp_err_to_name(error));
        }
        // Returning devices remain usable while the existing radio owners retry.
        // Missing or failed credentials are never repaired or rewritten here.
        s_startup_wifi_error = error;
    } else {
        s_startup_wifi_error = ESP_OK;
    }
    s_startup_pending = false;
    s_startup_pair_missing = false;
    s_startup_offline_home = false;
    s_startup_network_passive = false;
    s_startup_network_presented = false;
    changed = true;
    if (!wifi_ready || !kCodexIntegrationEnabled) {
        return enter_route(Route::CompanionIdle16, scene);
    }
    const auto &link = observation.radios.codex_link;
    if (pair_missing) {
        if (!link.data_valid || link.data_stale || link.pairing_repair_required ||
            (!link.retained_link_present && !link.pending_pairing_present)) {
            return begin_codex_connection(scene, CodexConnectionIntent::Setup);
        }
        if (link.state == CodexState::Connected) {
            return enter_route(Route::Connected15, scene);
        }
        if (link.state == CodexState::Failed || link.state == CodexState::TimedOut) {
            return show_codex_error(scene, link.last_error != ESP_OK ? link.last_error : ESP_ERR_INVALID_STATE);
        }
        // The retained-link owner is already reconnecting on the new LAN.
        s_codex_owned = true;
        s_codex_attempt = link.attempt_id;
        s_last_codex_change_us = -1;
        return enter_route(Route::LookingForPc14, scene);
    }
    if (!link.data_valid || link.data_stale || link.pairing_repair_required ||
        (!link.retained_link_present && !link.pending_pairing_present && link.last_error != ESP_OK)) {
        error = link.last_error != ESP_OK ? link.last_error : ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "Companion startup retains CCP failure (%s)", esp_err_to_name(error));
        return enter_route(Route::CompanionIdle16, scene);
    }
    // The retained-link acquisition owner resumes discovery independently of UI
    // ownership. Startup never opens pairing or admits a second discovery request.
    return enter_route(Route::CompanionIdle16, scene);
}

// scene: Wi-Fi is committed; the next route uses the current CCP association.
esp_err_t finish_wifi_setup(SceneFrame &scene, bool &changed)
{
    s_pairing_owned = false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    s_pairing_guide_return = Route::None;
    s_home_wifi_flow = false;
    s_home_wifi_pairing_direct = false;
    if (s_route != Route::Online09) {
        const auto observation = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(s_connection_status);
        if (observation != ESP_OK) return observation;
        changed = true;
        return enter_route(Route::Online09, scene, &s_connection_status.wifi);
    }
    const auto home = enter_route(Route::CompanionIdle16, scene);
    if (home == ESP_OK) {
        changed = true;
        s_widget_open_request = WidgetOpenRequest::Home;
    }
    return home;
#endif
    if (s_pairing_guide_return == Route::ConnectCodex12) {
        s_pairing_guide_return = Route::None;
        s_home_wifi_flow = false;
        s_home_wifi_pairing_direct = false;
        changed = true;
        return begin_codex_connection(scene, s_codex_retry_intent);
    }
    if (s_first_run_wifi_pending) {
        if (s_route != Route::Online09) {
            // Keep the successful result on screen until the user continues.
            // Its status and network identity come from the canonical snapshot.
            const auto error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(s_connection_status);
            if (error != ESP_OK) {
                s_first_run_wifi_result_pending = true;
                s_local_failure = true;
                ESP_LOGE(kTag, "First-run Wi-Fi result observation failed (%s)", esp_err_to_name(error));
                changed = true;
                const auto shown = show_error(scene, error);
                if (shown != ESP_OK) return shown;
                const auto action = prepare_action(OnboardingAction::Retry, true);
                return action == ESP_OK ? attach_content(scene) : action;
            }
            s_first_run_wifi_result_pending = false;
            s_local_failure = false;
            s_home_wifi_flow = false;
            s_home_wifi_pairing_direct = false;
            changed = true;
            return enter_route(Route::Online09, scene, &s_connection_status.wifi);
        }
        s_first_run_wifi_pending = false;
        s_first_run_intro = FirstRunIntro::None;
        changed = true;
        auto error = enter_route(Route::MakeItYours10, scene);
        if (error == ESP_OK) error = show_options_page(scene, OptionsPage::GuideButtons);
        return error;
    }
    request_saved_setup_startup();
    s_startup_pair_missing = true;
    return evaluate_saved_setup(scene, changed);
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// scene: Live first meeting. Muse remains touchable after a failed write.
// Exception: Returns caption or view attachment errors.
static esp_err_t show_muse_save_failure(SceneFrame &scene)
{
    const auto error = prepare_caption("Could not save. Tap Muse.", 371, s_view.lines[0], 300);
    s_view.lines[0].color = Theme::status_error;
    ++s_navigation_revision;
    ++s_text_generation;
    return error == ESP_OK ? attach_content(scene) : error;
}
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// scene: Only a newly presented page can arm a privileged action. Countdown updates keep a held control.
static esp_err_t show_web_page(SceneFrame &scene, OpenAISetupPage page)
{
    if (page != s_web_view.page) {
        s_web_contact = OpenAISetupControl::None;
        s_swipe_active = false;
    }
    s_web_view.page = page;
    s_web_view.revision = ++s_web_revision;
    return attach_openai_setup_view(scene, s_web_view);
}

// scene: Open a listener only after the explicit Preferences action or a retry on the device.
static esp_err_t start_web_setup(SceneFrame &scene)
{
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire)) return ESP_OK;
    if (s_route == Route::OpenAISetup) retire_openai_page();
    auto error = enter_route(Route::OpenAISetup, scene);
    if (error != ESP_OK) return error;
    s_web_start_pending = true;
    const auto visit = s_web_visit.fetch_add(1, std::memory_order_acq_rel) + 1;
    error = enqueue(Work::StartOpenAISetup, visit);
    if (error == ESP_OK) return ESP_OK;
    s_web_start_pending = false;
    s_web_view.portal.error = error;
    return show_web_page(scene, OpenAISetupPage::Failed);
}

// scene: Refresh the active portal using only a RAM snapshot and the current monotonic clock.
// receipt: Optional result of the blocking start, approval or rejection handled by the worker.
// changed: Set when a new session state or countdown value is presented.
static esp_err_t update_web_setup(SceneFrame &scene, const Result *receipt, bool &changed)
{
    using State = OpenAISetupPortalState;
    using Page = OpenAISetupPage;
    if (receipt && receipt->command.generation == s_generation) {
        s_command_pending = false;
        s_web_start_pending = false;
        changed = true;
        if (receipt->error != ESP_OK) {
            s_web_watch = false;
            wipe(&s_web_view.portal, sizeof(s_web_view.portal));
            s_web_view.portal.error = receipt->error;
            return show_web_page(scene, Page::Failed);
        }
        if (receipt->command.work == Work::RejectOpenAISetup) {
            s_web_watch = s_web_has_session = false;
            wipe(&s_web_view.portal, sizeof(s_web_view.portal));
            return show_web_page(scene, Page::Rejected);
        }
        if (receipt->command.work == Work::StartOpenAISetup) {
            s_view.qr = receipt->qr;
            s_web_has_session = true;
            s_web_watch = true;
        }
        s_web_next_poll_us = 0;
    }
    const int64_t now = esp_timer_get_time();
    if (!s_web_watch || s_command_pending || now < s_web_next_poll_us) return ESP_OK;
    s_web_next_poll_us = now + 150000;
    const auto old_state = s_web_view.portal.state;
    const auto old_seconds = s_web_view.remaining_seconds;
    read_openai_setup_portal(s_web_view.portal);
    const auto state = s_web_view.portal.state;
    auto page = s_web_view.page;
    const int64_t remaining = std::max<int64_t>(s_web_view.portal.expires_at_us - now, 0);
    s_web_view.remaining_seconds = static_cast<uint16_t>(std::min<int64_t>((remaining + 999999) / 1000000, UINT16_MAX));
    switch (state) {
    case State::Listening:
        if (page == Page::Starting) page = s_view.qr.side ? Page::Scan : Page::Connection;
        break;
    case State::AwaitingConfirmation:
        page = Page::Review;
        break;
    case State::Saved:
        page = Page::Saved;
        s_web_watch = false;
        break;
    case State::Expired: page = Page::Expired; s_web_watch = false; break;
    case State::Closed: page = Page::Rejected; s_web_watch = false; break;
    case State::Failed: page = Page::Failed; s_web_watch = false; break;
    }
    if (page == s_web_view.page && old_seconds == s_web_view.remaining_seconds && old_state == state)
        return ESP_OK;
    changed = true;
    return show_web_page(scene, page);
}

// scene: Visible step retains the draft for retry.
// hint: Static printable explanation.
// Exception: Returns the original presentation error.
static esp_err_t muse_setup_failure(SceneFrame &scene, const char *hint)
{
    if (s_route == Route::MuseGreeting) return show_muse_save_failure(scene);
    s_muse_hint = hint;
    return attach_muse_setup(scene);
}

// scene: Display-owned first meeting; the worker alone writes NVS.
// next: Destination after confirmed persistence.
// open_wifi: True only for the explicit setup choice.
// Exception: Failed admission leaves the current draft available for retry.
static esp_err_t queue_muse_setup(SceneFrame &scene, MuseSetupStep next, bool open_wifi = false)
{
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire)) return ESP_OK;
    s_muse_write = s_muse_draft;
    s_muse_write.step = s_muse_editing ? MuseSetupStep::Complete : next;
    s_muse_next = next;
    s_muse_open_wifi = open_wifi;
    const auto error = enqueue(Work::SaveMuseProfile, 0);
    return error == ESP_OK ? ESP_OK : muse_setup_failure(scene, "Save failed. Retry");
}

// scene: Retained route after the worker confirmed the edited values and next step.
// Exception: A failed optional setup entry keeps the offline action available.
static esp_err_t advance_muse_setup(SceneFrame &scene)
{
    s_muse_hint = nullptr;
    if (s_muse_next != MuseSetupStep::Complete) {
        s_muse_draft.step = s_muse_next;
        ESP_LOGI(kTag, "Muse setup step: %s", s_muse_next == MuseSetupStep::Name ? "name" :
            s_muse_next == MuseSetupStep::Color ? "color" : "pairing");
        return enter_route(Route::MuseSetup, scene);
    }
    if (s_muse_editing) {
        s_muse_editing = false;
        const auto error = enter_route(Route::MakeItYours10, scene);
        return error == ESP_OK ? show_options_page(scene, OptionsPage::CodyOptions) : error;
    }
    s_first_run_guide = false;
    ESP_LOGI(kTag, "Muse setup step: complete");
    if (s_muse_open_wifi) {
        const auto error = open_wifi_setup_from_home(scene);
        if (error == ESP_OK) return ESP_OK;
        ESP_LOGW(kTag, "Optional Wi-Fi setup unavailable (%s)", esp_err_to_name(error));
        s_muse_hint = "Wi-Fi unavailable";
        return enter_route(Route::MuseSetup, scene);
    }
    const auto error = enter_route(Route::CompanionIdle16, scene);
    if (error == ESP_OK) s_widget_open_request = WidgetOpenRequest::Home;
    return error;
}
#endif

#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
// No parameters. Follow the local worker's particular request through playback and terminal states.
// Returns whether the state or its original error changed.
static bool refresh_muse_voice_state()
{
    using State = LUNASHELL::SpeechState;
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readSpeechObservation(s_speech_observation);
    auto state = s_speech_test_state;
    auto status = s_speech_test_error;
    if (error != ESP_OK) {
        state = State::Unavailable;
        status = error;
    } else if (s_speech_observation.speech.request_id == s_speech_test_id) {
        state = s_speech_observation.speech.state;
        status = s_speech_observation.speech.last_error;
        switch (state) {
        case State::Completed: case State::Cancelled: case State::Suppressed:
        case State::Failed: case State::Unavailable:
            s_speech_test_id = 0;
            break;
        default:
            break;
        }
    } else if (s_speech_observation.speech.request_id > s_speech_test_id) {
        // A newer request can only be admitted after this test has retired.
        s_speech_test_id = 0;
        state = State::Idle;
        status = ESP_OK;
    }
    const bool changed = state != s_speech_test_state || status != s_speech_test_error;
    s_speech_test_state = state;
    s_speech_test_error = status;
    return changed;
}
#endif

// scene: Current first-setup scene, always owned by the existing display worker.
// completed_scene: Last fully retired text; never advance from a failed/partial frame.
// active_time_us: Existing animation time, excluding standby and pause.
// inactivity_active_time_us: Awake route time, including animation pause and excluding standby.
// changed: Receives whether scene geometry or content needs a new frame.
// scene_presented: Whether this scene was the last fully visible frame.
// Exception: Returns the original infrastructure or route error.
esp_err_t update_onboarding(SceneFrame &scene, const SceneFrame &completed_scene,
                            int64_t active_time_us, int64_t inactivity_active_time_us, bool &changed,
                            bool scene_presented)
{
    changed = false;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    // A synthetic frozen maintenance image has no request to poll or complete.
    if (s_studio_maintenance_inspection || s_studio_event_inspection ||
        s_studio_provisioning_debug_inspection) return ESP_OK;
#endif
    s_startup_avatar_only = false;
    const esp_err_t activity_error = synchronize_screen_activity(inactivity_active_time_us);
    if (activity_error != ESP_OK) {
        return activity_error;
    }
    if (s_event_origin == EventOrigin::Local) return update_local_notification(scene, changed);
    if (s_local_wifi.page != LocalWifiPage::None)
        return update_local_wifi(scene, active_time_us, scene_presented, changed);
    if (s_route == Route::MakeItYours10 && s_options_page == OptionsPage::ResetPending) {
        return update_factory_reset(scene, changed);
    }
    if (s_route == Route::MakeItYours10 && s_options_page == OptionsPage::RestartPending) {
        if (!scene_presented || !s_view.restart_mascot) return ESP_OK;
        const auto elapsed_us = std::max<int64_t>(0, esp_timer_get_time() - s_restart_mascot_started_us);
        const auto elapsed_ms = static_cast<uint32_t>(std::min<int64_t>(elapsed_us / 1000, UINT32_MAX));
        const auto frame_ms = elapsed_ms / kPixelAvatarFrameMs * kPixelAvatarFrameMs;
        if (frame_ms == s_restart_mascot_frame_ms) return ESP_OK;
        const auto error = compose_restart_mascot(frame_ms, scene.definition->background_rgb565);
        if (error != ESP_OK) return error;
        changed = true;
        return attach_content(scene);
    }
    // Do not consume a pairing worker result until its canonical snapshot can be
    // read: the attempt identity and cleanup state are needed to process it.
    LUNASHELL::ConnectivityObservation direct_observation{};
    const esp_err_t direct_observation_error = s_home_wifi_pairing_direct ?
        LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(direct_observation) : ESP_OK;
    Result result;
    bool have_result = direct_observation_error == ESP_OK && s_result_ready.load(std::memory_order_acquire) &&
        s_result.command.work != Work::RefreshAudioPreferences && s_result.command.work != Work::SaveAudioPreference &&
        s_result.command.work != Work::SaveCounterPin;
    if (have_result) {
        result = s_result;
        wipe(&s_result, sizeof(s_result));
        s_result_ready.store(false, std::memory_order_release);
        s_work_busy.store(false, std::memory_order_release);
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool web_receipt = have_result && (result.command.work == Work::StartOpenAISetup ||
        result.command.work == Work::ConfirmOpenAISetup || result.command.work == Work::RejectOpenAISetup);
    if (s_route == Route::OpenAISetup)
        return update_web_setup(scene, web_receipt ? &result : nullptr, changed);
    if (web_receipt) {
        // The owner may leave while the local listener starts; a late receipt cannot reopen its UI.
        if (result.command.generation == s_generation) s_command_pending = false;
        have_result = false;
        if (s_route == Route::MakeItYours10) {
            changed = true;
            const auto error = prepare_options_content(scene);
            return error == ESP_OK ? attach_content(scene) : error;
        }
    }
    if (onboarding_muse_setup_active()) {
        if (have_result && result.command.generation == s_generation) {
            s_command_pending = false;
            changed = true;
            if (result.command.work == Work::SaveMuseProfile) {
                if (result.error != ESP_OK) {
                    ESP_LOGE(kTag, "Muse setup save failed (%s)", esp_err_to_name(result.error));
                    return muse_setup_failure(scene, "Save failed. Retry");
                }
                return advance_muse_setup(scene);
            }
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
            if (result.command.work == Work::TestSynthVoice) {
                s_speech_test_id = result.speech_request_id;
                s_speech_test_state = result.error == ESP_OK ? LUNASHELL::SpeechState::Queued : LUNASHELL::SpeechState::Failed;
                s_muse_hint = result.error == ESP_OK ? "Preparing voice" : "Voice unavailable";
                return attach_muse_setup(scene);
            }
#endif
        }
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        if (s_route == Route::MuseSetup && s_muse_draft.step == MuseSetupStep::Pairing &&
            s_speech_test_id && refresh_muse_voice_state()) {
            using State = LUNASHELL::SpeechState;
            switch (s_speech_test_state) {
            case State::Playing: s_muse_hint = "Muse is speaking"; break;
            case State::Idle: case State::Completed: case State::Cancelled: s_muse_hint = nullptr; break;
            case State::Failed: case State::Unavailable: s_muse_hint = "Could not play voice"; break;
            case State::Suppressed: s_muse_hint = "Voice muted"; break;
            default: s_muse_hint = "Preparing voice"; break;
            }
            changed = true;
            return attach_muse_setup(scene);
        }
#endif
        return ESP_OK;
    }
    if (s_route == Route::CompanionIdle16 && !have_result) return ESP_OK;
#endif
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    if (have_result && result.command.work == Work::CheckRelay) {
        if (result.command.generation == s_generation && s_route == Route::SetupMenu) {
            s_command_pending = false;
            s_relay_result = result.relay;
            ++s_navigation_revision;
            changed = true;
            const auto error = prepare_relay_footer();
            return error == ESP_OK ? attach_content(scene) : error;
        }
        have_result = false;
    }
#endif
    if (s_timeout_cleanup.pending) {
        LUNASHELL::ConnectivityObservation observation{};
        const esp_err_t observation_error = LUNASHELL::DeviceSnapshotService::instance()
            .readConnectivityObservation(observation);
        if (observation_error != ESP_OK) {
            wipe(&result, sizeof(result));
            return observation_error;
        }
        const esp_err_t cleanup_error = update_timeout_cleanup(
            scene, observation, result, have_result, changed);
        if (cleanup_error != ESP_OK) {
            wipe(&result, sizeof(result));
            return cleanup_error;
        }
    }
    const bool observing_offline_home = kDeviceFirstSetup && s_route == Route::Hello04 &&
        s_first_run_intro == FirstRunIntro::None;
    if (s_startup_pending || observing_offline_home) {
        wipe(&result, sizeof(result));
        const esp_err_t startup_error = evaluate_saved_setup(scene, changed);
        if (startup_error != ESP_OK || changed || s_route == Route::None) {
            return startup_error;
        }
        // A pending reconnect keeps its current decision page while the radio retries.
    }
    if (onboarding_startup_active()) {
        if (!scene_presented) return ESP_OK;
        const auto elapsed = std::max<int64_t>(0, esp_timer_get_time() - s_startup_connection.started_us);
        const auto frame_ms = static_cast<uint32_t>(elapsed / 1000 / kPixelAvatarFrameMs * kPixelAvatarFrameMs);
        if (frame_ms == s_startup_mascot_frame_ms) return ESP_OK;
        const auto error = compose_startup_mascot(frame_ms, scene.definition->background_rgb565);
        if (error != ESP_OK) return error;
        const bool reveal_retired = s_view.actions_visible && completed_scene.valid &&
            completed_scene.definition == scene.definition &&
            completed_scene.visible_characters == scene.visible_characters &&
            completed_scene.intro_phase == SceneIntroPhase::Complete && scene.intro_phase == SceneIntroPhase::Complete;
        changed = true;
        const auto content_error = attach_content(scene);
        s_startup_avatar_only = content_error == ESP_OK && reveal_retired && s_view.actions_visible;
        return content_error;
    }
    if (s_route == Route::None) {
        wipe(&result, sizeof(result));
        return ESP_OK;
    }
    if (s_route == Route::Hello04 && !kDeviceFirstSetup) {
        wipe(&result, sizeof(result));
        if (s_hello_waits_for_touch) {
            return ESP_OK;
        }
        const bool hello_retired = scene.valid && scene.definition != nullptr &&
            scene.visible_characters == scene.title.text.length &&
            completed_scene.valid && completed_scene.definition == scene.definition &&
            completed_scene.definition->id == SceneId::Greeting &&
            completed_scene.visible_characters == completed_scene.title.text.length;
        if (!hello_retired) {
            return ESP_OK;
        }
        if (s_hello_completed_at_us < 0) {
            s_hello_completed_at_us = active_time_us;
        }
        if (active_time_us - s_hello_completed_at_us < kHelloReadableHoldUs) {
            return ESP_OK;
        }
        changed = true;
        return open_wifi_setup_from_home(scene);
    }
    if (!scene.valid || scene.definition == nullptr) {
        ESP_LOGE(kTag, "Active route has no prepared scene (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (scene.content.control_revision != s_navigation_revision) {
        scene.content.control_revision = s_navigation_revision;
        changed = true;
    }
    uint16_t preceding = scene.definition->title_visible ? scene.title.text.length : 0;
    bool caption_changed = false;
    for (uint8_t index = 0; index < s_view.line_count; ++index) {
        const uint16_t visible = line_visible_characters(scene, index, preceding);
        caption_changed = caption_changed || visible != s_view.visible_characters[index];
        if (visible != 0 && is_codex_event_route(s_route) && index < s_event_plan.line_count) {
            caption_changed = caption_changed || s_view.lines[index].color !=
                event_presentation::line_color(s_event_plan.lines[index], scene.text_elapsed_us);
        }
        if (!s_view.instant_lines[index]) {
            preceding += s_view.lines[index].text.length;
        }
    }
    caption_changed = caption_changed || actions_ready(scene) != s_view.actions_visible;
    if (caption_changed) {
        const esp_err_t caption_error = attach_content(scene);
        if (caption_error != ESP_OK) {
            return caption_error;
        }
        changed = true;
    }
    const bool has_settings_rows = !on_options_menu()
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        || s_options_page == OptionsPage::MenuMore
#endif
        ;
    if (s_route == Route::MakeItYours10 && has_settings_rows && !on_maintenance_page() && !on_quick_guide() &&
        !s_command_pending && !have_result && s_preference_error == ESP_OK) {
        capture_settings_view(s_settings_capture, options_settings_domains(s_options_page));
        const auto &options = s_settings_capture;
        bool network_time_changed = false;
        bool speech_changed = false;
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        if (s_options_page == OptionsPage::SynthVoice && s_speech_test_id != 0) {
            speech_changed = refresh_muse_voice_state();
        }
#endif
        if (s_options_page == OptionsPage::Time) {
            const auto clock_error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(s_network_time_observation);
            const auto &wifi = s_network_time_observation.wifi;
            const bool connected = clock_error == ESP_OK && wifi.data_valid && !wifi.data_stale && wifi.last_error == ESP_OK &&
                wifi.connection_state_valid && wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
            const auto state = clock_error == ESP_OK ? s_network_time_observation.clock.network_sync_state : LUNASHELL::NetworkTimeSyncState::Failed;
            const auto state_error = clock_error == ESP_OK ? s_network_time_observation.clock.network_sync_error : clock_error;
            const auto auto_error = clock_error == ESP_OK ? s_network_time_observation.clock.network_auto_error : ESP_OK;
            network_time_changed = connected != s_presented_network_time_connected || state != s_presented_network_time_state ||
                state_error != s_presented_network_time_error || auto_error != s_presented_network_auto_error;
            if (network_time_changed && (state == LUNASHELL::NetworkTimeSyncState::Pending ||
                state == LUNASHELL::NetworkTimeSyncState::Applied)) s_manual_network_time_error = ESP_OK;
        }
        if (options_presentation_changed(options) || network_time_changed || speech_changed) {
            esp_err_t refresh_error = prepare_options_content(scene, &options);
            if (refresh_error == ESP_OK) {
                refresh_error = attach_content(scene);
            }
            if (refresh_error != ESP_OK) {
                wipe(&result, sizeof(result));
                return refresh_error;
            }
            changed = true;
        }
    }
    LUNASHELL::ConnectivityObservation observation;
    esp_err_t error = direct_observation_error;
    if (s_home_wifi_pairing_direct) observation = direct_observation;
    else error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    if (error != ESP_OK) {
        wipe(&result, sizeof(result));
        if (s_home_wifi_pairing_direct) {
            // Preserve outstanding work and its result for the next valid read.
            if (s_command_pending || s_result_ready.load(std::memory_order_acquire)) return ESP_OK;
            if (s_route == Route::Failed08 && s_visible_error == error) return ESP_OK;
            changed = true;
            return show_home_wifi_snapshot_error(scene, error);
        }
        return error;
    }
    const auto &pairing = observation.radios.pairing;
    const auto &codex_link = observation.radios.codex_link;
    s_codex_discovery_presented = codex_link.data_valid && !codex_link.data_stale &&
        codex_link.attempt_id == s_codex_attempt && codex_link.state == CodexState::Discovering;
    if (s_view.wifi_menu && update_wifi_menu_name(s_view, observation.radios.ble)) {
        error = wifi_menu_art::prepare_identity(s_view.wifi_menu_name, s_view.lines[0]);
        if (error == ESP_OK) error = attach_content(scene);
        if (error != ESP_OK) {
            wipe(&result, sizeof(result));
            return error;
        }
        changed = true;
    }
    // A local failure can happen before commissioning starts, or while it is
    // still live. Reopen Setup only when the owner confirms no active code work.
    s_codex_error_allows_setup = codex_link.data_valid && !codex_link.data_stale &&
        !codex_link.command_pending && !codex_link.pairing_window_active;
    error = observe_pairing_progress(observation, inactivity_active_time_us);
    if (error != ESP_OK) {
        wipe(&result, sizeof(result));
        return error;
    }
    const auto *inactivity_policy = screen_inactivity_policy(s_route);
    const bool current_pairing_failure = s_pairing_owned && pairing.data_valid && !pairing.data_stale &&
        pairing.attempt_id == s_attempt && !s_command_pending &&
        (pairing.state == PairState::Failed || pairing.state == PairState::TimedOut);
    if (inactivity_policy != nullptr && !current_pairing_failure &&
        inactivity_active_time_us - s_screen_activity.last_activity_us >= inactivity_policy->timeout_us) {
        changed = true;
        error = begin_inactivity_return(*inactivity_policy, scene);
        if (error == ESP_OK) {
            error = update_timeout_cleanup(scene, observation, result, have_result, changed);
        }
        wipe(&result, sizeof(result));
        return error;
    }
    if (have_result && result.command.generation == s_generation) {
        s_command_pending = false;
        scene.content.control_revision = ++s_navigation_revision;
        changed = true;
        if (result.command.work == Work::SaveTourStep && s_first_run_guide) {
            const uint32_t saved_step = result.command.attempt;
            s_guide_save_error = result.error;
            wipe(&result, sizeof(result));
            if (s_guide_save_error != ESP_OK) {
                if (s_route != Route::MakeItYours10) {
                    error = enter_route(Route::MakeItYours10, scene);
                    if (error != ESP_OK) return error;
                    return show_options_page(scene, OptionsPage::GuideOffline);
                }
                error = prepare_options_content(scene);
                return error == ESP_OK ? attach_content(scene) : error;
            }
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (saved_step == static_cast<uint32_t>(OnboardingTourStep::Project)) {
                if (kCodexIntegrationEnabled) {
                    // Skip tour can arrive from any guide page; a resumed Project step
                    // uses its catalog predecessor when no prior live page is retained.
                    if (on_quick_guide() && s_options_page != OptionsPage::GuideThanks)
                        s_codex_choice_guide_parent = s_options_page;
                    if (retained_codex_ready(codex_link)) return resume_codex_connection(scene, codex_link);
                    return enter_route(Route::CodexChoice, scene);
                }
                return enqueue(Work::SaveTourStep, static_cast<uint32_t>(OnboardingTourStep::Thanks));
            }
#endif
            if (saved_step != static_cast<uint32_t>(OnboardingTourStep::Completed)) {
                if (s_route != Route::MakeItYours10) {
                    error = enter_route(Route::MakeItYours10, scene);
                    if (error != ESP_OK) return error;
                }
                return show_options_page(scene, tour_page(saved_step));
            }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            return resume_standalone_profile(scene);
#else
            s_first_run_guide = false;
            s_widget_open_request = WidgetOpenRequest::Home;
            return ESP_OK;
#endif
        } else if (result.command.work == Work::SyncNetworkTime) {
            s_manual_network_time_error = result.error;
            if (s_route == Route::MakeItYours10 && s_options_page == OptionsPage::Time) {
                error = prepare_options_content(scene);
                if (error == ESP_OK) error = attach_content(scene);
            }
        } else if (result.command.work == Work::TestSynthVoice && s_route == Route::MakeItYours10) {
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
            s_speech_test_id = result.speech_request_id;
            s_speech_test_state = result.error == ESP_OK ? LUNASHELL::SpeechState::Queued : LUNASHELL::SpeechState::Failed;
            s_speech_test_error = result.error;
#endif
            error = prepare_options_content(scene);
            if (error == ESP_OK) error = attach_content(scene);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        } else if (result.command.work == Work::ScheduleBirthIntro && result.setup_saved &&
                   s_route == Route::MakeItYours10) {
            s_birth_intro_scheduled = true;
            s_retry_birth_intro = false;
            s_restart_error = result.error;
            error = show_options_page(scene, s_restart_error == ESP_OK ?
                OptionsPage::RestartPending : OptionsPage::RestartConfirm);
#endif
        } else if ((result.command.work == Work::SavePreference || result.command.work == Work::ScheduleBirthIntro) &&
            s_route == Route::MakeItYours10) {
            if (result.command.work == Work::SavePreference && result.preference_changed)
                s_preference_confirmation = true;
            s_preference_error = result.error;
            s_retry_birth_intro = result.command.work == Work::ScheduleBirthIntro && result.error != ESP_OK;
            if (result.command.work == Work::ScheduleBirthIntro && result.error == ESP_OK)
                s_birth_intro_scheduled = true;
            if (result.error == ESP_OK && result.command.work == Work::SavePreference &&
                (result.command.preference == PreferenceId::QuietStart || result.command.preference == PreferenceId::QuietEnd) &&
                s_options_page == OptionsPage::QuietEdit) {
                error = show_options_page(scene, OptionsPage::QuietHours);
            } else {
                error = prepare_options_content(scene);
                if (error == ESP_OK) error = attach_content(scene);
            }
        } else if (result.error != ESP_OK) {
            if (result.command.work == Work::Cancel) s_home_wifi_exit_pending = false;
            if (result.command.work == Work::Cancel && s_retry_to_invitation) {
                // Admission failed, so a requested return to 05 has no confirmed cleanup.
                s_retry_to_invitation = false;
                s_cancel_to_install = false;
            }
            const bool codex_work = result.command.work == Work::CodexStart ||
                result.command.work == Work::CodexReplace ||
                result.command.work == Work::CodexCancel || result.command.work == Work::CodexForget ||
                result.command.work == Work::CodexCopyCode ||
                result.command.work == Work::CodexDiscover;
            const bool expired_codex_code = result.command.work == Work::CodexCopyCode &&
                result.error == ESP_ERR_INVALID_STATE && codex_link.data_valid &&
                codex_link.attempt_id == result.command.attempt &&
                codex_link.state == CodexState::Paired;
            // A QR copy can race credentials/cancellation: follow the newer real
            // state instead of treating an expired session as a renderer crash.
            const bool expired_qr = result.command.work == Work::SessionQr &&
                result.error == ESP_ERR_INVALID_STATE && pairing.data_valid &&
                (pairing.state != PairState::ReadyToScan || pairing.attempt_id != result.command.attempt ||
                 pairing.provisioning_session_id != result.command.session);
            if (codex_work && !expired_codex_code) {
                s_codex_cleanup = CodexCleanup::None;
                s_codex_defer_after_cleanup = false;
                error = show_codex_error(scene, result.error);
            } else if (!expired_qr && !expired_codex_code) {
                s_failed_work = result.command.work;
                s_local_failure = true;
                error = show_error(scene, result.error);
                if (error == ESP_OK) {
                    error = prepare_action(OnboardingAction::Retry, true);
                    if (error == ESP_OK) {
                        error = attach_content(scene);
                    }
                }
            }
        } else if ((result.command.work == Work::InstallQr || result.command.work == Work::InstallQrApple) && s_route == Route::Install06) {
            s_local_failure = false;
            s_view.qr = result.qr;
            error = ESP_OK;
            if (error == ESP_OK) {
                error = attach_content(scene);
            }
        } else if (result.command.work == Work::SessionQr && s_pairing_owned && pairing.data_valid &&
                   pairing.attempt_id == s_attempt && pairing.state == PairState::ReadyToScan &&
                   pairing.provisioning_session_id == result.command.session) {
            // The session QR now belongs to screen 07, not an intermediate route.
            static constexpr char title[] = "Scan to pair";
            static constexpr char home_title[] = "Pair Cody";
            // A retried QR copy may complete while the local error scene is active.
            error = s_route == Route::Pairing07 ? ESP_OK : enter_route(Route::Pairing07, scene);
            if (error == ESP_OK) {
                ++s_text_generation;
                error = s_home_wifi_flow ? set_scene_title(scene, {home_title, sizeof(home_title) - 1U}) :
                    set_scene_title(scene, {title, sizeof(title) - 1U});
            }
            if (error == ESP_OK) {
                s_local_failure = false;
                s_view.qr = result.qr;
                s_view.qr_bounds = kSessionQrBounds;
                s_view.line_count = 0;
                s_session = result.command.session;
                error = prepare_action(OnboardingAction::Cancel, true);
                if (error == ESP_OK) error = attach_content(scene);
            }
        } else if (result.command.work == Work::Start || result.command.work == Work::Retry) {
            s_local_failure = false;
            s_attempt = result.command.attempt + 1U; // Backend admission increments exactly once.
            s_pairing_owned = true;
            s_last_pairing_change_us = -1;
        } else if (result.command.work == Work::UseCompanion && s_first_run_offline_pending) {
            s_local_failure = false;
            s_first_boot_persisted = true;
            s_first_run_offline_pending = false;
            s_first_run_wifi_pending = false;
            s_first_run_intro = FirstRunIntro::None;
            error = enter_route(Route::MakeItYours10, scene);
            return error == ESP_OK ? show_options_page(scene, OptionsPage::GuideButtons) : error;
        } else if (result.command.work == Work::CompleteFirstBoot || result.command.work == Work::UseCompanion) {
            s_local_failure = false;
            s_first_boot_persisted = true;
        } else if (result.command.work == Work::CodexStart || result.command.work == Work::CodexReplace) {
            s_codex_retry_intent = CodexConnectionIntent::Retry;
            s_codex_error_visible = false;
            s_codex_attempt = result.command.attempt + 1U;
            s_codex_owned = true;
            s_last_codex_change_us = -1;
            wipe(s_codex_code, sizeof(s_codex_code));
        } else if (result.command.work == Work::CodexCopyCode &&
                   codex_link.data_valid && !codex_link.data_stale &&
                   codex_link.attempt_id == result.command.attempt &&
                   codex_link.state == CodexState::Pairing) {
            std::memcpy(s_codex_code, result.codex_code, sizeof(s_codex_code));
            error = enter_route(Route::ConnectCodex12, scene);
            if (error == ESP_OK) {
                // The same scene definition stays active. Refresh its anchor
                // once on canonical code delivery, giving the full reading interval.
                error = LUNASHELL_power_manager_set_scene_standby_override(
                    scene.definition->standby_override_seconds);
            }
        } else if (result.command.work == Work::CodexDiscover) {
            s_codex_error_visible = false;
        } else if (result.command.work == Work::CodexCancel || result.command.work == Work::CodexForget) {
            s_codex_cleanup_admitted = true;
        }
        wipe(&result, sizeof(result));
        if (error != ESP_OK) {
            return error;
        }
    } else {
        wipe(&result, sizeof(result));
    }
    if (s_first_run_guide && s_route == Route::CodexChoice && !s_command_pending &&
        !s_work_busy.load(std::memory_order_acquire) && retained_codex_ready(codex_link)) {
        changed = true;
        return resume_codex_connection(scene, codex_link);
    }
    if (s_codex_cleanup != CodexCleanup::None) {
        if (!s_codex_cleanup_admitted || codex_link.command_pending) {
            return ESP_OK;
        }
        const CodexCleanup cleanup = s_codex_cleanup;
        s_codex_cleanup = CodexCleanup::None;
        changed = true;
        const bool closed = cleanup == CodexCleanup::Forget
            ? codex_link.state == CodexState::Idle && !codex_link.retained_link_present
            : codex_link.state == CodexState::Idle || codex_link.state == CodexState::Paired;
        if (!codex_link.data_valid || codex_link.data_stale || !closed ||
            codex_link.attempt_id != s_codex_attempt || codex_link.pending_pairing_present ||
            codex_link.pairing_repair_required || codex_link.last_error != ESP_OK) {
            s_codex_defer_after_cleanup = false;
            return show_codex_error(scene, codex_link.last_error != ESP_OK ? codex_link.last_error : ESP_ERR_INVALID_STATE);
        }
        s_codex_owned = false;
        s_codex_retry_cleanup = CodexCleanup::None;
        if (s_codex_defer_after_cleanup && s_first_run_guide && cleanup == CodexCleanup::Cancel) {
            s_codex_defer_after_cleanup = false;
            return navigate_guide_page(scene, OptionsPage::GuideThanks);
        }
        return enter_route(s_first_run_guide ? Route::CodexChoice :
            cleanup == CodexCleanup::Forget ? Route::CodexForgotten : s_codex_parent, scene);
    }
    // A failed cancellation/forget retains its original cause and explicit retry or confirmation.
    if (s_route == Route::ConnectCodex12 && s_codex_error_visible && s_codex_retry_cleanup != CodexCleanup::None)
        return ESP_OK;
    // The connection owner may already be discovering when this screen is opened from startup.
    // Retain the observed attempt only while this exact waiting screen owns the portrait.
    if (kDeviceFirstSetup && s_route == Route::LookingForPc14 && !s_codex_owned &&
        codex_link.data_valid && !codex_link.data_stale && codex_link.last_error == ESP_OK &&
        codex_link.state == CodexState::Discovering) {
        s_pc_portrait_attempt = codex_link.attempt_id;
    }
    const bool pc_ready = s_pc_portrait_attempt != 0 && codex_link.attempt_id == s_pc_portrait_attempt &&
        codex_link.last_error == ESP_OK && codex_link.retained_link_present &&
        !codex_link.pairing_repair_required && LUNASHELL::codex_presence::ready_current(codex_link, esp_timer_get_time());
    if (kDeviceFirstSetup && s_route == Route::LookingForPc14 && pc_ready) {
        if (s_command_pending) return ESP_OK;
        const uint32_t attempt = s_pc_portrait_attempt;
        error = enter_route(Route::Connected15, scene);
        if (error == ESP_OK) error = prepare_pc_portrait(PcPortrait::Turning, scene.definition->background_rgb565);
        if (error == ESP_OK) error = attach_content(scene);
        if (error != ESP_OK) return error;
        s_codex_owned = false;
        s_pc_portrait_attempt = attempt;
        s_pc_greeting_started_us = active_time_us;
        changed = true;
        return ESP_OK;
    }
    const bool companion = is_companion_route(s_route) && !(s_route == Route::LookingForPc14 && s_codex_owned);
    const bool idle_options = s_route == Route::MakeItYours10 && !s_first_run_guide && !s_command_pending &&
        !s_work_busy.load(std::memory_order_acquire);
    if (companion || idle_options) {
        // The first-run guide owns its pairing journey. Outside the guide, an incoming
        // notification keeps its existing priority over the brief success reaction.
        if (!(s_first_run_guide && s_pc_greeting_started_us >= 0)) {
            bool event_handled = false;
            const esp_err_t event_error = present_codex_event(codex_link, scene,
                inactivity_active_time_us, changed, event_handled);
            if (event_error != ESP_OK || event_handled) return event_error;
        }
        if (s_pc_greeting_started_us >= 0) {
            const int64_t elapsed_us = active_time_us - s_pc_greeting_started_us;
            if (pc_ready && elapsed_us < kPcGreetingEndUs) {
                const auto portrait = elapsed_us < kPcSmileStartUs ? PcPortrait::Turning :
                    elapsed_us < kPcSmileEndUs ? PcPortrait::Smiling : PcPortrait::Resting;
                if (s_view.pc_portrait == portrait) return ESP_OK;
                error = prepare_pc_portrait(portrait, scene.definition->background_rgb565);
                if (error != ESP_OK) return error;
                changed = true;
                return attach_content(scene);
            }
            s_pc_greeting_started_us = -1;
            s_pc_portrait_attempt = 0;
            changed = true;
            if (s_first_run_guide) {
                if (pc_ready) return navigate_guide_page(scene, OptionsPage::GuideThanks);
                return show_codex_error(scene, codex_link.last_error != ESP_OK ?
                    codex_link.last_error : ESP_ERR_INVALID_STATE);
            }
        }
        if (companion) {
            return present_companion_activity(active_time_us, scene, changed, &observation.radios.wifi);
        }
    }
    if (s_codex_owned) {
        if (s_command_pending && codex_link.data_valid &&
            codex_link.attempt_id != s_codex_attempt) {
            return ESP_OK;
        }
        if (!codex_link.data_valid || codex_link.data_stale ||
            codex_link.attempt_id != s_codex_attempt) {
            changed = true;
            return show_codex_error(
                scene,
                codex_link.last_error != ESP_OK
                    ? codex_link.last_error
                    : ESP_ERR_INVALID_STATE
            );
        }
        if (codex_link.changed_at_us != s_last_codex_change_us) {
            changed = true;
            s_last_codex_change_us = codex_link.changed_at_us;
            if (codex_link.state == CodexState::Paired &&
                s_route == Route::ConnectCodex12) {
                s_codex_error_visible = false;
                wipe(s_codex_code, sizeof(s_codex_code));
                error = resume_codex_connection(scene, codex_link);
            } else if (codex_link.state == CodexState::Connected &&
                       s_route == Route::LookingForPc14) {
                if (kDeviceFirstSetup) {
                    // Connected without a current READY is not confirmation of a successful link.
                    return show_codex_error(scene, codex_link.last_error != ESP_OK ?
                        codex_link.last_error : ESP_ERR_INVALID_STATE);
                }
                s_codex_owned = false;
                error = s_first_run_guide ? navigate_guide_page(scene, OptionsPage::GuideThanks) :
                    enter_route(Route::Connected15, scene);
            } else if (codex_link.state == CodexState::Discovering &&
                       (s_route == Route::Connected15 || s_route == Route::ConnectCodex12)) {
                s_codex_error_visible = false;
                wipe(s_codex_code, sizeof(s_codex_code));
                error = enter_route(Route::LookingForPc14, scene);
            } else if ((codex_link.state == CodexState::Failed ||
                        codex_link.state == CodexState::TimedOut) &&
                       !s_codex_error_visible) {
                error = show_codex_error(
                    scene,
                    codex_link.last_error != ESP_OK
                        ? codex_link.last_error
                        : ESP_ERR_INVALID_STATE
                );
            } else if (codex_link.state == CodexState::Idle) {
                error = show_codex_error(scene, ESP_ERR_INVALID_STATE);
            }
            if (error != ESP_OK) {
                return error;
            }
        }
        if (!s_codex_error_visible && codex_link.state == CodexState::Pairing &&
            s_codex_code[0] == '\0' && !s_command_pending) {
            error = enqueue(Work::CodexCopyCode, codex_link.attempt_id);
            if (error != ESP_OK) {
                changed = true;
                return show_codex_error(scene, error);
            }
        }
        if (s_route == Route::LookingForPc14 && codex_link.state == CodexState::Discovering) {
            const auto &wifi = observation.radios.wifi;
            const bool lan_ready = wifi.data_valid && !wifi.data_stale && wifi.last_error == ESP_OK &&
                wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
            const char *caption = !lan_ready ? "Wi-Fi unavailable" :
                codex_link.pending_pairing_present ? "Finishing pairing" : "Open Codex on your PC";
            const char *detail = "Pairing stays saved";
            const uint16_t length = static_cast<uint16_t>(std::strlen(caption));
            if (s_view.lines[0].text.length != length ||
                std::memcmp(s_view.lines[0].text.characters, caption, length) != 0) {
                error = prepare_caption(caption, kDeviceFirstSetup ? kPcPortraitCaptionTop : kPcWaitCaptionTop,
                    s_view.lines[0]);
                if (error == ESP_OK) {
                    error = prepare_caption(detail, kDeviceFirstSetup ? kPcPortraitDetailTop : kPcWaitDetailTop,
                        s_view.lines[1]);
                    if (kDeviceFirstSetup) {
                        s_view.lines[1].color = kPairingCaption;
                    }
                }
                if (error == ESP_OK) {
                    error = attach_content(scene);
                }
                if (error != ESP_OK) {
                    return error;
                }
                changed = true;
            }
        }
        if (s_route == Route::ConnectCodex12 ||
            s_route == Route::SetupComplete13 ||
            s_route == Route::LookingForPc14) {
            return ESP_OK;
        }
        if (is_companion_route(s_route)) {
            return present_companion_activity(active_time_us, scene, changed, &observation.radios.wifi);
        }
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::Online09 && !s_pairing_owned) {
        // Change only the caption when the clock replies. Re-entering the route would
        // restart the title and momentarily invalidate the user's Continue touch.
        auto &status = s_network_time_observation;
        error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(status);
        if (error != ESP_OK) return error;
        const bool online = wifi_online_for_pairing(status.wifi);
        if (online != s_view.wifi_result_online ||
            (online && std::strcmp(status.wifi.ip_address, s_connection_status.wifi.ip_address) != 0)) {
            s_connection_status = status;
            changed = true;
            return enter_route(Route::Online09, scene, &s_connection_status.wifi);
        }
        const auto state = wifi_clock_status(status);
        if (online && state != s_view.wifi_time_state) {
            error = prepare_wifi_time_status(state);
            changed = true;
            return error == ESP_OK ? attach_content(scene) : error;
        }
    }
#endif
    if (!s_pairing_owned) {
        return ESP_OK;
    }
    if (!pairing.data_valid || pairing.data_stale || pairing.attempt_id != s_attempt) {
        if (s_route != Route::Failed08) {
            changed = true;
            const auto pairing_error = pairing.last_error != ESP_OK ? pairing.last_error : ESP_ERR_INVALID_STATE;
            return s_home_wifi_pairing_direct ? show_home_wifi_snapshot_error(scene, pairing_error) :
                show_error(scene, pairing_error);
        }
        return ESP_OK;
    }
    if (s_route == Route::Failed08 && s_local_failure && s_failed_work == Work::Cancel) {
        // Keep the rejected cleanup visible until another explicit Retry is pressed.
        return ESP_OK;
    }
    const bool pairing_waits_for_ip = pairing.state == PairState::Connecting &&
        wifi_waiting_for_ip(observation.radios.wifi);
    // DHCP can start or finish without a change in the Bluetooth session state.
    if (pairing.changed_at_us != s_last_pairing_change_us ||
        (s_route == Route::Pairing07 && pairing.state == PairState::Connecting &&
            !s_retry_to_invitation && !s_cancel_to_install && !s_command_pending &&
            pairing_waits_for_ip != s_view.wifi_waiting_for_ip)) {
        changed = true;
        s_last_pairing_change_us = pairing.changed_at_us;
        if (pairing.state == PairState::Cancelled) {
            const bool return_to_invitation = s_retry_to_invitation || s_pairing_from_guide;
            const bool retry_direct = s_home_wifi_pairing_direct && s_retry_to_invitation;
            s_pairing_owned = false;
            s_cancel_to_install = false;
            s_retry_to_invitation = false;
            if (s_home_wifi_exit_pending) {
                s_home_wifi_exit_pending = false;
                s_widget_open_request = WidgetOpenRequest::Home;
                error = enter_route(Route::Invitation05, scene);
            } else if (retry_direct) {
                error = start_wifi_pairing(scene, pairing);
            } else {
                error = return_to_invitation ? enter_route(Route::Invitation05, scene) : open_installation_qr(scene);
            }
        } else if ((pairing.state == PairState::Failed || pairing.state == PairState::TimedOut) &&
                   !s_command_pending) {
            s_retry_to_invitation = false;
            s_cancel_to_install = false;
            s_local_failure = false;
            error = show_error(scene, pairing.cleanup_error != ESP_OK ? pairing.cleanup_error : pairing.last_error);
            if (error == ESP_OK && kDeviceFirstSetup && pairing.cleanup_error == ESP_OK) {
                using Reason = LUNASHELL::ProvisioningFailureReason;
                const char *heading = nullptr;
                const char *hint = nullptr;
                if (pairing.state == PairState::TimedOut) {
                    heading = "Pairing timed out";
                    hint = "Try pairing again";
                } else if (pairing.failure_reason == Reason::AccessPointNotFound) {
                    heading = "Network not found";
                    hint = "Check your network";
                } else if (pairing.failure_reason == Reason::Authentication) {
                    heading = "Wi-Fi login failed";
                    hint = "Check your password";
                }
                if (heading != nullptr) {
                    error = set_scene_title(scene, {heading, static_cast<uint16_t>(std::strlen(heading))});
                    if (error == ESP_OK) error = prepare_caption(hint, 260, s_view.lines[0], 300);
                    if (error == ESP_OK) error = prepare_caption(s_view.error_text, 300, s_view.lines[1], 300);
                    if (error == ESP_OK) {
                        s_view.line_count = 2;
                        s_view.instant_lines[0] = true;
                        s_view.instant_lines[1] = true;
                    }
                }
            }
            if (error == ESP_OK) {
                // Retry returns to 05; failed cleanup first retries the typed Cancel operation.
                const bool can_return_or_close = pairing.cleanup_error == ESP_OK ||
                    pairing.state == PairState::Failed;
                error = prepare_action(OnboardingAction::Retry, can_return_or_close);
                if (error == ESP_OK) {
                    error = attach_content(scene);
                }
            }
        } else if (pairing.state == PairState::Connecting || pairing.state == PairState::Completing ||
                    pairing.state == PairState::Cancelling || pairing.state == PairState::Starting) {
            if (s_retry_to_invitation) {
                // Keep the failure view until the canonical owner confirms Cancelled.
                error = prepare_action(OnboardingAction::Retry, false);
                if (error == ESP_OK) {
                    error = attach_content(scene);
                }
            } else {
                if (s_route != Route::Pairing07) {
                    error = enter_route(Route::Pairing07, scene);
                }
                if (error == ESP_OK) {
                    error = prepare_action(OnboardingAction::Cancel, !s_command_pending &&
                        pairing.state != PairState::Cancelling && pairing.state != PairState::Completing);
                    if (error == ESP_OK) {
                        s_view.wifi_waiting_for_ip = pairing_waits_for_ip;
                        const char *message = pairing_waits_for_ip ? "Waiting for IP address" :
                            pairing.state == PairState::Connecting ? "Connecting to Wi-Fi" :
                            pairing.state == PairState::Completing ? "Finishing setup" :
                            pairing.state == PairState::Cancelling ? "Closing pairing" : "Starting Bluetooth";
                        error = show_pairing_progress(scene, message);
                    }
                }
            }
        } else if (pairing.state == PairState::Idle) {
            // A confirmed closed session may follow owner-controlled standby.
            // Never keep rendering the previous attempt's device QR.
            if (s_retry_to_invitation) {
                s_retry_to_invitation = false;
                s_cancel_to_install = false;
                error = show_error(scene, ESP_ERR_INVALID_STATE);
                if (error == ESP_OK) {
                    error = prepare_action(OnboardingAction::Retry, true);
                }
                if (error == ESP_OK) {
                    error = attach_content(scene);
                }
            } else {
                s_pairing_owned = false;
                s_cancel_to_install = false;
                error = s_pairing_from_guide ? enter_route(Route::Invitation05, scene) : open_installation_qr(scene);
            }
        }
        if (error != ESP_OK) {
            return error;
        }
    }
    if (s_retry_to_invitation) {
        return error;
    }
    if (s_route != Route::Failed08 && pairing.state == PairState::ReadyToScan &&
        pairing.provisioning_session_id != s_session &&
        !s_command_pending && !s_cancel_to_install) {
        if (s_view.qr.side != 0) {
            // Never leave an old session QR visible while a replacement encodes.
            changed = true;
            error = show_pairing_progress(scene, "Preparing pairing QR");
            if (error != ESP_OK) {
                return error;
            }
        }
        error = enqueue(Work::SessionQr, s_attempt, pairing.provisioning_session_id);
        if (error != ESP_OK) {
            changed = true;
            return show_error(scene, error);
        }
    }
    if (pairing.state == PairState::Online) {
        const auto &wifi = observation.radios.wifi;
        const bool online = wifi_online_for_pairing(wifi);
        const auto &ble = observation.radios.ble;
        const bool ble_restarted = ble.data_valid && !ble.data_stale &&
            ble.health == LUNASHELL::DeviceHealth::Ready && ble.last_error == ESP_OK &&
            ble.advertising && ble.device_name[0] != '\0';
        if (online && !s_first_boot_persisted) {
            if (s_local_failure && s_failed_work == Work::CompleteFirstBoot) {
                return ESP_OK; // Retry remains an explicit action on the visible error route.
            }
            if (!s_command_pending) {
                changed = true;
                error = s_route == Route::Pairing07 ? ESP_OK : enter_route(Route::Pairing07, scene);
                if (error == ESP_OK) {
                    error = prepare_action(OnboardingAction::None, false);
                }
                if (error == ESP_OK) {
                    error = show_pairing_progress(scene, "Saving setup");
                }
                if (error == ESP_OK) {
                    error = enqueue(Work::CompleteFirstBoot, pairing.attempt_id);
                }
            }
        } else if (online && s_first_boot_persisted && !ble_restarted) {
            if (s_route != Route::Pairing07 || s_view.line_count == 0 || s_view.action_visible) {
                changed = true;
                error = enter_route(Route::Pairing07, scene);
                if (error == ESP_OK) {
                    error = prepare_action(OnboardingAction::None, false);
                }
                if (error == ESP_OK) {
                    error = show_pairing_progress(scene, "Waiting for Bluetooth");
                }
            }
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
        } else if (online && s_first_boot_persisted && !s_pairing_debug_dismissed) {
            if (s_route != Route::DebugText) {
                changed = true;
                error = enter_pairing_debug(observation, scene);
            }
#endif
        } else if (online) {
            return finish_wifi_setup(scene, changed);
        } else if (s_route != Route::Online09) {
            // Manager completion alone is not an online route. Keep the pending
            // presentation until the same canonical observation has a live IP.
            if (s_route != Route::Pairing07 || s_view.line_count == 0 || s_view.action_visible) {
                changed = true;
                error = enter_route(Route::Pairing07, scene);
                if (error == ESP_OK) {
                    error = prepare_action(OnboardingAction::None, false);
                }
                if (error == ESP_OK) {
                    error = show_pairing_progress(scene, wifi_waiting_for_ip(wifi) ?
                        "Waiting for IP address" : "Waiting for Wi-Fi");
                }
            }
        } else if (s_pairing_debug_dismissed &&
                   (s_route != Route::Online09 || !s_online_presentation_current || online != s_online_link)) {
            changed = true;
            error = enter_route(Route::Online09, scene, &wifi);
            if (error == ESP_OK && !kDeviceFirstSetup && !online) {
                // TextSpan is borrowed by later frames, not copied by set_scene_title.
                static constexpr char title[] = "No connection";
                error = set_scene_title(scene, {title, sizeof(title) - 1U});
                if (error == ESP_OK) {
                    error = prepare_caption(wifi.data_valid && !wifi.data_stale ? "Wi-Fi disconnected" : "UNAVAILABLE",
                        300, s_view.lines[0]);
                }
            }
            if (error == ESP_OK && !kDeviceFirstSetup) {
                error = attach_content(scene);
            }
            if (error == ESP_OK) {
                s_online_link = online;
                s_online_presentation_current = true;
            }
        }
    }
    return error;
}

// bounds: Full-canvas rectangle whose half-open hit area matches renderer coordinates.
// point: Logical touch point already mapped through the display rotation owner.
bool point_in_rect(CODY2D::Rect bounds, CODY2D::Point point)
{
    return point.x >= bounds.x && point.y >= bounds.y &&
        point.x < bounds.x + bounds.width && point.y < bounds.y + bounds.height;
}

// No parameters: only routes with a real previous destination expose Back.
bool previous_navigation_available()
{
    if (s_route == Route::Lost32) return true;
    if (has_codex_setup_parent()) return true;
    if (s_local_wifi.page != LocalWifiPage::None) return true;
    if (s_home_wifi_pairing_direct && s_route == Route::Failed08) return true;
    if (is_codex_event_route(s_route)) {
        return s_event_plan.back;
    }
    return (s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect) ||
        s_route == Route::SetupMenu || s_route == Route::CodexReplace || s_route == Route::CodexForget ||
        ((kDeviceFirstSetup || s_home_wifi_flow) && s_route == Route::Invitation05) ||
        s_route == Route::Install06 ||
        options_back_available() ||
        (s_view.action_visible && s_view.action_id == OnboardingAction::Cancel);
}

// No parameters: forward actions retain their backend admission and enabled state.
bool next_navigation_available()
{
    if (s_home_wifi_flow && s_route == Route::Invitation05 && s_home_wifi_intro) return true;
    if (s_home_wifi_flow && s_route == Route::Install06) return true;
    if (is_codex_event_route(s_route)) {
        return false; // Only the visible explicit button can Send, dismiss or open an event.
    }
    if (s_route == Route::CodexChoice || s_route == Route::SetupMenu ||
        s_route == Route::NetworkWait || s_route == Route::CodexReplace || s_route == Route::CodexForget ||
        ((kDeviceFirstSetup || s_home_wifi_flow) && s_route == Route::Invitation05)) {
        return false; // Yes/No and setup choices require their own explicit capsule.
    }
    return s_view.action_visible && s_view.action_id != OnboardingAction::Cancel;
}

// No parameters: hidden lateral arrows do not retain invisible touch targets.
bool previous_control_visible()
{
    if (onboarding_standalone_tutorial_active()) return false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::MuseSetup) return s_muse_draft.step != MuseSetupStep::Name;
#endif
    // The Wi-Fi keyboard is returned by the physical button in Standalone.
    if (s_local_wifi.page == LocalWifiPage::Password) return false;
    if (s_route == Route::Lost32) return s_view.actions_visible;
    if (has_codex_setup_parent()) return s_view.actions_visible;
    if (s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect)
        return s_view.actions_visible;
    if (on_quick_guide()) return s_view.actions_visible &&
        !(s_first_run_guide && s_options_page == OptionsPage::GuideButtons);
    if (s_route == Route::MakeItYours10) return options_back_available();
    if ((s_route == Route::Install06 || s_route == Route::Pairing07) && s_view.qr.side != 0)
        return s_view.actions_visible && !s_command_pending && previous_navigation_available();
    if (s_local_wifi.page != LocalWifiPage::None) return !s_command_pending;
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    if (s_route == Route::SetupMenu && s_command_pending && s_relay_attempted) { return false; }
#endif
    if (s_home_wifi_pairing_direct && s_route == Route::Failed08) return s_view.actions_visible;
    if (s_home_wifi_flow && s_route == Route::Pairing07) return s_view.actions_visible &&
        s_view.action_id == OnboardingAction::Cancel && s_view.action.enabled;
    if (is_codex_event_route(s_route)) {
        return s_view.actions_visible && previous_navigation_available();
    }
    return s_route == Route::SetupMenu || s_route == Route::CodexReplace || s_route == Route::CodexForget ||
        ((kDeviceFirstSetup || s_home_wifi_flow) && (s_route == Route::Invitation05 || s_route == Route::Install06)) ||
        options_back_available() ||
        (previous_navigation_available() && s_route != Route::Install06 && !uses_footer_action());
}

// No parameters: show a forward arrow for pairing or an existing Options or guide page.
// Exception: None. Guide completion remains a captioned action.
bool next_control_visible()
{
    if (onboarding_standalone_tutorial_active()) return false;
    const bool bluetooth_intro = s_home_wifi_flow && s_home_wifi_intro && s_route == Route::Invitation05;
    const bool next_option = s_options_page != OptionsPage::GuideThanks && options_next_page_available();
    return s_view.actions_visible && !s_command_pending && (bluetooth_intro || next_option);
}

// direction: Existing lateral button whose current admission is shared by drawing and touch.
// Exception: None. Route visibility and outstanding commands are resolved by onboarding.
UI::NavigationButton onboarding_navigation_button(NavigationDirection direction)
{
    const bool ready = !s_command_pending && !s_work_busy.load(std::memory_order_acquire) &&
        !s_timeout_cleanup.pending;
    const bool admitted = direction == NavigationDirection::Previous ?
        previous_control_visible() && (s_view.action_id != OnboardingAction::Cancel || s_view.action.enabled) :
        next_control_visible();
    return UI::lateral_navigation_button(direction, ready && admitted);
}

// scene: Current Options frame; callers admit only a complete visible released action.
// action: Stable action identity shared by flat rows and the legacy footer.
// touch_x: Original logical contact x, used only to select the quiet-hours edit direction.
// Exception: Preserves original route/command errors; persistence stays on the existing worker.
esp_err_t activate_options_action(SceneFrame &scene, OnboardingAction action, int16_t touch_x)
{
    if (s_command_pending || maintenance_pending()) return ESP_OK;
    const bool quiet_action = action == OnboardingAction::QuietStart || action == OnboardingAction::QuietEnd ||
        action == OnboardingAction::QuietToggle || action == OnboardingAction::QuietSave;
    if (quiet_action) {
        // A remote write during a contact invalidates its old visible choice, never its editor draft.
        capture_settings_view(s_settings_capture, settings_domain(SettingsDomain::Clock));
        if (!same_quiet_hours_presentation(s_presented_quiet, project_quiet_hours(s_settings_capture))) {
            const auto error = prepare_options_content(scene, &s_settings_capture);
            return error == ESP_OK ? attach_content(scene) : error;
        }
    }
    switch (action) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case OnboardingAction::BackToSettings:
        return on_quick_guide() && !onboarding_standalone_tutorial_active() &&
            s_options_page == OptionsPage::GuideThanks ? show_options_page(scene, OptionsPage::MenuMore) : ESP_OK;
    case OnboardingAction::OpenSetupReset:
        return show_options_page(scene, OptionsPage::SetupReset);
    case OnboardingAction::ReplayTour:
        if (s_options_page != OptionsPage::SetupReset || s_first_run_guide) return ESP_OK;
        s_first_run_guide_replay = true;
        return show_options_page(scene, OptionsPage::GuideButtons);
    case OnboardingAction::NetworkSetup: {
        const auto error = open_wifi_setup_from_home(scene);
        if (error == ESP_OK) s_pairing_guide_return = Route::MakeItYours10;
        return error;
    }
    case OnboardingAction::PowerOptions:
        return show_options_page(scene, OptionsPage::Power);
    case OnboardingAction::OpenAudio:
        return show_options_page(scene, OptionsPage::Audio);
    case OnboardingAction::OpenMixer:
        return show_options_page(scene, OptionsPage::VoiceMix);
    case OnboardingAction::OpenSounds:
        return show_options_page(scene, OptionsPage::SoundOptions);
#endif
    case OnboardingAction::Connections:
        s_connections_from_options = kDeviceFirstSetup;
        return enter_route(Route::SetupMenu, scene);
    case OnboardingAction::DisplayOptions:
        return show_options_page(scene, OptionsPage::Display);
    case OnboardingAction::MoreDisplay:
        return show_options_page(scene, OptionsPage::DisplayRings);
    case OnboardingAction::MoreBehavior:
        return show_options_page(scene, OptionsPage::BehaviorMore);
    case OnboardingAction::MoreBehaviorSettings:
        return show_options_page(scene, OptionsPage::BehaviorMoreSettings);
    case OnboardingAction::QuietHours:
        return show_options_page(scene, OptionsPage::QuietHours);
    case OnboardingAction::Alarms:
        return show_options_page(scene, OptionsPage::Alarms);
    case OnboardingAction::IdleOptions:
        return show_options_page(scene, OptionsPage::IdleOptions);
    case OnboardingAction::QuietStart:
    case OnboardingAction::QuietEnd:
        s_quiet_draft.editing_start = action == OnboardingAction::QuietStart;
        s_quiet_draft.minute = s_quiet_draft.editing_start ? s_presented_quiet.start_minute : s_presented_quiet.end_minute;
        return show_options_page(scene, OptionsPage::QuietEdit);
    case OnboardingAction::QuietHour:
    case OnboardingAction::QuietMinute: {
        const int direction = touch_x < kPreferenceLeft + kPreferenceWidth / 2 ? -1 : 1;
        if (action == OnboardingAction::QuietHour) {
            s_quiet_draft.minute = static_cast<uint16_t>((s_quiet_draft.minute + direction * 60 + 1440) % 1440);
        } else {
            const int hour = s_quiet_draft.minute / 60;
            const int minute = (s_quiet_draft.minute % 60 + direction + 60) % 60;
            s_quiet_draft.minute = static_cast<uint16_t>(hour * 60 + minute);
        }
        auto error = prepare_options_content(scene);
        return error == ESP_OK ? attach_content(scene) : error;
    }
    case OnboardingAction::QuietToggle:
    case OnboardingAction::QuietSave: {
        const auto preference = action == OnboardingAction::QuietToggle ? PreferenceId::QuietEnabled :
            s_quiet_draft.editing_start ? PreferenceId::QuietStart : PreferenceId::QuietEnd;
        const uint32_t value = action == OnboardingAction::QuietToggle ?
            static_cast<uint32_t>(!s_presented_quiet.enabled) : s_quiet_draft.minute;
        auto error = enqueue_preference(preference, value);
        if (error != ESP_OK) s_preference_error = error;
        error = prepare_options_content(scene);
        return error == ESP_OK ? attach_content(scene) : error;
    }
    case OnboardingAction::SynthOptions:
        return show_options_page(scene, OptionsPage::SynthVoice);
    case OnboardingAction::TestSynthVoice: {
        const auto admission_error = enqueue(Work::TestSynthVoice, 0);
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
        if (admission_error != ESP_OK) {
            s_speech_test_error = admission_error;
            s_speech_test_state = LUNASHELL::SpeechState::Failed;
            s_speech_test_id = 0;
        }
#else
        (void)admission_error;
#endif
        const auto refresh = prepare_options_content(scene);
        return refresh == ESP_OK ? attach_content(scene) : refresh;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    case OnboardingAction::WebSetup: return start_web_setup(scene);
    case OnboardingAction::PersonalizeMuse: {
        const auto error = read_standalone_profile(s_muse_draft);
        if (error != ESP_OK) {
            s_preference_error = error;
            const auto refresh = prepare_options_content(scene);
            return refresh == ESP_OK ? attach_content(scene) : refresh;
        }
        s_muse_editing = true;
        s_muse_hint = nullptr;
        s_muse_draft.step = MuseSetupStep::Name;
        return enter_route(Route::MuseSetup, scene);
    }
#endif
    case OnboardingAction::OpenAbout:
        s_widget_open_request = WidgetOpenRequest::About;
        return ESP_OK;
    case OnboardingAction::ThirdParty:
        s_widget_open_request = WidgetOpenRequest::ThirdParty;
        return ESP_OK;
    case OnboardingAction::Prices:
        s_widget_open_request = WidgetOpenRequest::Prices;
        return ESP_OK;
    case OnboardingAction::CodyOptions:
        return show_options_page(scene, OptionsPage::CodyOptions);
    case OnboardingAction::CharacterThemes:
        return show_options_page(scene, OptionsPage::ThemesFirst);
    case OnboardingAction::ScheduleBirthIntro: {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (s_options_page != OptionsPage::SetupReset || s_birth_intro_scheduled) return ESP_OK;
#endif
        const auto admission_error = enqueue(Work::ScheduleBirthIntro, 0);
        if (admission_error != ESP_OK) {
            s_preference_error = admission_error;
            s_retry_birth_intro = true;
        }
        const auto error = prepare_options_content(scene);
        return error == ESP_OK ? attach_content(scene) : error;
    }
    case OnboardingAction::Retry: {
        if (s_options_page == OptionsPage::ResetFailed) {
            s_factory_reset_error = ESP_OK;
            return show_options_page(scene, OptionsPage::ResetConfirm);
        }
        if (s_preference_error == ESP_OK) return ESP_OK;
        auto error = s_retry_birth_intro ? enqueue(Work::ScheduleBirthIntro, 0) :
            enqueue_preference(s_requested_preference, s_requested_preference_value);
        s_preference_error = error;
        error = prepare_options_content(scene);
        return error == ESP_OK ? attach_content(scene) : error;
    }
    case OnboardingAction::OpenTime:
        s_manual_network_time_error = ESP_OK;
        return show_options_page(scene, OptionsPage::Time);
    case OnboardingAction::SyncNetworkTime: {
        s_manual_network_time_error = enqueue(Work::SyncNetworkTime, 0);
        if (s_manual_network_time_error != ESP_OK) {
            ESP_LOGW(kTag, "Network time request failed (%s)", esp_err_to_name(s_manual_network_time_error));
        }
        auto error = prepare_options_content(scene);
        return error == ESP_OK ? attach_content(scene) : error;
    }
    case OnboardingAction::BehaviorOptions:
        return show_options_page(scene, OptionsPage::Behavior);
    case OnboardingAction::FactoryReset:
        s_factory_reset_error = ESP_OK;
        return show_options_page(scene, OptionsPage::ResetConfirm);
    case OnboardingAction::RestartDevice:
        s_restart_error = ESP_OK;
        return show_options_page(scene, OptionsPage::RestartConfirm);
    case OnboardingAction::Cancel:
        return show_options_page(scene, kDeviceFirstSetup ? OptionsPage::MenuMore : OptionsPage::MenuMaintenance);
    case OnboardingAction::Done:
        return s_options_page == OptionsPage::GuideOffline ?
            show_options_page(scene, kDeviceFirstSetup ? OptionsPage::MenuMore : OptionsPage::MenuMaintenance) : ESP_OK;
    case OnboardingAction::ConfirmFactoryReset:
        return s_options_page == OptionsPage::ResetConfirm ? confirm_factory_reset(scene) : ESP_OK;
    case OnboardingAction::ConfirmRestart:
        if (s_options_page != OptionsPage::RestartConfirm) return ESP_OK;
        s_restart_error = LUNASHELL_power_manager_request_restart();
        return show_options_page(scene, s_restart_error == ESP_OK
            ? OptionsPage::RestartPending : OptionsPage::RestartConfirm);
    case OnboardingAction::CodexStatistics:
        s_widget_open_request = WidgetOpenRequest::Statistics;
        return ESP_OK;
    case OnboardingAction::AudioLevels:
        s_widget_open_request = WidgetOpenRequest::Audio;
        return ESP_OK;
    case OnboardingAction::QuickGuide:
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        s_first_run_guide_replay = false;
#endif
        return show_options_page(scene, OptionsPage::GuideButtons);
    case OnboardingAction::ReplayTutorial:
        if (!on_quick_guide() || s_options_page != OptionsPage::GuideThanks) return ESP_OK;
        s_first_run_guide_replay = s_first_run_guide;
        return navigate_guide_page(scene, OptionsPage::GuideButtons);
    default:
        return ESP_ERR_INVALID_ARG;
    }
}

// scene: Current route, never advanced on unconfirmed cancellation/cleanup.
// direction: Explicit previous/next intent, shared by tap and released swipe.
// from_footer: True for the captioned action, distinct from Options pagination.
// Exception: Returns the real persistence, snapshot, command or route error.
esp_err_t activate_onboarding_navigation(SceneFrame &scene, NavigationDirection direction, bool from_footer = false)
{
    if (s_timeout_cleanup.pending) {
        return ESP_OK;
    }
    if (on_quick_guide() && (!s_view.actions_visible || s_command_pending)) return ESP_OK;
    const bool page_forward = direction == NavigationDirection::Next && !from_footer && options_next_page_available();
    const bool back_hit = direction == NavigationDirection::Previous && previous_navigation_available();
    const bool action_hit = page_forward || (direction == NavigationDirection::Next && next_navigation_available());
    if (!back_hit && !action_hit) {
        return ESP_OK;
    }
    const bool cancel_hit = back_hit && s_view.action_id == OnboardingAction::Cancel;
    if ((action_hit || cancel_hit) && !s_view.actions_visible) {
        return ESP_OK;
    }
    const bool home_page_forward = s_home_wifi_flow && action_hit && !from_footer &&
        (s_route == Route::Install06 || (s_route == Route::Invitation05 && s_home_wifi_intro));
    const bool uses_captioned_action = (action_hit && !page_forward && !home_page_forward) || cancel_hit;
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire) ||
        (uses_captioned_action && !s_view.action.enabled)) {
        return ESP_OK;
    }
    ScenePresentation presentation;
    const esp_err_t presentation_error = prepare_scene_presentation(scene, presentation);
    if (presentation_error != ESP_OK || !presentation.content_visible) {
        return presentation_error;
    }
    if (is_codex_event_route(s_route)) {
        if (!back_hit || !s_view.actions_visible) {
            return ESP_OK;
        }
        event_presentation::Action back_action;
        back_action.id = event_presentation::ActionId::Back;
        back_action.enabled = s_event_plan.back;
        return activate_event_action(scene, back_action);
    }
    if (s_route == Route::Lost32) {
        if (back_hit && s_view.actions_visible) {
            bool changed = false;
            return present_local_companion(scene.text_elapsed_us, scene, changed);
        }
        if (action_hit && from_footer) {
            if (s_view.action_id == OnboardingAction::LocalWifi) {
                const auto error = open_wifi_setup_from_home(scene);
                return error == ESP_OK ? open_local_wifi(scene) : error;
            }
            s_codex_parent = Route::Lost32;
            return begin_codex_connection(scene, CodexConnectionIntent::Retry);
        }
        return ESP_OK;
    }
    if (back_hit && s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect) {
        s_first_run_intro = FirstRunIntro::Welcome;
        return enter_route(Route::Hello04, scene);
    }
    if (back_hit && s_home_wifi_pairing_direct && s_route == Route::Failed08 && !s_pairing_owned) {
        s_widget_open_request = WidgetOpenRequest::Home;
        return ESP_OK;
    }
    if (s_home_wifi_flow && s_route == Route::Invitation05) {
        if (back_hit && s_home_wifi_intro) {
            if (s_home_wifi_pairing_direct) {
                s_widget_open_request = WidgetOpenRequest::Home;
                return ESP_OK;
            }
            s_home_wifi_intro = false;
            return enter_route(Route::Invitation05, scene);
        }
        if (back_hit) {
            if (s_pairing_guide_return == Route::ConnectCodex12) {
                const auto error = show_codex_error(scene, s_codex_visible_error, s_codex_wifi_required);
                if (error == ESP_OK) {
                    s_home_wifi_flow = false;
                    s_pairing_guide_return = Route::None;
                }
                return error;
            }
            if (s_pairing_guide_return == Route::MakeItYours10 ||
                s_pairing_guide_return == Route::SetupMenu || s_pairing_guide_return == Route::Hello04 ||
                s_pairing_guide_return == Route::NetworkWait) {
                const auto error = enter_route(s_pairing_guide_return, scene);
                if (error == ESP_OK) {
                    s_home_wifi_flow = false;
                    s_home_wifi_pairing_direct = false;
                    s_pairing_guide_return = Route::None;
                }
                return error;
            }
            s_widget_open_request = WidgetOpenRequest::Home;
            return ESP_OK;
        }
        if (action_hit && s_home_wifi_intro) {
            LUNASHELL::ConnectivityObservation observation{};
            const auto error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
            return error == ESP_OK ? start_wifi_pairing(scene, observation.radios.pairing) : show_error(scene, error);
        }
    }
    if (s_home_wifi_flow && s_route == Route::Install06) {
        if (back_hit) {
            s_home_wifi_intro = true;
            return enter_route(Route::Invitation05, scene);
        }
        if (action_hit) {
            LUNASHELL::ConnectivityObservation observation{};
            const auto error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
            return error == ESP_OK ? start_wifi_pairing(scene, observation.radios.pairing) : show_error(scene, error);
        }
    }
    if (back_hit && s_route == Route::Install06) {
        return enter_route(Route::Invitation05, scene);
    }
    if (back_hit && kDeviceFirstSetup && s_route == Route::Invitation05) {
        return enter_route(s_pairing_guide_return, scene);
    }
    if (back_hit && s_route == Route::SetupMenu) {
        if (s_connections_from_options) {
            return enter_route(Route::MakeItYours10, scene);
        }
        if (kDeviceFirstSetup && (s_setup_return == Route::Hello04 || s_setup_return == Route::Invitation05)) {
            return enter_route(s_setup_return, scene);
        }
        if (kDeviceFirstSetup && s_setup_return == Route::Install06) {
            const auto error = open_installation_qr(scene);
            return error == ESP_OK ? ESP_OK : show_error(scene, error);
        }
        const bool return_to_companion = is_companion_route(s_setup_return) ||
            s_setup_return == Route::LookingForPc14;
        scene = {};
        reset_onboarding();
        if (return_to_companion) {
            request_saved_setup_startup();
        }
        return ESP_OK;
    }
    if (back_hit && s_route == Route::CodexReplace) {
        return enter_route(s_codex_parent, scene);
    }
    if (back_hit && s_route == Route::CodexChoice) {
        return s_first_run_guide ? navigate_guide_page(scene, s_codex_choice_guide_parent) :
            enter_route(Route::MakeItYours10, scene);
    }
    if (back_hit && s_route == Route::CodexForget) {
        return begin_codex_connection(scene, CodexConnectionIntent::Setup);
    }
    if (back_hit && (s_route == Route::ConnectCodex12 || s_route == Route::LookingForPc14 ||
                     s_route == Route::SetupComplete13)) {
        if (s_codex_owned && s_route != Route::SetupComplete13 &&
            (!s_codex_error_visible || !s_codex_error_allows_setup)) {
            return begin_codex_cleanup(scene, CodexCleanup::Cancel);
        }
        s_codex_owned = false;
        s_codex_error_visible = false;
        s_codex_retry_cleanup = CodexCleanup::None;
        return enter_route(s_codex_parent, scene);
    }
    if (action_hit && s_route == Route::CodexForgotten) {
        return enter_route(Route::SetupMenu, scene);
    }
    if (back_hit && s_route == Route::MakeItYours10) {
        if (s_options_page != OptionsPage::Menu) {
            s_preference_error = ESP_OK;
            if (s_options_page == OptionsPage::GuideButtons && s_first_run_guide) return ESP_OK;
            auto parent = options_parent_page(s_options_page);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (s_options_page == OptionsPage::GuideButtons && s_first_run_guide_replay)
                return show_options_page(scene, OptionsPage::SetupReset);
            if (s_options_page == OptionsPage::SynthVoice) parent = OptionsPage::Audio;
            if (s_options_page == OptionsPage::QuietHours) parent = OptionsPage::SoundOptions;
            if (s_options_page == OptionsPage::DisplayRings) parent = OptionsPage::CodyOptions;
            if (s_options_page == OptionsPage::Time) parent = OptionsPage::CodyOptions;
            if (onboarding_standalone_tutorial_active()) {
                const auto index = tutorial_index(s_options_page);
                if (!index || index >= kTutorialCount) return ESP_OK;
                parent = kTutorial[index - 1].page;
            }
#endif
#if !CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD && !CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (on_quick_guide() && parent == OptionsPage::GuideSofia) parent = OptionsPage::GuideTouch;
#endif
            if (parent == OptionsPage::None) return ESP_OK;
            return on_quick_guide() ? navigate_guide_page(scene, parent) : show_options_page(scene, parent);
        }
        if (kDeviceFirstSetup && !s_options_from_setup) {
            if (s_setup_return == Route::None || is_companion_route(s_setup_return)) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                s_widget_open_request = WidgetOpenRequest::Home;
#else
                s_widget_open_request = WidgetOpenRequest::ReturnFromOptions;
#endif
                return ESP_OK;
            }
            if (s_setup_return == Route::Install06) return open_installation_qr(scene);
            return enter_route(s_setup_return, scene);
        }
        return enter_route(Route::SetupMenu, scene);
    }
    if (action_hit && kDeviceFirstSetup && s_route == Route::Hello04) {
        if (s_first_run_intro == FirstRunIntro::Welcome) {
            s_first_run_intro = FirstRunIntro::Connect;
            return enter_route(Route::Hello04, scene);
        }
        return open_wifi_setup_from_home(scene);
    }
    if (action_hit && s_route == Route::Invitation05) {
        const auto error = open_installation_qr(scene);
        if (error != ESP_OK) {
            return show_error(scene, error);
        }
        return ESP_OK;
    }
    if (action_hit && s_route == Route::Online09) {
        bool changed = false;
        return finish_wifi_setup(scene, changed);
    }
    if (action_hit && s_route == Route::MakeItYours10) {
        if (from_footer && on_options_menu() && s_view.action_id == OnboardingAction::OpenAbout) {
            s_widget_open_request = WidgetOpenRequest::About;
            return ESP_OK;
        }
        if (on_quick_guide()) {
            if (from_footer) {
                if (!s_first_run_guide) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                    if (s_first_run_guide_replay) return show_options_page(scene, OptionsPage::SetupReset);
#endif
                    return show_options_page(scene, options_parent_page(OptionsPage::GuideButtons));
                }
                if (s_view.action_id == OnboardingAction::SkipTour) {
                    if (s_first_run_guide_replay) return show_options_page(scene, OptionsPage::GuideThanks);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                    return enqueue(Work::SaveTourStep, static_cast<uint32_t>(OnboardingTourStep::Completed));
#else
                    return enqueue(Work::SaveTourStep, static_cast<uint32_t>(OnboardingTourStep::Project));
#endif
                }
                s_guide_save_error = ESP_OK;
                return enqueue(Work::SaveTourStep, static_cast<uint32_t>(OnboardingTourStep::Completed));
            }
            if (!page_forward) return ESP_OK;
            const auto *page = options_page_definition(s_options_page);
            if (page == nullptr) return ESP_ERR_INVALID_STATE;
            auto next = page->next;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (onboarding_standalone_tutorial_active()) {
                const auto index = tutorial_index(s_options_page);
                if (index + 1 >= kTutorialCount) return ESP_OK;
                next = kTutorial[index + 1].page;
            }
#endif
#if !CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD && !CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (next == OptionsPage::GuideSofia) next = OptionsPage::GuideOffline;
#endif
            if (next != OptionsPage::None) return navigate_guide_page(scene, next);
            return ESP_OK; // The final page requires completion through the footer action.
        }
        if (from_footer && released_options_confirmation(s_view.action_id))
            return activate_options_action(scene, s_view.action_id, 233);
        if (on_maintenance_page() || s_preference_error != ESP_OK) return ESP_OK;
        if (page_forward) {
            const auto *page = options_page_definition(s_options_page);
            if (page == nullptr || page->next == OptionsPage::None) return ESP_ERR_INVALID_STATE;
            if (page->next == OptionsPage::Time) s_manual_network_time_error = ESP_OK;
            return show_options_page(scene, page->next);
        }
        if (on_options_menu() && !from_footer) return ESP_OK;
        if (s_view.action_id == OnboardingAction::MoreDisplay || s_view.action_id == OnboardingAction::MoreBehavior ||
            s_view.action_id == OnboardingAction::MoreBehaviorSettings || s_view.action_id == OnboardingAction::SynthOptions)
            return activate_options_action(scene, s_view.action_id, 233);
        if (!on_options_menu()) {
            return show_options_page(scene, OptionsPage::MenuMore);
        }
        if (s_options_from_setup) {
            return enter_route(Route::SetupMenu, scene);
        }
        return enter_route(kCodexIntegrationEnabled ? Route::CodexChoice : Route::SetupComplete13, scene);
    }
    if (action_hit && s_route == Route::ConnectCodex12) {
        if (s_view.action_id != OnboardingAction::Retry) {
            return ESP_OK;
        }
        if (s_codex_retry_cleanup == CodexCleanup::Cancel) return begin_codex_cleanup(scene, CodexCleanup::Cancel);
        if (s_codex_retry_cleanup == CodexCleanup::Forget) return enter_route(Route::CodexForget, scene);
        return begin_codex_connection(scene, s_codex_retry_intent);
    }
    if (action_hit && s_route == Route::SetupComplete13) {
        if (!kCodexIntegrationEnabled) {
            return choose_local_companion(scene);
        }
        return begin_codex_connection(scene, CodexConnectionIntent::Retry);
    }
    if (action_hit && s_route == Route::LookingForPc14) {
        if (s_first_run_guide) {
            if (!s_codex_owned) return navigate_guide_page(scene, OptionsPage::GuideThanks);
            s_codex_defer_after_cleanup = true;
            const auto error = begin_codex_cleanup(scene, CodexCleanup::Cancel);
            if (error != ESP_OK || s_codex_cleanup != CodexCleanup::Cancel) s_codex_defer_after_cleanup = false;
            return error;
        }
        return choose_local_companion(scene);
    }
    if (s_route == Route::Failed08 && s_first_run_wifi_result_pending) {
        bool changed = false;
        return finish_wifi_setup(scene, changed);
    }
    if (s_route == Route::Failed08 && s_local_failure &&
        (s_failed_work == Work::InstallQr || s_failed_work == Work::InstallQrApple)) {
        // The installation QR is local; no pairing session was started by this work.
        s_local_failure = false;
        return enter_route(Route::Invitation05, scene);
    }
    if (s_route == Route::Failed08 && s_local_failure && s_failed_work == Work::UseCompanion) {
        // A failed local write needs no BLE/Wi-Fi state and must never restart pairing.
        return s_first_run_offline_pending ? choose_first_run_offline(scene) : choose_local_companion(scene);
    }
    LUNASHELL::ConnectivityObservation observation;
    const esp_err_t observation_error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    if (observation_error != ESP_OK) {
        if (s_home_wifi_pairing_direct) return show_home_wifi_snapshot_error(scene, observation_error);
        return observation_error;
    }
    const auto &pairing = observation.radios.pairing;
    if (!pairing.data_valid || pairing.data_stale) {
        const auto error = pairing.last_error != ESP_OK ? pairing.last_error : ESP_ERR_INVALID_STATE;
        return s_home_wifi_pairing_direct ? show_home_wifi_snapshot_error(scene, error) : show_error(scene, error);
    }
    if (s_pairing_owned && pairing.attempt_id != s_attempt) {
        return show_error(scene, ESP_ERR_INVALID_STATE);
    }
    if (back_hit && s_home_wifi_pairing_direct && s_route == Route::Failed08) {
        const bool active_session = pairing.state == PairState::Starting ||
            pairing.state == PairState::ReadyToScan || pairing.state == PairState::Connecting ||
            pairing.state == PairState::Completing;
        const bool failed_cleanup = pairing.state == PairState::Failed && pairing.cleanup_error != ESP_OK;
        if (active_session || failed_cleanup || pairing.state == PairState::Cancelling) {
            s_home_wifi_exit_pending = true;
        } else if (pairing.cleanup_error == ESP_OK) {
            s_pairing_owned = false;
            s_widget_open_request = WidgetOpenRequest::Home;
            return ESP_OK;
        }
    }
    if (s_route == Route::Failed08) {
        if (s_local_failure && s_failed_work == Work::CompleteFirstBoot) {
            // Pairing already succeeded. Retry only the failed local write;
            // restarting an Online session would make the user pair again.
            if (!s_pairing_owned || pairing.state != PairState::Online) {
                return show_error(scene, ESP_ERR_INVALID_STATE);
            }
            s_local_failure = false;
            esp_err_t retry_error = enter_route(Route::Pairing07, scene);
            if (retry_error == ESP_OK) {
                retry_error = prepare_action(OnboardingAction::None, false);
            }
            if (retry_error == ESP_OK) {
                retry_error = show_pairing_progress(scene, "Saving setup");
            }
            if (retry_error == ESP_OK) {
                retry_error = enqueue(Work::CompleteFirstBoot, pairing.attempt_id);
            }
            if (retry_error != ESP_OK) {
                s_local_failure = true;
                s_failed_work = Work::CompleteFirstBoot;
                const esp_err_t display_error = show_error(scene, retry_error);
                if (display_error != ESP_OK) {
                    return display_error;
                }
                const esp_err_t action_error = prepare_action(OnboardingAction::Retry, true);
                return action_error == ESP_OK ? attach_content(scene) : action_error;
            }
            return ESP_OK;
        }
        const bool active_session = pairing.state == PairState::Starting ||
            pairing.state == PairState::ReadyToScan || pairing.state == PairState::Connecting ||
            pairing.state == PairState::Completing;
        const bool failed_cleanup = pairing.state == PairState::Failed && pairing.cleanup_error != ESP_OK;
        if (pairing.state == PairState::Cancelling) {
            const esp_err_t action_error = prepare_action(OnboardingAction::Retry, false);
            return action_error == ESP_OK ? attach_content(scene) : action_error;
        }
        if (active_session || failed_cleanup) {
            if (!s_pairing_owned) {
                return show_error(scene, ESP_ERR_INVALID_STATE);
            }
            // A retry from 08 is navigation intent. Close the owned session first.
            const esp_err_t cancel_error = enqueue(Work::Cancel, pairing.attempt_id);
            if (cancel_error != ESP_OK) {
                s_home_wifi_exit_pending = false;
                s_local_failure = true;
                s_failed_work = Work::Cancel;
                return show_error(scene, cancel_error);
            }
            s_local_failure = false;
            s_retry_to_invitation = true;
            s_cancel_to_install = true;
            const esp_err_t action_error = prepare_action(OnboardingAction::Retry, false);
            return action_error == ESP_OK ? attach_content(scene) : action_error;
        }
        if (pairing.cleanup_error != ESP_OK) {
            return show_error(scene, pairing.cleanup_error);
        }
        const bool clean_terminal = pairing.state == PairState::Idle ||
            pairing.state == PairState::Cancelled || pairing.state == PairState::Failed ||
            pairing.state == PairState::TimedOut || pairing.state == PairState::Online;
        if (!clean_terminal) {
            return show_error(scene, ESP_ERR_INVALID_STATE);
        }
        // Clean terminal attempts can be left in place. The next pairing action
        // selects START or RETRY from the canonical state.
        s_pairing_owned = false;
        s_cancel_to_install = false;
        s_retry_to_invitation = false;
        s_local_failure = false;
        s_session = 0;
        return s_home_wifi_pairing_direct && action_hit ? start_wifi_pairing(scene, pairing) :
            enter_route(Route::Invitation05, scene);
    }
    if (s_route == Route::Install06) {
        return start_wifi_pairing(scene, pairing);
    }
    if (back_hit && s_home_wifi_pairing_direct && s_route == Route::Pairing07) {
        if (!s_pairing_owned) {
            s_widget_open_request = WidgetOpenRequest::Home;
            return ESP_OK;
        }
        s_home_wifi_exit_pending = false;
    }
    s_cancel_to_install = true;
    const esp_err_t request_error = enqueue(Work::Cancel, pairing.attempt_id);
    if (request_error != ESP_OK) {
        s_home_wifi_exit_pending = false;
        return show_error(scene, request_error);
    }
    if (s_route == Route::Pairing07) {
        // Retire the session's secret immediately; navigation still awaits Cancelled.
        const esp_err_t action_error = prepare_action(OnboardingAction::Cancel, false);
        return action_error == ESP_OK ? show_pairing_progress(scene, "Closing pairing") : action_error;
    }
    const esp_err_t action_error = prepare_action(OnboardingAction::Cancel, false);
    return action_error == ESP_OK ? attach_content(scene) : action_error;
}

// scene: Current decision/menu frame, replaced only after an explicit choice.
// action: Typed action of the capsule that owns the acquired press.
// Exception: Returns backend admission, snapshot or route preparation failures.
esp_err_t activate_setup_choice(SceneFrame &scene, OnboardingAction action)
{
    ScenePresentation presentation{};
    esp_err_t error = prepare_scene_presentation(scene, presentation);
    if (error != ESP_OK || !presentation.content_visible || !s_view.actions_visible || s_timeout_cleanup.pending || s_command_pending ||
        s_work_busy.load(std::memory_order_acquire)) {
        return error;
    }
    if (s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect) {
        if (action == OnboardingAction::Later) return choose_first_run_offline(scene);
        if (action == OnboardingAction::NetworkSetup) return open_wifi_setup_from_home(scene);
    }
    if (s_home_wifi_flow && s_route == Route::Invitation05) {
        if (s_home_wifi_intro && (action == OnboardingAction::AppleApp || action == OnboardingAction::AndroidApp)) {
            s_home_wifi_apple = action == OnboardingAction::AppleApp;
            return open_installation_qr(scene);
        }
        if (action == OnboardingAction::LocalWifi) {
            return open_local_wifi(scene);
        }
        if (action == OnboardingAction::PairCody) {
            s_home_wifi_intro = true;
            return enter_route(Route::Invitation05, scene);
        }
    }
    const char *label = nullptr;
    error = action_label(action, label);
    if (error != ESP_OK) {
        return error;
    }
    ESP_LOGI(kTag, "Setup choice activated: %s", label != nullptr ? label : "None");
#if CONFIG_LUNASHELL_CODY_RELAY_PROBE
    if (s_route == Route::SetupMenu && action == OnboardingAction::CheckRelay) {
        s_relay_attempted = true;
        const auto admission_error = enqueue(Work::CheckRelay, 0);
        s_relay_result = {RelayProbeStage::Start, admission_error};
        const auto error = prepare_relay_footer();
        return error == ESP_OK ? attach_content(scene) : error;
    }
#endif
    if (s_home_wifi_flow && s_route == Route::Install06 &&
        (action == OnboardingAction::AndroidApp || action == OnboardingAction::AppleApp)) {
        const bool apple = action == OnboardingAction::AppleApp;
        if (apple == s_home_wifi_apple) return ESP_OK;
        s_home_wifi_apple = apple;
        return open_installation_qr(scene);
    }
    if (kDeviceFirstSetup && s_route == Route::Invitation05) {
        if (action == OnboardingAction::ShowQr) {
            error = open_installation_qr(scene);
            return error == ESP_OK ? ESP_OK : show_error(scene, error);
        }
        if (action == OnboardingAction::PairCody) {
            LUNASHELL::ConnectivityObservation observation{};
            error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
            return error == ESP_OK ? start_wifi_pairing(scene, observation.radios.pairing) : show_error(scene, error);
        }
    }
    if (action == OnboardingAction::KeepPairing && s_route == Route::CodexReplace) {
        return begin_codex_connection(scene, CodexConnectionIntent::Retry);
    }
    if (action == OnboardingAction::ReplacePairing && s_route == Route::CodexReplace) {
        return begin_codex_connection(scene, CodexConnectionIntent::ConfirmReplacement);
    }
    if (action == OnboardingAction::ForgetPairing && s_route == Route::CodexReplace) {
        return enter_route(Route::CodexForget, scene);
    }
    if (action == OnboardingAction::KeepSaved && s_route == Route::CodexForget) {
        return begin_codex_connection(scene, CodexConnectionIntent::Setup);
    }
    if (action == OnboardingAction::ConfirmForget && s_route == Route::CodexForget) {
        return begin_codex_cleanup(scene, CodexCleanup::Forget);
    }
    if (action == OnboardingAction::Options) {
        s_options_from_setup = true;
        return enter_route(Route::MakeItYours10, scene);
    }
    if (kDeviceFirstSetup && s_route == Route::NetworkWait &&
        (action == OnboardingAction::Later || action == OnboardingAction::NetworkSetup)) {
        if (onboarding_startup_active() && action == OnboardingAction::Later) {
            s_startup_pair_missing = false;
            s_codex_owned = false;
            return enter_route(Route::CompanionIdle16, scene);
        }
        if (action == OnboardingAction::Later) return enter_route(Route::Hello04, scene);
        error = open_wifi_setup_from_home(scene);
        if (error == ESP_OK) {
            s_startup_network_presented = false;
            s_codex_owned = false;
        }
        return error;
    }
    if (action == OnboardingAction::DeclineCodex && s_first_run_guide && s_route == Route::CodexChoice) {
        return navigate_guide_page(scene, OptionsPage::GuideThanks);
    }
    if (action == OnboardingAction::DeclineCodex || action == OnboardingAction::Later) {
        return choose_local_companion(scene);
    }
    if (action == OnboardingAction::NetworkSetup) {
        error = open_wifi_setup_from_home(scene);
        if (error == ESP_OK) s_codex_owned = false;
        return error;
    }
    if (action == OnboardingAction::AcceptCodex || action == OnboardingAction::ConnectCodex) {
        return begin_codex_connection(scene, CodexConnectionIntent::Setup);
    }
    ESP_LOGE(kTag, "Setup choice rejected: id=%u (%s)", to_index(action), esp_err_to_name(ESP_ERR_INVALID_ARG));
    return ESP_ERR_INVALID_ARG;
}

// point: Real logical coordinate, including contacts consumed by Debug controls.
// pressed: Actual contact state, not an inferred sensor value.
// pressed_edge: True only for the first pressed sample of the contact.
// inactivity_active_time_us: Awake route clock; only actual touch events refresh inactivity.
// Exception: Returns the original screen-activity clock error.
esp_err_t observe_onboarding_touch_activity(CODY2D::Point point, bool pressed,
                                            bool pressed_edge, int64_t inactivity_active_time_us)
{
    const bool moved_contact = pressed && s_activity_touch_pressed &&
        (point.x != s_activity_touch_point.x || point.y != s_activity_touch_point.y);
    const bool released_contact = !pressed && s_activity_touch_pressed;
    s_activity_touch_pressed = pressed;
    if (pressed) {
        s_activity_touch_point = point;
    }
    if (pressed_edge || moved_contact || released_contact) {
        return refresh_screen_activity(inactivity_active_time_us);
    }
    return ESP_OK;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// scene: Route whose controls have retired on the physical display.
// point, pressed, edge, rotation: Real logical touch samples for one contact in a stable orientation.
static esp_err_t handle_web_setup_touch(SceneFrame &scene, CODY2D::Point point, bool pressed,
                                       bool edge, uint16_t rotation)
{
    using Control = OpenAISetupControl;
    using Page = OpenAISetupPage;
    if (edge) {
        s_web_contact = s_web_retired_revision == s_web_view.revision
            ? openai_setup_control_at(s_web_view, point.x, point.y) : Control::None;
        s_swipe_start = point;
        s_swipe_rotation = rotation;
    }
    if (s_web_contact == Control::None) return ESP_OK;
    if (rotation != s_swipe_rotation || (pressed && (
        std::abs(point.x - s_swipe_start.x) > 12 || std::abs(point.y - s_swipe_start.y) > 12 ||
        openai_setup_control_at(s_web_view, point.x, point.y) != s_web_contact))) {
        s_web_contact = Control::None;
        return ESP_OK;
    }
    if (pressed) return ESP_OK;
    const auto action = s_web_contact;
    s_web_contact = Control::None;
    const auto page = s_web_view.page;
    if (s_command_pending && !(page == Page::Starting && action == Control::Back)) return ESP_OK;
    switch (action) {
    case Control::Back:
        return enter_route(Route::MakeItYours10, scene);
    case Control::Done: return enter_route(Route::MakeItYours10, scene);
    case Control::Details: return show_web_page(scene, Page::Connection);
    case Control::Scan: return show_web_page(scene, s_view.qr.side ? Page::Scan : Page::Connection);
    case Control::Wifi: {
        const auto error = open_wifi_setup_from_home(scene);
        if (error == ESP_OK) s_pairing_guide_return = Route::MakeItYours10;
        return error;
    }
    case Control::Retry: return start_web_setup(scene);
    case Control::Approve:
    case Control::Reject: {
        if (page != Page::Review || s_web_view.portal.state != OpenAISetupPortalState::AwaitingConfirmation ||
            !s_web_view.portal.session_id) return ESP_OK;
        const auto error = enqueue(action == Control::Approve ? Work::ConfirmOpenAISetup : Work::RejectOpenAISetup,
            0, s_web_view.portal.session_id);
        if (error == ESP_OK) {
            if (action == Control::Approve) return show_web_page(scene, Page::Saving);
            return ESP_OK; // Stop receipt must precede the Rejected page.
        }
        s_web_watch = false;
        s_web_view.portal.error = error;
        return show_web_page(scene, Page::Failed);
    }
    case Control::None: return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

// point: Logical acquired touch point on the visible color or pairing page.
// Returns one action using the same preset bounds as the renderer.
static MuseControl muse_control_at(CODY2D::Point point)
{
    if (UI::lateral_navigation_button(NavigationDirection::Previous).contains(point)) return MuseControl::Back;
    const auto inside = [point](CODY2D::Rect r) {
        return point.x >= r.x && point.x < r.x + r.width && point.y >= r.y && point.y < r.y + r.height;
    };
    if (s_muse_draft.step == MuseSetupStep::Color) {
        if (inside(kMuseNext)) return MuseControl::Next;
        for (size_t i = 0; i < std::size(kMusePresets); ++i) {
            if (inside(muse_preset_bounds(i)))
                return static_cast<MuseControl>(static_cast<size_t>(MuseControl::FirstPreset) + i);
        }
    }
    if (s_muse_draft.step == MuseSetupStep::Pairing) {
        if (inside(kMuseWifi)) return MuseControl::Wifi;
        if (inside(kMuseSkip)) return MuseControl::Skip;
    }
    return MuseControl::None;
}

// scene: Display-owned current setup page.
// point: Last genuinely pressed logical position; a release has no new coordinate.
// pressed: Acquired contact state.
// edge: A new contact, admitted only on the last presented content revision.
// rotation: Touch orientation must remain fixed through release.
// Exception: Preserves layout and worker errors with an actionable retry on persistence failure.
static esp_err_t handle_muse_setup_touch(SceneFrame &scene, CODY2D::Point point, bool pressed, bool edge,
                                         uint16_t rotation)
{
    if (s_command_pending || s_work_busy.load(std::memory_order_acquire) ||
        (edge && s_muse_retired_revision != s_muse_revision)) return ESP_OK;
    if (s_muse_draft.step == MuseSetupStep::Name) {
        TextEntryResult result = TextEntryResult::None;
        bool used = false;
        const auto error = handle_text_entry_touch(s_local_wifi.keyboard_touch, s_local_wifi.entry, point,
            pressed, edge, rotation, result, used);
        if (error != ESP_OK || result == TextEntryResult::None) return error;
        s_muse_hint = nullptr;
        if (result == TextEntryResult::Submit) {
            if (!valid_muse_name(s_local_wifi.entry.text)) return muse_setup_failure(scene, "Enter a name");
            std::memcpy(s_muse_draft.name, s_local_wifi.entry.text, s_local_wifi.entry.length + 1);
            if (!s_muse_editing) return queue_muse_setup(scene, MuseSetupStep::Color);
            s_muse_draft.step = MuseSetupStep::Color;
            return enter_route(Route::MuseSetup, scene);
        }
        if (result == TextEntryResult::Cancel) {
            bool closed = false;
            return close_onboarding_keyboard(scene, closed);
        }
        if (result == TextEntryResult::Full) s_muse_hint = "Name is full";
        return attach_muse_setup(scene);
    }

    if (edge) {
        s_muse_contact = muse_control_at(point);
        s_swipe_active = true;
        s_swipe_start = s_swipe_last = point;
        s_swipe_rotation = rotation;
    }
    if (!s_swipe_active) return ESP_OK;
    if (rotation != s_swipe_rotation) {
        s_swipe_active = false;
        s_muse_contact = MuseControl::None;
        return ESP_OK;
    }
    if (pressed) {
        s_swipe_last = point;
        if (muse_control_at(point) != s_muse_contact ||
            std::abs(point.x - s_swipe_start.x) > 12 || std::abs(point.y - s_swipe_start.y) > 12)
            s_muse_contact = MuseControl::None;
        return ESP_OK;
    }
    s_swipe_active = false;
    const int dx = s_swipe_last.x - s_swipe_start.x;
    const int dy = s_swipe_last.y - s_swipe_start.y;
    const auto control = dx >= 48 && dx * 2 > std::abs(dy) * 3 ? MuseControl::Back : s_muse_contact;
    s_muse_contact = MuseControl::None;
    if (control == MuseControl::None) return ESP_OK;
    s_muse_hint = nullptr;
    if (control >= MuseControl::FirstPreset) {
        const auto index = static_cast<size_t>(control) - static_cast<size_t>(MuseControl::FirstPreset);
        const auto preset = kMusePresets[index];
        auto &look = s_muse_draft.appearance;
        // The black-and-white preset keeps the last chromatic look in the stored profile.
        if (preset.monochrome) look.monochrome = true;
        else look = preset;
        return attach_muse_setup(scene);
    }
    switch (control) {
    case MuseControl::Next:
        return queue_muse_setup(scene, s_muse_editing ? MuseSetupStep::Complete : MuseSetupStep::Pairing);
    case MuseControl::Back:
        s_muse_draft.step = s_muse_draft.step == MuseSetupStep::Color ? MuseSetupStep::Name : MuseSetupStep::Color;
        return enter_route(Route::MuseSetup, scene);
    case MuseControl::Skip: case MuseControl::Wifi:
        return queue_muse_setup(scene, MuseSetupStep::Complete, control == MuseControl::Wifi);
    default: return ESP_OK;
    }
}
#endif

// scene: Current route; swipes use the exact same gated actions as the chevrons.
// point: Real logical coordinate from the existing touch acquisition owner.
// pressed: Actual contact state, not an inferred sensor value.
// pressed_edge: True only for the first pressed sample of the contact.
// rotation_degrees: Shared evaluated orientation, never a second sensor read.
// consumed: True for controls/list gestures and a recognized navigation release.
// Exception: Returns the real route, persistence, snapshot or action error.
esp_err_t handle_onboarding_touch(SceneFrame &scene, CODY2D::Point point,
                                  bool pressed, bool pressed_edge,
                                  uint16_t rotation_degrees, bool &consumed)
{
    consumed = false;
#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
    // Static inspection is read-only, even when the renderer shows Retry.
    if (s_studio_maintenance_inspection || s_studio_event_inspection ||
        s_studio_provisioning_debug_inspection) return ESP_ERR_NOT_SUPPORTED;
#endif
    if (s_local_wifi.page != LocalWifiPage::None) {
        return handle_local_wifi_touch(scene, point, pressed, pressed_edge, rotation_degrees, consumed);
    }
    if (s_route == Route::None) {
        return ESP_OK;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_route == Route::OpenAISetup) {
        consumed = true;
        return handle_web_setup_touch(scene, point, pressed, pressed_edge, rotation_degrees);
    }
    if (s_route == Route::MuseSetup) {
        consumed = true;
        return handle_muse_setup_touch(scene, point, pressed, pressed_edge, rotation_degrees);
    }
    if (onboarding_muse_greeting_active()) {
        consumed = true;
        if (pressed_edge) {
            // The display owner dispatches only fresh contacts after the first greeting frame retires.
            s_swipe_active = !s_command_pending && kMuseGreetingBounds.contains(point.x, point.y);
            s_swipe_start = point;
            s_swipe_rotation = rotation_degrees;
        }
        if (pressed && (std::abs(point.x - s_swipe_start.x) > 12 || std::abs(point.y - s_swipe_start.y) > 12 ||
            !kMuseGreetingBounds.contains(point.x, point.y))) s_swipe_active = false;
        if (rotation_degrees != s_swipe_rotation) s_swipe_active = false;
        if (!pressed && s_swipe_active) {
            s_swipe_active = false;
            return queue_muse_setup(scene, MuseSetupStep::Name);
        }
        return ESP_OK;
    }
#endif
    const bool guide_qr = on_quick_guide() && s_options_page == OptionsPage::GuideProject;
    if ((s_route == Route::Install06 || s_route == Route::Pairing07 ||
         guide_qr) && s_view.qr.side != 0) {
        consumed = true;
        if (pressed_edge) {
            s_swipe_moved = false;
            s_swipe_active = s_view.actions_visible && !s_command_pending;
            s_swipe_start = s_swipe_last = point;
            s_swipe_route = s_route;
            s_swipe_rotation = rotation_degrees;
        }
        if (s_swipe_route != s_route || s_swipe_rotation != rotation_degrees) s_swipe_active = false;
        if (pressed) {
            s_swipe_last = point;
            if (std::abs(point.x - s_swipe_start.x) > 12 || std::abs(point.y - s_swipe_start.y) > 12)
                s_swipe_moved = true;
        }
        if (!pressed && s_swipe_active) {
            s_swipe_active = false;
            const int dx = s_swipe_last.x - s_swipe_start.x;
            const int dy = s_swipe_last.y - s_swipe_start.y;
            const auto back = onboarding_navigation_button(NavigationDirection::Previous);
            const bool back_tapped = !s_swipe_moved && back.contains(s_swipe_start) && back.contains(s_swipe_last);
            if (back_tapped || (dx >= 48 && dx * 2 > std::abs(dy) * 3))
                return activate_onboarding_navigation(scene, NavigationDirection::Previous);
            if (guide_qr) {
                const auto next = onboarding_navigation_button(NavigationDirection::Next);
                const bool next_tapped = !s_swipe_moved && next.contains(s_swipe_start) && next.contains(s_swipe_last);
                if (next_tapped || (dx <= -48 && -dx * 2 > std::abs(dy) * 3))
                    return activate_onboarding_navigation(scene, NavigationDirection::Next);
            }
        }
        return ESP_OK;
    }
    if (s_route == Route::Hello04 && !kDeviceFirstSetup) {
        if (!s_hello_waits_for_touch) {
            return ESP_OK;
        }
        // Timeout Welcome is an escape back to choices. Do not start Wi-Fi on
        // the first pressed sample: act only after a complete stationary contact.
        consumed = true;
        if (pressed_edge) {
            s_swipe_active = can_open_setup_menu();
            s_swipe_start = point;
            s_swipe_rotation = rotation_degrees;
        }
        const int dx = point.x - s_swipe_start.x;
        const int dy = point.y - s_swipe_start.y;
        if (s_swipe_rotation != rotation_degrees || (pressed && dx * dx + dy * dy > 12 * 12)) {
            s_swipe_active = false;
        }
        if (!pressed && s_swipe_active) {
            s_swipe_active = false;
            return can_open_setup_menu() ? open_setup_menu(scene) : ESP_OK;
        }
        return ESP_OK;
    }
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
    if (s_route == Route::DebugText) {
        consumed = true;
        if (!pressed_edge) {
            return ESP_OK;
        }
        const LUNASHELL::WifiSnapshot *wifi = nullptr;
        if (kDeviceFirstSetup) {
            const auto error = LUNASHELL::DeviceSnapshotService::instance()
                .readHardwareStatus(s_connection_status);
            if (error != ESP_OK) { return error; }
            wifi = &s_connection_status.wifi;
        }
        const auto error = enter_route(Route::Online09, scene, wifi);
        if (error == ESP_OK) { s_pairing_debug_dismissed = true; }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        // The manager has already completed. Hold the Wi-Fi result until Continue.
        if (error == ESP_OK) s_pairing_owned = false;
#endif
        return error;
    }
#endif
    if (s_swipe_route != s_route || (s_swipe_active && s_swipe_rotation != rotation_degrees)) {
        s_swipe_active = false;
    }
    const bool tutorial = onboarding_standalone_tutorial_active();
    if (pressed_edge) {
        s_swipe_moved = false;
        s_options_tap_admitted = false;
        if (is_codex_event_route(s_route)) {
            ScenePresentation presentation;
            const esp_err_t presentation_error = prepare_scene_presentation(scene, presentation);
            if (presentation_error != ESP_OK) { return presentation_error; }
            if (!s_view.actions_visible || !presentation.content_visible) { return ESP_OK; }
            if (event_presentation::hit_back(s_event_plan, true, point.x, point.y)) {
                consumed = true;
                return activate_onboarding_navigation(scene, NavigationDirection::Previous);
            }
            // Rows and the review footer act only on release. A vertical drag
            // starting on a row must scroll instead of prematurely choosing it.
            s_swipe_active = point_in_rect({73, 196, 320, 228}, point);
            s_swipe_start = s_swipe_last = point;
            s_swipe_route = s_route;
            s_swipe_rotation = rotation_degrees;
            s_swipe_axis = GestureAxis::Undecided;
            consumed = s_swipe_active;
            return ESP_OK;
        }
        if (s_route == Route::MakeItYours10 && s_view.actions_visible && !s_command_pending) {
            for (uint8_t index = 0; index < s_view.preference_count; ++index) {
                if (FlatMenuRow::contains(s_view.preferences[index].control, point)) {
                    s_options_tap_admitted = true;
                    break;
                }
            }
        }
        const bool choice_route = s_route == Route::CodexChoice || s_route == Route::SetupMenu ||
            s_route == Route::NetworkWait || s_route == Route::CodexReplace || s_route == Route::CodexForget ||
            (s_route == Route::Hello04 && s_first_run_intro == FirstRunIntro::Connect) ||
            (kDeviceFirstSetup && s_route == Route::Invitation05) ||
            (s_home_wifi_flow && s_route == Route::Invitation05) ||
            (s_home_wifi_flow && s_route == Route::Install06);
        if (choice_route && s_view.actions_visible) {
            const auto action_hit = [&](const CODY2D::CapsuleControl &control) {
                return s_view.wifi_menu || s_view.platform_choices || s_view.action_icon_size != 0
                    ? control.enabled && point_in_rect(control.bounds, point)
                    : CODY2D::capsule_contains(control, point);
            };
            const bool primary_hit = s_view.action_visible && action_hit(s_view.action);
            const bool alternative_hit = s_view.alternative_id != OnboardingAction::None &&
                action_hit(s_view.alternative);
            const bool options_hit = s_view.options.caption.valid &&
                (s_view.options_id == OnboardingAction::CheckRelay ?
                    CODY2D::capsule_contains(s_view.options, point) : action_hit(s_view.options));
            if (primary_hit || alternative_hit || options_hit) {
                consumed = true;
                const CODY2D::CapsuleControl *control = &s_view.options;
                OnboardingAction action = s_view.options_id;
                const char *slot = "options";
                if (primary_hit) {
                    control = &s_view.action;
                    action = s_view.action_id;
                    slot = "primary";
                } else if (alternative_hit) {
                    control = &s_view.alternative;
                    action = s_view.alternative_id;
                    slot = "alternative";
                }
                ESP_LOGI(kTag, "Setup action pressed: x=%d y=%d slot=%s", point.x, point.y,
                    slot);
                return control->enabled ? activate_setup_choice(scene, action) : ESP_OK;
            }
        }
        const bool footer_hit = uses_footer_action() && s_view.actions_visible && s_view.action_visible &&
            CODY2D::capsule_contains(s_view.action, point);
        if (footer_hit && s_route == Route::MakeItYours10 &&
            (tutorial || released_options_confirmation(s_view.action_id))) {
            s_options_tap_admitted = true;
        } else if (footer_hit) {
            consumed = true;
            return activate_onboarding_navigation(scene, s_view.action_id == OnboardingAction::Cancel ?
                NavigationDirection::Previous : NavigationDirection::Next, true);
        }
        const bool back_hit = onboarding_navigation_button(NavigationDirection::Previous).contains(point);
        const bool next_hit = onboarding_navigation_button(NavigationDirection::Next).contains(point);
        if (back_hit || next_hit) {
            consumed = true;
            return activate_onboarding_navigation(scene,
                back_hit ? NavigationDirection::Previous : NavigationDirection::Next);
        }
        // Only an unmistakable horizontal release navigates on an ordinary setup page.
        s_swipe_active = tutorial ? s_view.actions_visible && !s_command_pending :
            s_options_tap_admitted || point_in_rect({73, 73, 320, 320}, point);
        s_swipe_start = point;
        s_swipe_last = point;
        s_swipe_route = s_route;
        s_swipe_rotation = rotation_degrees;
        s_swipe_axis = GestureAxis::Undecided;
    }
    if (pressed && s_swipe_active) {
        consumed = tutorial || s_options_tap_admitted;
        s_swipe_last = point;
        const int dx = std::abs(point.x - s_swipe_start.x);
        const int dy = std::abs(point.y - s_swipe_start.y);
        if (std::max(dx, dy) >= 12) { s_swipe_moved = true; }
        if (s_swipe_axis == GestureAxis::Undecided && std::max(dx, dy) >= 12) {
            if (dx * 2 > dy * 3) {
                s_swipe_axis = GestureAxis::Horizontal;
            } else if (dy * 2 > dx * 3) {
                s_swipe_axis = GestureAxis::Vertical;
            }
        }
    }
    if (!pressed && s_swipe_active) {
        s_swipe_active = false;
        const int dx = s_swipe_last.x - s_swipe_start.x;
        const int dy = s_swipe_last.y - s_swipe_start.y;
        if (is_codex_event_route(s_route)) {
            consumed = true;
            auto navigation = event_navigation();
            const event_presentation::Action *action = nullptr;
            const auto effect = event_presentation::release(s_event_plan, navigation, s_view.actions_visible,
                s_swipe_start.x, s_swipe_start.y, s_swipe_last.x, s_swipe_last.y, action);
            // An excursion followed by a return to the origin is still a drag.
            if (s_swipe_moved && std::abs(dx) < 12 && std::abs(dy) < 12) {
                return ESP_OK;
            }
            if (effect == event_presentation::Effect::Render) {
                if (s_event_origin == EventOrigin::Local) {
                    s_event_detail_page = navigation.detail_page;
                    return render_codex_event(scene, true);
                }
                retain_event_navigation(navigation, effect);
                return render_codex_event(scene, true);
            }
            return action != nullptr ? activate_event_action(scene, *action) : ESP_OK;
        }
        if (s_swipe_axis == GestureAxis::Horizontal && std::abs(dx) >= 48 &&
            std::abs(dx) * 2 > std::abs(dy) * 3) {
            consumed = true;
            return activate_onboarding_navigation(scene,
                dx < 0 ? NavigationDirection::Next : NavigationDirection::Previous,
                tutorial && dx < 0 && s_options_page == OptionsPage::GuideThanks);
        }
        if (tutorial) {
            consumed = true;
            if (s_swipe_moved || !s_view.actions_visible || s_command_pending) return ESP_OK;
            if (s_options_tap_admitted && !CODY2D::capsule_contains(s_view.action, s_swipe_last)) return ESP_OK;
            return activate_onboarding_navigation(scene, NavigationDirection::Next,
                s_options_tap_admitted || s_options_page == OptionsPage::GuideThanks);
        }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (on_quick_guide() && !s_swipe_moved && s_options_page != OptionsPage::GuideThanks &&
            s_view.actions_visible && !s_command_pending) {
            consumed = true;
            return activate_onboarding_navigation(scene, NavigationDirection::Next);
        }
#endif
        if (s_route == Route::MakeItYours10 && s_options_tap_admitted) {
            consumed = true;
            if (s_swipe_moved || !s_view.actions_visible || s_command_pending) {
                return ESP_OK;
            }
            // The BSP must observe the release before the worker may rotate panel and touch.
            if (released_options_confirmation(s_view.action_id) &&
                CODY2D::capsule_contains(s_view.action, s_swipe_start) &&
                CODY2D::capsule_contains(s_view.action, s_swipe_last)) {
                return activate_onboarding_navigation(scene, NavigationDirection::Next, true);
            }
            for (uint8_t index = 0; index < s_view.preference_count; ++index) {
                const auto &row = s_view.preferences[index];
                if (!FlatMenuRow::contains(row.control, s_swipe_start) ||
                    !FlatMenuRow::contains(row.control, s_swipe_last)) {
                    continue;
                }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                const bool increase = s_swipe_start.x >= 233;
                if (row.adjust[0].bounds.width) {
                    const auto &button = row.adjust[increase ? 1 : 0];
                    if (!button.enabled || !CODY2D::capsule_contains(button, s_swipe_start) ||
                        !CODY2D::capsule_contains(button, s_swipe_last)) return ESP_OK;
                }
#endif
                if (row.action != OnboardingAction::None)
                    return activate_options_action(scene, row.action, s_swipe_start.x);
                auto next_value = row.requested_value;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                if (is_audio_mix(row.identity)) {
                    const auto step = audio_mix_max(row.identity) == 3U ? 1U : 5U;
                    const auto value = row.presented.value;
                    next_value = increase ? std::min<uint32_t>(audio_mix_max(row.identity), value + step) :
                        std::max<uint32_t>(audio_mix_min(row.identity), value > step ? value - step : 0U);
                }
#endif
                esp_err_t error = enqueue_preference(row.identity, next_value);
                if (error != ESP_OK) {
                    s_preference_error = error;
                }
                error = prepare_options_content(scene);
                return error == ESP_OK ? attach_content(scene) : error;
            }
        }
    }
    return ESP_OK;
}

// strip: Valid caller-owned logical tile outside the content slot as well.
// first_row: Logical tile y origin, shared with scene rendering.
// first_column: Logical tile x origin, shared with hit testing.
// opacity: Temporary Next visibility on QR pages. Ordinary guide Next and all Back controls stay visible.
// background: Native RGB565 scene color.
// Exception: Returns the real surface or primitive drawing error.
esp_err_t draw_onboarding_navigation(CODY2D::Surface strip, uint16_t first_row,
                                    uint16_t first_column, uint8_t opacity, uint16_t background,
                                    [[maybe_unused]] const UI::WingPalette *wings)
{
    const auto draw = [&](NavigationDirection direction, uint8_t visibility) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        // Background work can defer a touch without changing the appearance of a visible wing.
        if (wings) return UI::draw_navigation_wing(UI::lateral_navigation_button(direction),
            strip, first_row, first_column, visibility, *wings);
#endif
        return UI::draw_navigation_button(onboarding_navigation_button(direction),
            strip, first_row, first_column, visibility, background);
    };
    esp_err_t error = ESP_OK;
    if (previous_control_visible()) {
        error = draw(NavigationDirection::Previous, 255);
    }
    if (error == ESP_OK && next_control_visible()) {
        error = draw(NavigationDirection::Next, onboarding_qr_visible() ? opacity : 255);
    }
    return error;
}

// No parameters. Both guides allow deliberate page turns without activating footer actions.
// Exception: None. Disabled when motion acquisition is unavailable in this build.
bool onboarding_uses_tilt_paging()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE && CONFIG_LUNASHELL_BUILD_ENABLE_IMU
    return s_route == Route::MakeItYours10 &&
        (s_options_page == OptionsPage::Menu || s_options_page == OptionsPage::MenuMore ||
         s_options_page == OptionsPage::VoiceMix || s_options_page == OptionsPage::EffectsMix ||
         s_options_page == OptionsPage::ListenFilters || onboarding_theme_grid_active() ||
         on_quick_guide());
#else
    return false;
#endif
}

bool onboarding_theme_grid_active()
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    return s_route == Route::MakeItYours10 &&
        (s_options_page == OptionsPage::ThemesFirst || s_options_page == OptionsPage::ThemesSecond);
#else
    return false;
#endif
}

// direction: Logical page turn after rotation and tilt direction mapping.
// Exception: None. Tilt may turn guide pages but never dismiss the guide.
bool onboarding_tilt_available(LateralNavigation direction)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE && CONFIG_LUNASHELL_BUILD_ENABLE_IMU
    if (onboarding_standalone_tutorial_active()) {
        const auto index = tutorial_index(s_options_page);
        if (!s_view.actions_visible || s_command_pending || s_guide_save_error != ESP_OK ||
            s_work_busy.load(std::memory_order_acquire) || index >= kTutorialCount) return false;
        return direction == LateralNavigation::Previous ? index > 0 :
            direction == LateralNavigation::Next && index + 1 < kTutorialCount;
    }
#endif
    if (on_quick_guide() && direction == LateralNavigation::Previous &&
        s_options_page == OptionsPage::GuideButtons) return false;
    return onboarding_uses_tilt_paging() && direction != LateralNavigation::None &&
        s_view.actions_visible && s_preference_error == ESP_OK &&
        onboarding_navigation_button(direction == LateralNavigation::Previous ?
            NavigationDirection::Previous : NavigationDirection::Next).enabled;
}

esp_err_t handle_onboarding_tilt(SceneFrame &scene, LateralNavigation direction)
{
    if (!onboarding_tilt_available(direction)) return ESP_OK;
    return activate_onboarding_navigation(scene, direction == LateralNavigation::Previous ?
        NavigationDirection::Previous : NavigationDirection::Next);
}

// point: Acquired logical coordinates within the same full targets we render.
// Exception: None. Route availability is checked by the caller.
LateralNavigation lateral_navigation_at(CODY2D::Point point)
{
    if (UI::lateral_navigation_button(NavigationDirection::Previous).contains(point)) {
        return LateralNavigation::Previous;
    }
    return UI::lateral_navigation_button(NavigationDirection::Next).contains(point)
        ? LateralNavigation::Next : LateralNavigation::None;
}

// point: Logical coordinates in the current scene, with no touch side effects.
// Exception: None. Hidden or disabled arrows do not claim the contact.
bool onboarding_lateral_control_at(CODY2D::Point point)
{
    if (is_codex_event_route(s_route)) {
        return event_presentation::hit_back(s_event_plan, s_view.actions_visible, point.x, point.y);
    }
    return onboarding_navigation_button(NavigationDirection::Previous).contains(point) ||
        onboarding_navigation_button(NavigationDirection::Next).contains(point);
}

} // namespace CODY
