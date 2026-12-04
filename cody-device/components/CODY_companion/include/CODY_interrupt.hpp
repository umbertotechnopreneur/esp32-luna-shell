#pragma once

#include "CODY_scene.hpp"
#include "CODY_notifications.hpp"

namespace LUNASHELL { struct CodexEventSnapshot; struct CodexInboxSnapshot; }

namespace CODY {

// event: Fresh, authenticated event selected by its exact request identity.
// now_us: Monotonic display clock.
// from_history: Allows explicit return to the same unread row.
// Exception: Returns invalid/stale identity, allocation, or busy overlay errors.
esp_err_t open_remote_interrupt(const LUNASHELL::CodexEventSnapshot &event, int64_t now_us, bool from_history = false);

// entry: Exact record already admitted by the local notification owner.
// now_us: Monotonic display clock.
// from_history: Allows explicit return to the same unread row.
// Exception: Returns invalid identity, allocation, or busy overlay errors.
esp_err_t open_local_interrupt(const Notification &entry, int64_t now_us, bool from_history = false);

// event: Latest observation, which can belong to the next queued notification.
// online: Current authenticated PC link availability.
// now_us: Monotonic display clock.
// inbox: Optional authenticated read receipt from the current peer.
// Exception: Returns a state error only when a caller supplies an invalid clock.
esp_err_t update_remote_interrupt(const LUNASHELL::CodexEventSnapshot &event, bool online,
    int64_t now_us, const LUNASHELL::CodexInboxSnapshot *inbox = nullptr);

// No parameters. Includes remote and local events presented by the shared overlay.
bool remote_interrupt_active();

// content: Receives the overlay's independent native content layer.
// Exception: Returns the original native text or control preparation error.
esp_err_t prepare_remote_interrupt(SceneContent &content);

// now_us: Time at which the overlay frame finished rendering.
void remote_interrupt_presented(int64_t now_us);

// No parameters. Restarts visual dwell after the panel wakes; ticket expiry keeps real time.
void remote_interrupt_hidden();

// point: Logical touch point, already mapped for device orientation.
// pressed: Actual contact state from the display owner.
// Exception: Returns renderer errors. Transaction failures are displayed for recovery.
esp_err_t touch_remote_interrupt(CODY2D::Point point, bool pressed);

// No parameters. Cancels a contact when the owner, orientation or surface changes.
void cancel_remote_interrupt_touch();

} // namespace CODY