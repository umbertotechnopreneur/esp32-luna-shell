/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "CODY_state_query.hpp"
#include "esp_err.h"

namespace LUNASHELL::compact_chats {

// The CCP worker owns the socket. All entry points share its association mutex.
enum class View : uint8_t { Chats, Events };
struct Request {
    View view{};
    uint64_t chat{};
    uint64_t anchor{};
    uint16_t offset{};
    uint64_t seq{};
    bool same_page(const Request &other) const
    {
        return view == other.view && chat == other.chat && offset == other.offset && anchor == other.anchor;
    }
};

// No parameters. Invalidate all outstanding requests and observations on association loss.
void invalidate();
// chat: Stable source-qualified selection; now: current device clock. Only signed, fresh rows can be followed.
esp_err_t validate_selection(CODY::Domain::ChatId chat, int64_t now);
// project, title: Exact pair from an originating question; zero on missing/ambiguous matches.
uint8_t project_color(const char *project, const char *title);
// now: Current device clock. request receives a pending request whose consumer is still visible.
// Returns false if no retrieval or retry is due.
bool next_request(int64_t now, Request &request);
// expected: Request echoed by an authenticated chat-page packet.
// data: Strict base64url representation of the bounded PC page.
// now: Monotonic receipt time. On error no previously accepted observation is overwritten.
esp_err_t receive(const Request &expected, const char *data, int64_t now);
// query: Browser query or scoped cursor. result receives copied rows on success.
// now: Positive device clock; an absent, expired or pending page has an explicit error.
esp_err_t query(const CODY::Domain::StateQuery &query, CODY::Domain::StateQueryResult &result, int64_t now);
} // namespace LUNASHELL::compact_chats
