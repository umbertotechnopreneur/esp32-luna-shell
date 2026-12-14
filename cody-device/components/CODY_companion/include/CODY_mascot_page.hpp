#pragma once

#include <array>
#include <span>

#include "CODY2D_controls.hpp"
#include "CODY_device_capabilities.hpp"
#include "CODY_scene.hpp"

namespace CODY {

struct SpeechBubble {
    DamageRect bounds{};
    CODY2D::Rect body{};
    std::array<CODY2D::TextLine, 4> lines{};
    size_t line_count = 0;
    uint32_t revision = 0;
    uint16_t accent = 0;
    uint16_t fill = 0;
};

// bubble: Display-owned presentation, changed only outside a frame transfer.
// body: Complete logical cloud slot.
// captions: Two to four printable lines borrowed until the presentation is retired or replaced.
// accent: Current native RGB565 theme accent used to tint the cloud surface.
// Exception: Returns the original text preparation error or invalid geometry.
esp_err_t prepare_speech_bubble(SpeechBubble &bubble, CODY2D::Rect body,
    std::span<const char *const> captions, uint16_t accent);

// bubble: Prepared speech artwork without a touch target.
// strip: Borrowed logical display tile.
// row: Tile origin along Y.
// column: Tile origin along X.
// Exception: Preserves shape and text raster errors.
esp_err_t draw_speech_bubble(const SpeechBubble &bubble, CODY2D::Surface strip, uint16_t row, uint16_t column);

enum class MascotFooterKind : uint8_t { None, Speech, Voice };
enum class MascotVoiceAction : uint8_t { None, Live, Record };

struct MascotFooter {
    MascotFooterKind kind = MascotFooterKind::None;
    DamageRect bounds{};
    uint32_t revision = 0;
};

struct MascotPage {
    SpeechBubble speech{};
    CODY2D::CapsuleControl live{};
    CODY2D::CapsuleControl record{};
    uint16_t voice_accent = 0;
};

inline constexpr LogicalRect kMascotHomeViewport{105, 100, 256, 256};
inline constexpr CODY2D::Rect kMascotSpeechSlot{103, 17, 260, 126};
inline constexpr DamageRect kMascotVoiceBounds{98, 359, 368, 407};
static_assert(kMascotHomeViewport.y + kMascotHomeViewport.height <= kMascotVoiceBounds.top);

// page: Display-owned page elements retained through frame retirement.
// accent: Current interface color of the recording controls.
// footer: Receives the exact voice footer geometry and identity.
// Exception: Preserves the original text or button layout error.
esp_err_t prepare_mascot_voice_footer(MascotPage &page, uint16_t accent, MascotFooter &footer);

// page: Prepared page elements.
// footer: Footer admitted by this frame.
// character: Prepared native Cody character, which is independent from the footer.
// show_character: False when higher-priority artwork occupies the character slot.
// strip: Borrowed logical display tile.
// row: Tile origin along Y.
// column: Tile origin along X.
// Exception: Preserves the original character or footer raster error.
esp_err_t draw_mascot_page(const MascotPage &page, const MascotFooter &footer, const SceneContent &character,
    bool show_character, CODY2D::Surface strip, uint16_t row, uint16_t column);

// page: Prepared page elements.
// footer: Footer admitted by the last completed frame.
// point: Current logical touch position.
// Exception: None. Speech and an empty footer have no voice controls.
MascotVoiceAction mascot_voice_action_at(const MascotPage &page, const MascotFooter &footer, CODY2D::Point point);

} // namespace CODY
