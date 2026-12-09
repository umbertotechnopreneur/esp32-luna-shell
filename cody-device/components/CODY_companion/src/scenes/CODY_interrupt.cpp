#include "CODY_interrupt.hpp"
#include "CODY_project_identity.hpp"

#include "CODY_codex_event_presentation.hpp"
#include "CODY_typography.hpp"
#include "LUNASHELL_platform.h"
#include "LUNASHELL_codex_state_status.hpp"
#include "esp_log.h"
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#endif

#include <algorithm>
#include <cstring>
#include <new>

namespace CODY {
namespace {
namespace Events = event_presentation;
using Kind = LUNASHELL::CodexEventKind;
using State = LUNASHELL::CodexEventState;
using Tone = LUNASHELL::CodexChoiceTone;
using Action = Events::ActionId;
enum class Page { Closed, Introduction, Choices, Review, Waiting, Delivered, Notice, Reading, Terminal, Unavailable, ReleaseError };
constexpr int64_t kIntroductionUs = 1200000;
constexpr int64_t kDeliveryUs = 1500000;
constexpr int64_t kReadRetryUs = 8000000;
constexpr char kTag[] = "CODY_interrupt";
constexpr Events::Bounds kNoticeReadFace{173, 368, 120, 40};

struct Interrupt {
    Page page = Page::Closed;
    Events::Navigation navigation{};
    LUNASHELL::CodexEventSnapshot event{};
    Notification local{};
    Events::Plan plan{};
    StyledTitle heading{}, source{}, source_first{}, project{};
    CODY2D::Rect project_icon{};
    uint8_t project_color = 0;
    uint16_t source_offset = 0;
    uint32_t frame_revision = 0;
    CODY2D::TextLine lines[8]{};
    CODY2D::CapsuleControl controls[3]{};
    CODY2D::TextLine second[3]{};
    CODY2D::Point press{}, last{};
    bool contact = false;
    bool finger_down = false;
    bool block_contact = false;
    bool online = false;
    bool owns_current = false;
    bool prepared = false;
    bool read_pending = false;
    bool from_history = false;
    bool reply_submitted = false;
    esp_err_t error = ESP_OK;
    uint32_t revision = 0;
    uint32_t displayed = 0;
    int64_t now = 0;
    int64_t first_presented = -1;
    int64_t read_started = 0;
};
// Large projections and prepared glyph/control data stay off the display task stack.
Interrupt *s_interrupt = nullptr;

// No parameters. The display owner retains a single reusable external-RAM buffer.
// Exception: Returns ESP_ERR_NO_MEM on allocation failure.
esp_err_t allocate_interrupt()
{
    if (s_interrupt != nullptr) return ESP_OK;
#if defined(ESP_PLATFORM)
    void *memory = heap_caps_malloc(sizeof(Interrupt), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory != nullptr) s_interrupt = new (memory) Interrupt{};
#else
    s_interrupt = new (std::nothrow) Interrupt{};
#endif
    return s_interrupt != nullptr ? ESP_OK : ESP_ERR_NO_MEM;
}

// view: Retained display owner; a new plan must be drawn before accepting a contact.
void invalidate(Interrupt &view)
{
    ++view.revision;
    ++view.frame_revision;
    if (view.finger_down) view.block_contact = true;
    view.prepared = false;
    view.contact = false;
}

// view: Exact notification and its retained navigation.
// page: Next local presentation stage.
void change_page(Interrupt &view, Page page)
{
    view.page = page;
    view.navigation.detail_page = 0;
    view.first_presented = -1;
    view.error = ESP_OK;
    invalidate(view);
}

// view: Single display-owned retained model.
// event: Authenticated device observation. Private speech is not display content.
void retain_event(Interrupt &view, const LUNASHELL::CodexEventSnapshot &event)
{
    view.event = event;
    std::memset(view.event.reply_speech, 0, sizeof(view.event.reply_speech));
}

// view: Retained immutable answer identity.
// Returns the signed terminal category, differentiating expiry before and after a send.
const char *terminal_title(const Interrupt &view)
{
    if (view.event.state == State::Expired)
        return view.reply_submitted || view.event.selected_id[0] ? "Delivery unconfirmed" : "Question expired";
    if (view.event.state == State::Cancelled) return "Question cancelled";
    return "Reply rejected";
}

// view: Current acknowledgment or close operation.
// error: Original admission error, retained for the user's retry.
void show_error(Interrupt &view, esp_err_t error)
{
    ESP_LOGW(kTag, "Event operation could not finish (%s)", esp_err_to_name(error));
    view.error = error;
    invalidate(view);
}

// view: A remote row deliberately opened from history. The transport admits release even offline.
void leave_history(Interrupt &view)
{
    const auto result = LUNASHELL_codex_event_release_selection(view.event.request_id);
    if (result == ESP_OK) change_page(view, Page::Closed);
    else {
        change_page(view, Page::ReleaseError);
        show_error(view, result);
    }
}

// view: Terminal question whose confirmed acknowledgment or final outcome was shown.
// Exception: Retains a visible retry if its current transaction cannot be released.
void close_terminal(Interrupt &view)
{
    if (view.owns_current) {
        const auto result = LUNASHELL_codex_event_dismiss(view.event.request_id);
        if (result != ESP_OK) {
            show_error(view, result);
            return;
        }
    }
    change_page(view, Page::Closed);
}

// view: The open request and its immutable submitted answer, if any.
// Only a signed terminal state for this request can replace the delivery wait.
void observe_question(Interrupt &view)
{
    if (view.event.state == State::Delivered) {
        if (view.page != Page::Delivered) change_page(view, Page::Delivered);
    } else if (LUNASHELL::codexEventIsTerminal(view.event.state)) {
        if (view.page != Page::Terminal) change_page(view, Page::Terminal);
    } else if (view.event.state == State::Sending || view.event.state == State::Received) {
        view.reply_submitted = true;
        if (view.page != Page::Waiting) change_page(view, Page::Waiting);
    }
}

// now_us: Monotonic time of admission. A separate completed frame starts visual dwell.
// from_history: Allows an explicit return without marking the selected record read.
// Exception: Refuses overlapping events or a nonmonotonic clock.
esp_err_t begin_interrupt(int64_t now_us, bool from_history)
{
    if (now_us < 0) return ESP_ERR_INVALID_ARG;
    const auto error = allocate_interrupt();
    if (error != ESP_OK) return error;
    auto &view = *s_interrupt;
    if (view.page != Page::Closed) return ESP_ERR_INVALID_STATE;
    view.local.id = 0;
    view.from_history = from_history;
    view.navigation = {};
    view.read_pending = view.reply_submitted = false;
    view.online = view.owns_current = false;
    view.now = now_us;
    return ESP_OK;
}

// view: Current local/remote presentation, retaining the exact ticket until read.
// Full reply metadata remains available after the short notification's first page.
bool is_ready_notice(const Interrupt &view)
{
    return view.page == Page::Notice && view.local.id == 0 && view.event.kind == Kind::ReplyReady;
}

// view: The ready reply and the exact origin stored by the authenticated owner.
// capacity: Number of body font glyphs that fit the measured viewport.
// Exception: Preserves paging and text-layout errors.
esp_err_t ready_notice(Interrupt &view, size_t capacity)
{
    const auto &event = view.event;
    auto &plan = view.plan;
    const bool show_connection = view.error != ESP_OK || !view.online;
    const auto &preview = event.replyPreview();
    const bool has_prompt = preview.prompt_preview[0] != '\0';
    const bool has_reply = preview.reply_preview[0] != '\0';
    const char *prompt[] = {has_prompt ? preview.prompt_preview : "Message preview unavailable",
        has_prompt && preview.prompt_truncated ? "Full message in Codex." : ""};
    const char *reply[] = {has_reply ? preview.reply_preview : "Reply preview unavailable",
        !has_reply ? "Read the reply in Codex." : preview.reply_truncated ? "Reply continues in Codex." : ""};

    char project[sizeof(event.context) + sizeof("Project ")]{};
    const char *details[4]{};
    size_t count = 0;
    if (event.context[0] && std::strcmp(event.context, event.origin_title) != 0) {
        std::snprintf(project, sizeof(project), "Project %s", event.context);
        details[count++] = project;
    }
    for (const char *text : {event.body, event.title, event.status}) {
        if (!text[0] || std::strcmp(text, event.origin_title) == 0 || std::strcmp(text, event.context) == 0 ||
            std::strcmp(text, preview.prompt_preview) == 0 || std::strcmp(text, preview.reply_preview) == 0 ||
            std::strcmp(text, "Reply ready") == 0 || std::strcmp(text, "Chat waiting") == 0 ||
            std::strcmp(text, "Chat title unavailable") == 0 || std::strcmp(text, "Open Codex to read it.") == 0 ||
            std::strcmp(text, "Open Codex to read the reply") == 0) continue;
        if (std::none_of(details, details + count, [text](const char *previous) {
                return std::strcmp(previous, text) == 0;
            })) details[count++] = text;
    }

    constexpr uint16_t first_row = 178;
    const uint8_t rows = show_connection ? 4 : 5;
    struct Section { const char *title; const char *const *fields; size_t count; uint8_t pages; };
    Section sections[] = {{"Your message", prompt, std::size(prompt), 0},
        {"Codex replied", reply, std::size(reply), 0}, {"Reply details", details, count, 0}};
    unsigned total_pages = 0;
    for (auto &section : sections) {
        if (section.count == 0) continue;
        plan.line_count = 0;
        const auto error = Events::prepare_text_page(plan, section.fields, section.count, 0, capacity, rows, first_row);
        if (error != ESP_OK) return error;
        section.pages = plan.page_count;
        total_pages += section.pages;
    }
    auto &page = view.navigation.detail_page;
    if (page >= total_pages) page = 0;
    // A single swipe opens the answer even when the prompt continues on later pages.
    unsigned section = page, local_page = 0;
    if (page >= 2) {
        if (page < 1U + sections[1].pages) {
            section = 1;
            local_page = page - 1;
        } else if (page < sections[0].pages + sections[1].pages) {
            section = 0;
            local_page = page - sections[1].pages;
        } else {
            section = 2;
            local_page = page - sections[0].pages - sections[1].pages;
        }
    }
    const auto &selected = sections[section];
    plan.line_count = 0;
    auto error = Events::prepare_text_page(plan, selected.fields, selected.count,
        static_cast<uint8_t>(local_page), capacity, rows, first_row);
    if (error != ESP_OK) return error;
    plan.page_count = static_cast<uint8_t>(total_pages);
    plan.page_index = page;
    plan.scrollable = true;
    std::strcpy(plan.title, selected.title);
    if (page == 0) {
        uint16_t top = 104;
        error = Events::append_lines(plan, "Codex replied", top, capacity, 26, true, true, Events::LineStyle::Detail);
        if (error != ESP_OK) return error;
    }
    if (show_connection) {
        char status[40] = "PC offline";
        if (view.error != ESP_OK) std::snprintf(status, sizeof(status), "%s 0x%08lX",
            view.online ? "Read error:" : "PC offline:", static_cast<unsigned long>(view.error));
        uint16_t top = 295;
        error = Events::append_lines(plan, status, top, capacity, 26, true, true, Events::LineStyle::Detail);
        if (error != ESP_OK) return error;
    }
    char hint[32] = "Swipe for Codex's reply";
    if (page == 0 && sections[0].pages > 1) std::strcpy(hint, "More text - swipe for reply");
    else if (section == 1 && local_page + 1 < selected.pages) std::strcpy(hint, "Reply continues - swipe up");
    else if (page != 0) std::snprintf(hint, sizeof(hint), "%u/%u - swipe %s", unsigned(page + 1),
        unsigned(plan.page_count), page + 1 < plan.page_count ? "up for more" : "down");
    uint16_t hint_top = 326;
    error = Events::append_lines(plan, hint, hint_top, capacity, 26, true, true, Events::LineStyle::Detail);
    if (error != ESP_OK) return error;
    Events::add_action(plan, Action::Dismiss, view.error == ESP_OK ? "Got it" : "Try again", view.online, Tone::Positive);
    Events::style(plan.actions[0]);
    plan.back = view.from_history || !view.online || view.error != ESP_OK;
    return ESP_OK;
}

// view: Display owner of the selected local or remote message.
// capacity: Actual count of body font glyphs fitting the scene's horizontal slot.
// Exception: Returns the shared pagination or measured layout error.
esp_err_t prepare_plan(Interrupt &view, size_t capacity)
{
    auto &plan = view.plan;
    plan = {};
    const auto &event = view.event;
    auto &nav = view.navigation;
    if (is_ready_notice(view)) return ready_notice(view, capacity);
    if (view.page == Page::Introduction) {
        std::strcpy(plan.title, "New question");
        return ESP_OK;
    }
    if (view.page == Page::Choices || view.page == Page::Review) {
        nav.stage = view.page == Page::Choices ? Events::EventStage::Choices : Events::EventStage::Confirm;
        Events::Context context{};
        context.online = view.online && view.owns_current;
        context.ui_error = view.error;
        context.retry = view.error == ESP_OK ? Events::EventRetry::None : Events::EventRetry::Reply;
        const auto result = Events::prepare(event, nav, context, capacity, plan);
        if (result != ESP_OK) return result;
        plan.back = view.page == Page::Review || view.from_history || !context.online;
        if (view.page == Page::Choices) {
            plan.line_count = 0;
            uint16_t top = 158;
            auto error = Events::append_lines(plan, event.body[0] ? event.body : event.title, top, capacity,
                26, true, true, Events::LineStyle::Subject);
            if (error != ESP_OK) return error;
            const char *hint = !context.online ? "Offline - view only" : event.choice_count == 3 ?
                (nav.choice_page ? "3 of 3 - swipe down" : "1-2 of 3 - swipe up") : "Choose a reply";
            if (event.choice_count == 3 || !context.online) return Events::append_list_hint(plan, hint);
        }
        return ESP_OK;
    }

    const bool is_local = view.local.id != 0;
    const char *subject = "";
    const char *body = "";
    const char *origin = "";
    const char *status = "";
    char failure[48]{}, progress[48]{}, paging[32]{};
    if (view.error != ESP_OK) std::snprintf(failure, sizeof(failure), "Error: 0x%08lX",
        static_cast<unsigned long>(view.error));
    const char *heading = "";
    if (view.page == Page::Notice) {
        heading = is_local ? "Notification" : event.kind == Kind::ApprovalOnPc ? "Approval on PC" :
            event.kind == Kind::ReplyReady ? "Reply ready" : event.title;
        subject = is_local ? view.local.title : event.title;
        body = is_local ? view.local.body : event.body;
        origin = is_local ? view.local.source : event.origin_title;
        if (!is_local && event.kind == Kind::ApprovalOnPc) status = "Continue on your PC";
        else if (!is_local && !view.online) status = "PC offline";
        if (!is_local && event.progress_valid)
            std::snprintf(progress, sizeof(progress), "%u / %u checks passed", unsigned(event.passed), unsigned(event.total));
    } else if (view.page == Page::Reading) {
        heading = "Marking as read";
        subject = event.title;
        status = view.online ? "Waiting for your PC" : "PC offline";
    } else if (view.page == Page::Waiting) {
        heading = "Sending reply";
        const auto *choice = Events::find_choice(event, event.selected_id[0] ? event.selected_id : nav.selected_id);
        subject = choice ? choice->label : event.body;
        status = !view.online ? "Offline - reply pending" : event.state == State::Received ?
            "Reply reached your PC" : "Confirming delivery";
        if (event.last_error != ESP_OK && failure[0] == '\0') std::snprintf(failure, sizeof(failure),
            "Delivery: 0x%08lX", static_cast<unsigned long>(event.last_error));
    } else if (view.page == Page::Delivered) {
        heading = "Reply received";
        const auto *choice = Events::find_choice(event, event.selected_id);
        subject = choice != nullptr ? choice->label : event.title;
    } else if (view.page == Page::ReleaseError) {
        heading = "Return to history";
        subject = "Could not release this item.";
    } else if (view.page == Page::Unavailable) {
        heading = view.reply_submitted ? "Delivery unconfirmed" : "Reply time elapsed";
        subject = event.body;
        status = "Check on your PC";
    } else if (view.page == Page::Terminal) {
        heading = terminal_title(view);
        subject = event.body;
        status = event.state == State::Expired && (view.reply_submitted || event.selected_id[0]) ? "Check on your PC" : "";
    }
    std::snprintf(plan.title, sizeof(plan.title), "%s", heading);
    const char *fields[16]{};
    size_t count = 0;
    // Prompt and action come before chat metadata on the round display.
    if (status[0]) fields[count++] = status;
    if (failure[0]) fields[count++] = failure;
    if (subject[0] && (std::strcmp(subject, heading) != 0 || (body[0] == '\0' && origin[0] == '\0')))
        fields[count++] = subject;
    if (body[0] && std::strcmp(body, subject) != 0) fields[count++] = body;
    if (origin[0] && std::strcmp(origin, body) != 0 && std::strcmp(origin, subject) != 0) fields[count++] = origin;
    if (!is_local && view.page == Page::Notice) {
        if (event.context[0] && std::strcmp(event.context, origin) != 0) fields[count++] = event.context;
        if (event.status[0]) fields[count++] = event.status;
        if (progress[0]) fields[count++] = progress;
        if (event.severity == LUNASHELL::CodexEventSeverity::Warning) fields[count++] = "Warning";
        if (event.severity == LUNASHELL::CodexEventSeverity::Critical) fields[count++] = "Critical";
        for (uint8_t i = 0; i < event.failure_count; ++i) fields[count++] = event.failed_checks[i];
    }
    if (count == 0) fields[count++] = heading;
    auto error = Events::prepare_text_page(plan, fields, count, nav.detail_page, capacity);
    if (error != ESP_OK && nav.detail_page != 0) {
        nav.detail_page = 0;
        plan.line_count = 0;
        error = Events::prepare_text_page(plan, fields, count, 0, capacity);
    }
    if (error != ESP_OK) return error;
    if (plan.scrollable) {
        std::snprintf(paging, sizeof(paging), "Swipe %u/%u", unsigned(plan.page_index + 1), unsigned(plan.page_count));
        uint16_t top = 326;
        error = Events::append_lines(plan, paging, top, capacity, 26, true);
    }
    if (view.page == Page::ReleaseError) {
        Events::add_action(plan, Action::Retry, "Try again", true);
        Events::style(plan.actions[0]);
    } else if (view.page == Page::Notice || view.page == Page::Terminal || view.page == Page::Unavailable || (view.page == Page::Delivered && view.error != ESP_OK)) {
        Events::add_action(plan, Action::Dismiss, view.error != ESP_OK ? "Try again" : view.page == Page::Notice ?
            "Got it" : "Close", is_local || view.online || view.page != Page::Notice, Tone::Positive);
        Events::style(plan.actions[0]);
    }
    // Returning while offline preserves the unread message; it can be opened again from history.
    plan.back = view.page == Page::Notice && (view.from_history || (!view.online && !is_local) || view.error != ESP_OK);
    return error;
}

// raw: Stable prepared display state.
// strip: Current native display tile.
// row: Logical first row of the tile.
// column: Logical first column of the tile.
// Exception: Returns the original glyph, text, or control drawing error.
esp_err_t draw_interrupt(const void *raw, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const Interrupt *>(raw);
    auto result = CODY2D::validate_surface(strip);
    if (result != ESP_OK) return result;
    result = draw_styled_title_rows(view.heading, strip, row, column, view.heading.text.length);
    if (view.page == Page::Introduction && result == ESP_OK) {
        // Scale the same native pixel glyph used by device headings.
        const auto &glyph = *TitleStyleDetail::punctuation('?');
        constexpr int scale = 19, left = (466 - 5 * scale) / 2, top = 155;
        const auto ink = CODY2D::rgb565_native_to_stored(Theme::accent_question, strip.byte_order);
        for (int y = std::max<int>(top, row); y < std::min<int>(top + 7 * scale, row + strip.height); ++y) {
            auto *pixels = strip.pixels + (y - row) * strip.stride;
            for (int x = std::max<int>(left, column); x < std::min<int>(left + 5 * scale, column + strip.width); ++x) {
                if (glyph.columns[(x - left) / scale] & (1U << ((y - top) / scale))) pixels[x - column] = ink;
            }
        }
    }
    if (result == ESP_OK && view.project.scale) {
        result = CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Branch, view.project_icon,
            codex_project_color(view.project_color), strip, row, column);
        if (result == ESP_OK)
            result = draw_styled_title_rows(view.project, strip, row, column, view.project.text.length, true);
    }
    if (result == ESP_OK && view.source_first.scale)
        result = draw_styled_title_rows(view.source_first, strip, row, column, view.source_first.text.length, true);
    if (result == ESP_OK && view.source.scale) {
        result = draw_styled_title_rows(view.source, strip, row, column, view.source.text.length, true, view.source_offset);
    }
    if (result == ESP_OK && (view.page == Page::Delivered || view.page == Page::Waiting)) {
        result = CODY2D::draw_action_icon_rows(view.page == Page::Delivered ? CODY2D::ActionIcon::Check :
            CODY2D::ActionIcon::Clock, {211, 154, 44, 44}, view.page == Page::Delivered ?
            Theme::dashboard_positive : Theme::accent_active, strip, row, column);
    }
    for (uint8_t i = 0; result == ESP_OK && i < view.plan.line_count; ++i) {
        const auto &line = view.lines[i];
        result = CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
    }
    for (uint8_t i = 0; result == ESP_OK && i < view.plan.action_count; ++i) {
        result = view.plan.actions[i].row ? UI::draw_text_action(view.controls[i], strip, row, column) :
            CODY2D::draw_capsule_rows(view.controls[i], strip, row, column);
        if (result == ESP_OK && view.second[i].valid)
            result = CODY2D::draw_text_rows(view.second[i], view.second[i].text.length, strip, row, column);
    }
    if (result == ESP_OK && view.plan.back) result = UI::draw_navigation_button(
        UI::lateral_navigation_button(UI::NavigationDirection::Previous), strip, row, column, 255, 0);
    return result;
}

// Keep the first part of the authenticated chat name still. A long second line uses the existing marquee.
esp_err_t prepare_reply_origin(Interrupt &view, const char *origin, uint16_t top)
{
    const CODY2D::Rect first{83, top, 300, 22}, second{65, static_cast<uint16_t>(top + 20), 336, 22};
    constexpr uint16_t scale = 2, pitch = 6 * scale;
    const uint16_t first_capacity = (first.width + scale) / pitch;
    const uint16_t second_capacity = (second.width + scale) / pitch;
    const auto length = static_cast<uint16_t>(std::strlen(origin));
    if (length <= second_capacity)
        return prepare_styled_title({origin, length}, {65, static_cast<uint16_t>(top + 10), 336, 22}, view.source, scale, true);

    uint16_t split = first_capacity;
    while (split > 0 && origin[split] != ' ') --split;
    // Preserve a two-line fit for long unbroken names and titles with a very early space.
    if (split == 0 || (length <= first_capacity + second_capacity && length - split - 1 > second_capacity))
        split = first_capacity;
    const auto result = prepare_styled_title({origin, split}, first, view.source_first, scale, false);
    if (result != ESP_OK) return result;
    const auto next = static_cast<uint16_t>(split + (origin[split] == ' ' ? 1 : 0));
    return prepare_styled_title({origin + next, static_cast<uint16_t>(length - next)}, second, view.source, scale, true);
}

// view: Owning model providing stable labels and controls until the next frame.
// Exception: Returns the first shared layout or native raster preparation error.
esp_err_t prepare_interrupt(Interrupt &view)
{
    const auto &font = SceneData::body_font;
    const bool ready = is_ready_notice(view);
    const size_t capacity = ((ready ? 344U : 300U) - font.width) / font.advance + 1U;
    auto result = prepare_plan(view, capacity);
    if (result != ESP_OK) return result;
    const auto &plan = view.plan;
    const bool question = view.local.id == 0 && view.event.kind == Kind::Question;
    const uint16_t heading_top = ready ? 130 : view.page == Page::Introduction ? 298 : question ? 120 : 66;
    result = prepare_styled_title({plan.title, static_cast<uint16_t>(std::strlen(plan.title))},
        {73, heading_top, 320, 42}, view.heading, 3, false);
    view.source_first = {};
    view.source = {};
    view.project = {};
    view.source_offset = 0;
    if (result == ESP_OK && (question || ready)) {
        const char *origin = view.event.origin_title[0] ? view.event.origin_title : "Chat title unavailable";
        if (ready) {
            result = prepare_reply_origin(view, origin, 62);
        } else {
            const auto length = static_cast<uint16_t>(std::strlen(view.event.context));
            if (length) {
                const auto width = static_cast<uint16_t>(std::min<uint32_t>(224, TitleStyleDetail::width(length, 2)));
                const auto left = static_cast<uint16_t>((466 - width - 28) / 2);
                view.project_icon = {left, 63, 22, 22};
                result = prepare_styled_title({view.event.context, length},
                    {static_cast<uint16_t>(left + 28), 63, width, 22}, view.project, 2, false);
            }
            if (result == ESP_OK)
                result = prepare_reply_origin(view, origin, 84);
        }
    }
    for (uint8_t i = 0; result == ESP_OK && i < plan.line_count; ++i) {
        const auto &line = plan.lines[i];
        const auto length = static_cast<uint16_t>(std::strlen(line.text));
        uint32_t width = 0;
        result = CODY2D::measure_text_width(font, {line.text, length}, width);
        if (result != ESP_OK) return result;
        if (width > (ready ? 344U : 320U)) return ESP_ERR_INVALID_SIZE;
        result = CODY2D::prepare_text_line(font, {line.text, length},
            {static_cast<int16_t>((466 - width) / 2), static_cast<int16_t>(line.top)},
            line.style == Events::LineStyle::Detail ? Theme::text_secondary : Theme::text_bright, view.lines[i]);
    }
    for (uint8_t i = 0; result == ESP_OK && i < plan.action_count; ++i) {
        const auto &action = plan.actions[i];
        const bool read_notice = view.page == Page::Notice && view.error == ESP_OK && action.id == Action::Dismiss;
        result = Events::prepare_control(action, font, view.controls[i], view.second[i],
            read_notice ? &kNoticeReadFace : nullptr);
    }
    view.prepared = result == ESP_OK;
    return result;
}

// view: Holding the exact remote event until its authenticated read receipt arrives.
// Retry is safe for a read of the same identity. It never resubmits a user answer.
void mark_read(Interrupt &view)
{
    if (view.local.id != 0) {
        const auto error = view.local.read ? ESP_OK : mark_notification_read(view.local.id);
        if (error == ESP_OK) change_page(view, Page::Closed);
        else show_error(view, error);
        return;
    }
    if (!view.online) return;
    const auto error = LUNASHELL_codex_inbox_dismiss(view.event.request_id);
    if (error != ESP_OK) {
        show_error(view, error);
        return;
    }
    view.read_pending = true;
    view.read_started = view.now;
    change_page(view, Page::Reading);
}
} // namespace

