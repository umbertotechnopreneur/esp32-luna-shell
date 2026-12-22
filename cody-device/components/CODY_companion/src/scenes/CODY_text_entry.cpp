#include "CODY_text_entry.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_ui_navigation.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace CODY {
namespace {

using CODY2D::Rect;
using CODY2D::TextSpan;

enum Key : uint8_t { Page = 13, Back, Case, Numbers, Symbols, Delete, Submit };
static_assert(Submit + 1 == kTextEntryKeyCount);
constexpr const char *kLower[] = {"abcdefghijklm", "nopqrstuvwxyz"};
constexpr const char *kUpper[] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ"};
constexpr const char *kSymbols[] = {"!@#$%&*?-_.+", "()/[]{}<>=,;", "\"':\\^\x60~| "};
constexpr char kDigits[] = "1234567890";
constexpr Rect kField{80, 94, 306, 51};
constexpr uint16_t kFieldTextX = 96;
constexpr uint16_t kTextWidth = 270;
// Each band itself fits inside the circular display, including its corners.
constexpr DamageRect kBodyBands[] = {{80, 60, 386, 145}, {27, 151, 438, 319},
    {49, 326, 416, 368}, {133, 380, 333, 431}};

// entry: Display-owned mode and page to check before indexing immutable key maps.
// Exception: None. Unknown modes or pages are rejected by the caller.
bool valid_page(const TextEntry &entry)
{
    switch (entry.mode) {
    case TextEntryMode::Letters: return entry.page < 2;
    case TextEntryMode::Numbers: return entry.page == 0;
    case TextEntryMode::Symbols: return entry.page < 3;
    }
    return false;
}

// entry: Active mode, case and page, changed only by the keyboard owner.
// Exception: None. Returned character bytes have static lifetime.
const char *characters(const TextEntry &entry)
{
    switch (entry.mode) {
    case TextEntryMode::Letters: return entry.uppercase ? kUpper[entry.page] : kLower[entry.page];
    case TextEntryMode::Numbers: return kDigits;
    case TextEntryMode::Symbols: return kSymbols[entry.page];
    }
    return "";
}

// x: Nonnegative logical left edge.
// y: Nonnegative logical top edge.
// width: Horizontal extent in pixels.
// height: Vertical extent in pixels.
// Exception: None. Callers keep geometry within the panel.
constexpr Rect box(int x, int y, int width, int height)
{
    return {static_cast<uint16_t>(x), static_cast<uint16_t>(y),
        static_cast<uint16_t>(width), static_cast<uint16_t>(height)};
}

// A key has exactly one shape for rendering and touch. Absent character cells have no hit area.
// entry: Current mode and page determine the visible cells.
// key: Stable character or action index.
// Exception: None. Inactive cells return empty bounds.
Rect key_bounds(const TextEntry &entry, uint8_t key)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    // BOOT owns Back for every editor. Split the complete lower chord into four equal keys.
    if (key == Back) return {};
    if (key >= Case && key <= Delete) {
        constexpr int left = 50, width = 87, gap = 6;
        static_assert(2 * left + 4 * width + 3 * gap == 466);
        return box(left + (width + gap) * (key - Case), 326, width, 42);
    }
#endif
    switch (key) {
    case Back:    return {49, 326, 72, 42};
    case Case:    return {127, 326, 70, 42};
    case Numbers: return {200, 326, 62, 42};
    case Symbols: return {265, 326, 64, 42};
    case Delete:  return {335, 326, 81, 42};
    case Submit:  return {133, 380, 200, 51};
    case Page:    return entry.mode == TextEntryMode::Numbers ? Rect{} : Rect{355, 255, 77, 47};
    }
    if (key >= std::strlen(characters(entry))) return {};
    if (entry.mode == TextEntryMode::Numbers) {
        if (key == 9) return {177, 280, 111, 39};
        return box(60 + 117 * (key % 3), 151 + 43 * (key / 3), 111, 39);
    }
    if (entry.mode == TextEntryMode::Letters) {
        if (key < 5) return box(27 + 83 * key, 151, 79, 47);
        if (key < 9) return box(51 + 92 * (key - 5), 203, 88, 47);
        return box(39 + 79 * (key - 9), 255, 75, 47);
    }
    if (key < 8) return box(51 + 92 * (key % 4), 151 + 52 * (key / 4), 88, 47);
    return box(39 + 79 * (key - 8), 255, 75, 47);
}

