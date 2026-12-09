/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_codex_browser.hpp"
#include "CODY_title_style.hpp"
#include "CODY_project_identity.hpp"
#include "CODY_typography.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "LUNASHELL_device_snapshot.hpp"
#include "CODY_flat_menu.hpp"
#include "CODY_page_marks.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_screen_resources.hpp"
#include "scene_data.hpp"

namespace CODY {
namespace {

using Action = CodexBrowserAction;
using Destination = CodexBrowserDestination;
using Route = CodexBrowserRoute;
using Icon = CODY2D::ActionIcon;
using Domain::Availability;
using Domain::Freshness;
using Domain::StateQueryKind;
using Domain::StateViewHealth;
using LUNASHELL::DeviceSnapshotService;

constexpr DamageRect kBounds{73, 68, 393, 393};
constexpr DamageRect kHubBounds{73, 73, 393, 407};
constexpr uint16_t kWhite = UI::Palette::text;
constexpr uint16_t kMuted = UI::Palette::muted;
constexpr uint16_t kAmber = UI::Palette::warning;
constexpr uint16_t kCyan = UI::Palette::cyan;
constexpr uint16_t kMint = Theme::secondary_muted;
constexpr int64_t kRefreshUs = 350000;
constexpr int kPickerTop = 166;
constexpr int kPickerRow = 60;
constexpr int kPickerHeight = 3 * kPickerRow;
constexpr int kPickerBottom = kPickerTop + kPickerHeight;
constexpr size_t kPickerFooter = kActiveChatLimit;

// count: Number of admitted rows, including any partly below the viewport.
int picker_scroll_limit(uint8_t count)
{
    return std::max(0, count * kPickerRow - kPickerHeight);
}

// out: Fixed display-owned caption buffer.
// text: Immutable ASCII text from the bounded projection or a literal.
template<size_t Size>
void copy(std::array<char, Size> &out, const char *text)
{
    out.fill(0);
    std::copy_n(text, std::min(std::strlen(text), Size - 1), out.data());
}

// route: Stable browser route identity.
// Exception: None.
const char *heading(Route route)
{
    switch (route) {
    case Route::Hub: return ScreenText::kCodex;
    case Route::Chats: return "Active chats";
    case Route::ChatActivity: return "Chat activity";
    case Route::ActivityDetail: return "Activity detail";
    case Route::Turns: return "Turns";
    case Route::Calls: return "Tool activity";
    case Route::ActiveCalls: return "Active tools";
    case Route::PendingQuestions: return "Pending questions";
    default: return "";
    }
}

// fact: Field evidence copied independently from the link lease.
const char *state_note(const Domain::StateFactView &fact)
{
    switch (fact.availability) {
    case Availability::Failed: return "Observation failed";
    case Availability::Conflict: return "Conflicting evidence";
    case Availability::Absent: return "No observed value";
    case Availability::Unsupported: return "Unsupported";
    case Availability::Unknown: return "Unknown";
    case Availability::Known: break;
    }
    switch (fact.freshness) {
    case Freshness::Historical: return "Historical";
    case Freshness::Stale: return "Stale";
    case Freshness::Unknown: return "Freshness unknown";
    case Freshness::Current: return nullptr;
    }
    return "Unknown";
}

// value: Typed turn execution, independent of outcome.
const char *execution(Domain::ExecutionState value)
{
    switch (value) {
    case Domain::ExecutionState::Queued: return "Queued";
    case Domain::ExecutionState::Running: return "Running";
    case Domain::ExecutionState::Waiting: return "Waiting";
    case Domain::ExecutionState::Stopped: return "Stopped";
    case Domain::ExecutionState::Interrupted: return "Interrupted";
    default: return "Unknown state";
    }
}

// value: Observed tool invocation state, not task success.
const char *call_state(Domain::CallState value)
{
    switch (value) {
    case Domain::CallState::Queued: return "Queued";
    case Domain::CallState::Running: return "Running";
    case Domain::CallState::Returned: return "Returned";
    case Domain::CallState::Failed: return "Failed";
    case Domain::CallState::Cancelled: return "Cancelled";
    default: return "Unknown state";
    }
}

// value: Observed result of this exact turn or call.
const char *outcome(Domain::Outcome value)
{
    switch (value) {
    case Domain::Outcome::Succeeded: return "Succeeded";
    case Domain::Outcome::Failed: return "Failed";
    case Domain::Outcome::Cancelled: return "Cancelled";
    default: return "Outcome unknown";
    }
}

// category: Native category supplying the generic fallback.
// name: Exact native identity supplying a provider icon when recognized.
Icon tool_icon(Domain::ToolCategory category, std::string_view name)
{
    constexpr std::string_view drive = "mcp__codex_apps__google_drive_";
    constexpr std::string_view github = "mcp__codex_apps__github_";
    if (name.starts_with(drive) && name.size() > drive.size()) return Icon::Drive;
    if (name.starts_with(github) && name.size() > github.size()) return Icon::Branch;
    if (name == "view_image" || name == "functions.view_image" || name == "image_gen.imagegen" ||
        name == "image_gen__imagegen") return Icon::Image;
    switch (category) {
    case Domain::ToolCategory::Command: return Icon::Terminal;
    case Domain::ToolCategory::FileRead: return Icon::PlanAccount;
    case Domain::ToolCategory::FileEdit: return Icon::Orientation;
    case Domain::ToolCategory::Search: return Icon::Qr;
    case Domain::ToolCategory::Browser: return Icon::Link;
    case Domain::ToolCategory::Agent: return Icon::Motion;
    case Domain::ToolCategory::Service: return Icon::Gear;
    default: return Icon::Gear;
    }
}

// destination: Presentation-only row owned by the current browser page.
// label: Bounded title or tool label.
// detail: Bounded typed status caption.
// icon: Semantic presentation artwork.
// color: Semantic glyph/secondary text color.
// control: Stable identity associated with the visible row, or empty for read-only rows.
void set_row(CodexBrowserRow &destination, const char *label, const char *detail,
             Icon icon, uint16_t color, CodexBrowserControl control = {})
{
    copy(destination.label, label);
    copy(destination.detail, detail);
    destination.icon = icon;
    destination.color = color;
    destination.control = control;
    destination.operation[0] = '\0';
}

// row: Prepared visual row containing a bounded status caption.
// fact: Exact typed field observation projected by the domain owner.
// value: Caption for its last admitted value.
void append_stale_state(CodexBrowserRow &row, const Domain::StateFactView &fact, const char *value)
{
    if (fact.availability != Availability::Known) return;
    if (fact.freshness == Freshness::Stale || fact.freshness == Freshness::Historical) {
        std::snprintf(row.detail.data(), row.detail.size(), "%s / %s", value,
            fact.freshness == Freshness::Historical ? "Historical" : "Stale");
    }
}

// destination: Status caption for an unavailable or rejected source.
// error: Original query or optional bookmark admission result.
void show_error(std::array<char, 72> &destination, esp_err_t error)
{
    if (error == ESP_ERR_INVALID_STATE || error == ESP_ERR_NOT_FOUND) {
        copy(destination, "Waiting for Codex state");
    } else if (error == ESP_ERR_NOT_SUPPORTED) {
        copy(destination, "Codex unavailable");
    } else {
        std::snprintf(destination.data(), destination.size(), "Error: %s", esp_err_to_name(error));
    }
}

// browser: Owner of the current route and its stable page trails.
CodexBrowserTrail &trail(CodexBrowser &browser)
{
    if (browser.route == Route::Chats) return browser.chats;
    if (browser.route == Route::Turns) return browser.turns;
    return browser.records;
}

// browser: Query scratch owned by the display worker.
// chat: Exact selected identity from the visible row or verified bookmark.
// Exception: Returns the canonical owner error for an unavailable query.
esp_err_t read_chat(CodexBrowser &browser, Domain::ChatId chat)
{
    Domain::StateQuery request{};
    request.kind = StateQueryKind::Chat;
    request.chat = chat;
    request.compact_chat_metadata = browser.route != Route::Turns;
    return DeviceSnapshotService::instance().readCodexDomainObservation(request, browser.observation);
}

// browser: Display-owned projection of the hub controls and optional Resume action.
// Exception: None. Query failures are shown in the page.
void read_hub(CodexBrowser &browser)
{
    auto &draft = browser.draft;
    draft.count = 4;
    set_row(draft.rows[0], ScreenText::kCodyNow, "", Icon::Motion, kMint, {Action::CodyNow});
    set_row(draft.rows[1], "Chats", "", Icon::PlanAccount, kCyan, {Action::Chats});
    set_row(draft.rows[2], "Active tools", "", Icon::Motion, kMint, {Action::ActiveCalls});
    set_row(draft.rows[3], ScreenText::kNotifications, "", Icon::Clock, kAmber,
        {Action::Events});

    auto &service = DeviceSnapshotService::instance();
    const auto summary_error = service.readCodexDomainObservation({}, browser.observation);
    if (summary_error == ESP_ERR_TIMEOUT ||
        (summary_error == ESP_OK && browser.observation.health == StateViewHealth::Unavailable)) {
        copy(draft.note, "Codex unavailable");
    } else if (summary_error != ESP_OK) {
        show_error(draft.note, summary_error);
    } else if (browser.observation.health == StateViewHealth::Historical) {
        copy(draft.note, "Historical summary");
    } else if (browser.observation.health != StateViewHealth::Live) {
        copy(draft.note, "Codex state is stale");
    } else {
        const auto &attention = browser.observation.attention;
        if (attention.questions_complete) {
            auto &detail = draft.rows[3].detail;
            std::snprintf(detail.data(), detail.size(), "%lu pending question%s",
                static_cast<unsigned long>(attention.pending_questions), attention.pending_questions == 1 ? "" : "s");
        }
        if (attention.calls_complete) {
            std::snprintf(draft.rows[2].detail.data(), draft.rows[2].detail.size(), "%lu in progress",
                static_cast<unsigned long>(attention.active_calls));
        } else {
            copy(draft.rows[2].detail, "Activity incomplete");
        }
        // Counts only describe current turns; incomplete coverage cannot prove zero.
        if (attention.turns_complete) {
            std::snprintf(draft.note.data(), draft.note.size(), "%lu working / %lu waiting",
                static_cast<unsigned long>(attention.running_turns),
                static_cast<unsigned long>(attention.waiting_turns));
        } else {
            copy(draft.note, "Turn activity incomplete");
        }
    }

    Domain::ChatId bookmark{};
    const auto bookmark_error = service.readCodexSelection(bookmark);
    if (bookmark_error == ESP_OK && bookmark.valid() && read_chat(browser, bookmark) == ESP_OK &&
        browser.observation.health == StateViewHealth::Live) {
        const auto *page = std::get_if<Domain::StateChatPage>(&browser.observation.page);
        if (page && page->count == 1 && page->rows[0].id == bookmark) draft.resume = bookmark;
    } else if (bookmark_error != ESP_OK && bookmark_error != ESP_ERR_NOT_FOUND &&
               bookmark_error != ESP_ERR_NOT_FINISHED && bookmark_error != ESP_ERR_NOT_SUPPORTED) {
        std::snprintf(draft.note.data(), draft.note.size(), "Bookmark: %s", esp_err_to_name(bookmark_error));
    }

    LUNASHELL::CodexRecoveryObservation recovery{};
    const auto recovery_error = service.readCodexRecovery(recovery);
    if (recovery_error == ESP_OK && recovery.attempt_count != 0) {
        // Historical attempts supply no current question, selection or Send action.
        copy(draft.note, "Saved reply unconfirmed");
    } else if (recovery_error != ESP_OK && recovery_error != ESP_ERR_NOT_FOUND &&
               recovery_error != ESP_ERR_NOT_SUPPORTED && recovery_error != ESP_ERR_NOT_FINISHED) {
        std::snprintf(draft.note.data(), draft.note.size(), "Recovery: %s", esp_err_to_name(recovery_error));
    }
}

// browser: Current route and stable selected identities.
// position: Page history scoped to one generation.
Domain::StateQuery page_request(const CodexBrowser &browser, const CodexBrowserTrail &position)
{
    Domain::StateQuery request{};
    request.cursor = position.cursor;
    switch (browser.route) {
    case Route::Chats:
        request.kind = StateQueryKind::ActiveChats;
        break;
    case Route::ChatActivity:
        request.kind = StateQueryKind::ChatActivity;
        request.chat = browser.chat;
        if (browser.first_activity_key != 0) {
            request.cursor = {};
            request.activity_anchor = browser.first_activity_key;
        }
        break;
    case Route::Turns: request.kind = StateQueryKind::Turns; request.chat = browser.chat; break;
    case Route::Calls: request.kind = StateQueryKind::Calls; request.turn = browser.turn; break;
    case Route::ActiveCalls: request.kind = StateQueryKind::ActiveCalls; break;
    case Route::PendingQuestions: request.kind = StateQueryKind::PendingQuestions; break;
    default: break;
    }
    return request;
}

// draft: Bounded visual projection owned by the display worker.
// source: Copied rows from one committed generation.
// saved: Confirmed local bookmark, or an empty identity while unavailable.
void project_chats(CodexBrowserPage &draft, const Domain::StateChatPage &source, Domain::ChatId saved)
{
    for (uint8_t index = 0; index < source.count && draft.count < kActiveChatLimit; ++index) {
        const auto &row = source.rows[index];
        const auto *title = row.title.fact.availability == Availability::Known && row.title.value[0]
            ? row.title.value.data() : "Untitled chat";
        const auto *project = row.project[0] ? row.project.data() : "Project unavailable";
        auto &visual = draft.rows[draft.count++];
        set_row(visual, title, project, Icon::Branch, codex_project_color(row.project_color), {Action::Chat, row.id.value});
        const char *marker = row.pending_question ? "? " : saved.valid() && row.id == saved ? "Following / " : "";
        if (marker[0]) std::snprintf(visual.detail.data(), visual.detail.size(), "%s%.*s", marker,
            static_cast<int>(visual.detail.size() - std::strlen(marker) - 1), project);
    }
}

// browser: Owns the copied first five active rows and the single shared query scratch.
// A revision change between cursor reads restarts the whole projection once.
// Returns the canonical observation error without publishing a mixed list.
esp_err_t read_chat_picker(CodexBrowser &browser)
{
    auto &draft = browser.draft;
    auto &result = browser.observation;
    for (int attempt = 0; attempt < 2; ++attempt) {
        Domain::StateQuery request{};
        request.kind = StateQueryKind::ActiveChats;
        draft.count = 0;
        do {
            const auto error = DeviceSnapshotService::instance().readCodexDomainObservation(request, result);
            if (error == ESP_ERR_INVALID_STATE && request.cursor.after != 0) break;
            if (error != ESP_OK) return error;
            if (result.health != StateViewHealth::Live) {
                draft.count = 0;
                copy(draft.note, "Waiting for live chats");
                return ESP_OK;
            }
            const auto *page = std::get_if<Domain::StateChatPage>(&result.page);
            if (!page) return ESP_ERR_INVALID_RESPONSE;
            if (request.cursor.after && draft.generation != result.generation) break;
            draft.generation = result.generation;
            draft.source = result.summary.source;
            project_chats(draft, *page, draft.followed);
            if (!result.next.after || draft.count == kActiveChatLimit) {
                if (!draft.count) copy(draft.note,
                    result.coverage[static_cast<uint8_t>(Domain::EntityKind::Chat)].state == Domain::CoverageState::Complete
                    ? "No active chats" : "Chat activity unavailable");
                return ESP_OK;
            }
            if (!page->count || request.cursor.after == result.next.after) return ESP_ERR_INVALID_RESPONSE;
            request.cursor = result.next;
        } while (true);
    }
    return ESP_ERR_INVALID_STATE;
}

// draft: Bounded visual projection owned by the display worker.
// source: Copied rows from the selected chat.
// current: Its same-generation current turn, if known.
void project_turns(CodexBrowserPage &draft, const Domain::StateTurnPage &source, Domain::TurnId current)
{
    draft.count = source.count;
    for (uint8_t index = 0; index < source.count; ++index) {
        const auto &row = source.rows[index];
        const auto *note = state_note(row.execution.fact);
        auto &visual = draft.rows[index];
        set_row(visual, row.id == current ? "Current activity" : "Turn",
            note ? note : execution(row.execution.value), Icon::Clock, note ? kAmber : kCyan,
            {Action::Turn, row.id.value});
        append_stale_state(visual, row.execution.fact, execution(row.execution.value));
        if (!note && row.outcome.fact.availability == Availability::Known &&
            row.outcome.fact.freshness == Freshness::Current && row.outcome.value != Domain::Outcome::Unknown) {
            std::snprintf(visual.detail.data(), visual.detail.size(), "%s / %s",
                execution(row.execution.value), outcome(row.outcome.value));
        }
    }
}

// draft: Bounded visual projection owned by the display worker.
// source: Copied tool rows and their referenced definitions.
// activity: Allows grouped event controls only in the selected chat.
// Exception: No exceptions; source freshness controls which status details can be shown.
void project_calls(CodexBrowserPage &draft, const Domain::StateCallPage &source, bool activity)
{
    draft.count = source.count;
    for (uint8_t index = 0; index < source.count; ++index) {
        const auto &row = source.rows[index];
        const auto *note = state_note(row.state.fact);
        const auto *label = row.label.fact.availability == Availability::Known && row.label.value[0] != '\0'
            ? row.label.value.data() : row.original_name.data();
        const char *state = call_state(row.state.value);
        auto &visual = draft.rows[index];
        set_row(visual, label[0] ? label : "Unknown tool", note ? note : state,
            tool_icon(row.category.fact.availability == Availability::Known ? row.category.value : Domain::ToolCategory::Unknown,
                row.original_name.data()),
            note ? kAmber : kCyan);
        if (activity) {
            visual.control = {Action::ActivityDetail, row.activity_key};
            if (row.activity_kind == Domain::StateActivityKind::Compaction) {
                set_row(visual, "Context compacted", "", Icon::Rotate, kMint, visual.control);
                continue;
            }
            const bool command = row.category.fact.availability == Availability::Known &&
                row.category.value == Domain::ToolCategory::Command;
            // Expose only a supplied display label from this exact operation. Provider-native tool names stay on the PC.
            const bool named = row.label.fact.availability == Availability::Known && row.label.value[0] &&
                std::strcmp(row.label.value.data(), row.original_name.data()) != 0;
            if (named) {
                const auto *description = row.label.value.data();
                if (std::strncmp(description, "Tool: ", 6) == 0 && description[6]) description += 6;
                copy(visual.operation, description);
                copy(visual.label, description);
            } else copy(visual.label, command ? "Command" : "Tool activity");
            if (row.command_count > 1 && command) {
                std::snprintf(visual.label.data(), visual.label.size(), "Ran %u commands", unsigned(row.command_count));
            } else if (row.command_count > 1) {
                std::snprintf(visual.label.data(), visual.label.size(), "%.*s (%u)",
                    96, named ? visual.operation.data() : "Tool activity", unsigned(row.command_count));
            }
        }
        append_stale_state(visual, row.state.fact, state);
        const char *result = outcome(row.outcome.value);
        if (!note && row.outcome.fact.availability == Availability::Known &&
            row.outcome.fact.freshness == Freshness::Current && row.outcome.value != Domain::Outcome::Unknown &&
            std::strcmp(state, result) != 0) {
            std::snprintf(visual.detail.data(), visual.detail.size(), "%s / %s", state, result);
        }
    }
}

// draft: Display-owned read-only rows, independent of the signed reply owner.
// source: Pending question projections from one committed generation.
void project_questions(CodexBrowserPage &draft, const Domain::StateQuestionPage &source)
{
    draft.count = source.count;
    for (uint8_t index = 0; index < source.count; ++index) {
        const auto &row = source.rows[index];
        const bool prompt_known = row.prompt.fact.availability == Availability::Known && row.prompt.value[0] != '\0';
        auto &visual = draft.rows[index];
        set_row(visual, prompt_known ? row.prompt.value.data() : "Question text unavailable",
            "", Icon::Clock, kAmber);
        if (const auto *note = state_note(row.state.fact)) {
            copy(visual.detail, note);
            continue;
        }
        if (prompt_known && row.prompt.fact.freshness != Freshness::Current) {
            copy(visual.detail, "Text not current");
            continue;
        }
        if (row.chat.fact.availability == Availability::Absent) {
            copy(visual.detail, "No linked chat");
            continue;
        }
        if (row.chat.fact.availability != Availability::Known || !row.chat.value.valid()) {
            copy(visual.detail, "Chat link unknown");
            continue;
        }
        if (row.chat.fact.freshness != Freshness::Current) {
            copy(visual.detail, "Chat link stale");
            continue;
        }
        const auto *title = row.chat_title[0] ? row.chat_title.data() : "Title unavailable";
        const bool linked_turn = row.turn.fact.availability == Availability::Known &&
            row.turn.fact.freshness == Freshness::Current && row.turn.value.valid();
        // Keep the association cue visible even when the title needs ellipsis.
        const auto title_limit = static_cast<int>(visual.detail.size() - sizeof("Turn / "));
        std::snprintf(visual.detail.data(), visual.detail.size(), "%s / %.*s",
            linked_turn ? "Turn" : "Chat", title_limit, title);
    }
}

// browser: Current scope, page trail, and caller-owned query scratch.
// Returns false only while the transport is refreshing the exact activity page restored after a question.
bool read_page(CodexBrowser &browser)
{
    auto &service = DeviceSnapshotService::instance();
    auto &draft = browser.draft;
    auto &position = trail(browser);
    Domain::TurnId current{};
    uint64_t header_generation = 0;
    std::array<char, 72> parent{};
    if (browser.route == Route::Chats || browser.route == Route::ChatActivity) {
        Domain::ChatId saved{};
        const auto error = service.readCodexSelection(saved);
        draft.follow_available = error == ESP_OK || error == ESP_ERR_NOT_FOUND;
        if (error == ESP_OK) draft.followed = saved;
        if (browser.saving_follow && draft.follow_available) {
            if (draft.followed != browser.saving_bookmark) browser.selection_error = ESP_ERR_INVALID_RESPONSE;
            else if (browser.route == Route::ChatActivity) browser.bookmark_sound_pending = true;
            browser.saving_follow = false;
            browser.saving_bookmark = {};
        } else if (!draft.follow_available && error != ESP_ERR_NOT_FINISHED && error != ESP_ERR_TIMEOUT) {
            browser.selection_error = error;
            browser.saving_follow = false;
            browser.saving_bookmark = {};
        }
    }
    if (browser.route == Route::Chats) {
        const auto error = read_chat_picker(browser);
        if (error != ESP_OK) {
            draft.count = 0;
            show_error(draft.note, error);
        } else if (browser.selection_error != ESP_OK) {
            show_error(draft.note, browser.selection_error);
        }
        return true;
    }
    if ((browser.route == Route::Turns || browser.route == Route::ChatActivity) && read_chat(browser, browser.chat) == ESP_OK) {
        const auto *page = std::get_if<Domain::StateChatPage>(&browser.observation.page);
        if (page && page->count == 1) {
            const auto &chat = page->rows[0];
            header_generation = browser.observation.generation;
            if (chat.title.fact.availability == Availability::Known) {
                copy(parent, chat.title.value.data());
                if (browser.route == Route::ChatActivity) copy(draft.heading, chat.title.value.data());
            }
            if (browser.route == Route::ChatActivity) {
                draft.project_color = chat.project_color;
                copy(draft.project, chat.project[0] ? chat.project.data() : "Project unavailable");
                draft.follow_available &= browser.observation.health == StateViewHealth::Live;
            }
            if (chat.current_turn.fact.availability == Availability::Known &&
                chat.current_turn.fact.freshness == Freshness::Current) current = chat.current_turn.value;
        }
    } else if (browser.route == Route::Calls) {
        Domain::StateQuery request{};
        request.kind = StateQueryKind::Turn;
        request.turn = browser.turn;
        if (service.readCodexDomainObservation(request, browser.observation) == ESP_OK) {
            const auto *page = std::get_if<Domain::StateTurnPage>(&browser.observation.page);
            if (page && page->count == 1) {
                const auto &turn = page->rows[0];
                const auto *note = state_note(turn.execution.fact);
                header_generation = browser.observation.generation;
                copy(parent, note ? note : execution(turn.execution.value));
            }
        }
    }

    auto error = service.readCodexDomainObservation(page_request(browser, position), browser.observation);
    if (error == ESP_ERR_INVALID_STATE && position.cursor.generation != 0 &&
        browser.route == Route::ChatActivity && browser.first_activity_key == 0) {
        // A swipe can straddle a commit. Renew the cursor metadata only inside the same source and epoch.
        Domain::StateSummary previous{};
        previous.source = position.cursor.source;
        previous.epoch = position.cursor.epoch;
        if (service.readCodexDomainObservation({}, browser.observation) == ESP_OK &&
            browser.observation.summary.source == previous.source && browser.observation.summary.epoch == previous.epoch) {
            position.cursor.generation = browser.observation.generation;
            position.cursor.revision = browser.observation.summary.revision;
            error = service.readCodexDomainObservation(page_request(browser, position), browser.observation);
        }
    }
    if (error == ESP_ERR_INVALID_STATE && position.cursor.generation != 0 && browser.route != Route::ChatActivity) {
        // Any intervening commit retires the cursor. Start at the first page
        // under the same identity scope instead of moving the selection.
        position.reset();
        error = service.readCodexDomainObservation(page_request(browser, position), browser.observation);
    }
    if (browser.awaiting_returned_activity && browser.route == Route::ChatActivity &&
        error == ESP_ERR_NOT_FINISHED && browser.first_activity_key && browser.page.count &&
        browser.page.source == browser.chat.source && browser.page.rows[0].control.id == browser.first_activity_key) {
        return false;
    }
    browser.awaiting_returned_activity = false;
    if (error != ESP_OK) {
        if (browser.route == Route::PendingQuestions && error == ESP_ERR_NOT_SUPPORTED) {
            // The signed inbox can still serve questions without state-v1 question coverage.
            copy(draft.note, "Open Notifications to reply");
        } else if (error == ESP_ERR_NOT_FOUND && (browser.route == Route::Turns || browser.route == Route::Calls)) {
            copy(draft.note, "Selection unavailable");
        } else {
            show_error(draft.note, error);
        }
        return true;
    }

    const auto &result = browser.observation;
    draft.generation = result.generation;
    draft.source = result.summary.source;
    draft.next = result.next;
    draft.previous = position.count != 0;
    if (const auto *turns = std::get_if<Domain::StateTurnPage>(&result.page)) {
        project_turns(draft, *turns, header_generation == result.generation ? current : Domain::TurnId{});
    } else if (const auto *calls = std::get_if<Domain::StateCallPage>(&result.page)) {
        project_calls(draft, *calls, browser.route == Route::ChatActivity);
        if (browser.route == Route::ChatActivity && position.count > 0 && draft.count > 0)
            browser.first_activity_key = draft.rows[0].control.id;
    } else if (const auto *questions = std::get_if<Domain::StateQuestionPage>(&result.page)) {
        project_questions(draft, *questions);
    }

    auto kind = Domain::EntityKind::ToolCall;
    switch (browser.route) {
    case Route::Chats: kind = Domain::EntityKind::Chat; break;
    case Route::Turns: kind = Domain::EntityKind::Turn; break;
    case Route::PendingQuestions: kind = Domain::EntityKind::Question; break;
    default: break;
    }
    // A last page establishes a total only for this complete, live generation.
    // Unvisited cursor pages never imply an exact future total.
    const bool complete = result.health == StateViewHealth::Live && result.generation != 0 &&
        result.coverage[static_cast<uint8_t>(kind)].state == Domain::CoverageState::Complete;
    if (!complete || (position.known_generation != 0 && position.known_generation != result.generation)) {
        position.known_generation = 0;
        position.known_page_count = 0;
    }
    if (complete && result.next.after == 0) {
        position.known_generation = result.generation;
        position.known_page_count = static_cast<uint8_t>(position.count + 1U);
    }
    draft.page_index = position.count;
    if (complete && position.known_generation == result.generation &&
        position.known_page_count > position.count) {
        draft.known_page_count = position.known_page_count;
    }
    if (result.health != StateViewHealth::Live) {
        copy(draft.note, "Historical / stale data");
    } else if (result.coverage[static_cast<uint8_t>(kind)].state != Domain::CoverageState::Complete) {
        copy(draft.note, "Coverage incomplete");
    } else if (draft.count == 0) {
        const char *empty = "No records";
        if (browser.route == Route::ChatActivity) empty = "No activity reported";
        if (browser.route == Route::Chats) empty = "No active chats";
        if (browser.route == Route::ActiveCalls) empty = "No active tools reported";
        if (browser.route == Route::PendingQuestions) empty = "No pending questions";
        copy(draft.note, empty);
    } else if (browser.route != Route::ChatActivity && parent[0] && header_generation == result.generation) {
        copy(draft.note, parent.data());
    }
    if (browser.saving_follow) copy(draft.note, "Saving subscription");
    if (browser.selection_error != ESP_OK) {
        std::snprintf(draft.note.data(), draft.note.size(), "Selection: %s", esp_err_to_name(browser.selection_error));
    }
    return true;
}

// left: Last rendered presentation, including retired control IDs.
// right: Newly projected captions and controls.
bool same_page(const CodexBrowserPage &left, const CodexBrowserPage &right)
{
    if (left.count != right.count || std::strcmp(left.note.data(), right.note.data()) != 0 ||
        left.heading != right.heading || left.project != right.project || left.project_color != right.project_color || left.followed != right.followed ||
        left.follow_available != right.follow_available || left.source != right.source || left.resume != right.resume ||
        left.generation != right.generation ||
        left.previous != right.previous || left.next.after != right.next.after ||
        left.page_index != right.page_index || left.known_page_count != right.known_page_count) return false;
    for (uint8_t index = 0; index < left.count; ++index) {
        const auto &a = left.rows[index];
        const auto &b = right.rows[index];
        if (std::strcmp(a.label.data(), b.label.data()) != 0 || std::strcmp(a.detail.data(), b.detail.data()) != 0 ||
            a.operation != b.operation || !(a.control == b.control) || a.icon != b.icon || a.color != b.color) return false;
    }
    return true;
}

// browser: Display owner with fixed text-line slots.
// text: ASCII source caption, copied and ellipsized before preparing glyphs.
// font: Existing native caption face; fitting uses measured glyph widths.
// slot: Exact safe rectangle for the text line.
// color: Native RGB565 ink.
// centered: True for headings/footer rather than row titles.
// compact: Optional smaller face used only if it preserves the entire caption.
// Exception: Preserves native font/layout error.
esp_err_t add_line(CodexBrowser &browser, const char *text, const CODY2D::MonoFont &font,
                   CODY2D::Rect slot, uint16_t color, bool centered, const CODY2D::MonoFont *compact = nullptr)
{
    if (!text[0]) return ESP_OK;
    if (browser.line_count == browser.lines.size() || slot.height < font.height ||
        slot.width < font.width || font.advance == 0) return ESP_ERR_INVALID_SIZE;
    auto &prepared = browser.lines[browser.line_count];
    if (browser.line_count == 0) {
        const auto length = std::strlen(text);
        // Heading is a literal or a member of the retained page (valid until the frame retires).
        prepared.line.text = {text, static_cast<uint16_t>(length)};
        ++browser.line_count;
        return ESP_OK;
    }
    const auto *face = &font;
    if (compact != nullptr && compact->height <= slot.height) {
        const CODY2D::TextSpan full{text, static_cast<uint16_t>(std::strlen(text))};
        uint32_t full_width = 0;
        auto error = CODY2D::measure_text_width(font, full, full_width);
        if (error != ESP_OK) return error;
        if (full_width > slot.width) {
            error = CODY2D::measure_text_width(*compact, full, full_width);
            if (error != ESP_OK) return error;
            if (full_width <= slot.width) face = compact;
        }
    }
    const auto error = FlatMenuRow::prepare_label(*face, text, slot, color,
        prepared.text.data(), prepared.text.size(), prepared.line);
    if (error != ESP_OK) return error;
    uint32_t width = 0;
    const auto measured = CODY2D::measure_text_width(*face, prepared.line.text, width);
    if (measured != ESP_OK) return measured;
    if (width > slot.width) return ESP_ERR_INVALID_SIZE;
    const auto x = slot.x + (centered ? (slot.width - width) / 2U : 0U);
    prepared.line.origin.x = static_cast<int16_t>(x);
    prepared.line.bounds.x = static_cast<uint16_t>(x);
    ++browser.line_count;
    return ESP_OK;
}

// browser: Last prepared panel.
// index: Fixed button slot, separately tracked for touch.
// bounds: Complete touch area within the circular safe square.
// action: Semantic target for this button.
// caption: Static English button caption.
// icon: Existing semantic glyph, or None for a text-only action.
// Exception: Preserves native glyph preparation errors.
esp_err_t add_button(CodexBrowser &browser, uint8_t index, CODY2D::Rect bounds,
                     CodexBrowserControl action, const char *caption, Icon icon = Icon::None)
{
    auto &control = browser.controls[index];
    control.bounds = bounds;
    browser.actions[index] = action;
    control.corner_radius = bounds.height / 2U;
    const auto tone = action.action == Action::Resume ? UI::ButtonTone::Positive : UI::ButtonTone::Primary;
    UI::style_raised_button(control, tone);
    const auto &font = SceneData::body_font;
    const CODY2D::TextSpan span{caption, static_cast<uint16_t>(std::strlen(caption))};
    uint32_t width = 0;
    const auto error = CODY2D::measure_text_width(font, span, width);
    if (error != ESP_OK) return error;
    constexpr uint16_t kFooterIconSize = 16;
    constexpr uint16_t kFooterIconGap = 1;
    const uint16_t content_height = static_cast<uint16_t>(font.height +
        (icon == Icon::None ? 0U : kFooterIconSize + kFooterIconGap));
    if (width > bounds.width || content_height > bounds.height) return ESP_ERR_INVALID_SIZE;
    const auto top = static_cast<uint16_t>(bounds.y + (bounds.height - content_height) / 2U);
    if (icon != Icon::None) {
        control.icon = icon;
        control.icon_center = {static_cast<int16_t>(bounds.x + bounds.width / 2U),
            static_cast<int16_t>(top + kFooterIconSize / 2U)};
    }
    return CODY2D::prepare_text_line(font, span, {
        static_cast<int16_t>(bounds.x + (bounds.width - width) / 2U),
        static_cast<int16_t>(top + (icon == Icon::None ? 0U : kFooterIconSize + kFooterIconGap))},
        UI::raised_button_ink(tone), control.caption);
}

// browser: Retains the text and hit target for the activity footer.
// action: Follow the selected chat or open the remaining notices.
// caption: Stable, printable UI string for the action.
// checked: Draw the check inline when this is the followed chat.
// Exception: Returns the measuring or text preparation error.
esp_err_t add_chat_footer(CodexBrowser &browser, CodexBrowserControl action, const char *caption, bool checked)
{
    const size_t slot = browser.route == Route::Chats ? kPickerFooter : 3;
    auto &control = browser.controls[slot];
    control = {};
    control.bounds = {113, 348, 240, 52};
    browser.actions[slot] = action;
    const auto &font = SceneData::body_font;
    const CODY2D::TextSpan span{caption, static_cast<uint16_t>(std::strlen(caption))};
    uint32_t width = 0;
    auto error = CODY2D::measure_text_width(font, span, width);
    if (error != ESP_OK) return error;
    const uint16_t inset = checked ? 23 : 0;
    if (width + inset > control.bounds.width) return ESP_ERR_INVALID_SIZE;
    const auto left = static_cast<int16_t>((466 - width - inset) / 2);
    if (checked) {
        control.icon = Icon::Check;
        control.icon_color = kMint;
        control.icon_center = {static_cast<int16_t>(left + 8), 374};
    }
    return CODY2D::prepare_text_line(font, span,
        {static_cast<int16_t>(left + inset), static_cast<int16_t>(374 - font.height / 2)}, kMint, control.caption);
}

// browser: Captured page from one canonical generation.
// Exception: Returns the first preparation error from the native renderer.
esp_err_t prepare_layout(CodexBrowser &browser)
{
    browser.line_count = 0;
    browser.controls = {};
    browser.actions = {};
    browser.paging_hint = {};
    const auto &page = browser.page;
    const bool hub = browser.route == Route::Hub;
    const bool activity = browser.route == Route::ChatActivity;
    auto error = add_line(browser, page.heading[0] ? page.heading.data() : heading(browser.route),
        SceneData::title_font, {73, 89, 320, 44}, kWhite, true);
    if (error == ESP_OK && activity && page.project[0]) {
        error = add_line(browser, page.project.data(), Typography::secondary(), {126, 72, 240, 22},
            codex_project_color(page.project_color), false);
    }
    if (error == ESP_OK) error = add_line(browser, page.note.data(), Typography::secondary(),
        {73, 136, 320, static_cast<uint16_t>(hub ? 21 : 26)}, kMuted, true);
    for (uint8_t index = 0; error == ESP_OK && index < page.count; ++index) {
        const auto y = static_cast<uint16_t>(hub ? 158 + index * 50 :
            (browser.route == Route::Chats ? kPickerTop : 168) + index * kPickerRow);
        const auto &row = page.rows[index];
        auto &control = browser.controls[index];
        control.bounds = {93, y, 280, static_cast<uint16_t>(hub ? 49 : 56)};
        control.top_color = Theme::controls_browser_row_top;
        control.bottom_color = Theme::controls_browser_row_bottom;
        control.corner_radius = 16;
        control.border_color = Theme::controls_browser_row_border;
        control.icon = row.icon;
        control.icon_center = {120, static_cast<int16_t>(y + (hub ? 24 : 28))};
        control.icon_color = row.color;
        browser.actions[index] = row.control;
        const bool picker = browser.route == Route::Chats;
        const unsigned label_top = picker ? 25U : hub ? (row.detail[0] == '\0' ? 12U : 0U) : 3U;
        const CODY2D::Rect label_bounds{141, static_cast<uint16_t>(y + label_top), 224, 25};
        error = add_line(browser, row.label.data(), Typography::system(), label_bounds, kWhite, false,
            &Typography::secondary());
        if (error == ESP_OK) error = add_line(browser, row.detail.data(), Typography::secondary(),
            {141, static_cast<uint16_t>(y + (picker ? 2 : hub ? 24 : 28)), 224, 25}, picker ? row.color : kMuted, false);
    }
    if (error != ESP_OK) return error;
    if (hub) {
        if (page.resume.valid()) {
            error = add_button(browser, 4, {113, 362, 240, 42}, {Action::Resume, page.resume.value}, "Following", Icon::Check);
        }
    } else if (activity && page.follow_available && !browser.saving_follow) {
        const bool following = page.followed == browser.chat;
        error = add_chat_footer(browser, {Action::Follow, browser.chat.value}, following ? "Following" : "Follow", following);
    } else if (browser.route == Route::Chats) {
        error = add_chat_footer(browser, {Action::Events}, "Other notices", false);
    } else if (browser.route == Route::PendingQuestions) {
        // Canonical previews are read-only; Notifications opens the signed detail.
        error = add_button(browser, 3, {113, 350, 240, 42}, {Action::Events}, ScreenText::kNotifications);
        if (error == ESP_OK && browser.navigation_pulse)
            UI::style_raised_button(browser.controls[3], UI::ButtonTone::Positive);
    } else if (browser.route == Route::Turns) {
        // This opens the PC-followed chat, which can differ from the local bookmark.
        error = add_button(browser, 3, {113, 350, 240, 42}, {Action::CurrentTurn}, "PC chat activity");
        if (error == ESP_OK && browser.navigation_pulse)
            UI::style_raised_button(browser.controls[3], UI::ButtonTone::Positive);
    } else if ((page.previous || page.next.after != 0) &&
               (page.known_page_count == 0 || page.known_page_count > 16)) {
        // Only a cursor is known; invite paging without presenting a made-up total.
        static constexpr char text[] = "Swipe to browse";
        const CODY2D::TextSpan span{text, sizeof(text) - 1U};
        uint32_t width = 0;
        error = CODY2D::measure_text_width(SceneData::body_font, span, width);
        if (error == ESP_OK && width > 260) error = ESP_ERR_INVALID_SIZE;
        if (error == ESP_OK) error = CODY2D::prepare_text_line(SceneData::body_font, span,
            {static_cast<int16_t>((466U - width) / 2U), 350}, kMuted, browser.paging_hint);
    }
    return error;
}

// browser: Retained, bounded chat projection with row geometry in content coordinates.
// strip: Borrowed screen tile respecting stride and byte order.
// row: First logical tile row.
// column: First logical tile column.
// Returns the first native drawing error.
esp_err_t draw_chat_picker(const CodexBrowser &browser, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    auto error = UI::draw_text_action(browser.controls[kPickerFooter], strip, row, column, 16);
    uint8_t first_line = 1;
    if (error == ESP_OK && browser.page.note[0]) {
        const auto &note = browser.lines[first_line++].line;
        error = CODY2D::draw_text_rows(note, note.text.length, strip, row, column);
    }
    const int top = std::max<int>(row, kPickerTop);
    const int bottom = std::min<int>(row + strip.height, kPickerBottom);
    if (error != ESP_OK || top >= bottom) return error;
    auto clipped = strip;
    const auto skip = static_cast<uint32_t>((top - row) * strip.stride);
    clipped.pixels += skip;
    clipped.pixel_capacity -= skip;
    clipped.height = static_cast<uint16_t>(bottom - top);
    const auto virtual_top = static_cast<uint16_t>(top + browser.chat_scroll);
    for (uint8_t i = 0; error == ESP_OK && i < browser.page.count; ++i) {
        if (!codex_chat_row_visible(browser, i)) continue;
        error = FlatMenuRow::draw(browser.controls[i], 30, clipped, virtual_top, column);
        for (unsigned n = 0; n < 2 && error == ESP_OK; ++n) {
            const auto &line = browser.lines[first_line + 2 * i + n].line;
            error = CODY2D::draw_text_rows(line, line.text.length, clipped, virtual_top, column);
        }
    }
    const int limit = picker_scroll_limit(browser.page.count);
    const int left = std::max<int>(column, 381);
    const int right = std::min<int>(column + strip.width, 385);
    if (error != ESP_OK || !limit || right <= left) return error;
    const int thumb_height = kPickerHeight * kPickerHeight / (kPickerHeight + limit);
    const int thumb_top = kPickerTop + browser.chat_scroll * (kPickerHeight - thumb_height) / limit;
    for (int y = top; y < bottom; ++y) {
        const auto color = (y >= thumb_top && y < thumb_top + thumb_height) ? kMint : Theme::dashboard_track;
        auto *begin = strip.pixels + (y - row) * strip.stride + left - column;
        std::fill_n(begin, right - left, CODY2D::rgb565_native_to_stored(color, strip.byte_order));
    }
    return ESP_OK;
}

// state: Immutable display-owner panel through strip retirement.
// strip: Borrowed native RGB565 tile.
// row: Logical first row of the tile.
// column: Logical first column of the tile.
// Exception: Returns the first native raster error.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    if (!state) return ESP_ERR_INVALID_ARG;
    const auto &browser = *static_cast<const CodexBrowser *>(state);
    if (browser.route == Route::Chats) return draw_chat_picker(browser, strip, row, column);
    auto error = FlatMenu::draw(browser.controls.data(), browser.controls.size(), browser.page.count,
        strip, row, column);
    if (error != ESP_OK) return error;
    if (browser.route == Route::ChatActivity && browser.page.project[0]) {
        error = CODY2D::draw_action_icon_rows(Icon::Branch, {98, 72, 21, 21}, codex_project_color(browser.page.project_color),
            strip, row, column);
        if (error != ESP_OK) return error;
    }
    for (uint8_t index = 0; index < browser.line_count; ++index) {
        const auto &line = browser.lines[index].line;
        if (index == 1 && browser.page.note[0] != '\0') {
            ScreenHeader header{};
            header.description = &line;
            error = ScreenContent::draw_decoration(header, strip, row, column);
        } else {
            error = index == 0 ? ESP_OK : CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
        }
        if (error != ESP_OK) return error;
    }
    if (browser.paging_hint.valid) {
        error = CODY2D::draw_text_rows(browser.paging_hint, browser.paging_hint.text.length,
            strip, row, column);
        if (error != ESP_OK) return error;
    }
    if (browser.route != Route::Hub && browser.page.known_page_count > 1 && browser.page.known_page_count <= 16) {
        // Questions reserve the footer for the signed Notifications action.
        const uint16_t top = browser.route == Route::PendingQuestions || browser.route == Route::Turns ||
            browser.route == Route::ChatActivity || browser.route == Route::Chats ? 340 : 370;
        return draw_page_marks(browser.page.page_index, browser.page.known_page_count, strip, row, column, top);
    }
    return ESP_OK;
}

// browser: Owner of the visible bounded page.
// chat: Exact row or resume target to confirm against the current generation.
// Exception: A stale identity leaves the picker visible and displays the read error.
void choose_chat(CodexBrowser &browser, Domain::ChatId chat)
{
    const auto error = read_chat(browser, chat);
    const auto *page = std::get_if<Domain::StateChatPage>(&browser.observation.page);
    if (error != ESP_OK || !page || page->count != 1 || page->rows[0].id != chat) {
        browser.selection_error = error != ESP_OK ? error : ESP_ERR_INVALID_STATE;
        return;
    }
    browser.chat = chat;
    browser.records.reset();
    browser.first_activity_key = 0;
    browser.resume_activity_frame = false;
    browser.awaiting_returned_activity = false;
    browser.route = Route::ChatActivity;
    browser.refresh_at_us = 0;
}

// browser: Fully prepared native browser layout.
// content: Receives its heading, raster and control revision.
// Returns the original screen attachment error.
esp_err_t attach_browser_content(CodexBrowser &browser, SceneContent &content)
{
    ScreenHeader header{};
    header.title = browser.lines[0].line.text;
    header.title_bounds = {73, static_cast<uint16_t>(browser.route == Route::ChatActivity ? 98 : 89), 320, 44};
    const auto error = ScreenContent::attach(content, browser.route == Route::Hub ? kHubBounds : kBounds,
        &browser, browser.revision, draw_rows, header);
    if (error != ESP_OK) return error;
    content.control_revision = browser.revision;
    return ESP_OK;
}

} // namespace

