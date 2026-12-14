#include "CODY_mascot_page.hpp"

#include <algorithm>
#include <cmath>

#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"

namespace CODY {
namespace {
constexpr auto kCloudPaper = UI::ElectricBlue::rgb565(0xfff9fe);
constexpr auto kCloudInk = UI::ElectricBlue::rgb565(0x261c32);
constexpr auto kVoiceSubdued = UI::ElectricBlue::rgb565(0x171824);
constexpr auto kVoiceDarkInk = UI::ElectricBlue::rgb565(0x10121c);
constexpr uint16_t kVoiceButtonWidth = 128;
constexpr uint16_t kVoiceButtonHeight = 48;
constexpr CODY2D::Rect kLiveButton{kMascotVoiceBounds.left, kMascotVoiceBounds.top,
    kVoiceButtonWidth, kVoiceButtonHeight};
constexpr CODY2D::Rect kRecordButton{static_cast<uint16_t>(kMascotVoiceBounds.right - kVoiceButtonWidth),
    kMascotVoiceBounds.top, kVoiceButtonWidth, kVoiceButtonHeight};

struct CloudPart {
    uint8_t left;
    uint8_t top;
    uint8_t right;
    uint8_t bottom;
};

// Proportional bounds of the approved cloud, shared by every destination size.
constexpr CloudPart kCloudCore{8, 20, 92, 91};
constexpr std::array<CloudPart, 5> kCloudLobes{{
    {0, 32, 26, 85}, {10, 4, 44, 94}, {32, 0, 67, 92}, {55, 5, 91, 95}, {74, 32, 100, 87},
}};

// body: Complete cloud slot in logical pixels.
// part: Component bounds as percentages of that slot.
// Exception: None. Admitted cloud and component bounds keep the result inside the logical canvas.
CODY2D::Rect cloud_part_bounds(CODY2D::Rect body, CloudPart part)
{
    const auto offset = [](uint16_t extent, uint8_t percent) {
        return (extent * percent + 50U) / 100U;
    };
    const auto left = offset(body.width, part.left);
    const auto top = offset(body.height, part.top);
    return {static_cast<uint16_t>(body.x + left), static_cast<uint16_t>(body.y + top),
        static_cast<uint16_t>(offset(body.width, part.right) - left),
        static_cast<uint16_t>(offset(body.height, part.bottom) - top)};
}

// bounds: Complete ellipse bounds inside the cloud slot.
// fill: Native RGB565 lobe color.
// strip: Validated writable RGB565 tile borrowed from the display owner.
// row: Logical tile row origin.
// column: Logical tile column origin.
// Exception: None. Only the overlap with the validated tile is written.
void draw_cloud_lobe(CODY2D::Rect bounds, uint16_t fill, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const float rx = bounds.width * .5f;
    const float ry = bounds.height * .5f;
    const float cx = bounds.x + rx;
    const float cy = bounds.y + ry;
    const int tile_right = column + strip.width;
    const int bottom = std::min<int>(row + strip.height, bounds.y + bounds.height);
    const uint16_t stored_fill = CODY2D::rgb565_native_to_stored(fill, strip.byte_order);
    for (int y = std::max<int>(row, bounds.y); y < bottom; ++y) {
        const float dy = (y + .5f - cy) / ry;
        const float extent = rx * std::sqrt(std::max(0.f, 1.f - dy * dy));
        const float left = cx - extent;
        const float right = cx + extent;
        const int first = std::max<int>(column, static_cast<int>(std::floor(left)));
        const int end = std::min<int>(tile_right, static_cast<int>(std::ceil(right)));
        for (int x = first; x < end; ++x) {
            auto &pixel = strip.pixels[(y - row) * strip.stride + x - column];
            const float coverage = std::min(right, x + 1.f) - std::max(left, static_cast<float>(x));
            if (coverage >= 1.f) {
                pixel = stored_fill;
            } else if (coverage > 0.f) {
                const auto ink = CODY2D::blend_rgb565(fill,
                    CODY2D::rgb565_stored_to_native(pixel, strip.byte_order),
                    static_cast<uint8_t>(coverage * 255.f + .5f));
                pixel = CODY2D::rgb565_native_to_stored(ink, strip.byte_order);
            }
        }
    }
}

// fill: Native RGB565 action color used to select readable light or dark label ink.
// Exception: None. The threshold follows the luminance of the two label colors.
uint16_t flat_action_ink(uint16_t fill)
{
    const auto linear = [](float component) {
        return component <= .04045f ? component / 12.92f : std::pow((component + .055f) / 1.055f, 2.4f);
    };
    const float luminance = .2126f * linear(((fill >> 11U) & 31U) / 31.f) +
        .7152f * linear(((fill >> 5U) & 63U) / 63.f) + .0722f * linear((fill & 31U) / 31.f);
    return luminance > .20f ? kVoiceDarkInk : 0xffffU;
}

// control: Receives one retained, filled action on success.
// bounds: Canonical visible and interactive action bounds.
// label: Stable display caption retained through frame retirement.
// fill: Native RGB565 solid action surface.
// Exception: Preserves the original button font or geometry error.
esp_err_t prepare_flat_action(CODY2D::CapsuleControl &control, CODY2D::Rect bounds,
    const char *label, uint16_t fill)
{
    CODY2D::CapsuleControl prepared{bounds};
    prepared.corner_radius = 14;
    const auto error = UI::prepare_button(prepared, Typography::system(), label, flat_action_ink(fill),
        32, {fill, fill, 0});
    if (error == ESP_OK) control = prepared;
    return error;
}
}

esp_err_t prepare_speech_bubble(SpeechBubble &bubble, CODY2D::Rect body,
    std::span<const char *const> captions, uint16_t accent)
{
    if (captions.size() < 2 || captions.size() > bubble.lines.size()) return ESP_ERR_INVALID_SIZE;
    const auto &font = Typography::secondary();
    constexpr uint16_t gap = 3;
    const uint16_t inset = body.width / 5;
    const auto text_height = captions.size() * (font.height + gap) - gap;
    const uint16_t text_top = (body.height * 21U + 50U) / 100U;
    const uint16_t text_bottom = (body.height * 85U + 50U) / 100U;
    const auto text_slot_height = static_cast<size_t>(text_bottom - text_top);
    if (body.width < body.height || body.height == 0 || text_slot_height < text_height ||
        body.x + body.width > 466 || body.y + body.height > 466)
        return ESP_ERR_INVALID_SIZE;
    std::array<CODY2D::TextLine, 4> lines{};
    CODY2D::Rect line_bounds{static_cast<uint16_t>(body.x + inset),
        static_cast<uint16_t>(body.y + text_top + (text_slot_height - text_height) / 2),
        static_cast<uint16_t>(body.width - 2 * inset), font.height};
    for (size_t i = 0; i < captions.size(); ++i) {
        const auto error = UI::prepare_text(font, captions[i], line_bounds, kCloudInk, lines[i], 28);
        if (error != ESP_OK) return error;
        line_bounds.y += font.height + gap;
    }
    bubble.body = body;
    bubble.bounds = {body.x, body.y,
        static_cast<uint16_t>(body.x + body.width), static_cast<uint16_t>(body.y + body.height)};
    bubble.lines = lines;
    bubble.line_count = captions.size();
    bubble.accent = accent;
    bubble.fill = CODY2D::blend_rgb565(accent, kCloudPaper, 71);
    ++bubble.revision;
    return ESP_OK;
}

esp_err_t draw_speech_bubble(const SpeechBubble &bubble, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &bounds = bubble.bounds;
    if (bounds.empty() || row >= bounds.bottom || row + strip.height <= bounds.top ||
        column >= bounds.right || column + strip.width <= bounds.left) return ESP_OK;
    CODY2D::CapsuleControl core{cloud_part_bounds(bubble.body, kCloudCore)};
    core.top_color = core.bottom_color = bubble.fill;
    core.corner_radius = bubble.body.height * 26U / 100U;
    auto error = CODY2D::draw_capsule_rows(core, strip, row, column);
    if (error != ESP_OK) return error;
    for (const auto lobe : kCloudLobes) {
        draw_cloud_lobe(cloud_part_bounds(bubble.body, lobe), bubble.fill, strip, row, column);
    }
    for (size_t i = 0; error == ESP_OK && i < bubble.line_count; ++i) {
        const auto &line = bubble.lines[i];
        error = CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
    }
    return error;
}

esp_err_t prepare_mascot_voice_footer(MascotPage &page, uint16_t accent, MascotFooter &footer)
{
    if (page.voice_accent != accent || !page.live.caption.valid || !page.record.caption.valid) {
        const auto secondary = CODY2D::blend_rgb565(accent, kVoiceSubdued, 161);
        CODY2D::CapsuleControl live{};
        CODY2D::CapsuleControl record{};
        auto error = prepare_flat_action(live, kLiveButton, "Live", secondary);
        if (error == ESP_OK)
            error = prepare_flat_action(record, kRecordButton, "Record", accent);
        if (error != ESP_OK) return error;
        page.live = live;
        page.record = record;
        page.voice_accent = accent;
    }
    footer = {MascotFooterKind::Voice, kMascotVoiceBounds, accent};
    return ESP_OK;
}

esp_err_t draw_mascot_page(const MascotPage &page, const MascotFooter &footer, const SceneContent &character,
    bool show_character, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    auto error = ESP_OK;
    if (show_character && character.draw_rows != nullptr)
        error = character.draw_rows(character.state, strip, row, column);
    if (error != ESP_OK) return error;
    switch (footer.kind) {
    case MascotFooterKind::Speech:
        return draw_speech_bubble(page.speech, strip, row, column);
    case MascotFooterKind::Voice:
        error = CODY2D::draw_capsule_rows(page.live, strip, row, column);
        return error == ESP_OK ? CODY2D::draw_capsule_rows(page.record, strip, row, column) : error;
    case MascotFooterKind::None:
        return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

MascotVoiceAction mascot_voice_action_at(const MascotPage &page, const MascotFooter &footer, CODY2D::Point point)
{
    if (footer.kind != MascotFooterKind::Voice) return MascotVoiceAction::None;
    const auto contains = [point](CODY2D::Rect bounds) {
        return point.x >= bounds.x && point.x < bounds.x + bounds.width &&
            point.y >= bounds.y && point.y < bounds.y + bounds.height;
    };
    if (contains(page.live.bounds)) return MascotVoiceAction::Live;
    if (contains(page.record.bounds)) return MascotVoiceAction::Record;
    return MascotVoiceAction::None;
}

} // namespace CODY