// key: Character or action index whose hit shape matches its visual corners.
// Exception: None.
uint16_t radius(uint8_t key)
{
    return key == Submit ? UI::kKeyboardActionRadius : 11;
}

// bounds: Existing Back key slot in the keyboard action row.
// Exception: None. The compact variant preserves the full key target.
UI::NavigationButton keyboard_back_button(Rect bounds)
{
    return {bounds, UI::NavigationDirection::Previous, true, radius(Back)};
}

// entry: Active keyboard page.
// point: Display-oriented touch coordinate.
// Exception: None. Returns -1 for a gap or hidden key.
int key_at(const TextEntry &entry, CODY2D::Point point)
{
    for (uint8_t key = 0; key < kTextEntryKeyCount; ++key) {
        const auto bounds = key_bounds(entry, key);
        if (bounds.width == 0) continue;
        if (key == Back) {
            if (keyboard_back_button(bounds).contains(point)) return key;
            continue;
        }
        CODY2D::CapsuleControl control{bounds};
        control.corner_radius = radius(key);
        if (CODY2D::capsule_contains(control, point)) return key;
    }
    return -1;
}

// label: NUL-terminated static or frame-owned caption.
// Exception: None. Returns a borrowed view.
TextSpan span(const char *label)
{
    return {label, static_cast<uint16_t>(std::strlen(label))};
}

// entry: Active keyboard page.
// key: Visible character or action index.
// submit_label: Action text retained for the frame.
// Exception: None. Delete uses an icon.
TextSpan key_label(const TextEntry &entry, uint8_t key, const char *submit_label)
{
    switch (key) {
    case Page:
        if (entry.mode == TextEntryMode::Symbols) {
            constexpr const char *next[] = {"2/3 >", "3/3 >", "1/3 >"};
            return span(next[entry.page]);
        }
        if (entry.uppercase) return span(entry.page == 0 ? "N-Z >" : "A-M >");
        return span(entry.page == 0 ? "n-z >" : "a-m >");
    case Back: return {};
    case Case: return span(entry.mode == TextEntryMode::Letters && entry.uppercase ? "abc" : "ABC");
    case Numbers: return span("123");
    case Symbols: return span("Sym");
    case Delete: return {};
    case Submit: return span(submit_label);
    }
    const char *character = characters(entry) + key;
    return *character == ' ' ? span("Space") : TextSpan{character, 1};
}

// entry: Bounded display-owned draft to edit in place.
// key: Released, visible key matched against the active page.
// Exception: A full field returns Full and preserves the draft.
TextEntryResult activate(TextEntry &entry, uint8_t key)
{
    switch (key) {
    case Page:
        entry.page = static_cast<uint8_t>((entry.page + 1) % (entry.mode == TextEntryMode::Symbols ? 3 : 2));
        break;
    case Back: return TextEntryResult::Cancel;
    case Case:
        entry.uppercase = entry.mode == TextEntryMode::Letters && !entry.uppercase;
        if (entry.mode != TextEntryMode::Letters) entry.page = 0;
        entry.mode = TextEntryMode::Letters;
        break;
    case Numbers:
        entry.mode = TextEntryMode::Numbers;
        entry.page = 0;
        break;
    case Symbols:
        entry.mode = TextEntryMode::Symbols;
        entry.page = 0;
        break;
    case Delete:
        if (entry.length > 0) entry.text[--entry.length] = '\0';
        break;
    case Submit: return TextEntryResult::Submit;
    default:
        if (entry.length >= entry.limit) return TextEntryResult::Full;
        entry.text[entry.length++] = characters(entry)[key];
        entry.text[entry.length] = '\0';
        break;
    }
    return TextEntryResult::Changed;
}