// browser: Display-owned navigation, fresh entry from the native Tools page.
void open_codex_browser(CodexBrowser &browser)
{
    browser.route = Route::Hub;
    browser.from_notifications = false;
    browser.refresh_at_us = 0;
    browser.selection_error = ESP_OK;
    browser.bookmark_sound_pending = false;
}

// browser: Opens the active picker. Following a chat remains independent of entering from BOOT.
void open_chat_notifications(CodexBrowser &browser)
{
    open_codex_browser(browser);
    browser.from_notifications = true;
    browser.route = Route::Chats;
    browser.chats.reset();
    browser.chat_scroll = 0;
    browser.chat_scroll_anchor = 0;
}

// browser: Display-owned browser retaining the page of each caller.
void back_codex_browser(CodexBrowser &browser)
{
    switch (browser.route) {
    case Route::Hub: browser.route = Route::Closed; break;
    case Route::Chats: browser.route = browser.from_notifications ? Route::Closed : Route::Hub; break;
    case Route::ChatActivity: browser.route = browser.turns_parent; break;
    case Route::ActivityDetail: browser.route = Route::ChatActivity; break;
    case Route::ActiveCalls:
    case Route::CodyNow:
    case Route::PendingQuestions: browser.route = Route::Hub; break;
    case Route::Turns: browser.route = browser.turns_parent; break;
    case Route::Calls: browser.route = Route::Turns; break;
    default: break;
    }
    browser.refresh_at_us = 0;
    browser.selection_error = ESP_OK;
}

