/* Copyright (c) 2026 Umberto Giacobbi */
#include "LUNASHELL_codex_compact_chats.hpp"
#include "esp_attr.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace LUNASHELL::compact_chats {
namespace {
using namespace CODY::Domain;
constexpr int64_t kRefreshUs = 1500000;
constexpr int64_t kRetryUs = 700000;
constexpr int64_t kConsumerLeaseUs = 1500000;
constexpr int64_t kPageLeaseUs = 8000000;
constexpr size_t kMaxDecoded = 15 + kActiveChatLimit * (8 + 2 + 1 + 64 + 1 + 96);

struct Row {
    uint64_t id{};
    uint16_t repeats{};
    uint8_t flags{}, color{}, state{};
    std::array<char, 65> project{};
    std::array<char, 97> label{};
    bool operator==(const Row &other) const
    {
        return id == other.id && repeats == other.repeats && flags == other.flags && color == other.color &&
            state == other.state && project == other.project && label == other.label;
    }
};
struct Page {
    Request request{};
    uint64_t source{};
    uint16_t first{}, total{};
    uint8_t count{}, status{};
    std::array<Row, kActiveChatLimit> rows{};
    bool same(const Page &other) const
    {
        return request.view == other.request.view && request.chat == other.request.chat &&
            source == other.source && first == other.first && total == other.total &&
            count == other.count && status == other.status &&
            std::equal(rows.begin(), rows.begin() + count, other.rows.begin());
    }
};
struct Slot {
    Page page{};
    Request pending{};
    uint64_t generation{};
    uint64_t expected_source{};
    int64_t received{}, wanted{}, sent{};
};
EXT_RAM_BSS_ATTR Slot s_slots[2]{};
EXT_RAM_BSS_ATTR Page s_candidate{};
EXT_RAM_BSS_ATTR uint8_t s_bytes[kMaxDecoded]{};
uint64_t s_serial = 0;
uint64_t s_epoch = 1;

Slot &slot(View view) { return s_slots[view == View::Chats ? 0 : 1]; }

// text: Canonical, unpadded URL-safe Base64. size receives decoded length within the page's fixed maximum.
bool unpack(const char *text, size_t &size)
{
    size = 0;
    uint32_t bits = 0;
    unsigned pending = 0;
    if (!text || !*text) return false;
    for (const char *p = text; *p; ++p) {
        const char c = *p;
        unsigned value;
        if (c >= 'A' && c <= 'Z') value = c - 'A';
        else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
        else if (c >= '0' && c <= '9') value = c - '0' + 52;
        else if (c == '-' || c == '_') value = c == '-' ? 62 : 63;
        else return false;
        bits = (bits << 6) | value;
        pending += 6;
        if (pending >= 8) {
            if (size >= sizeof(s_bytes)) return false;
            pending -= 8;
            s_bytes[size++] = static_cast<uint8_t>(bits >> pending);
        }
    }
    return pending < 6 && (bits & ((1U << pending) - 1)) == 0;
}

struct Reader {
    const uint8_t *ptr{};
    const uint8_t *end{};
    bool ok{true};
    uint64_t number(size_t bytes)
    {
        if (!ok || static_cast<size_t>(end - ptr) < bytes) { ok = false; return 0; }
        uint64_t value = 0;
        while (bytes--) value = (value << 8) | *ptr++;
        return value;
    }
    template<size_t N> void text(std::array<char, N> &out)
    {
        const size_t n = number(1);
        if (!ok || n >= N || static_cast<size_t>(end - ptr) < n) { ok = false; return; }
        for (size_t i = 0; i < n; ++i) if (ptr[i] < 32 || ptr[i] > 126) { ok = false; return; }
        out.fill(0);
        std::memcpy(out.data(), ptr, n);
        ptr += n;
    }
};

// request: Authenticated, matched query. data contains only the encoded page body.
// page: Scratch owned by the worker. On malformed data it is never published.
bool decode(const Request &request, const char *data, Page &page)
{
    size_t length = 0;
    if (!unpack(data, length)) return false;
    Reader in{s_bytes, s_bytes + length};
    if (in.number(1) != 1) return false;
    page.request = request;
    page.status = in.number(1);
    page.first = in.number(2);
    page.total = in.number(2);
    page.count = in.number(1);
    page.source = in.number(8);
    if (!in.ok || page.status > 2) return false;
    if (page.status) return !page.first && !page.total && !page.count && in.ptr == in.end;
    if (!page.source || page.first > page.total || page.count > page.total - page.first) return false;
    const bool chats = request.view == View::Chats;
    if (chats && (page.first || page.total != page.count || page.count > kActiveChatLimit)) return false;
    if (!chats && (page.count != std::min<unsigned>(kStateQueryPageSize, page.total - page.first) ||
        (!request.anchor && page.first != request.offset))) return false;
    for (unsigned i = 0; i < page.count; ++i) {
        auto &row = page.rows[i];
        row = {};
        row.id = in.number(8);
        row.flags = in.number(1);
        if (!row.id || row.flags > 1) return false;
        for (unsigned j = 0; j < i; ++j) if (page.rows[j].id == row.id) return false;
        if (chats) {
            row.color = in.number(1);
            if (row.color > 12) return false;
            in.text(row.project);
        } else {
            row.state = in.number(1);
            row.repeats = in.number(2);
            if (row.state > 3 || !row.repeats) return false;
        }
        in.text(row.label);
    }
    if (!chats && request.anchor && request.offset == 0 &&
        (!page.count || page.rows[0].id != request.anchor)) return false;
    return in.ok && in.ptr == in.end;
}

// now: Owner's current device clock, compared to a stamp on the same clock.
bool recent(int64_t now, int64_t stamp, int64_t lease) { return stamp > 0 && now >= stamp && now - stamp < lease; }

// target: Immutable request parameters; source is the authenticated identity expected by the caller.
// now: Display refresh time. The network worker alone performs I/O.
void request_page(const Request &target, uint64_t source, int64_t now)
{
    auto &state = slot(target.view);
    state.wanted = now;
    if (state.pending.seq && target.same_page(state.pending) && source == state.expected_source) return;
    if (!state.pending.seq && target.same_page(state.page.request) && recent(now, state.received, kRefreshUs)) return;
    state.pending = target;
    state.pending.seq = ++s_serial;
    if (!state.pending.seq) state.pending.seq = ++s_serial;
    state.expected_source = source;
    state.sent = 0;
}

// Page failure is authoritative and distinct from a verified empty list.
esp_err_t page_error(uint8_t status)
{
    return status == 1 ? ESP_ERR_NOT_FOUND : status == 2 ? ESP_ERR_NOT_FINISHED : ESP_OK;
}

StateFactView fact()
{
    StateFactView live{};
    live.availability = Availability::Known;
    live.freshness = Freshness::Current;
    live.provenance = Provenance::Broker;
    return live;
}

// result: Caller-owned projection. page and generation describe one committed page of the compact view.
void publish_header(StateQueryResult &result, const Page &page, uint64_t generation)
{
    result.reset();
    result.summary.source = {page.source};
    result.summary.epoch = {s_epoch};
    result.summary.revision = result.generation = generation;
    result.health = StateViewHealth::Live;
    const EntityKind kind = page.request.view == View::Chats ? EntityKind::Chat : EntityKind::ToolCall;
    auto &coverage = result.coverage[static_cast<uint8_t>(kind)];
    coverage.source = result.summary.source;
    coverage.kind = kind;
    coverage.admitted = page.total;
    coverage.state = CoverageState::Complete;
    coverage.omitted_state = Availability::Known;
}

// row: Authenticated live entry copied from the PC. source: Stable paired broker namespace.
// out: The native picker or selected chat's bounded display copy.
void copy_chat(const Row &row, SourceId source, StateChatRow &out)
{
    out.id = {source, row.id};
    out.project_color = static_cast<decltype(out.project_color)>(row.color);
    out.pending_question = (row.flags & 1) != 0;
    out.project = row.project;
    std::copy(row.label.begin(), row.label.end(), out.title.value.begin());
    if (row.label[0]) out.title.fact = fact();
}

// row: A single PC-grouped activity. out: Only the label, group key and confirmed state are projected.
void copy_event(const Row &row, StateCallRow &out)
{
    out.activity_key = row.id;
    out.command_count = row.repeats;
    out.activity_kind = row.flags ? StateActivityKind::Compaction : StateActivityKind::Tool;
    out.label.value = row.label;
    if (row.label[0]) out.label.fact = fact();
    if (row.state) {
        out.state.value = row.state == 1 ? CallState::Running : CallState::Returned;
        out.state.fact = fact();
    }
}
} // namespace

