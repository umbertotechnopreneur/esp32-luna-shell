#pragma once

#include "CODY_onboarding_catalog.hpp"
#include "CODY2D_text.hpp"
#include "sdkconfig.h"

namespace CODY {

enum class GuideFooter : uint8_t { None, Skip, Continue, Done };
struct GuidePresentation {
    CODY2D::TextLine lines[8]{};
    uint8_t line_count = 0;
    uint8_t position = 0;
    uint16_t title_color = 0;
    bool project_qr = false;
    bool button_illustration = false;
    GuideFooter footer = GuideFooter::None;
};

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// Keep stored tour identities stable when inserting the tilt lesson after the welcome.
struct TutorialSlide {
    OptionsPage page;
    const char *title;
    const char *caption;
    const char *hint;
};
inline constexpr TutorialSlide kTutorial[] = {
    {OptionsPage::GuideButtons, "Meet Cody", "Press BOOT for Menu", "Tap or swipe to continue"},
    {OptionsPage::GuideSofia, "Tilt to turn", "Tilt left or right and hold.", "Level Cody after each turn."},
    {OptionsPage::GuideTouch, "Personalize Cody", "Choose a name and a color", nullptr},
    {OptionsPage::GuideOffline, "Connect to Wi-Fi", "Choose a network", "You can do it later"},
    {OptionsPage::GuideThanks, "Link Codex", "Scan the QR code", "Approve on your phone"},
};
inline constexpr uint8_t kTutorialCount = sizeof(kTutorial) / sizeof(kTutorial[0]);

// page: Stored page identity. Titles and transitions use the same display order.
// Exception: None. Returns kTutorialCount for an unknown page.
constexpr uint8_t tutorial_index(OptionsPage page)
{
    for (uint8_t i = 0; i < kTutorialCount; ++i) if (kTutorial[i].page == page) return i;
    return kTutorialCount;
}

// page: Stable guide identity shared with the first-run illustrations.
// Exception: None. Non-guide pages have no manual guide heading.
const char *standalone_guide_title(OptionsPage page);
#endif

// page: Explicit catalog identity of the guide page.
// first_run: Selects the illustrated tour, including a manual replay on Standalone.
// qr_available: Confirmed availability of the already encoded project QR.
// save_error: Last actual progress-write result, preserved separately from QR availability.
// presentation: Caller-owned display scratch; lines borrow immutable literal text and fonts.
// Exception: Returns invalid catalog IDs or the original measured text-layout error.
esp_err_t prepare_guide_presentation(OptionsPage page, bool first_run,
    bool qr_available, esp_err_t save_error, GuidePresentation &presentation);

} // namespace CODY