// browser: Off-stack display owner storage.
// now_us: Worker monotonic time for the refresh interval.
// content: Captured frame view, borrowed only through strip retirement.
// Exception: Preserves native caption/raster preparation errors.
esp_err_t prepare_codex_browser(CodexBrowser &browser, int64_t now_us, SceneContent &content)
{
    if (browser.route == Route::Closed) return ESP_ERR_INVALID_STATE;
    // Keep the touched identity and layout fixed until release; a question still owns the foreground.
    if (browser.route == Route::Chats && browser.drawn_route == Route::Chats && browser.chat_touch)
        return attach_browser_content(browser, content);
    if (browser.resume_activity_frame && browser.drawn_route == Route::ChatActivity && browser.route == Route::ChatActivity) {
        browser.resume_activity_frame = false;
        browser.first_activity_key = browser.page.count ? browser.page.rows[0].control.id : 0;
        browser.awaiting_returned_activity = browser.first_activity_key != 0;
        browser.refresh_at_us = now_us + kRefreshUs;
        return attach_browser_content(browser, content);
    }
    if (browser.refresh_at_us == 0 || now_us >= browser.refresh_at_us || browser.drawn_route != browser.route) {
        browser.refresh_at_us = now_us + kRefreshUs;
        if ((browser.route == Route::PendingQuestions || browser.route == Route::Turns) &&
            browser.drawn_route != browser.route) {
            browser.navigation_animation_until_us = now_us + 2100000;
        }
        auto &draft = browser.draft;
        draft.heading.fill(0);
        draft.project.fill(0);
        draft.project_color = 0;
        draft.followed = {};
        draft.follow_available = false;
        draft.note.fill(0);
        draft.source = {};
        draft.resume = {};
        draft.next = {};
        draft.generation = 0;
        draft.count = 0;
        draft.page_index = 0;
        draft.known_page_count = 0;
        draft.previous = false;
        if (browser.route == Route::Hub) read_hub(browser);
        else if (browser.route == Route::ActivityDetail) {
            copy(draft.heading, browser.detail.label.data());
            copy(draft.note, browser.detail.detail.data());
            if (browser.detail.operation[0] && std::strcmp(browser.detail.operation.data(), browser.detail.label.data()) != 0) {
                set_row(draft.rows[0], browser.detail.operation.data(), "Latest step", browser.detail.icon, kCyan);
                draft.count = 1;
            }
        } else if (!read_page(browser)) return attach_browser_content(browser, content);
        const bool navigation_pulse = (browser.route == Route::PendingQuestions || browser.route == Route::Turns) &&
            browser.navigation_animation_until_us > now_us &&
            ((browser.navigation_animation_until_us - now_us) / kRefreshUs) % 2 == 0;
        const bool navigation_pulse_changed = navigation_pulse != browser.navigation_pulse;
        browser.navigation_pulse = navigation_pulse;
        if (browser.route != browser.drawn_route || navigation_pulse_changed ||
            !same_page(browser.page, draft)) {
            if (browser.route == Route::Chats) {
                if (browser.chat_scroll_anchor && browser.chat_scroll > 0) {
                    for (uint8_t i = 0; i < draft.count; ++i) {
                        if (draft.rows[i].control.id == browser.chat_scroll_anchor) {
                            browser.chat_scroll = i * kPickerRow + browser.chat_scroll % kPickerRow;
                            break;
                        }
                    }
                }
                browser.chat_scroll = std::min(browser.chat_scroll, picker_scroll_limit(draft.count));
                browser.chat_scroll_anchor = draft.count ? draft.rows[browser.chat_scroll / kPickerRow].control.id : 0;
            }
            browser.page = draft;
            const auto error = prepare_layout(browser);
            if (error != ESP_OK) {
                browser.drawn_route = Route::Closed;
                return error;
            }
            browser.drawn_route = browser.route;
            if (++browser.revision == 0) ++browser.revision;
        }
    }
    return attach_browser_content(browser, content);
}