void invalidate()
{
    ++s_epoch;
    for (auto &state : s_slots) {
        state.received = state.wanted = state.sent = 0;
        state.pending.seq = state.generation = 0;
    }
}

esp_err_t validate_selection(CODY::Domain::ChatId chat, int64_t now)
{
    const auto &events = slot(View::Events);
    if (events.generation && !events.page.status && events.page.request.chat == chat.value &&
        events.page.source == chat.source.value && recent(now, events.received, kPageLeaseUs)) return ESP_OK;
    const auto &directory = slot(View::Chats);
    if (!directory.generation || directory.page.status || directory.page.source != chat.source.value ||
        !recent(now, directory.received, kPageLeaseUs)) return ESP_ERR_INVALID_STATE;
    for (unsigned i = 0; i < directory.page.count; ++i) {
        if (directory.page.rows[i].id == chat.value) return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

uint8_t project_color(const char *project, const char *title)
{
    const auto &directory = slot(View::Chats);
    if (!project || !*project || !title || !*title || !directory.generation || directory.page.status) return 0;
    uint8_t color = 0;
    bool found = false;
    for (unsigned i = 0; i < directory.page.count; ++i) {
        const auto &row = directory.page.rows[i];
        if (std::strcmp(row.project.data(), project) || std::strcmp(row.label.data(), title)) continue;
        if (found) return 0;
        found = true;
        color = row.color;
    }
    return color;
}

bool next_request(int64_t now, Request &next)
{
    for (auto &state : s_slots) {
        if (!state.pending.seq || !recent(now, state.wanted, kConsumerLeaseUs) || recent(now, state.sent, kRetryUs)) continue;
        state.sent = now;
        next = state.pending;
        return true;
    }
    return false;
}

esp_err_t receive(const Request &expected, const char *data, int64_t now)
{
    auto &state = slot(expected.view);
    if (!expected.seq || expected.seq != state.pending.seq || !expected.same_page(state.pending)) return ESP_ERR_INVALID_STATE;
    if (!decode(expected, data, s_candidate)) return ESP_ERR_INVALID_RESPONSE;
    if (state.expected_source && s_candidate.source && state.expected_source != s_candidate.source)
        return ESP_ERR_INVALID_STATE;
    if (!state.generation || !state.page.same(s_candidate)) state.generation = expected.seq;
    state.page = s_candidate;
    state.pending.seq = 0;
    state.received = now;
    return ESP_OK;
}

esp_err_t query(const CODY::Domain::StateQuery &q, CODY::Domain::StateQueryResult &result, int64_t now)
{
    const bool metadata = q.kind == StateQueryKind::Chat && q.compact_chat_metadata;
    const bool chats = metadata || q.kind == StateQueryKind::ActiveChats;
    if ((!chats && q.kind != StateQueryKind::ChatActivity) || now <= 0 || (!chats && !q.chat.valid()))
        return ESP_ERR_INVALID_ARG;
    const auto view = chats ? View::Chats : View::Events;
    auto &state = slot(view);
    const Page &page = state.page;
    const bool continuation = q.cursor.after != 0;
    if (continuation && (q.cursor.kind != q.kind || q.cursor.chat != q.chat || q.cursor.epoch.value != s_epoch ||
        q.cursor.source.value != (chats ? page.source : q.chat.source.value))) return ESP_ERR_INVALID_STATE;
    Request target{};
    target.view = view;
    if (!chats) {
        target.chat = q.chat.value;
        target.anchor = continuation ? q.cursor.after : q.activity_anchor;
        target.offset = continuation ? 1 : 0;
    }
    // A selected chat's metadata may outlast its directory lease while reading its events.
    // Never change scope or issue background list traffic from a retained chat page.
    if (!metadata || !state.generation) request_page(target, chats ? 0 : q.chat.source.value, now);
    bool reusable = state.generation && page.request.same_page(target);
    // The first visible row can become the inclusive restore anchor between two reads.
    if (!chats && target.anchor && !target.offset && state.generation && page.source == q.chat.source.value &&
        page.request.chat == target.chat && !page.status && page.count && page.rows[0].id == target.anchor) reusable = true;
    if (!reusable || (!metadata && !recent(now, state.received, kPageLeaseUs))) return ESP_ERR_NOT_FINISHED;
    const auto error = page_error(page.status);
    if (error != ESP_OK) return error;
    if (!chats && page.source != q.chat.source.value) return ESP_ERR_INVALID_STATE;
    publish_header(result, page, state.generation);
    if (chats) {
        uint8_t first = 0;
        if (metadata || continuation) {
            const uint64_t wanted = metadata ? q.chat.value : q.cursor.after;
            if ((metadata && q.chat.source != result.summary.source) ||
                (!metadata && q.cursor.generation != state.generation)) return ESP_ERR_INVALID_STATE;
            while (first < page.count && page.rows[first].id != wanted) ++first;
            if (first == page.count) return ESP_ERR_NOT_FOUND;
            if (!metadata) ++first;
        }
        auto &typed = result.page.emplace<StateChatPage>();
        typed.count = metadata ? 1 : std::min<uint8_t>(kStateQueryPageSize, page.count - first);
        for (uint8_t i = 0; i < typed.count; ++i) copy_chat(page.rows[first+i], result.summary.source, typed.rows[i]);
        if (!metadata && first + typed.count < page.count) result.next.after = typed.rows[typed.count-1].id.value;
    } else {
        auto &typed = result.page.emplace<StateCallPage>();
        typed.count = page.count;
        for (uint8_t i = 0; i < page.count; ++i) copy_event(page.rows[i], typed.rows[i]);
        if (page.count && page.first + page.count < page.total) result.next.after = page.rows[page.count-1].id;
    }
    if (result.next.after) {
        result.next.source = result.summary.source;
        result.next.epoch = result.summary.epoch;
        result.next.generation = result.next.revision = state.generation;
        result.next.kind = q.kind;
        result.next.chat = q.chat;
    }
    return ESP_OK;
}
} // namespace LUNASHELL::compact_chats
