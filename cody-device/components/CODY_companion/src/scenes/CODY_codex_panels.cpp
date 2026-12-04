#include "CODY_codex_panels.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_screen_resources.hpp"
#include "CODY_title_style.hpp"
#include "CODY_flat_menu_row.hpp"
#include "CODY_menu_portrait.hpp"
#include "CODY_pixel_avatar.hpp"
#include "CODY_typography.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>

#include "CODY2D_controls.hpp"
#include "CODY2D_paths.hpp"
#include "CODY_home_dashboard.hpp"
#include "home_dashboard_fonts.hpp"
#include "scene_data.hpp"

namespace CODY {
namespace {

constexpr uint16_t kWhite = Theme::text_default;
constexpr uint16_t kMuted = Theme::text_muted;
constexpr uint16_t kAmber = Theme::status_warning_content;
constexpr uint16_t kMint = Theme::secondary_muted;
constexpr uint16_t kCyan = Theme::firmware_codex_panels_cyan;
constexpr uint16_t kRule = Theme::firmware_codex_panels_rule;
constexpr CODY2D::Rect kList{73, 155, 320, 234};
constexpr CODY2D::Rect kEmptyInboxPortrait{137, 135, 192, 192};
constexpr uint16_t kRowHeight = 78;
constexpr DamageRect kBounds{73, 73, 393, 415};

// source: Original canonical validity and owner error, already aged at acquisition.
bool current(const LUNASHELL::ComponentSnapshot &source)
{
    return source.data_valid && !source.data_stale && source.last_error == ESP_OK;
}

// view: Persistent glyph owner; borrowed text is static or retained by view.
// text: Bounded source caption.
// font: Immutable native font metrics.
// box: Logical text slot.
// color: Semantic RGB565 text color.
// center: Centers short text; long titles remain clipped to the safe column.
// offset: Horizontal position of the one scrolling preview.
// Exception: Returns the original native measurement or glyph error.
esp_err_t add_line(CodexPanelView &view, const char *text, const CODY2D::MonoFont &font,
    CODY2D::Rect box, uint16_t color, bool center = true, uint16_t offset = 0)
{
    if (text[0] == '\0') return ESP_OK;
    if (view.line_count >= view.lines.size() || font.height > box.height) return ESP_ERR_INVALID_SIZE;
    const CODY2D::TextSpan span{text, static_cast<uint16_t>(std::strlen(text))};
    if (view.line_count == 0) {
        view.lines[0].text = span;
        view.line_boxes[0] = box;
        ++view.line_count;
        return ESP_OK;
    }
    uint32_t width = 0;
    auto error = CODY2D::measure_text_width(font, span, width);
    if (error != ESP_OK) return error;
    auto window = span;
    int x = box.x;
    if (width > box.width) {
        int16_t origin_offset = 0;
        error = CODY2D::select_text_window(font, span, offset, box.width, window, origin_offset);
        if (error != ESP_OK) return error;
        x += origin_offset;
    } else if (center) {
        x += (box.width - width) / 2U;
    }
    error = CODY2D::prepare_text_line(font, window,
        {static_cast<int16_t>(x), static_cast<int16_t>(box.y + (box.height - font.height) / 2U)},
        color, view.lines[view.line_count]);
    if (error == ESP_OK) {
        view.line_boxes[view.line_count] = box;
        ++view.line_count;
    }
    return error;
}

// view: Display-owned line slots retained through frame retirement.
// text: Complete source caption; only its display projection is shortened.
// font: Immutable shared label face.
// box: Exact single-line viewport, separate from the full-row touch bounds.
// color: Semantic RGB565 ink.
// storage: Persistent display buffer receiving a measured ASCII ellipsis.
// capacity: Storage size including the terminator.
// Exception: Returns the original font/layout error or invalid size for exhausted slots.
esp_err_t add_short_line(CodexPanelView &view, const char *text, const CODY2D::MonoFont &font,
    CODY2D::Rect box, uint16_t color, char *storage, size_t capacity)
{
    if (view.line_count == 0 || view.line_count >= view.lines.size()) return ESP_ERR_INVALID_SIZE;
    const auto error = FlatMenuRow::prepare_label(font, text, box, color, storage, capacity,
        view.lines[view.line_count]);
    if (error == ESP_OK) {
        view.line_boxes[view.line_count] = box;
        ++view.line_count;
    }
    return error;
}

// view: Display-owned line slots; the caption borrows the retained detail storage.
// text: Complete shell caption, bounded before it reaches the presenter.
// font: Existing proportional secondary face for a dense command.
// Exception: Preserves native text errors or reports that the available caption rows were exhausted.
esp_err_t add_wrapped_shell_lines(CodexPanelView &view, CODY2D::TextSpan text, const CODY2D::MonoFont &font)
{
    // The terminal ends at y=234. All text stays inside the chord at the last admitted row.
    constexpr CODY2D::Rect block{87, 248, 292, 157};
    constexpr uint16_t line_gap = 4;
    for (uint16_t top = block.y; text.length > 0; top += font.height + line_gap) {
        if (top + font.height > block.y + block.height || view.line_count == view.lines.size())
            return ESP_ERR_INVALID_SIZE;

        CODY2D::TextSpan line{};
        int16_t origin_offset = 0;
        auto error = CODY2D::select_text_window(font, text, 0, block.width, line, origin_offset);
        if (error != ESP_OK) return error;
        uint32_t width = 0;
        error = CODY2D::measure_text_width(font, line, width);
        if (error != ESP_OK) return error;
        // The window admits an intersecting last glyph. Keep only complete glyphs.
        if (width > block.width) --line.length;
        if (line.length == 0) return ESP_ERR_INVALID_SIZE;
        if (line.length < text.length && text.characters[line.length] != ' ') {
            // Keep an argument intact on the next line when possible. Split a
            // token only if no complete word fits in this line's viewport.
            uint16_t word_end = line.length;
            while (word_end > 0 && text.characters[word_end - 1] != ' ') --word_end;
            if (word_end > 1) line.length = static_cast<uint16_t>(word_end - 1U);
        }
        auto &prepared = view.lines[view.line_count];
        error = CODY2D::prepare_text_line(font, line,
            {static_cast<int16_t>(block.x), static_cast<int16_t>(top)}, kCyan, prepared);
        if (error != ESP_OK) return error;
        view.line_boxes[view.line_count++] = {block.x, top, block.width, font.height};

        uint16_t consumed = line.length;
        while (consumed < text.length && text.characters[consumed] == ' ') ++consumed;
        text = {text.characters + consumed, static_cast<uint16_t>(text.length - consumed)};
    }
    return ESP_OK;
}

// view: Display-owned command and prepared line slots retained until retirement.
// label: Bounded printable shell caption from retained detail or status storage.
// inline_box: Single-line slot beside the terminal icon.
// Exception: Preserves font and geometry failures.
esp_err_t add_shell_caption(CodexPanelView &view, const char *label, CODY2D::Rect inline_box)
{
    const CODY2D::TextSpan span{label, static_cast<uint16_t>(std::strlen(label))};
    const auto &secondary = Typography::secondary();
    const CODY2D::MonoFont *const faces[]{&Typography::system(), &secondary};
    for (const auto *font : faces) {
        uint32_t width = 0;
        const auto error = CODY2D::measure_text_width(*font, span, width);
        if (error != ESP_OK) return error;
        if (width <= inline_box.width)
            return add_short_line(view, label, *font, inline_box, kCyan,
                view.activity_label, sizeof(view.activity_label));
    }
    const auto initial_count = view.line_count;
    const auto error = add_wrapped_shell_lines(view, span, secondary);
    if (error != ESP_ERR_INVALID_SIZE) return error;
    // Keep the existing abbreviated rendition if an arbitrary external label
    // exceeds the available rows. The admitted build command fits the block.
    view.line_count = initial_count;
    return add_short_line(view, label, secondary, inline_box, kCyan,
        view.activity_label, sizeof(view.activity_label));
}

// type: Declared semantic category, independent of origin and caption text.
CODY2D::ActionIcon notification_icon(NotificationType type)
{
    using Icon = CODY2D::ActionIcon;
    switch (type) {
    case NotificationType::Message:
    case NotificationType::Information: return Icon::PlanAccount;
    case NotificationType::Question:
    case NotificationType::Warning: return Icon::Clock;
    case NotificationType::Error: return Icon::Close;
    case NotificationType::Success: return Icon::Check;
    }
    return Icon::PlanAccount;
}

// type: Declared semantic category with its attention or result color.
uint16_t notification_color(NotificationType type)
{
    switch (type) {
    case NotificationType::Question:
    case NotificationType::Warning: return kAmber;
    case NotificationType::Error: return Theme::status_error;
    case NotificationType::Success:
    case NotificationType::Message: return kMint;
    case NotificationType::Information: return kCyan;
    }
    return kCyan;
}

// strip: Borrowed native tile.
// row: First logical row represented by the tile.
// column: First logical column represented by the tile.
// box: Logical rectangle clipped before any write.
// color: Native RGB565 fill.
// Exception: Returns the original fill error.
esp_err_t fill(CODY2D::Surface strip, uint16_t row, uint16_t column, CODY2D::Rect box, uint16_t color)
{
    const int left = std::max<int>(column, box.x);
    const int right = std::min<int>(column + strip.width, box.x + box.width);
    const int top = std::max<int>(row, box.y);
    const int bottom = std::min<int>(row + strip.height, box.y + box.height);
    if (left >= right || top >= bottom) return ESP_OK;
    return CODY2D::fill_rect(strip, {static_cast<uint16_t>(left - column), static_cast<uint16_t>(top - row),
        static_cast<uint16_t>(right - left), static_cast<uint16_t>(bottom - top)}, color);
}

struct Segment { CODY2D::Vec2 start; CODY2D::Vec2 end; };
constexpr Segment kShell[]{
    {{105, 191}, {160, 191}}, {{160, 191}, {160, 232}}, {{160, 232}, {105, 232}},
    {{105, 232}, {105, 191}}, {{115, 202}, {125, 211}}, {{125, 211}, {115, 220}}, {{132, 220}, {150, 220}},
};
constexpr Segment kWeb[]{
    {{126, 185}, {142, 190}}, {{142, 190}, {152, 201}}, {{152, 201}, {153, 211}},
    {{126, 185}, {109, 190}}, {{109, 190}, {100, 203}}, {{100, 203}, {100, 219}},
    {{100, 219}, {110, 231}}, {{110, 231}, {127, 236}}, {{127, 236}, {135, 233}},
    {{104, 200}, {149, 200}}, {{100, 218}, {125, 218}},
    {{126, 185}, {117, 199}}, {{117, 199}, {115, 219}}, {{115, 219}, {126, 235}},
    {{126, 185}, {135, 198}}, {{135, 198}, {138, 209}},
    {{135, 215}, {146, 210}}, {{146, 210}, {156, 216}}, {{156, 216}, {158, 227}},
    {{158, 227}, {151, 235}}, {{151, 235}, {140, 236}}, {{140, 236}, {132, 228}},
    {{132, 228}, {135, 215}}, {{155, 233}, {165, 243}},
};
constexpr Segment kEditing[]{
    {{107, 230}, {115, 214}}, {{115, 214}, {147, 185}}, {{147, 185}, {160, 198}},
    {{160, 198}, {130, 228}}, {{130, 228}, {107, 230}}, {{140, 193}, {153, 205}},
};
constexpr Segment kCompacting[]{
    {{101, 211}, {119, 211}}, {{111, 202}, {120, 211}}, {{120, 211}, {111, 220}},
    {{129, 196}, {149, 196}}, {{129, 211}, {149, 211}}, {{129, 226}, {149, 226}},
    {{178, 211}, {159, 211}}, {{168, 202}, {159, 211}}, {{159, 211}, {168, 220}},
};

// glyph: Semantic observed activity, separate from its caption.
// strip: Borrowed native tile.
// row: First logical row represented by the tile.
// column: First logical column represented by the tile.
// Exception: Returns the original path raster error.
esp_err_t draw_glyph(TurnGlyph glyph, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    if (glyph == TurnGlyph::None || row >= 247 || row + strip.height <= 180) return ESP_OK;
    if (glyph == TurnGlyph::Tool) {
        return CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Gear, {103, 185, 56, 56},
            kCyan, strip, row, column);
    }
    const Segment *segments = nullptr;
    size_t count = 0;
    switch (glyph) {
    case TurnGlyph::Shell: segments = kShell; count = std::size(kShell); break;
    case TurnGlyph::Web: segments = kWeb; count = std::size(kWeb); break;
    case TurnGlyph::Editing: segments = kEditing; count = std::size(kEditing); break;
    case TurnGlyph::Tool: return ESP_OK; // Rendered with the shared browser glyph above.
    case TurnGlyph::Compacting: segments = kCompacting; count = std::size(kCompacting); break;
    case TurnGlyph::None: return ESP_OK;
    }
    const auto color = glyph == TurnGlyph::Compacting ? kAmber : kCyan;
    for (size_t index = 0; index < count; ++index) {
        const auto error = CODY2D::stroke_rows(strip, row, segments[index].start, segments[index].end, 4, color, column);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

// state: Immutable prepared panel borrowed through frame retirement.
// strip: Borrowed native tile.
// row: First logical row represented by the tile.
// column: First logical column represented by the tile.
// Exception: Returns the first original native raster error.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const CodexPanelView *>(state);
    esp_err_t error = ESP_OK;
    if (view.kind != CodexPanelKind::Events || view.page.count > 0) {
        error = fill(strip, row, column, {80, 153, 303, 1}, kRule);
    }
    if (error == ESP_OK && view.kind == CodexPanelKind::Events) {
        if (view.inbox_confirmed_empty) {
            error = draw_pixel_avatar_rows(empty_inbox_cody(), kEmptyInboxPortrait, strip, row, column);
        }
        for (uint8_t index = 0; error == ESP_OK && index < view.page.count; ++index) {
            const auto y = static_cast<uint16_t>(kList.y + index * kRowHeight);
            const auto &entry = view.page.rows[index];
            const auto color = entry.current && !entry.read ? notification_color(entry.type) : kMuted;
            if (!entry.read) error = fill(strip, row, column, {78, static_cast<uint16_t>(y + 31), 4, 4}, color);
            if (error == ESP_OK) error = CODY2D::draw_action_icon_rows(notification_icon(entry.type),
                {86, static_cast<uint16_t>(y + 20), 26, 26},
                color, strip, row, column);
            if (error == ESP_OK) error = fill(strip, row, column, {80, static_cast<uint16_t>(y + 74), 303, 1}, kRule);
        }
        if (error == ESP_OK && view.page.count > 0 && view.page.total > view.page.count) {
            constexpr uint16_t track_height = 192;
            const auto thumb = static_cast<uint16_t>(std::max<unsigned>(8, track_height * view.page.count / view.page.total));
            const auto top = static_cast<uint16_t>(169 + (track_height - thumb) * view.page.offset /
                (view.page.total - view.page.count));
            error = fill(strip, row, column, {387, 169, 2, track_height}, kRule);
            if (error == ESP_OK) error = fill(strip, row, column, {387, top, 2, thumb}, kMuted);
        }
    } else if (error == ESP_OK) {
        error = draw_glyph(view.glyph, strip, row, column);
        if (error == ESP_OK && view.kind == CodexPanelKind::CurrentTurn) {
            error = draw_chat_title(view.chat_title, strip, row, column);
        }
    }
    for (uint8_t index = 0; error == ESP_OK && index < view.line_count; ++index) {
        const auto &line = view.lines[index];
        const auto &box = view.line_boxes[index];
        if (row >= box.y + box.height || row + strip.height <= box.y) continue;
        const int left = std::max<int>(column, box.x);
        const int right = std::min<int>(column + strip.width, box.x + box.width);
        if (left >= right) continue;
        auto clipped = strip;
        const size_t skip = left - column;
        clipped.pixels += skip;
        clipped.pixel_capacity -= skip;
        clipped.width = static_cast<uint16_t>(right - left);
        error = index == 0 ? ESP_OK :
            CODY2D::draw_text_rows(line, line.text.length, clipped, row, left);
    }
    return error;
}

// view: Prepared panel whose text storage remains stable until frame retirement.
// content: Receives the native damage and draw callback.
// Exception: Preserves native caption preparation errors.
esp_err_t attach(const CodexPanelView &view, SceneContent &content)
{
    ScreenHeader header{};
    header.title = view.lines[0].text;
    header.title_bounds = view.line_boxes[0];
    return ScreenContent::attach(content, kBounds, &view, view.revision, draw_rows, header);
}

// view: Persistent panel; borrows only its own storage or static captions.
// content: Receives the callback only after successful preparation.
// error: Original preparation result.
esp_err_t finish(CodexPanelView &view, SceneContent &content, esp_err_t error)
{
    if (error != ESP_OK) return error;
    if (view.revision == std::numeric_limits<uint32_t>::max()) return ESP_ERR_INVALID_STATE;
    ++view.revision;
    view.valid = true;
    return attach(view, content);
}

// left: Previous coherent local/remote display projection.
// right: New bounded page; origin, identity, state and source metadata matter.
// Exception: None; callers validate the bounded row count before comparison.
bool same_page(const NotificationListPage &left, const NotificationListPage &right)
{
    if (left.total != right.total || left.unread != right.unread || left.offset != right.offset ||
        left.count != right.count || left.revision != right.revision || left.dropped != right.dropped ||
        left.remote_current != right.remote_current || left.remote_retained != right.remote_retained ||
        left.local_error != right.local_error || left.remote_error != right.remote_error ||
        left.remote_pending != right.remote_pending ||
        left.action_error != right.action_error) return false;
    for (uint8_t index = 0; index < left.count; ++index) {
        const auto &a = left.rows[index];
        const auto &b = right.rows[index];
        if (!(a.key == b.key) || a.type != b.type || a.read != b.read || a.current != b.current ||
            std::strcmp(a.source, b.source) != 0 || std::strcmp(a.title, b.title) != 0) return false;
    }
    return true;
}

} // namespace

// view: Persistent panel and glyph owner.
// inbox: Coherent merged Notifications page with per-row origin and availability.
// now_us: Display clock; compact notification rows do not animate their captions.
// content: Receives the bounded Notifications render.
// Exception: Returns invalid bounds or the original font or geometry error.
esp_err_t prepare_codex_events(CodexPanelView &view, const NotificationListPage &inbox,
    int64_t now_us, SceneContent &content)
{
    (void)now_us;
    if (inbox.count > kNotificationPageSize || inbox.unread > inbox.total) return ESP_ERR_INVALID_SIZE;
    if (inbox.count > 0 && (inbox.offset >= inbox.total || inbox.count > inbox.total - inbox.offset))
        return ESP_ERR_INVALID_ARG;
    bool available = inbox.remote_current;
    for (uint8_t index = 0; index < inbox.count; ++index) available = available || inbox.rows[index].current;
    const bool retained = inbox.count > 0 || inbox.remote_retained;
    const bool confirmed_empty = inbox.count == 0 && inbox.total == 0 && inbox.dropped == 0 &&
        inbox.local_error == ESP_OK && inbox.action_error == ESP_OK && inbox.remote_error == ESP_OK &&
        inbox.remote_current && !inbox.remote_pending;
    char subtitle[sizeof(view.subtitle)]{};
    if (inbox.local_error != ESP_OK) std::strcpy(subtitle, "Local notices unavailable");
    else if (inbox.dropped > 0) std::snprintf(subtitle, sizeof(subtitle), "%u/%u unread; %lu dropped",
        unsigned(inbox.unread), unsigned(inbox.total), static_cast<unsigned long>(inbox.dropped));
    else if (confirmed_empty) std::strcpy(subtitle, "You're all caught up");
    else if (inbox.total == 0) std::strcpy(subtitle, "No local notices");
    else std::snprintf(subtitle, sizeof(subtitle), "%u unread / %u saved", unsigned(inbox.unread), unsigned(inbox.total));
    char remote_status[sizeof(view.notification_status)]{};
    if (inbox.action_error != ESP_OK) std::snprintf(remote_status, sizeof(remote_status), "Action failed 0x%08lX",
        static_cast<unsigned long>(inbox.action_error));
    else if (inbox.remote_error != ESP_OK) std::snprintf(remote_status, sizeof(remote_status), "PC error 0x%08lX",
        static_cast<unsigned long>(inbox.remote_error));
    else if (inbox.remote_pending) std::strcpy(remote_status, "Updating PC notices");
    else if (!inbox.remote_current) std::snprintf(remote_status, sizeof(remote_status), "%s",
        inbox.remote_retained ? "Saved PC notices - reconnect" : "PC notices unavailable");
    const bool unchanged = view.valid && view.kind == CodexPanelKind::Events &&
        view.inbox_current == available && view.inbox_retained == retained &&
        std::strcmp(view.subtitle, subtitle) == 0 &&
        std::strcmp(view.notification_status, remote_status) == 0 && same_page(view.page, inbox);
    if (unchanged) return attach(view, content);
    view.valid = false;
    view.kind = CodexPanelKind::Events;
    view.glyph = TurnGlyph::None;
    view.inbox_confirmed_empty = confirmed_empty;
    view.inbox_current = available;
    view.inbox_retained = retained;
    view.line_count = 0;
    view.page = inbox;
    std::snprintf(view.subtitle, sizeof(view.subtitle), "%s", subtitle);
    std::snprintf(view.notification_status, sizeof(view.notification_status), "%s", remote_status);
    auto error = add_line(view, ScreenText::kNotifications, SceneData::title_font, {73, 75, 320, 50}, kWhite);
    const bool empty = inbox.count == 0;
    const uint16_t subtitle_top = confirmed_empty ? 338 : empty ? 207 : 125;
    if (error == ESP_OK) error = add_line(view, view.subtitle, empty ? Typography::system() : Typography::secondary(),
        {73, subtitle_top, 320, 25}, empty ? kWhite : kMuted);
    for (uint8_t index = 0; error == ESP_OK && index < view.page.count; ++index) {
        const auto &entry = view.page.rows[index];
        const auto y = static_cast<uint16_t>(kList.y + index * kRowHeight);
        error = add_short_line(view, entry.title, Typography::system(),
            {121, static_cast<uint16_t>(y + 8), 255, 25}, entry.current && !entry.read ? kWhite : kMuted,
            view.notification_labels[index], sizeof(view.notification_labels[index]));
        if (error == ESP_OK) error = add_short_line(view, entry.source, Typography::secondary(),
            {121, static_cast<uint16_t>(y + 35), 255, 25}, kMuted,
            view.notification_titles[index], sizeof(view.notification_titles[index]));
    }
    // Keep the source status beside an empty inbox, or below the last touchable row.
    if (error == ESP_OK) error = add_line(view, view.notification_status, Typography::secondary(),
        empty ? CODY2D::Rect{73, 245, 320, 25} : CODY2D::Rect{99, 389, 268, 25}, kMuted);
    return finish(view, content, error);
}

// observation: Authenticated activity for the currently followed chat.
// now_us: Monotonic time for the device's link lease.
bool current_turn_has_data(const LUNASHELL::CodexTechnicalObservation &observation, int64_t now_us)
{
    using Phase = LUNASHELL::CodexActivityState;
    const auto &activity = observation.link.activity;
    return LUNASHELL::codex_presence::ready_current(observation.link, now_us) && current(activity) &&
        activity.state != Phase::None && activity.state != Phase::Unavailable && activity.chat_id[0] != '\0';
}

// view: Persistent panel and text owner.
// observation: Canonical read-only activity and technical source.
// now_us: Monotonic time used only for freshness and elapsed duration.
// content: Receives the bounded turn render.
// Exception: Returns the original font or geometry error.
esp_err_t prepare_current_turn(CodexPanelView &view, const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, SceneContent &content)
{
    return prepare_observed_turn(view, observation, now_us, content, current_turn_has_data(observation, now_us));
}

// view: Persistent panel and caption storage borrowed through frame retirement.
// observation: Canonical activity and technical source for the selected chat.
// now_us: Monotonic time for freshness and elapsed duration.
// content: Receives the prepared native turn view.
// live: Whether the caller has admitted fresh activity for this chat.
// Exception: Returns the original font or geometry error.
esp_err_t prepare_observed_turn(CodexPanelView &view, const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, SceneContent &content, bool live)
{
    const auto &activity = observation.link.activity;
    const auto &technical = observation.technical;
    const char *title = live ? codex_chat_title_caption(activity, now_us) : "Chat unavailable";
    const char *detail = "";
    const char *status = "Activity unavailable";
    char elapsed[12]{};
    TurnGlyph glyph = TurnGlyph::None;
    using Phase = LUNASHELL::CodexActivityState;
    using Compact = LUNASHELL::CodexCompactionState;
    const bool compacting = live && current(technical) && technical.compaction_valid &&
        technical.compaction == Compact::Active && technical.revision == activity.revision &&
        std::strcmp(technical.chat_id, activity.chat_id) == 0;
    if (compacting) {
        status = "Compacting";
        glyph = TurnGlyph::Compacting;
        if (technical.compaction_age_valid && technical.received_at_us > 0 && now_us >= technical.received_at_us) {
            const auto seconds = (technical.compaction_age_at_receive_us + now_us - technical.received_at_us) / 1000000U;
            std::snprintf(elapsed, sizeof(elapsed), "%02u:%02u", unsigned(seconds / 60U), unsigned(seconds % 60U));
        }
    } else if (live) {
        switch (activity.state) {
        case Phase::Running: status = "Shell"; glyph = TurnGlyph::Shell; break;
        case Phase::Editing: status = "Editing"; glyph = TurnGlyph::Editing; break;
        case Phase::Working:
            if (std::strcmp(activity.description, "Tool: Web lookup") == 0) {
                status = "Web search";
                glyph = TurnGlyph::Web;
            } else {
                status = std::strncmp(activity.description, "Tool: ", 6) == 0 ? "Using a tool" : "Working";
                if (std::strncmp(activity.description, "Tool: ", 6) == 0) glyph = TurnGlyph::Tool;
            }
            break;
        case Phase::ResponseReady: status = "Reply ready"; break;
        case Phase::Paused: status = "Waiting for you"; break;
        case Phase::Interrupted: status = "Interrupted"; break;
        case Phase::Ended: status = "Turn ended"; break;
        case Phase::None:
        case Phase::Active: status = "No turn in progress"; break;
        case Phase::Unavailable: break;
        }
        if (activity.state == Phase::Working || activity.state == Phase::Running || activity.state == Phase::Editing) {
            detail = activity.description;
        }
    }
    const bool same_view = view.valid && view.kind == CodexPanelKind::CurrentTurn;
    bool title_changed = false;
    auto error = prepare_chat_title(view.chat_title, title, live ? activity.chat_id : "", SceneData::body_font,
        now_us, !same_view, title_changed);
    if (error != ESP_OK) return error;
    if (same_view && !title_changed && view.glyph == glyph && std::strcmp(view.detail, detail) == 0 &&
        std::strcmp(view.elapsed, elapsed) == 0 && std::strcmp(view.status, status) == 0) {
        return attach(view, content);
    }
    view.valid = false;
    view.kind = CodexPanelKind::CurrentTurn;
    view.glyph = glyph;
    view.line_count = 0;
    std::snprintf(view.detail, sizeof(view.detail), "%s", detail);
    std::snprintf(view.status, sizeof(view.status), "%s", status);
    std::snprintf(view.elapsed, sizeof(view.elapsed), "%s", elapsed);
    const char *label = view.detail[0] != '\0' ? view.detail : view.status;
    if (std::strncmp(label, "Tool: ", 6) == 0 && label[6] != '\0') label += 6;
    error = add_line(view, ScreenText::kActivity, SceneData::title_font, {73, 83, 320, 46}, kWhite);
    const auto label_box = glyph == TurnGlyph::None ? CODY2D::Rect{73, 191, 320, 44}
        : CODY2D::Rect{185, 185, 195, static_cast<uint16_t>(compacting ? 25 : 50)};
    if (error == ESP_OK) {
        error = glyph == TurnGlyph::Shell ? add_shell_caption(view, label, label_box)
            : add_short_line(view, label, Typography::system(), label_box,
                compacting ? kAmber : kCyan, view.activity_label, sizeof(view.activity_label));
    }
    if (error == ESP_OK && compacting) {
        error = add_line(view, "context", Typography::system(), {185, 210, 195, 25}, kAmber);
        if (error == ESP_OK) error = add_line(view, view.elapsed, SceneData::title_font,
            {73, 257, 320, 46}, kWhite);
        if (error == ESP_OK && view.elapsed[0] != '\0') {
            error = add_line(view, "Elapsed", Typography::system(), {73, 306, 320, 27}, kMuted);
        }
    }
    return finish(view, content, error);
}

namespace {

struct CodyNowProjection {
    const char *status = "Activity unavailable";
    const char *action = "";
    CodyNowPose pose = CodyNowPose::Calm;
};

// observation: Canonical chat, activity, technical and transport observation.
// now_us: Receiver time used to admit only a brief, measured completion reaction.
// live: Whether the selected source admitted a current activity sample.
CodyNowProjection project_cody_now(const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, bool live)
{
    const auto &activity = observation.link.activity;
    const auto &technical = observation.technical;
    using Phase = LUNASHELL::CodexActivityState;
    using Compact = LUNASHELL::CodexCompactionState;
    if (!live) {
        if (LUNASHELL::codex_presence::ready_current(observation.link, now_us) &&
            LUNASHELL::codex_presence::is_open(observation.link.app_presence, now_us) &&
            activity.chat_id[0] == '\0') return {"No active chat"};
        return {"Codex unavailable", "", CodyNowPose::Disconnected};
    }
    const bool correlated = current(technical) && technical.compaction_valid &&
        technical.revision == activity.revision && std::strcmp(technical.chat_id, activity.chat_id) == 0;
    if (correlated && technical.compaction == Compact::Active) {
        return {"Compacting context", "", CodyNowPose::Compacting};
    }
    if (correlated && technical.compaction == Compact::Refreshed &&
        technical.compaction_age_valid && technical.received_at_us > 0 && now_us >= technical.received_at_us) {
        constexpr uint64_t kReactionUs = 3000000;
        const auto age = technical.compaction_age_at_receive_us;
        if (age < kReactionUs && static_cast<uint64_t>(now_us - technical.received_at_us) < kReactionUs - age) {
            return {"Context refreshed", technical.context_valid && !technical.context_stale
                ? "" : "Waiting for token counts", CodyNowPose::Refreshed};
        }
    }
    if (correlated && (technical.compaction == Compact::Orphaned || technical.compaction == Compact::Stale)) {
        return {"Compaction unconfirmed"};
    }
    if (correlated && technical.compaction == Compact::Interrupted) return {"Compaction interrupted"};
    switch (activity.state) {
    case Phase::Running:
        if (std::strstr(activity.description, ScreenText::kCodyBuildCommand) != nullptr)
            return {ScreenText::kBuildingCody, activity.description, CodyNowPose::Typing};
        return {"Running a command", activity.description, CodyNowPose::Typing};
    case Phase::Editing:
        return {"Editing", activity.description, CodyNowPose::Typing};
    case Phase::Working:
        if (std::strncmp(activity.description, "Tool: ", 6) == 0)
            return {"Using a tool", activity.description + 6, CodyNowPose::Thinking};
        return {"Thinking", activity.description, CodyNowPose::Thinking};
    case Phase::Paused: return {"Waiting for you"};
    case Phase::ResponseReady: return {"Reply ready"};
    case Phase::Interrupted: return {"Interrupted"};
    case Phase::Ended: return {"Turn ended"};
    case Phase::Active:
    case Phase::None: return {"Ready"};
    case Phase::Unavailable: return {};
    }
    return {};
}

// color: Native semantic theme entry; particle styles consume an RGB888 color.
constexpr uint32_t particle_rgb(uint16_t color)
{
    return (((color >> 11U) & 31U) * 255U / 31U << 16U) |
        (((color >> 5U) & 63U) * 255U / 63U << 8U) | ((color & 31U) * 255U / 31U);
}

// pose: Visual meaning derived solely from the current canonical activity.
// theme: Confirmed character theme.
MuseVisualStyle cody_now_style(CodyNowPose pose, uint8_t theme)
{
    MuseVisualStyle style{};
    style.character_theme = theme;
    style.pose_transition_seconds = 0;
    style.particles.custom_color = true;
    style.particles.color_rgb = particle_rgb(Theme::secondary_default);
    style.particles.count = 0;
    if (pose == CodyNowPose::Thinking || pose == CodyNowPose::Typing) {
        style.particles.count = pose == CodyNowPose::Thinking ? 4 : 3;
        style.particles.speed = 0.75f;
    } else if (pose == CodyNowPose::Compacting) {
        style.particles.color_rgb = particle_rgb(kAmber);
        style.particles.count = 11;
        style.particles.speed = 1.45f;
        style.particles.radius = 22.0f;
    } else if (pose == CodyNowPose::Refreshed) {
        style.emotion = MuseEmotion::Joy;
        style.particles.count = 3;
    } else if (pose == CodyNowPose::Disconnected) {
        style.emotion = MuseEmotion::Sadness;
    }
    return style;
}

// images: Validated packed thumbnails and count, borrowed through retirement.
// strip: Native RGB565 tile.
// row: First row in logical coordinates.
// column: First column in logical coordinates.
void draw_cody_now_images(const CodyNowImageBatch &images, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    using namespace ScreenLayout::CodyNow;
    const auto total_width = images.thumbnail_count * (kThumbnailSize + kThumbnailGap) - kThumbnailGap;
    const int first_x = (466 - total_width) / 2;
    const int top = std::max<int>(row, kThumbnailTop);
    const int bottom = std::min<int>(row + strip.height, kThumbnailTop + kThumbnailSize);
    for (uint8_t index = 0; index < images.thumbnail_count; ++index) {
        const int x = first_x + index * (kThumbnailSize + kThumbnailGap);
        const int left = std::max<int>(column, x);
        const int right = std::min<int>(column + strip.width, x + kThumbnailSize);
        for (int y = top; y < bottom; ++y) {
            auto *out = strip.pixels + (y - row) * strip.stride;
            const auto *source = images.thumbnails + (index * kThumbnailSize + y - kThumbnailTop) * kThumbnailSize;
            for (int pixel = left; pixel < right; ++pixel)
                out[pixel - column] = CODY2D::rgb565_native_to_stored(source[pixel - x], strip.byte_order);
        }
    }
}

// state: The prepared native Cody now content.
// strip: Borrowed native tile.
// row: Logical first row of the tile.
// column: Logical first column of the tile.
// Exception: Preserves the first native raster failure.
esp_err_t draw_cody_now(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    using namespace ScreenLayout::CodyNow;
    const auto &view = *static_cast<const CodyNowView *>(state);
    auto error = draw_pixel_avatar_rows(view.portrait, view.images.thumbnail_count != 0
        ? kPreviewPortrait : kPortrait, strip, row, column);
    if (error == ESP_OK) error = draw_chat_title(view.chat_title, strip, row, column);
    if (error == ESP_OK && view.images.thumbnail_count != 0) draw_cody_now_images(view.images, strip, row, column);
    if (error == ESP_OK && view.images.total != 0) {
        const auto y = view.images.thumbnail_count != 0 ? kImageStatus.y : kStatus.y;
        error = CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Image, {102, y, 24, 24},
            kCyan, strip, row, column);
    } else if (error == ESP_OK && view.pose == CodyNowPose::Typing && view.action.line.valid) {
        error = CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Terminal, {92, kAction.y, 22, 22},
            kCyan, strip, row, column);
    }
    if (error == ESP_OK && view.status_line.valid)
        error = CODY2D::draw_text_rows(view.status_line, view.status_line.text.length, strip, row, column);
    if (error == ESP_OK) error = draw_chat_caption(view.action.line, view.action_bounds, strip, row, column);
    if (error == ESP_OK && view.details_line.valid)
        error = CODY2D::draw_text_rows(view.details_line, view.details_line.text.length, strip, row, column);
    return error;
}

} // namespace