// key: Visible control whose semantic role selects the shared key material.
UI::ButtonTone key_tone(uint8_t key)
{
    using UI::ButtonTone;
    if (key == Delete) return ButtonTone::Attention;
    if (key == Submit) return ButtonTone::Positive;
    return key >= Page ? ButtonTone::Secondary : ButtonTone::Primary;
}

// font: Immutable native typeface.
// text: Borrowed persistent caption.
// bounds: Available space in display coordinates.
// color: Native RGB565 foreground.
// line: Prepared text retained by the caller.
// Exception: Propagates native text errors and rejects a caption larger than its slot.
esp_err_t centered_line(const CODY2D::MonoFont &font, TextSpan text, Rect bounds,
    uint16_t color, CODY2D::TextLine &line)
{
    uint32_t width = 0;
    const auto error = CODY2D::measure_text_width(font, text, width);
    if (error != ESP_OK) return error;
    if (width > bounds.width || font.height > bounds.height) return ESP_ERR_INVALID_SIZE;
    return CODY2D::prepare_text_line(font, text,
        {static_cast<int16_t>(bounds.x + (bounds.width - width) / 2),
         static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2)}, color, line);
}

// entry: Validated local draft, read only by the display task.
// view: Retains only full glyphs fitting in the field, plus the caret position.
// Exception: Propagates font failures after checking printable ASCII independently of the secret.
esp_err_t prepare_value(const TextEntry &entry, TextEntryView &view)
{
    const auto &font = Typography::system();
    // The low-level font code reports unsupported glyphs. Check the whole allowed
    // alphabet before asking it to measure any part of a user's password.
    static constexpr char printable[] =
        " !\"#$%&'()*+,-./0123456789:;<=>?@"
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_\x60"
        "abcdefghijklmnopqrstuvwxyz{|}~";
    static_assert(sizeof(printable) == 96);
    uint32_t width = 0;
    auto error = CODY2D::measure_text_width(font, span(printable), width);
    if (error != ESP_OK) return error;
    width = 0;
    uint8_t start = entry.length;
    while (start > 0) {
        uint32_t advance = 0;
        error = CODY2D::measure_text_width(font, {entry.text + start - 1, 1}, advance);
        if (error != ESP_OK) return error;
        if (width + advance > kTextWidth) break;
        width += advance;
        --start;
    }
    view.caret_x = static_cast<uint16_t>(kFieldTextX + width + 2);
    const auto visible = static_cast<uint16_t>(entry.length - start);
    if (visible == 0) return ESP_OK;
    std::memcpy(view.visible_text, entry.text + start, visible);
    return CODY2D::prepare_text_line(font, {view.visible_text, visible},
        {kFieldTextX, static_cast<int16_t>(kField.y + (kField.height - font.height) / 2)},
        view.accent ? UI::ElectricBlue::ink : Theme::keyboard_ink, view.value);
}

// bounds: Logical rectangle to examine.
// strip: Borrowed tile geometry.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: None.
bool intersects(Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    return bounds.x < column + strip.width && bounds.x + bounds.width > column &&
        bounds.y < row + strip.height && bounds.y + bounds.height > row;
}

// area: Logical rectangle to paint.
// ink: Native RGB565 foreground.
// strip: Borrowed tile and its byte order.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: Propagates native fill errors for the intersection.
esp_err_t clipped_rect(Rect area, uint16_t ink, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    if (!intersects(area, strip, row, column)) return ESP_OK;
    const int left = std::max(area.x, column);
    const int top = std::max(area.y, row);
    const int right = std::min(area.x + area.width, column + strip.width);
    const int bottom = std::min(area.y + area.height, row + strip.height);
    return CODY2D::fill_rect(strip, box(left - column, top - row, right - left, bottom - top), ink);
}

