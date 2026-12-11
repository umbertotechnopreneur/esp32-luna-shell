#include "CODY_guide_presenter.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_typography.hpp"
#include "sdkconfig.h"
#include <iterator>

namespace CODY {
namespace {
// view: Owner-provided output, with room for one more complete line.
// text: Immutable catalog caption.
// font: Existing immutable title or body font.
// bounds: Admitted caption slot; alignment preserves the circular center or the button column.
// color: Semantic foreground role.
// alignment: Explicit horizontal caption policy.
// Exception: Returns capacity or original text preparation errors before exposing the line.
esp_err_t append_line(GuidePresentation &view, const char *text, const CODY2D::MonoFont &font,
    CODY2D::Rect bounds, uint16_t color, UI::TextAlignment alignment = UI::TextAlignment::Center)
{
    if (view.line_count >= std::size(view.lines)) return ESP_ERR_INVALID_SIZE;
    const auto error = UI::prepare_text(font, text, bounds, color, view.lines[view.line_count], 63, alignment);
    if (error == ESP_OK) ++view.line_count;
    return error;
}
} // namespace

// page: Explicit page selected by the checked catalog.
// first_run: Whether footer actions must persist skip/completion.
// qr_available: Confirmed project QR availability; this presenter never encodes it.
// save_error: Exact prior progress-write failure, displayed without changing page ownership.
// presentation: Caller-owned output; literal text and font lifetimes exceed the frame.
// Exception: Returns invalid page or original caption layout errors.
esp_err_t prepare_guide_presentation(OptionsPage page, bool first_run,
    bool qr_available, esp_err_t save_error, GuidePresentation &presentation)
{
    const auto *definition = options_page_definition(page);
    if (definition == nullptr || definition->tour_position == 0) return ESP_ERR_INVALID_ARG;
    presentation = {};
    presentation.position = definition->tour_position;
    constexpr uint16_t width = 280;
    constexpr uint16_t left = (466U - width) / 2U;
    const auto centered = [&](const char *text, uint16_t top, const CODY2D::MonoFont &font, uint16_t color) {
        return append_line(presentation, text, font, {left, top, width, font.height}, color);
    };
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (first_run) {
        const bool buttons = page == OptionsPage::GuideButtons;
        const bool personalize = page == OptionsPage::GuideTouch;
        const bool wifi = page == OptionsPage::GuideOffline;
        presentation.position = buttons ? 1 : personalize ? 2 : wifi ? 3 : 4;
        presentation.title_color = UI::ElectricBlue::ink;
        presentation.footer = presentation.position == 4 ? GuideFooter::Continue : GuideFooter::Skip;
        const char *first = buttons ? "BOOT opens the menu" : personalize ? "Choose a name and a color" :
            wifi ? "Choose a network" : "Scan the QR with your phone";
        const char *second = buttons ? "Choose Mascot or Meter" : personalize ? nullptr :
            wifi ? "You can do it later" : "Approve sign-in on your phone";
        auto error = centered(first, 307, Typography::secondary(), UI::ElectricBlue::ink);
        if (error == ESP_OK && second && save_error == ESP_OK)
            error = centered(second, 331, Typography::secondary(), UI::ElectricBlue::ink);
        if (error == ESP_OK && buttons && save_error == ESP_OK)
            error = centered("Swipe or tap to continue", 352, Typography::secondary(), UI::ElectricBlue::ink);
        if (error == ESP_OK && save_error != ESP_OK)
            error = centered("Save failed. Try again", 331, Typography::secondary(), UI::ElectricBlue::ink);
        return error;
    }
#endif
    if (page == OptionsPage::GuideProject) {
        presentation.project_qr = qr_available && save_error == ESP_OK;
        return presentation.project_qr ? ESP_OK : centered(save_error != ESP_OK ? "Save failed. Swipe again" :
            "QR unavailable", 200, Typography::secondary(), Theme::text_detail);
    }
    constexpr const char *buttons[]{"Tap BOOT for the menu",
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        "Hold BOOT 2s for voice",
#else
        "Hold BOOT 2s for settings",
#endif
        "Tap PWR to sleep or wake", "Hold PWR 3s to turn off"};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    constexpr const char *touch[]{"Open Mode in the BOOT menu", "Choose Mascot or Meter", "Tap Meter for reset or credits"};
#else
    constexpr const char *touch[]{"Swipe to change pages", "Swipe from the top for Home", "Tap a row to open it"};
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
    constexpr const char *sofia[]{"Say Sophia to wake Cody", "Turn voice wake on or off", "under Wake & idle"};
#else
    constexpr const char *sofia[]{"Voice wake is unavailable", "Use the PWR button", "to wake Cody"};
#endif
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    constexpr const char *offline[]{"Open Wi-Fi from the BOOT menu", "Pairing shows a QR code", "Approve Codex on your phone"};
    constexpr const char *thanks[]{"Pair Codex when ready"};
#else
    constexpr const char *offline[]{"You can use Cody offline", "To go online later, open", "Settings > Connections"};
    constexpr const char *thanks[]{"Open Notifications via BOOT"};
#endif
    const auto *lines = page == OptionsPage::GuideButtons ? buttons :
        page == OptionsPage::GuideTouch ? touch : page == OptionsPage::GuideSofia ? sofia :
        page == OptionsPage::GuideThanks ? thanks : offline;
    const size_t line_count = page == OptionsPage::GuideThanks ? 1U : save_error != ESP_OK ? 2U :
        page == OptionsPage::GuideButtons && save_error == ESP_OK ? 4U : 3U;
    constexpr uint16_t caption_top = 277;
    constexpr uint16_t caption_step = 25;
    constexpr uint16_t buttons_caption_step = 22;
    const auto spacing = line_count == 4U ? buttons_caption_step : caption_step;
    for (size_t i = 0; i < line_count; ++i) {
        const auto error = centered(lines[i], static_cast<uint16_t>(caption_top + i * spacing),
            Typography::secondary(), Theme::text_primary);
        if (error != ESP_OK) return error;
    }
    if (page == OptionsPage::GuideThanks)
        presentation.footer = GuideFooter::Continue;
    else if (first_run)
        presentation.footer = GuideFooter::Skip;
    if (save_error != ESP_OK) return centered("Save failed. Try again",
        page == OptionsPage::GuideThanks ? 303 : 327, Typography::secondary(), Theme::text_primary);
    return ESP_OK;
}

} // namespace CODY
