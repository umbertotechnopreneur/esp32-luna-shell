#include "CODY_host_live_chats.hpp"
#include "CODY_state_store.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_codex_state_status.hpp"
#include "LUNASHELL_snapshot_internal.hpp"
#include "esp_timer.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>

#if defined(_WIN32)
#define LIVE_EXPORT extern "C" __declspec(dllexport)
#else
#define LIVE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
using namespace CODY::Domain;
using namespace LUNASHELL;
std::mutex s_store_mutex;
StateStore s_store;
bool s_published = false;
struct ChatColor { uint64_t chat = 0; uint8_t color = 0; };
std::array<ChatColor, 5> s_colors{};
using ReplySink = int (*)(const char *, const char *);
std::atomic<ReplySink> s_reply_sink{nullptr};
using DismissSink = int (*)(const char *);
std::atomic<DismissSink> s_dismiss_sink{nullptr};

struct LinkUpdate {
    CodexEventSnapshot event{};
    bool connected = false;
    bool changed = false;
};
}

namespace CODY::host_live_chats {
esp_err_t query(const Domain::StateQuery &request, Domain::StateQueryResult &result, bool &handled)
{
    std::lock_guard<std::mutex> lock(s_store_mutex);
    handled = s_published;
    if (!handled) return ESP_ERR_NOT_FOUND;
    const auto error = s_store.query(request, esp_timer_get_time(), true, result);
    if (error != Protocol::RejectCode::None) return ESP_ERR_INVALID_STATE;
    if (auto *page = std::get_if<Domain::StateChatPage>(&result.page)) {
        for (unsigned i = 0; i < page->count; ++i) {
            for (const auto &entry : s_colors)
                if (entry.chat == page->rows[i].id.value) page->rows[i].project_color = entry.color;
        }
    }
    return ESP_OK;
}

esp_err_t reply(const char *request, const char *choice)
{
    if (!request || !choice) return ESP_ERR_INVALID_ARG;
    const auto send = s_reply_sink.load();
    return send ? send(request, choice) : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t dismiss(const char *request)
{
    if (!request) return ESP_ERR_INVALID_ARG;
    const auto retire = s_dismiss_sink.load();
    return retire ? retire(request) : ESP_ERR_NOT_SUPPORTED;
}
}

// input: UTF-8 state-v1 snapshot from the selected genuine session observations.
// size: Exact input byte count; never accepts more than one MiB.
// source, epoch, revision: Caller-observed state-v1 header fields.
// request_id: Outstanding request whose exact identity must be present in the document.
// Exception: Returns the original StateStore RejectCode, with zero indicating success.
LIVE_EXPORT int cody_host_import_chat_snapshot(const uint8_t *input, size_t size, uint64_t source,
    uint64_t epoch, uint64_t revision, uint64_t request_id)
{
    if (!input || !size || size > 1024 * 1024) return ESP_ERR_INVALID_SIZE;
    std::lock_guard<std::mutex> lock(s_store_mutex);
    CapacityLimits limits{};
    limits.sources = 1;
    limits.agents = limits.operations = limits.waits = 0;
    limits.open_questions = limits.resolved_questions = limits.choices = limits.answer_attempts = 0;
    auto error = s_store.configure(limits, std::malloc, std::free);
    StateRequest request{};
    request.source = {source};
    request.epoch = {epoch};
    request.snapshot = true;
    request.request_id = request_id;
    const auto now = static_cast<uint64_t>(esp_timer_get_time());
    if (error == Protocol::RejectCode::None) error = s_store.begin(request);
    for (size_t offset = 0; error == Protocol::RejectCode::None && offset < size;) {
        auto count = static_cast<uint16_t>(std::min<size_t>(4096, size - offset));
        error = s_store.consume(input + offset, count);
        offset += count;
    }
    if (error == Protocol::RejectCode::None) {
        Protocol::TransferIdentity identity{};
        identity.source = {source};
        identity.epoch = {epoch};
        identity.revision = revision;
        identity.document_bytes = size;
        error = s_store.commit(identity, now, esp_timer_get_time());
    }
    if (error == Protocol::RejectCode::None) {
        s_colors.fill({});
        s_published = true;
    } else s_store.cancel();
    return static_cast<int>(error);
}

// chat: Stable native registry ID from the imported SIMULATED source.
// color: Known Codex project palette ID from that same projection.
// Returns the original unsupported, invalid input or capacity error.
LIVE_EXPORT int cody_host_set_chat_project_color(uint64_t chat, uint8_t color)
{
    if (!chat || !color || color > 12) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_store_mutex);
    if (!s_published) return ESP_ERR_INVALID_STATE;
    for (auto &entry : s_colors) {
        if (!entry.chat || entry.chat == chat) {
            entry = {chat, color};
            return ESP_OK;
        }
    }
    return ESP_ERR_NO_MEM;
}