// bounds: Full delete key, including the area around its glyph.
// strip: Borrowed tile and its byte order.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// ink: Color of the outline and cross.
// Exception: Preserves the first native drawing error.
esp_err_t draw_delete(Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column, uint16_t ink)
{
    constexpr int width = 29, height = 19;
    const int left = bounds.x + (bounds.width - width) / 2;
    const int top = bounds.y + (bounds.height - height) / 2;
    for (int y = std::max<int>(top, row); y < std::min<int>(top + height, row + strip.height); ++y) {
        const int dy = std::abs(y - (top + height / 2));
        const int inset = dy;
        const bool edge = dy >= 8;
        auto error = clipped_rect(box(left + inset, y, edge ? width - inset : 3, 1),
            ink, strip, row, column);
        if (error != ESP_OK) return error;
        if (edge) continue;
        error = clipped_rect(box(left + width - 2, y, 2, 1), ink, strip, row, column);
        if (error != ESP_OK) return error;
        if (dy <= 4) {
            error = clipped_rect(box(left + 17 - dy, y, 2, 1), ink, strip, row, column);
            if (error == ESP_OK) error = clipped_rect(box(left + 17 + dy, y, 2, 1),
                ink, strip, row, column);
            if (error != ESP_OK) return error;
        }
    }
    return ESP_OK;
}

// control: Prepared key with a retained caption.
// key: Character or shortcut.
// active: True for the current modifier.
// accent: Theme color, zero on Companion.
// Exception: None.
void style_key(CODY2D::CapsuleControl &control, uint8_t key, bool active, uint16_t accent)
{
    control.corner_radius = radius(key);
    if (!accent) {
        UI::style_raised_button(control, active ? UI::ButtonTone::Primary : key_tone(key));
        if (active) control.border_color = control.lip_color;
        return;
    }
    if (key == Delete) {
        UI::style_themed_button(control, UI::ButtonTone::Secondary, accent);
        return;
    }
    control.caption.color = key < Page ? UI::ElectricBlue::ink : accent;
    control.border_color = UI::ElectricBlue::tint(accent, 64);
}

// view: Prepared page geometry and captions, valid until frame retirement.
// key: Index of the keycap to draw.
// strip: Borrowed tile and its byte order.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: Preserves native capsule or icon drawing errors.
esp_err_t draw_key(const TextEntryView &view, uint8_t key, CODY2D::Surface strip,
    uint16_t row, uint16_t column)
{
    const auto &control = view.keys[key];
    if (control.bounds.width == 0 || !intersects(control.bounds, strip, row, column)) return ESP_OK;
    if (key == Back) {
        return UI::draw_navigation_button(keyboard_back_button(control.bounds), strip, row, column, 255,
            view.accent ? UI::ElectricBlue::canvas : Theme::surface_canvas, view.accent);
    }
    auto error = view.accent ? UI::draw_text_action(control, strip, row, column) :
        CODY2D::draw_capsule_rows(control, strip, row, column);
    if (error == ESP_OK && view.accent && key <= Page) {
        const auto &b = control.bounds;
        error = clipped_rect(box(b.x + 8, b.y + b.height - 2, b.width - 16, 1),
            control.border_color, strip, row, column);
    }
    if (error == ESP_OK && key == Delete) error = draw_delete(control.bounds, strip, row, column,
        view.accent ? UI::ElectricBlue::ink : Theme::keyboard_ink);
    return error;
}

