#pragma once
#include "CODY_theme_generated.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "CODY2D_text.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

inline constexpr CODY2D::Rect kChatTitleBounds{73, 129, 320, 25};

// Prepared windows borrow the full display-owned text through frame retirement.
template<std::size_t Capacity>
struct ChatCaptionView {
    char text[Capacity]{};
    char chat[sizeof(LUNASHELL::CodexActivitySnapshot::chat_id)]{};
    CODY2D::TextLine line{};
    int64_t started_at_us = 0;
    uint32_t width = 0;
    uint16_t offset = 0;
};

using ChatTitleView = ChatCaptionView<sizeof(LUNASHELL::CodexActivitySnapshot::title)>;
static_assert(sizeof(ChatTitleView) <= 416, "Chat title storage belongs to the view, outside the frame stack");

// view: Display-owned caption and scroll state.
// text: Complete printable caption.
// chat: Opaque identity used only to restart the window after a chat switch.
// font: Immutable native glyphs.
// bounds: Caption slot, including its clipping edges.
// color: Native ink color.
// now_us: Monotonic display time.
// reset: True on view entry or when the slot or font changes.
// changed: Receives whether repainting is necessary.
// Exception: Returns native text measurement and layout failures.
template<std::size_t Capacity>
inline esp_err_t prepare_chat_caption(ChatCaptionView<Capacity> &view, const char *text, const char *chat,
    const CODY2D::MonoFont &font, CODY2D::Rect bounds, uint16_t color, int64_t now_us, bool reset, bool &changed)
{
    const auto length = std::strlen(text);
    const auto chat_length = std::strlen(chat);
    if (length == 0 || length >= Capacity || chat_length >= sizeof(view.chat) ||
        bounds.width == 0 || font.height > bounds.height) return ESP_ERR_INVALID_SIZE;
    const bool new_caption = reset || !view.line.valid || std::strcmp(view.text, text) != 0 ||
        std::strcmp(view.chat, chat) != 0;
    if (new_caption) {
        const auto error = CODY2D::measure_text_width(font, {text, static_cast<uint16_t>(length)}, view.width);
        if (error != ESP_OK) return error;
        std::memcpy(view.text, text, length + 1U);
        std::memcpy(view.chat, chat, chat_length + 1U);
        view.started_at_us = now_us;
    }
    uint16_t offset = 0;
    if (view.width > bounds.width) {
        constexpr int64_t step_us = 16000;
        constexpr int64_t start_hold_us = 1200000;
        constexpr int64_t end_hold_us = 1600000;
        const int64_t travel = view.width - bounds.width;
        const int64_t cycle = start_hold_us + travel * step_us + end_hold_us;
        const auto elapsed = std::max<int64_t>(0, now_us - view.started_at_us) % cycle;
        offset = static_cast<uint16_t>(std::clamp<int64_t>((elapsed - start_hold_us) / step_us, 0, travel));
    }
    changed = new_caption || offset != view.offset;
    if (!changed) return ESP_OK;
    view.line.valid = false;
    view.offset = offset;
    CODY2D::TextSpan span{view.text, static_cast<uint16_t>(length)};
    int16_t x = bounds.x;
    if (view.width > bounds.width) {
        CODY2D::TextSpan window{};
        int16_t origin = 0;
        const auto error = CODY2D::select_text_window(font, span, offset, bounds.width, window, origin);
        if (error != ESP_OK) return error;
        span = window;
        x += origin;
    } else {
        x += (bounds.width - view.width) / 2U;
    }
    return CODY2D::prepare_text_line(font, span,
        {x, static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2U)}, color, view.line);
}

// view: Persistent heading and chat identity.
// title: Complete canonical title or its availability caption.
// chat: Opaque chat identity.
// font: Native heading font.
// now_us: Monotonic display clock.
// reset: True on view entry.
// changed: Receives whether the title needs repainting.
// Exception: Propagates caption preparation errors.
inline esp_err_t prepare_chat_title(ChatTitleView &view, const char *title, const char *chat,
    const CODY2D::MonoFont &font, int64_t now_us, bool reset, bool &changed)
{
    return prepare_chat_caption(view, title, chat, font, kChatTitleBounds, Theme::accent_cyan, now_us, reset, changed);
}

// line: Prepared window borrowing display-owned text through frame retirement.
// box: Same clipped slot used to prepare the line.
// strip: Borrowed native tile with original stride and byte order.
// row: First logical row.
// column: First logical column.
// Exception: Returns the native text raster error.
inline esp_err_t draw_chat_caption(const CODY2D::TextLine &line, CODY2D::Rect box, CODY2D::Surface strip,
    uint16_t row, uint16_t column)
{
    const auto left = std::max<int>(column, box.x);
    const auto right = std::min<int>(column + strip.width, box.x + box.width);
    if (!line.valid || row >= box.y + box.height || row + strip.height <= box.y || left >= right) return ESP_OK;
    const size_t skip = left - column;
    strip.pixels += skip;
    strip.pixel_capacity -= skip;
    strip.width = static_cast<uint16_t>(right - left);
    return CODY2D::draw_text_rows(line, line.text.length, strip, row, left);
}

// view: Prepared chat title.
// strip: Borrowed native tile.
// row: First logical tile row.
// column: First logical tile column.
// Exception: Propagates native text raster errors.
inline esp_err_t draw_chat_title(const ChatTitleView &view, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    return draw_chat_caption(view.line, kChatTitleBounds, strip, row, column);
}

} // namespace CODY