// event: Current authenticated source event; its identity is retained through confirmation.
// now_us: Monotonic display-owner clock.
// from_history: Enables Back to the retained inbox without consuming the event.
// Exception: Returns invalid source, busy surface, or allocation failure.
esp_err_t open_remote_interrupt(const LUNASHELL::CodexEventSnapshot &event, int64_t now_us, bool from_history)
{
    if (!event.data_valid || event.data_stale || event.kind == Kind::None || event.state == State::None ||
        strnlen(event.request_id, sizeof(event.request_id)) != 32 || event.failure_count > 6 ||
        (event.kind == Kind::Question && (event.choice_count < 2 || event.choice_count > 3)))
        return ESP_ERR_INVALID_ARG;
    const auto result = begin_interrupt(now_us, from_history);
    if (result != ESP_OK) return result;
    auto &view = *s_interrupt;
    retain_event(view, event);
    view.project_color = event.kind == Kind::Question
        ? LUNASHELL::readCodexProjectColor(event.context, event.origin_title) : 0;
    view.owns_current = view.online = true;
    change_page(view, event.kind == Kind::Question ? Page::Introduction : Page::Notice);
    if (event.kind == Kind::Question) observe_question(view);
    return ESP_OK;
}

// entry: Local notification identified by its owner-issued ID.
// now_us: Monotonic display-owner clock.
// from_history: Enables Back to the retained inbox without consuming the event.
// Exception: Returns invalid source, busy surface, or allocation failure.
esp_err_t open_local_interrupt(const Notification &entry, int64_t now_us, bool from_history)
{
    if (entry.id == 0) return ESP_ERR_INVALID_ARG;
    const auto result = begin_interrupt(now_us, from_history);
    if (result != ESP_OK) return result;
    auto &view = *s_interrupt;
    view.local = entry;
    change_page(view, Page::Notice);
    return ESP_OK;
}