// browser: Captured panel used by the last successfully retired frame.
// point: Logical coordinate from the existing rotated touch owner.
CodexBrowserControl codex_browser_control_at(const CodexBrowser &browser, CODY2D::Point point)
{
    if (browser.route == Route::Chats && point.x >= 78 && point.x < 391 && point.y >= kPickerTop && point.y < kPickerBottom) {
        const auto index = static_cast<unsigned>((point.y - kPickerTop + browser.chat_scroll) / kPickerRow);
        return index < browser.page.count ? browser.page.rows[index].control : CodexBrowserControl{};
    }
    const size_t first = browser.route == Route::Chats ? kPickerFooter : 0;
    for (size_t index = first; index < browser.controls.size(); ++index) {
        if (browser.actions[index].action != Action::None && CODY2D::capsule_contains(browser.controls[index], point)) {
            return browser.actions[index];
        }
    }
    return {};
}

// browser: Retired picker frame.
// index: Stable order in the bounded active projection.
bool codex_chat_row_visible(const CodexBrowser &browser, size_t index)
{
    const int row = static_cast<int>(index) * kPickerRow - browser.chat_scroll;
    return row < kPickerHeight && row + kPickerRow > 0;
}

// browser: Display-thread picker with a frozen touch projection.
// point: Current logical point, or the last measured point on release.
// pressed: True while the finger remains down.
// began: True on the first pressed sample.
// selected: Exact control returned only for a tap.
// back: Set for the existing right-swipe Back gesture.
bool touch_codex_chat_list(CodexBrowser &browser, CODY2D::Point point, bool pressed, bool began,
    CodexBrowserControl &selected, bool &back)
{
    if (began) {
        browser.chat_touch = point.x >= 78 && point.x < 391 && point.y >= kPickerTop && point.y < kPickerBottom;
        browser.chat_drag = false;
        browser.chat_press = point;
        browser.chat_scroll_start = browser.chat_scroll;
        browser.chat_pressed_row = codex_browser_control_at(browser, point);
    }
    if (!browser.chat_touch) return false;
    const int dx = point.x - browser.chat_press.x;
    const int dy = point.y - browser.chat_press.y;
    if (std::abs(dx) > 9 || std::abs(dy) > 9) browser.chat_drag = true;
    if (browser.chat_drag && std::abs(dy) >= std::abs(dx)) {
        const int offset = std::clamp(browser.chat_scroll_start - dy, 0, picker_scroll_limit(browser.page.count));
        if (offset != browser.chat_scroll) {
            browser.chat_scroll = offset;
            browser.chat_scroll_anchor = browser.page.rows[offset / kPickerRow].control.id;
            if (++browser.revision == 0) ++browser.revision;
        }
    }
    if (!pressed) {
        browser.chat_touch = false;
        const auto end = codex_browser_control_at(browser, point);
        if (!browser.chat_drag && end == browser.chat_pressed_row) selected = end;
        back = dx >= 48 && dx * 2 > std::abs(dy) * 3 && browser.chat_scroll == browser.chat_scroll_start;
    }
    return true;
}