// Parameters and exception behavior are defined in CODY_codex_panels.hpp.
esp_err_t prepare_cody_now(CodyNowView &view, const LUNASHELL::CodexTechnicalObservation &observation,
    int64_t now_us, uint8_t character_theme, bool live, SceneContent &content, const CodyNowImageBatch *images)
{
    using namespace ScreenLayout::CodyNow;
    if (images != nullptr && (images->thumbnail_count > 3 || images->thumbnail_count > images->total ||
        (images->thumbnail_count != 0 && images->thumbnails == nullptr))) return ESP_ERR_INVALID_ARG;
    const CodyNowImageBatch batch = images != nullptr ? *images : CodyNowImageBatch{};
    char image_status[sizeof(view.status)]{};
    char image_detail[20]{};
    const auto &activity = observation.link.activity;
    auto state = project_cody_now(observation, now_us, live);
    if (batch.total != 0) {
        std::snprintf(image_status, sizeof(image_status), "Viewed %u image%s",
            static_cast<unsigned>(batch.total), batch.total == 1 ? "" : "s");
        state.status = image_status;
        if (batch.thumbnail_count != 0 && batch.total > batch.thumbnail_count) {
            std::snprintf(image_detail, sizeof(image_detail), "+%u more",
                static_cast<unsigned>(batch.total - batch.thumbnail_count));
        }
        state.action = image_detail;
        state.pose = CodyNowPose::Calm;
    }
    const bool details = live && batch.total == 0;
    const bool animating = state.pose == CodyNowPose::Thinking || state.pose == CodyNowPose::Typing ||
        state.pose == CodyNowPose::Compacting || state.pose == CodyNowPose::Refreshed;
    const auto frame = animating ? static_cast<uint32_t>(now_us / kCodyNowFrameUs) : 0U;
    const bool art_changed = !view.valid || view.pose != state.pose || view.character_theme != character_theme ||
        view.animation_frame != frame;
    const bool labels_changed = !view.valid || view.show_details != details || view.images.total != batch.total ||
        view.images.thumbnail_count != batch.thumbnail_count || std::strcmp(view.status, state.status) != 0 ||
        view.pose != state.pose;
    const bool images_changed = view.images.revision != batch.revision || view.images.thumbnails != batch.thumbnails;
    const char *title = live ? codex_chat_title_caption(activity, now_us) : "Activity from your PC";
    bool title_changed = false;
    auto error = prepare_chat_title(view.chat_title, title, live ? activity.chat_id : "", SceneData::body_font,
        now_us, !view.valid, title_changed);
    if (error != ESP_OK) return error;
    if (art_changed) {
        const auto style = cody_now_style(state.pose, character_theme);
        const auto pose = state.pose == CodyNowPose::Refreshed ? PixelAvatarPose::Reply :
            animating ? PixelAvatarPose::Thinking : PixelAvatarPose::Idle;
        const auto elapsed_ms = frame * static_cast<uint32_t>(kCodyNowFrameUs / 1000);
        if (compose_muse_frame(view.portrait, {pose, elapsed_ms, elapsed_ms, kPixelAvatarReactionMs, 0.0f,
            state.pose == CodyNowPose::Typing, style}) != PixelAvatarComposeStatus::Ok) return ESP_ERR_INVALID_STATE;
    }
    const bool previews = batch.thumbnail_count != 0;
    bool action_changed = false;
    if (state.action[0] != '\0') {
        view.action_bounds = previews ? kDetails : state.pose == CodyNowPose::Typing
            ? CODY2D::Rect{116, kAction.y, 259, kAction.height} : kAction;
        const bool reset = !view.valid || view.pose != state.pose || previews != (view.images.thumbnail_count != 0);
        error = prepare_chat_caption(view.action, state.action, live ? activity.chat_id : "", Typography::secondary(),
            view.action_bounds, kMuted, now_us, reset, action_changed);
        if (error != ESP_OK) return error;
    } else if (view.action.line.valid) {
        view.action.line.valid = false;
        action_changed = true;
    }
    if (labels_changed) {
        std::snprintf(view.status, sizeof(view.status), "%s", state.status);
        view.details_line = {};
        const auto tint = state.pose == CodyNowPose::Compacting ? kAmber : animating ? kMint : kWhite;
        error = UI::prepare_text(Typography::system(), view.status, previews ? kImageStatus : kStatus,
            tint, view.status_line, sizeof(view.status));
        if (error == ESP_OK && details)
            error = UI::prepare_text(Typography::system(), ScreenText::kActivityDetails, kDetails,
                kCyan, view.details_line, sizeof(ScreenText::kActivityDetails));
        if (error != ESP_OK) return error;
    }
    if (art_changed || labels_changed || images_changed || title_changed || action_changed) ++view.revision;
    view.valid = true;
    view.pose = state.pose;
    view.character_theme = character_theme;
    view.animation_frame = frame;
    view.animating = animating;
    view.show_details = details;
    view.images = batch;
    ScreenHeader header{};
    header.title = {ScreenText::kCodyNow, sizeof(ScreenText::kCodyNow) - 1U};
    header.title_bounds = kTitle;
    return ScreenContent::attach(content, {73, 77, 393, 414}, &view, view.revision, draw_cody_now, header);
}

// view: Last complete Cody now presentation.
// point: Logical touch coordinate admitted by the display owner.
bool cody_now_details_at(const CodyNowView &view, CODY2D::Point point)
{
    const auto &bounds = ScreenLayout::CodyNow::kDetails;
    return view.show_details && point.x >= bounds.x && point.x < bounds.x + bounds.width &&
        point.y >= bounds.y && point.y < bounds.y + bounds.height;
}

// point: Logical touch location on a retired Events page.
int codex_event_row_at(CODY2D::Point point)
{
    if (point.x < kList.x || point.x >= kList.x + kList.width ||
        point.y < kList.y || point.y >= kList.y + kList.height) return -1;
    return (point.y - kList.y) / kRowHeight;
}

} // namespace CODY