// event: Latest canonical remote observation, possibly belonging to the next item.
// online: Fresh authenticated transport availability, independent of selected event ID.
// now_us: Monotonic display clock.
// inbox: Optional authenticated receipt; a different ID cannot confirm a read.
// Exception: Returns invalid argument for a negative time.
esp_err_t update_remote_interrupt(const LUNASHELL::CodexEventSnapshot &event, bool online,
    int64_t now_us, const LUNASHELL::CodexInboxSnapshot *inbox)
{
    if (now_us < 0) return ESP_ERR_INVALID_ARG;
    if (!remote_interrupt_active()) return ESP_OK;
    auto &view = *s_interrupt;
    view.now = now_us;
    if (view.local.id != 0) return ESP_OK;
    const bool matching = event.data_valid && !event.data_stale && event.kind == view.event.kind &&
        std::strcmp(event.request_id, view.event.request_id) == 0;
    if (online != view.online || view.owns_current != matching) {
        view.online = online;
        view.owns_current = matching;
        invalidate(view);
    }
    if (matching && online && (event.revision != view.event.revision || event.state != view.event.state) &&
        event.failure_count <= 6 && event.choice_count <= 3) {
        const bool redraw = event.state != view.event.state || event.last_error != view.event.last_error ||
            event.progress_valid != view.event.progress_valid || event.passed != view.event.passed ||
            event.total != view.event.total || std::strcmp(event.status, view.event.status) != 0 ||
            std::strcmp(event.origin_title, view.event.origin_title) != 0 ||
            std::strcmp(event.context, view.event.context) != 0 ||
            (is_ready_notice(view) && (std::strcmp(event.body, view.event.body) != 0 ||
                std::strcmp(event.title, view.event.title) != 0 ||
                std::strcmp(event.replyPreview().prompt_preview, view.event.replyPreview().prompt_preview) != 0 ||
                std::strcmp(event.replyPreview().reply_preview, view.event.replyPreview().reply_preview) != 0 ||
                event.replyPreview().prompt_truncated != view.event.replyPreview().prompt_truncated || event.replyPreview().reply_truncated != view.event.replyPreview().reply_truncated));
        const bool choices_changed = event.choice_count != view.event.choice_count ||
            std::memcmp(event.choices, view.event.choices, sizeof(event.choices)) != 0;
        retain_event(view, event);
        if (choices_changed && view.page == Page::Review) change_page(view, Page::Choices);
        else if (redraw || choices_changed) invalidate(view);
        if (event.kind == Kind::Question) observe_question(view);
    }
    if (view.read_pending && inbox != nullptr && online && inbox->data_valid && !inbox->data_stale &&
        inbox->last_error == ESP_OK && std::strcmp(inbox->acknowledged_reply, view.event.request_id) == 0) {
        if (matching) {
            // The signed read already completed. A concurrently advanced EVENT belongs to its new owner.
            const auto error = LUNASHELL_codex_event_dismiss(view.event.request_id);
            if (error != ESP_OK) ESP_LOGW(kTag, "Read confirmed; previous projection retired separately (%s)",
                esp_err_to_name(error));
        }
        change_page(view, Page::Closed);
        return ESP_OK;
    }
    if (view.page == Page::Reading && now_us - view.read_started >= kReadRetryUs) {
        change_page(view, Page::Notice);
        show_error(view, ESP_ERR_TIMEOUT);
    }
    if (view.event.kind == Kind::Question && view.event.expires_at_us > 0 && now_us >= view.event.expires_at_us &&
        (view.page == Page::Introduction || view.page == Page::Choices || view.page == Page::Review || view.page == Page::Waiting)) {
        // The local deadline only closes this reply path. Actual delivery or semantic resolution still needs the peer.
        change_page(view, Page::Unavailable);
    }
    if (view.first_presented >= 0 && now_us >= view.first_presented) {
        const auto visible_us = now_us - view.first_presented;
        if (view.prepared && view.source.scale) {
            const uint32_t width = TitleStyleDetail::width(view.source.text.length, view.source.scale);
            const uint16_t offset = styled_title_scroll_offset(width, view.source.bounds.width, visible_us);
            if (view.source_offset != offset) { view.source_offset = offset; ++view.frame_revision; }
        }
        if (view.page == Page::Introduction && visible_us >= kIntroductionUs) change_page(view, Page::Choices);
        else if (view.page == Page::Delivered && view.error == ESP_OK && visible_us >= kDeliveryUs)
            close_terminal(view);
    }
    return ESP_OK;
}

