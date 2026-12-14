#include "CODY_mascot_page.hpp"

#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"

namespace CODY {
namespace {
constexpr uint16_t kTailHeight = 14;
constexpr auto kBubbleFill = UI::ElectricBlue::rgb565(0xfff1dc);
constexpr CODY2D::Rect kLiveButton{91, 357, 108, 51};
constexpr CODY2D::Rect kRecordButton{207, 357, 168, 51};
}

esp_err_t prepare_speech_bubble(SpeechBubble &bubble, CODY2D::Rect body, std::span<const char *const> captions)
{
    if (captions.size() < 2 || captions.size() > bubble.lines.size()) return ESP_ERR_INVALID_SIZE;
    const auto &font = Typography::secondary();
    constexpr uint16_t gap = 2;
    constexpr uint16_t inset = 12;
    const auto text_height = captions.size() * (font.height + gap) - gap;
    if (body.y < kTailHeight || body.width < body.height || body.width <= 2 * inset ||
        body.height < text_height || body.x + body.width > UINT16_MAX || body.y + body.height > UINT16_MAX)
        return ESP_ERR_INVALID_SIZE;
    CODY2D::Rect line_bounds{static_cast<uint16_t>(body.x + inset),
        static_cast<uint16_t>(body.y + (body.height - text_height) / 2),
        static_cast<uint16_t>(body.width - 2 * inset), font.height};
    for (size_t i = 0; i < captions.size(); ++i) {
        const auto error = UI::prepare_text(font, captions[i], line_bounds, UI::ElectricBlue::canvas,
            bubble.lines[i], 28);
        if (error != ESP_OK) return error;
        line_bounds.y += font.height + gap;
    }
    bubble.body = body;
    bubble.bounds = {body.x, static_cast<uint16_t>(body.y - kTailHeight),
        static_cast<uint16_t>(body.x + body.width), static_cast<uint16_t>(body.y + body.height)};
    bubble.line_count = captions.size();
    ++bubble.revision;
    return ESP_OK;
}

esp_err_t draw_speech_bubble(const SpeechBubble &bubble, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &bounds = bubble.bounds;
    if (bounds.empty() || row >= bounds.bottom || row + strip.height <= bounds.top ||
        column >= bounds.right || column + strip.width <= bounds.left) return ESP_OK;
    CODY2D::CapsuleControl body{bubble.body};
    body.top_color = body.bottom_color = kBubbleFill;
    body.corner_radius = 16;
    auto error = CODY2D::draw_capsule_rows(body, strip, row, column);
    const auto tail_center = bubble.body.x + bubble.body.width / 2;
    const auto tail_bottom = std::min<uint16_t>(bubble.body.y, row + strip.height);
    for (uint16_t y = std::max(row, bounds.top); error == ESP_OK && y < tail_bottom; ++y) {
        const auto spread = y - bounds.top;
        error = UI::fill_rows(strip, row, column,
            {static_cast<uint16_t>(tail_center - spread), y, static_cast<uint16_t>(2 * spread + 1), 1}, kBubbleFill);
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
        auto error = UI::prepare_choice(page.live, Typography::system(), "Live", kLiveButton, accent, false, true);
        if (error == ESP_OK)
            error = UI::prepare_choice(page.record, Typography::system(), "Record", kRecordButton, accent, true, true);
        if (error != ESP_OK) return error;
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
        error = UI::draw_text_action(page.live, strip, row, column);
        return error == ESP_OK ? UI::draw_text_action(page.record, strip, row, column) : error;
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
