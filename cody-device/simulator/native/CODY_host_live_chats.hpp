#pragma once

#include "CODY_state_query.hpp"
#include "esp_err.h"

// Studio imports a bounded state-v1 document built only from the two explicitly
// selected local sessions. The real StateStore owns and validates its graph.
namespace CODY::host_live_chats {
// request: A regular browser query.
// result: Receives a copy from the current imported generation.
// handled: True when the live source owns this query.
// Exception: Returns scope and unavailable errors from the production state owner.
esp_err_t query(const Domain::StateQuery &request, Domain::StateQueryResult &result, bool &handled);

// request: Reviewed ticket ID from the native input owner.
// choice: Stable choice ID on this ticket.
// Exception: Returns the loopback endpoint's admission or transport failure.
esp_err_t reply(const char *request, const char *choice);

// request: Exact visible terminal ticket dismissed by the native scene.
// Exception: Returns the authenticated endpoint's original admission failure.
esp_err_t dismiss(const char *request);
}
