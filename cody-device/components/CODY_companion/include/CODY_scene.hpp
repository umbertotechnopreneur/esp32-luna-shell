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

#include "CODY2D_text.hpp"
#if defined(CODY_DEVICE_UI_ONLY)
#include "CODY_rig.hpp" // Authored scene pose and placement value types.
#else
#include "CODY_dirty_plan.hpp"
#endif
#include "CODY_activity_overlay.hpp"
#include "CODY_title_style.hpp"

namespace LUNASHELL { enum class CodexCostBand : uint8_t; }

namespace CODY {

struct ActivityDescriptionState;
struct ActivityIdentityState;
struct CommandHintsState;
enum class ActivityIdentityKind : uint8_t;
enum class HomeTokenMetric : uint8_t;

// Explicit IDs do not change if authoring declarations are reordered.
enum class SceneId : uint16_t {
    AnimationDemo = 0, Greeting = 1, PairInvitation = 2, InstallApp = 3,
    ScanToPair = 4, Pairing = 5, PairingFailed = 6, Online = 7,
    DebugText = 9, MakeItYours = 10, Settings = 11, ConnectCodex = 12,
    SetupComplete = 13, LookingForPc = 14, Connected = 15,
    CodexChoice = 16, SetupMenu = 17, NetworkWait = 18,
    ProjectActive = 19, Working = 20, ResponseReady = 21, SessionPaused = 22,
    SessionEnded = 23, ConnectionLost = 24, CompanionIdle = 25, ActivityUnavailable = 26,
    PrPending = 27, ChecksRunning = 28, ChecksFailed = 29, CheckFailures = 30,
    DecisionNotice = 31, DecisionChoices = 32, DecisionConfirm = 33, DecisionWaiting = 34,
    ReplySent = 35, CodexNotice = 36, ApprovalOnPc = 37, EventUnavailable = 38,
};
enum class SceneElementId : uint8_t { Cloud, Title, Content };
enum class SceneIntroPhase : uint8_t { BitmapFadeOut, CloudFadeIn, Complete };

struct SceneIntroDefinition {
    uint16_t bitmap_fade_out_ms;
    uint16_t cloud_fade_in_ms;
};

struct SceneEntranceDefinition {
    Transform from{};
    uint16_t move_ms = 0;
    uint16_t text_delay_ms = 0;
};

struct SceneDefinition {
    SceneId id;
    const char *name;
#if !defined(CODY_DEVICE_UI_ONLY)
    Transform cloud;
    SceneIntroDefinition intro;
    Channels face;
#endif
    const CODY2D::MonoFont *font;
    CODY2D::TextSpan title;
    uint16_t title_top;
    uint16_t title_color;
#if !defined(CODY_DEVICE_UI_ONLY)
    uint16_t character_interval_ms;
#endif
    bool navigation_visible;
    bool readout_visible;
    bool title_visible = true;
#if !defined(CODY_DEVICE_UI_ONLY)
    SceneEntranceDefinition entrance{};
#endif
    uint16_t background_rgb565 = 0;
    // Zero inherits the configured timeout; positive values live only in this scene.
    uint32_t standby_override_seconds;

#if defined(CODY_DEVICE_UI_ONLY)
    // Consume the shared constexpr authoring table without retaining pose or animation data.
    constexpr SceneDefinition(SceneId scene_id, const char *scene_name, Transform, SceneIntroDefinition,
        Channels, const CODY2D::MonoFont *title_font, CODY2D::TextSpan title_text, uint16_t top,
        uint16_t color, uint16_t, bool show_navigation, bool show_readout, bool show_title,
        SceneEntranceDefinition, uint16_t background, uint32_t standby_seconds)
        : id(scene_id), name(scene_name), font(title_font), title(title_text), title_top(top),
          title_color(color), navigation_visible(show_navigation), readout_visible(show_readout),
          title_visible(show_title), background_rgb565(background), standby_override_seconds(standby_seconds)
    {}
#endif
};

// Optional caller-owned content, e.g. text, a button or a QR in a later scene.
// The callback borrows immutable state; it may neither allocate nor submit DMA.
struct SceneContent {
    SceneElementId id = SceneElementId::Content;
    DamageRect bounds{};
    // Optional caption above the title; it never shares the title or body raster slot.
    DamageRect leading_caption_bounds{};
    // Separate lower action slot: a broad card pair cannot borrow bottom-arc width.
    DamageRect bottom_action_bounds{};
    const void *state = nullptr;
    uint32_t revision = 0;
    DamageRect control_bounds[2]{};
    uint32_t control_revision = 0;
    // A drawn bottom action reserves the HUD area even when its action is disabled.
    bool bottom_action_visible = false;
    // Captured body/button prefix count; completed frames never read mutable route state.
    uint16_t visible_characters = 0;
    // Stable while a prefix types; replacing or scrolling text starts a new baseline.
    uint32_t text_generation = 0;
    // state: Immutable content owned by the caller through complete frame retirement.
    // strip: Borrowed tile clipped to this content slot; never submit a display transaction.
    // first_row: Logical y origin shared with cloud and title.
    // first_column: Logical x origin shared with cloud and title.
    esp_err_t (*draw_rows)(const void *state, CODY2D::Surface strip,
                          uint16_t first_row, uint16_t first_column) = nullptr;
    StyledTitle heading{};
    // Optional stable, non-overlapping horizontal bands. Their union's exact bounding
    // box is bounds for invalidation. The renderer admits pixels only within each band.
    const DamageRect *body_bands = nullptr;
    uint8_t body_band_count = 0;
};

// content: Prepared screen content with an optional heading.
// strip: Borrowed display tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// offset: Leading pixels hidden by the marquee viewport.
// Exception: Returns the original heading raster error.
inline esp_err_t draw_content_heading_rows(const SceneContent &content, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint16_t offset = 0)
{
    if (content.heading.scale == 0) return ESP_OK;
    return draw_styled_title_rows(content.heading, strip, first_row, first_column,
        content.heading.text.length, false, offset);
}

struct SceneFrame {
    const CommandHintsState *command_hints = nullptr;
    uint32_t command_hints_revision = 0;
    // Home retains semantic activity owners while dedicated native layers replace their legacy drawing.
    bool home_dashboard = false;
    const SceneDefinition *definition = nullptr;
    CODY2D::TextLine title{};
    SceneContent content{};
    uint16_t visible_characters = 0;
    uint32_t character_remainder_us = 0;
    SceneIntroPhase intro_phase = SceneIntroPhase::Complete;
    uint32_t intro_elapsed_us = 0;
    uint32_t entrance_elapsed_us = 0;
    // Retitling restarts text without replaying the cloud's entrance placement.
    uint64_t text_elapsed_us = 0;
    ActivityOverlayFrame activity_overlay{};
    // Stable route-owned description; its revision is captured independently of mutable storage.
    const ActivityDescriptionState *activity_description = nullptr;
    uint32_t activity_description_revision = 0;
    const ActivityIdentityState *activity_identity = nullptr;
    uint32_t activity_identity_revision = 0;
    HomeTokenMetric activity_token_metric{};
    uint64_t activity_identity_timer_seconds = 0;
    uint16_t activity_identity_offset = 0;
    uint8_t activity_identity_opacity = 0;
    ActivityIdentityKind activity_identity_kind{};
    LUNASHELL::CodexCostBand activity_cost_band{};
    bool activity_cost_visible = false;
    bool activity_identity_timer_visible = false;
    bool valid = false;
};

struct ScenePresentation {
    bool boot_bitmap_visible = false;
    uint8_t opacity = 255;
    bool content_visible = true;
};

// frame: Valid prepared scene whose intro uses only active animation time.
// presentation: Receives the selected layer, opacity and content gate on success.
esp_err_t prepare_scene_presentation(const SceneFrame &frame, ScenePresentation &presentation);

// identity: Named generic scene, not a table position; demo has its own existing route.
// definition: Receives an immutable flash-owned definition on success only.
esp_err_t find_scene(SceneId identity, const SceneDefinition *&definition);

// definition: Flash-owned cloud/expression/title layout retained by this frame.
// frame: Receives a fresh typewriter and prepared text only after validation succeeds.
esp_err_t begin_scene(const SceneDefinition &definition, SceneFrame &frame);

// frame: Prepared reusable layout; geometry and optional content stay owned by it.
// title: Immutable ASCII text retained until all frames referencing it retire.
esp_err_t set_scene_title(SceneFrame &frame, CODY2D::TextSpan title);

// frame: Prepared title and its authored scene.
bool scene_title_overflows(const SceneFrame &frame);

// frame: Scene carrying the title's active-time clock.
uint16_t scene_title_scroll_offset(const SceneFrame &frame);

// frame: Prepared scene retaining the absolute activity layer and its active clock.
// state: Authenticated activity or Hidden when unavailable, stale, disconnected or idle.
// Exception: Returns invalid scene or activity identity without changing the frame.
esp_err_t set_scene_activity_overlay(SceneFrame &frame, ActivityOverlayState state);

// frame: Serialized current scene receiving bounded identity visual keys for damage planning.
// identity: Stable route-owned native captions, or nullptr to clear the identity and timer.
// revision: Monotonic owner generation changed by new identity text, retained across view resets.
void capture_scene_activity_identity(SceneFrame &frame, const ActivityIdentityState *identity, uint32_t revision);

// frame: Current prepared scene; unchanged if the request is invalid.
// active_delta_us: Nonnegative animation time, excluding pause and standby intervals.
esp_err_t advance_scene(SceneFrame &frame, int64_t active_delta_us);

#if !defined(CODY_DEVICE_UI_ONLY)
// frame: Prepared scene whose entrance clock excludes pause and standby.
// transform: Receives the reusable animated placement before IMU/touch composition.
// Exception: Returns the real scene-state error; never substitutes a placement.
esp_err_t scene_cloud_transform(const SceneFrame &frame, Transform &transform);
#endif

// frame: Prepared scene with its authored delay and character cadence.
// length: Counted ASCII characters in this content line.
// preceding_characters: Title and preceding lines already in the teletype sequence.
uint16_t scene_content_characters(const SceneFrame &frame, uint16_t length,
                                 uint16_t preceding_characters);

// frame: Valid prepared scene whose content slot is updated after validation.
// content: Immutable body below the title, with separate optional leading caption and lower action.
// Exception: Rejects invalid or overlapping regions before replacing the frame.
esp_err_t set_scene_content(SceneFrame &frame, const SceneContent &content);

#if !defined(CODY_DEVICE_UI_ONLY)
// previous: Last completely displayed text/content state, not a partially written frame.
// current: Next prepared scene sharing the same stable scene identity.
// plan: Existing cloud damage; text/content changes are accumulated, never cleared.
esp_err_t plan_scene_damage(const SceneFrame &previous, const SceneFrame &current, DirtyPlan &plan);
#endif

// frame: Valid immutable text prefix and optional content for this frame.
// strip: Cloud-composited caller-owned RGB565 tile; this layer does not clear it.
// first_row: Logical tile y origin shared by all layers.
// first_column: Logical tile x origin shared by all layers.
// heading_offset: Marquee position for a heading owned by the scene's content.
esp_err_t draw_scene_rows(const SceneFrame &frame, CODY2D::Surface strip,
                          uint16_t first_row, uint16_t first_column, uint16_t heading_offset = 0, uint16_t accent = 0);

} // namespace CODY