// No parameters. Used to gate native display composition and touch routing.
bool remote_interrupt_active()
{
    return s_interrupt != nullptr && s_interrupt->page != Page::Closed;
}

// content: Entire independent foreground layer; its owner retains the original underlying route.
// Exception: Returns the exact layout error or unavailable presentation state.
esp_err_t prepare_remote_interrupt(SceneContent &content)
{
    if (!remote_interrupt_active()) return ESP_ERR_INVALID_STATE;
    auto &view = *s_interrupt;
    if (!view.prepared) {
        const auto error = prepare_interrupt(view);
        if (error != ESP_OK) return error;
    }
    content = {};
    content.bounds = {0, 0, 466, 466};
    content.revision = view.frame_revision;
    content.state = &view;
    content.draw_rows = draw_interrupt;
    return ESP_OK;
}

// now_us: Time of completion of the visible native frame; hidden frames do not start dwell.
void remote_interrupt_presented(int64_t now_us)
{
    if (!remote_interrupt_active() || !s_interrupt->prepared) return;
    auto &view = *s_interrupt;
    view.displayed = view.revision;
    if (view.first_presented < 0) view.first_presented = now_us;
}

// No parameters. Sleeping suspends presentation dwell while transaction expiry keeps real time.
void remote_interrupt_hidden()
{
    if (!remote_interrupt_active()) return;
    auto &view = *s_interrupt;
    view.first_presented = -1;
    view.displayed = 0;
    view.finger_down = view.block_contact = view.contact = false;
}

