#pragma once

#include <array>
#include <cstdint>
#include "CODY2D_controls.hpp"
#include "CODY_scene.hpp"

namespace CODY {

// The draft and its visible tail belong only to the local display/input owner.
constexpr size_t kTextEntryCapacity = 64;
constexpr size_t kTextEntryKeyCount = 20;
enum class TextEntryMode : uint8_t { Letters, Numbers, Symbols };
enum class TextEntryResult : uint8_t { None, Changed, Full, Cancel, Submit };

struct TextEntry {
    char text[kTextEntryCapacity + 1]{};
    uint8_t length = 0;
    uint8_t limit = 0;
    TextEntryMode mode = TextEntryMode::Letters;
    uint8_t page = 0;
    bool uppercase = false;
    bool hide_back = false;
};

struct TextEntryView {
    uint16_t accent = 0;
    std::array<CODY2D::CapsuleControl, kTextEntryKeyCount> keys{};
    CODY2D::TextLine title{};
    CODY2D::TextLine value{};
    char visible_text[kTextEntryCapacity + 1]{};
    uint16_t caret_x = 0;
    uint8_t active_mode_key = 0xff;
    uint32_t revision = 0;
    bool valid = false;
};

struct TextEntryTouch {
    CODY2D::Point start{};
    int8_t key = -1;
    uint16_t rotation = 0;
    bool active = false;
    bool moved = false;
};

// Clears the previous draft and begins a field admitting 1 to 64 printable bytes.
esp_err_t begin_text_entry(TextEntry &entry, uint8_t limit);
esp_err_t set_text_entry_text(TextEntry &entry, const char *text);
void clear_text_entry(TextEntry &entry);

// Activates once on release. Movement outside the pressed key or a rotation cancels it.
esp_err_t handle_text_entry_touch(TextEntryTouch &touch, TextEntry &entry, CODY2D::Point point,
    bool pressed, bool pressed_edge, uint16_t rotation, TextEntryResult &result, bool &consumed);

// The draft stays in the display task. Title and submit label must outlive the frame.
esp_err_t prepare_text_entry_view(const TextEntry &entry, const char *title, const char *submit_label,
    TextEntryView &view, SceneContent &content, uint16_t accent = 0);
void clear_text_entry_view(TextEntryView &view);

} // namespace CODY