// project: Originating project from the received question.
// chat_title: Originating chat title from that question.
uint8_t LUNASHELL::readCodexProjectColor(const char *project, const char *chat_title)
{
    if (!project || !chat_title || !*project || !*chat_title) return 0;
    std::lock_guard<std::mutex> lock(s_store_mutex);
    if (!s_published) return 0;
    StateQuery request{};
    request.kind = StateQueryKind::ActiveChats;
    StateQueryResult result{};
    uint8_t color = 0;
    bool matched = false;
    do {
        if (s_store.query(request, esp_timer_get_time(), true, result) != Protocol::RejectCode::None) return 0;
        const auto *page = std::get_if<StateChatPage>(&result.page);
        if (!page) return 0;
        for (unsigned i = 0; i < page->count; ++i) {
            const auto &chat = page->rows[i];
            if (std::strcmp(project, chat.project.data()) || std::strcmp(chat_title, chat.title.value.data())) continue;
            if (matched) return 0;
            matched = true;
            for (const auto &entry : s_colors) if (entry.chat == chat.id.value) color = entry.color;
        }
        request.cursor = result.next;
    } while (request.cursor.after);
    return color;
}

// callback: Active in-process SIMULATED endpoint, or null to detach after stopping native input.
// Exception: No exceptions. Real device firmware never links this host service.
LIVE_EXPORT void cody_host_bind_chat_reply(ReplySink callback) { s_reply_sink.store(callback); }

// callback: Active endpoint handling native terminal dismissals, or null to detach.
LIVE_EXPORT void cody_host_bind_chat_dismiss(DismissSink callback) { s_dismiss_sink.store(callback); }

// connected: Current authenticated loopback endpoint lease.
// request: Exact ID from the simulator transaction, or empty if it has no event.
// state: Semantic event state token observed by the endpoint.
// payload: Existing CCP payload encoding; never receives a pairing key or transcript.
// ttl: Remaining seconds of the endpoint's ticket.
// changed: Update the event revision only on a semantic change.
// Exception: Preserves decoder validation and device-snapshot errors.
LIVE_EXPORT int cody_host_publish_chat_event(bool connected, const char *request, const char *state,
    const char *payload, uint32_t ttl, bool changed)
{
    if (!request || !state || !payload || (request[0] && std::strlen(request) != 32)) return ESP_ERR_INVALID_ARG;
    LinkUpdate update{};
    update.connected = connected;
    update.changed = changed;
    auto &event = update.event;
    if (request[0]) {
        const auto error = decodeCodexEventPayload(payload, std::strlen(payload), event);
        if (error != ESP_OK) return error;
        bool valid = false;
        for (uint8_t i = 0; i <= static_cast<uint8_t>(CodexEventState::Rejected); ++i) {
            auto candidate = static_cast<CodexEventState>(i);
            if (std::strcmp(state, codexEventStateToken(candidate)) == 0) {
                event.state = candidate;
                valid = true;
                break;
            }
        }
        if (!valid) return ESP_ERR_INVALID_ARG;
        std::strcpy(event.request_id, request);
        event.data_valid = true;
        event.last_error = ESP_OK;
        event.health = DeviceHealth::Ready;
        event.last_success_at_us = esp_timer_get_time();
        event.expires_at_us = event.last_success_at_us + static_cast<int64_t>(ttl) * 1000000;
    }
    return snapshot_detail::apply_snapshot_mutation([](DeviceSnapshot &snapshot, void *context) {
        auto &u = *static_cast<LinkUpdate *>(context);
        auto &link = snapshot.radios.codex_link;
        link.state = u.connected ? CodexLinkState::Connected : CodexLinkState::Discovering;
        link.health = DeviceHealth::Ready;
        link.data_valid = u.connected;
        link.data_stale = !u.connected;
        link.last_error = u.connected ? ESP_OK : ESP_ERR_TIMEOUT;
        link.retained_link_present = true;
        if (u.connected) link.ready_at_us = link.last_success_at_us = esp_timer_get_time();
        if (u.changed) {
            u.event.revision = snapshot.codex_event.revision + 1;
            snapshot.codex_event = u.event;
        }
    }, &update, snapshot_detail::SnapshotPublicationPolicy::Required);
}