// state: Immutable TextEntryView borrowed from the display owner.
// strip: Borrowed tile and its byte order.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: Rejects missing state and propagates native drawing errors.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto *view = static_cast<const TextEntryView *>(state);
    if (view == nullptr || !view->valid) return ESP_ERR_INVALID_STATE;
    auto error = CODY2D::draw_text_rows(view->title, view->title.text.length, strip, row, column);
    if (error == ESP_OK && intersects(kField, strip, row, column)) {
        CODY2D::CapsuleControl field{kField};
        field.top_color = field.bottom_color = view->accent ? UI::ElectricBlue::surface : Theme::keyboard_field;
        field.border_color = view->accent ? view->accent : Theme::keyboard_field_border;
        field.corner_radius = 13;
        field.caption = view->value;
        error = CODY2D::draw_capsule_rows(field, strip, row, column);
        if (error == ESP_OK) error = clipped_rect({view->caret_x, 106, 2, 27},
            view->accent ? UI::ElectricBlue::ink : Theme::keyboard_ink, strip, row, column);
    }
    for (uint8_t key = 0; error == ESP_OK && key < kTextEntryKeyCount; ++key)
        error = draw_key(*view, key, strip, row, column);
    return error;
}

} // namespace

// entry: Retired draft whose entire backing storage must be erased.
// Exception: None.
void clear_text_entry(TextEntry &entry)
{
    volatile char *bytes = entry.text;
    for (size_t i = 0; i < sizeof(entry.text); ++i) bytes[i] = 0;
    entry = {};
}

// entry: Caller-owned draft erased before reuse.
// limit: Maximum admitted printable bytes.
// Exception: Rejects limits outside the supported 1 to 64 range.
esp_err_t begin_text_entry(TextEntry &entry, uint8_t limit)
{
    if (limit == 0 || limit > kTextEntryCapacity) return ESP_ERR_INVALID_ARG;
    clear_text_entry(entry);
    entry.limit = limit;
    return ESP_OK;
}

// entry: Active draft replaced only after validation.
// text: NUL-terminated printable ASCII, optionally aliasing the draft.
// Exception: Rejects malformed input or text longer than the configured limit.
esp_err_t set_text_entry_text(TextEntry &entry, const char *text)
{
    if (text == nullptr || entry.limit == 0 || entry.limit > kTextEntryCapacity) return ESP_ERR_INVALID_ARG;
    size_t length = 0;
    while (length <= entry.limit && text[length] != '\0') {
        const auto byte = static_cast<unsigned char>(text[length]);
        if (byte < 32 || byte > 126) return ESP_ERR_INVALID_ARG;
        ++length;
    }
    if (length > entry.limit) return ESP_ERR_INVALID_SIZE;
    std::memmove(entry.text, text, length);
    volatile char *remaining = entry.text + length;
    for (size_t i = length; i < sizeof(entry.text); ++i) *remaining++ = 0;
    entry.length = static_cast<uint8_t>(length);
    return ESP_OK;
}

// touch: Caller-owned tracking for the current contact.
// entry: Active local draft.
// point: Logical coordinate, valid only while pressed.
// pressed: Hardware contact state.
// pressed_edge: First sample of a new contact.
// rotation: Current logical screen rotation.
// result: Edit, cancellation or submission admitted on release.
// consumed: True for an input gesture that started on a key.
// Exception: Rejects an inactive or invalid draft.
esp_err_t handle_text_entry_touch(TextEntryTouch &touch, TextEntry &entry, CODY2D::Point point,
    bool pressed, bool pressed_edge, uint16_t rotation, TextEntryResult &result, bool &consumed)
{
    result = TextEntryResult::None;
    consumed = false;
    if (entry.limit == 0 || entry.limit > kTextEntryCapacity || entry.length > entry.limit || !valid_page(entry))
        return ESP_ERR_INVALID_STATE;
    if (pressed_edge) {
        touch = {};
        const int key = key_at(entry, point);
        if (!pressed || key < 0) return ESP_OK;
        touch = {point, static_cast<int8_t>(key), rotation, true, false};
    }
    if (!touch.active) return ESP_OK;
    consumed = true;
    if (rotation != touch.rotation) { touch = {}; return ESP_OK; }
    if (pressed) {
        const int dx = point.x - touch.start.x, dy = point.y - touch.start.y;
        if (dx * dx + dy * dy > 12 * 12 || key_at(entry, point) != touch.key) touch.moved = true;
    } else {
        // Hardware only supplies coordinates while pressed.
        if (!touch.moved) result = activate(entry, static_cast<uint8_t>(touch.key));
        touch = {};
    }
    return ESP_OK;
}

