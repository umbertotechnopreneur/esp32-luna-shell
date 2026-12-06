/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "CODY_openai_setup_portal.hpp"
#include "CODY_scene.hpp"

namespace CODY {

enum class OpenAISetupPage : uint8_t {
    Starting, Scan, Connection, Fingerprint, Review, Saving, Saved, Rejected, Expired, Failed,
};

enum class OpenAISetupControl : uint8_t {
    None, Back, Details, Fingerprint, Scan, Approve, Reject, Retry, Done, Wifi,
};

struct OpenAISetupViewModel {
    OpenAISetupPage page = OpenAISetupPage::Starting;
    OpenAISetupPortalSnapshot portal{};
    uint32_t revision = 0;
    uint16_t remaining_seconds = 0;
    bool persistent = false;
};

// scene: Route frame with its default title hidden.
// model: Snapshot and presentation revision captured by the onboarding owner.
// Exception: Propagates native text preparation or round-layout errors.
esp_err_t attach_openai_setup_view(SceneFrame &scene, const OpenAISetupViewModel &model);

// model: Page whose visible actions are eligible.
// x: Logical display column.
// y: Logical display row.
OpenAISetupControl openai_setup_control_at(const OpenAISetupViewModel &model, int x, int y);

// No parameters. Drops retained connection fields when the onboarding owner closes the route.
void clear_openai_setup_view();

// bounds: Square viewport for modules owned by the onboarding router.
// strip: Borrowed RGB565 raster tile.
// first_row: Logical display row of this tile.
// first_column: Logical display column of this tile.
// Exception: Reports invalid module dimensions or a viewport too small for whole modules.
esp_err_t draw_openai_setup_qr(CODY2D::Rect bounds, CODY2D::Surface strip,
                               uint16_t first_row, uint16_t first_column);

} // namespace CODY
