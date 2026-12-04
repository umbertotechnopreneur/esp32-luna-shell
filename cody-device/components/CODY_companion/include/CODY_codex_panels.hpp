#pragma once

#include <array>
#include "CODY2D_controls.hpp"
#include "CODY_chat_title_view.hpp"
#include "CODY_muse_frame.hpp"
#include "CODY_notification_view.hpp"
#include "CODY_scene.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

enum class CodexPanelKind : uint8_t { Events = 0, CurrentTurn = 1 };
enum class TurnGlyph : uint8_t { None, Shell, Web, Editing, Tool, Compacting };

struct CodexPanelView {
    NotificationListPage page{};
    // Header, subtitle, remote-status footer and two captions per admitted row.
    std::array<CODY2D::TextLine, 3 + kNotificationPageSize * 2> lines{};
    std::array<CODY2D::Rect, 3 + kNotificationPageSize * 2> line_boxes{};
    ChatTitleView chat_title{};
    char notification_labels[kNotificationPageSize][64]{};
    char notification_titles[kNotificationPageSize][64]{};
    char activity_label[64]{};
    char subtitle[64]{};
    char notification_status[64]{};
    char detail[193]{};
    char status[32]{};
    char elapsed[12]{};
    uint32_t revision = 0;
    uint8_t line_count = 0;
    CodexPanelKind kind = CodexPanelKind::Events;
    TurnGlyph glyph = TurnGlyph::None;
    bool inbox_confirmed_empty = false;
    bool inbox_current = false;
    bool inbox_retained = false;
    bool valid = false;
};

// Explicit successful image results from one observed call. The producer retains
// up to three packed 56x56 native RGB565 previews through frame retirement.
struct CodyNowImageBatch {
    uint16_t total = 0;
    uint8_t thumbnail_count = 0;
    const uint16_t *thumbnails = nullptr;
    uint32_t revision = 0;
};

enum class CodyNowPose : uint8_t { Calm, Thinking, Typing, Compacting, Refreshed, Disconnected };

// Display-owned text, indexed artwork and stable state used to pace animation.
struct CodyNowView {
    ChatTitleView chat_title{};
    PixelAvatarFrame portrait{};
    CODY2D::TextLine status_line{};
    CODY2D::TextLine details_line{};
    ChatCaptionView<sizeof(LUNASHELL::CodexActivitySnapshot::description)> action{};
    CODY2D::Rect action_bounds{};
    char status[40]{};
    CodyNowImageBatch images{};
    uint32_t revision = 0;
    uint32_t animation_frame = 0;
    CodyNowPose pose = CodyNowPose::Calm;
    uint8_t character_theme = 0;
    bool show_details = false;
    bool animating = false;
    bool valid = false;
};
inline constexpr int64_t kCodyNowFrameUs = 100000;

// view: Persistent frame content and animation owned by the native renderer.
// observation: Canonical activity and technical projection for the same source.
// now_us: Current monotonic time used for freshness and the animation clock.
// character_theme: Confirmed native character palette selection.
// live: Whether receiver freshness and source identity have admitted the activity.
// content: Receives a bounded native raster callback.
// images: Optional structured results for that call, retained through frame retirement.
// Exception: Returns invalid image metadata or preserves the original native rendering failure.
esp_err_t prepare_cody_now(CodyNowView &view, const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, uint8_t character_theme, bool live, SceneContent &content,
    const CodyNowImageBatch *images = nullptr);

// view: Last completed Cody now presentation.
// point: Logical touch coordinate.
bool cody_now_details_at(const CodyNowView &view, CODY2D::Point point);

// view: Persistent panel and last prepared page, borrowed through frame retirement.
// inbox: Coherent merged projection of local and authenticated remote records.
// now_us: Display clock; compact rows do not animate their captions.
// content: Receives the display callback and its bounded damage.
// Exception: Returns invalid bounds or the original native text/geometry error.
esp_err_t prepare_codex_events(CodexPanelView &view, const NotificationListPage &inbox,
    int64_t now_us, SceneContent &content);

// observation: Authenticated activity for the currently followed chat.
// now_us: Monotonic time for the device's link lease.
bool current_turn_has_data(const LUNASHELL::CodexTechnicalObservation &observation, int64_t now_us);

// view: Persistent panel; text belongs to the display worker.
// observation: Coherent canonical activity and technical snapshots.
// now_us: Monotonic clock for title freshness and real elapsed compaction.
// content: Receives the display callback and its bounded damage.
// Exception: Returns the original native text or geometry error.
esp_err_t prepare_current_turn(CodexPanelView &view, const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, SceneContent &content);

// point: Logical touch location on a retired Events screen.
int codex_event_row_at(CODY2D::Point point);

// view: Retained native presenter.
// observation: Coherent source activity and technical metadata.
// now_us: Monotonic observation clock.
// content: Receives the native draw callback.
// current_source: Whether this source has current activity for its selected chat.
// Returns the native font or geometry error.
esp_err_t prepare_observed_turn(CodexPanelView &view, const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, SceneContent &content, bool current_source);

} // namespace CODY