// browser: Current page and stable selection owned by the display thread.
// control: Matched action copied from the visible control at touch start and end.
CodexBrowserDestination activate_codex_browser(CodexBrowser &browser, CodexBrowserControl control)
{
    browser.refresh_at_us = 0;
    browser.selection_error = ESP_OK;
    browser.awaiting_returned_activity = false;
    switch (control.action) {
    case Action::CodyNow:
        browser.route = Route::CodyNow;
        break;
    case Action::Chats:
        browser.from_notifications = false;
        browser.route = Route::Chats;
        browser.chats.reset();
        browser.chat_scroll = 0;
        browser.chat_scroll_anchor = 0;
        break;
    case Action::ActiveCalls:
        browser.route = Route::ActiveCalls;
        browser.records.reset();
        break;
    case Action::PendingQuestions:
        browser.route = Route::PendingQuestions;
        browser.records.reset();
        break;
    case Action::Events:
        return Destination::Events;
    case Action::CurrentTurn:
        return Destination::CurrentTurn;
    case Action::Resume:
        if (browser.page.resume.value == control.id && browser.page.resume.valid()) {
            browser.turns_parent = Route::Hub;
            choose_chat(browser, browser.page.resume);
        }
        break;
    case Action::Chat:
        browser.turns_parent = Route::Chats;
        choose_chat(browser, {browser.page.source, control.id});
        break;
    case Action::Follow: {
        if (browser.route != Route::ChatActivity || browser.saving_follow || !browser.page.follow_available ||
            control.id != browser.chat.value || browser.page.source != browser.chat.source) break;
        const Domain::ChatId requested = browser.page.followed == browser.chat ? Domain::ChatId{} : browser.chat;
        browser.selection_error = DeviceSnapshotService::instance().saveCodexSelection(requested);
        if (browser.selection_error == ESP_OK) {
            browser.saving_follow = true;
            browser.saving_bookmark = requested;
        }
        break;
    }
    case Action::ActivityDetail:
        for (uint8_t index = 0; index < browser.page.count; ++index) {
            if (browser.page.rows[index].control == control && browser.route == Route::ChatActivity) {
                browser.first_activity_key = browser.page.rows[0].control.id;
                browser.detail = browser.page.rows[index];
                browser.route = Route::ActivityDetail;
                break;
            }
        }
        break;
    case Action::Turn: {
        Domain::StateQuery request{};
        request.kind = StateQueryKind::Turn;
        request.turn = {browser.page.source, control.id};
        const auto error = DeviceSnapshotService::instance().readCodexDomainObservation(request, browser.observation);
        const auto *page = std::get_if<Domain::StateTurnPage>(&browser.observation.page);
        if (error != ESP_OK || !page || page->count != 1 || page->rows[0].id != request.turn ||
            page->rows[0].chat != browser.chat) {
            browser.selection_error = error != ESP_OK ? error : ESP_ERR_INVALID_RESPONSE;
            break;
        }
        browser.turn = request.turn;
        browser.route = Route::Calls;
        browser.records.reset();
        break;
    }
    case Action::PreviousPage: {
        auto &position = trail(browser);
        if (position.count == 0) break;
        browser.first_activity_key = 0;
        const auto after = position.previous[--position.count];
        if (after == 0) position.cursor = {};
        else position.cursor.after = after;
        break;
    }
    case Action::NextPage: {
        auto &position = trail(browser);
        if (browser.page.next.after == 0 || position.count == position.previous.size()) break;
        browser.first_activity_key = 0;
        position.previous[position.count++] = position.cursor.after;
        position.cursor = browser.page.next;
        break;
    }
    default:
        break;
    }
    return Destination::None;
}

