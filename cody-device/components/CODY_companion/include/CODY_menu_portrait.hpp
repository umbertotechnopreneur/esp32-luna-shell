#pragma once

#include "CODY_pixel_avatar.hpp"

namespace CODY {

// No parameters. Compose Cody once before live animation or Studio requests.
// Exception: Logs and returns any fixed-pose composition failure.
esp_err_t initialize_empty_inbox_cody();

// No parameters. Apply the confirmed character theme before preparing the empty inbox.
// Exception: An unavailable theme retains the last confirmed palette.
void prepare_empty_inbox_cody_theme();

// No parameters. The display worker owns the complete, themed character frame.
// Exception: None.
const PixelAvatarFrame &empty_inbox_cody();

} // namespace CODY