// view: Retired frame whose visible field storage must be erased.
// Exception: None.
void clear_text_entry_view(TextEntryView &view)
{
    volatile char *bytes = view.visible_text;
    for (size_t i = 0; i < sizeof(view.visible_text); ++i) bytes[i] = 0;
    view = {};
}

// entry: Active local draft, not retained by the renderer.
// title: Caption retained through frame retirement.
// submit_label: Submission caption retained through frame retirement.
// view: Caller-owned storage for prepared geometry and the visible tail.
// content: Receives the native draw callback and circle-safe bands.
// accent: Standalone theme ink, zero for raised Companion keys.
// Exception: Rejects malformed text and propagates the original font or layout error.
esp_err_t prepare_text_entry_view(const TextEntry &entry, const char *title, const char *submit_label,
    TextEntryView &view, SceneContent &content, uint16_t accent)
{
    content = {};
    if (title == nullptr || submit_label == nullptr || entry.limit == 0 || entry.limit > kTextEntryCapacity ||
        entry.length > entry.limit || entry.text[entry.length] != '\0' || !valid_page(entry)) return ESP_ERR_INVALID_ARG;
    for (uint8_t i = 0; i < entry.length; ++i)
        if (entry.text[i] < ' ' || entry.text[i] > '~') return ESP_ERR_INVALID_ARG;
    const auto revision = view.revision + 1;
    clear_text_entry_view(view);
    view.accent = accent;
    if (entry.mode == TextEntryMode::Numbers) view.active_mode_key = Numbers;
    else if (entry.mode == TextEntryMode::Symbols) view.active_mode_key = Symbols;
    else if (entry.uppercase) view.active_mode_key = Case;
    auto error = centered_line(Typography::system(), span(title), {82, 60, 302, 32},
        accent ? UI::ElectricBlue::ink : Theme::text_default, view.title);
    if (error == ESP_OK) error = prepare_value(entry, view);
    for (uint8_t key = 0; error == ESP_OK && key < kTextEntryKeyCount; ++key) {
        auto bounds = key_bounds(entry, key);
        auto &control = view.keys[key];
        control.bounds = bounds;
        if (bounds.width == 0 || key == Back) continue;
        if (key == Submit || (accent && key >= Case && key <= Symbols)) {
            const auto label = key_label(entry, key, submit_label);
            const auto tone = key == view.active_mode_key ? UI::ButtonTone::Primary : key_tone(key);
            error = UI::prepare_filled_button(control, Typography::system(), label.characters, bounds, tone, accent, true);
            control.corner_radius = radius(key);
            continue;
        }
        if (key != Delete) {
            if (!accent) bounds.height -= UI::kRaisedButtonLipHeight;
            const auto label = key_label(entry, key, submit_label);
            const auto &font = key == Page ? Typography::secondary() : Typography::system();
            error = centered_line(font, label, bounds, Theme::keyboard_ink, control.caption);
        }
        style_key(control, key, key == view.active_mode_key, accent);
    }
    if (error != ESP_OK) { clear_text_entry_view(view); return error; }
    view.revision = revision;
    view.valid = true;
    content.bounds = {27, 60, 438, 431};
    content.body_bands = kBodyBands;
    content.body_band_count = sizeof(kBodyBands) / sizeof(kBodyBands[0]);
    content.state = &view;
    content.revision = revision;
    content.draw_rows = draw_rows;
    return ESP_OK;
}

} // namespace CODY