#if defined(CODY_HOST_REAL_AUDIO) && !defined(ESP_PLATFORM)
// Arguments and returned errors follow the declaration in CODY_codex_browser.hpp.
esp_err_t prepare_observed_tools(CodexBrowser &browser, const char *const *names, const Icon *icons,
    int count, SceneContent &content)
{
    if (count < -1 || count > 256 || (count > 0 && (!names || !icons))) return ESP_ERR_INVALID_ARG;
    browser.route = Route::ActiveCalls;
    browser.page = {};
    for (int i = 0; i < std::min(count, 3); ++i) {
        if (!names[i] || !names[i][0]) return ESP_ERR_INVALID_ARG;
        set_row(browser.page.rows[i], names[i], "Running", icons[i], kMint, {});
        ++browser.page.count;
    }
    if (count < 0) copy(browser.page.note, "Tool list unavailable");
    else if (count == 0) copy(browser.page.note, "No active tools reported");
    else if (count > 3) std::snprintf(browser.page.note.data(), browser.page.note.size(), "Showing 3 of %d active tools", count);
    const esp_err_t err = prepare_layout(browser);
    if (err != ESP_OK) return err;
    browser.drawn_route = browser.route;
    ++browser.revision;
    return attach_browser_content(browser, content);
}
#endif

} // namespace CODY