// point: Actual logical position, the last pressed position is retained for release.
// pressed: Acquired contact, after the runtime has fenced the interrupting touch.
// Exception: The view displays original transport errors and preserves the exact selected answer.
esp_err_t touch_remote_interrupt(CODY2D::Point point, bool pressed)
{
    if (!remote_interrupt_active()) return ESP_ERR_INVALID_STATE;
    auto &view = *s_interrupt;
    const bool started = pressed && !view.finger_down;
    view.finger_down = pressed;
    if (!view.prepared || view.displayed != view.revision || view.page == Page::Introduction || view.block_contact) {
        view.block_contact = pressed;
        view.contact = false;
        return ESP_OK;
    }
    if (pressed) {
        if (started) view.press = point;
        else if (!view.contact) return ESP_OK;
        view.last = point;
        view.contact = true;
        return ESP_OK;
    }
    if (!view.contact) return ESP_OK;
    view.contact = false;
    auto &nav = view.navigation;
    const auto &plan = view.plan;
    if (view.page != Page::Choices && view.page != Page::Review) nav.stage = Events::EventStage::Notice;
    const Events::Action *action = nullptr;
    const auto effect = Events::release(plan, nav, true, view.press.x, view.press.y, view.last.x, view.last.y, action);
    if (effect == Events::Effect::Render) {
        invalidate(view);
        return ESP_OK;
    }
    const int dx = view.last.x - view.press.x, dy = view.last.y - view.press.y;
    if (plan.back && dx * dx + dy * dy < 144 && Events::hit_back(plan, true, view.press.x, view.press.y) &&
        Events::hit_back(plan, true, view.last.x, view.last.y)) {
        if (view.page == Page::Review) change_page(view, Page::Choices);
        else if (view.from_history && !view.local.id) leave_history(view);
        else change_page(view, Page::Closed);
        return ESP_OK;
    }
    if (action == nullptr) return ESP_OK;
    if (view.page == Page::ReleaseError && action->id == Action::Retry) leave_history(view);
    else if (view.page == Page::Choices && action->id == Action::Choose) {
        std::memcpy(nav.selected_id, action->choice_id, sizeof(nav.selected_id));
        change_page(view, Page::Review);
    } else if (view.page == Page::Review && (action->id == Action::Send || action->id == Action::Retry) &&
        view.online && view.owns_current && !view.reply_submitted && view.event.state == State::Pending &&
        Events::find_choice(view.event, nav.selected_id) != nullptr) {
        const auto error = LUNASHELL_codex_event_reply(view.event.request_id, nav.selected_id);
        if (error != ESP_OK) show_error(view, error);
        else {
            view.reply_submitted = true;
            change_page(view, Page::Waiting);
        }
    } else if (action->id == Action::Dismiss) {
        if (view.page == Page::Notice) mark_read(view);
        else if (view.page == Page::Unavailable) change_page(view, Page::Closed);
        else if (view.page == Page::Terminal || view.page == Page::Delivered) close_terminal(view);
    }
    return ESP_OK;
}

// No parameters. Gesture continuity is lost when the scene or physical orientation changes.
void cancel_remote_interrupt_touch()
{
    if (s_interrupt == nullptr) return;
    s_interrupt->block_contact = s_interrupt->finger_down;
    s_interrupt->contact = false;
}
} // namespace CODY
