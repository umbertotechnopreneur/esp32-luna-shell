#pragma once

#include <array>

#include "CODY_ui_components.hpp"

namespace CODY::UI {

// top: Shared y origin of the footer. height: Height of both actions.
// Exception: None. Both faces lie within the native 320-pixel content column.
constexpr std::array<CODY2D::Rect, 2> footer_action_row(uint16_t top, uint16_t height = 50)
{
    return {{{73, top, 154, height}, {239, top, 154, height}}};
}

template<typename Action>
struct ActionButton {
    Action action{};
    const char *label = nullptr;
    CODY2D::Rect bounds{};
    ButtonTone tone = ButtonTone::Secondary;
    bool enabled = true;
};

// bounds: Half-open logical area for a control with a rectangular hit target.
// point: Coordinate mapped by the display touch owner.
// Exception: None.
constexpr bool rect_contains(CODY2D::Rect bounds, CODY2D::Point point)
{
    return point.x >= bounds.x && point.x < bounds.x + bounds.width &&
        point.y >= bounds.y && point.y < bounds.y + bounds.height;
}

// buttons: Route-owned descriptions for a released touch.
// point: Coordinate mapped by the display touch owner.
// Exception: None. An unused or disabled description never supplies an action.
template<typename Action, std::size_t Capacity>
Action action_at(const std::array<ActionButton<Action>, Capacity> &buttons, CODY2D::Point point)
{
    for (const auto &button : buttons) {
        if (button.label != nullptr && button.enabled && rect_contains(button.bounds, point))
            return button.action;
    }
    return {};
}

// Fixed-capacity controls are retained by the presenter until a complete frame retires.
template<typename Action, std::size_t Capacity>
class ButtonGroup {
public:
    // Exception: None. Previously prepared captions are unreachable after clearing.
    void clear() { count_ = 0; }

    // Exception: None.
    std::size_t size() const { return count_; }

    // button: Caption, stable typed action and authored geometry.
    // font: Immutable native caption face.
    // accent: Active theme color.
    // Exception: Returns the first invalid action, capacity or native layout error.
    esp_err_t add(const ActionButton<Action> &button, const CODY2D::MonoFont &font, uint16_t accent)
    {
        if (button.label == nullptr) return ESP_OK;
        if (button.action == Action{} || count_ == Capacity) return ESP_ERR_INVALID_ARG;
        for (std::size_t index = 0; index < count_; ++index)
            if (actions_[index] == button.action) return ESP_ERR_INVALID_ARG;
        const auto error = prepare_filled_button(faces_[count_], font, button.label, button.bounds,
            button.tone, accent, button.enabled);
        if (error == ESP_OK) actions_[count_++] = button.action;
        return error;
    }

    // strip: Borrowed native tile.
    // row: Logical y origin of the tile.
    // column: Logical x origin of the tile.
    // Exception: Preserves the first button raster error.
    esp_err_t draw(CODY2D::Surface strip, uint16_t row, uint16_t column) const
    {
        for (std::size_t index = 0; index < count_; ++index) {
            const auto error = draw_text_action(faces_[index], strip, row, column);
            if (error != ESP_OK) return error;
        }
        return ESP_OK;
    }

    // point: Coordinate on the retired button group.
    // include_disabled: Consume a hit on a disabled face so it cannot fall through to a page tap.
    // Exception: None. The caller gates action dispatch on the current operation state.
    Action capsule_action_at(CODY2D::Point point, bool include_disabled = false) const
    {
        for (std::size_t index = 0; index < count_; ++index) {
            auto face = faces_[index];
            if (include_disabled) face.enabled = true;
            if (CODY2D::capsule_contains(face, point)) return actions_[index];
        }
        return {};
    }

private:
    std::array<CODY2D::CapsuleControl, Capacity> faces_{};
    std::array<Action, Capacity> actions_{};
    std::size_t count_ = 0;
};

} // namespace CODY::UI
