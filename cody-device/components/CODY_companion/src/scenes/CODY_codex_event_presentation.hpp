/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 *
 * VBWR E */

#pragma once

#include <cstdint>
#include <cstring>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <iterator>
#include "CODY2D_controls.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_ui_navigation.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "esp_err.h"

namespace CODY::event_presentation {
enum class Route : uint8_t {
    None, Hello04, Invitation05, Install06, Pairing07, Failed08, Online09,
    MakeItYours10, Look11, ConnectCodex12, SetupComplete13, LookingForPc14,
    Connected15, Settings36, DebugText, CodexChoice, SetupMenu, NetworkWait, CodexReplace,
    CodexForget, CodexCleanup, CodexForgotten,
    Project17, Working18, Response19, Paused20, Ended20, Lost32, CompanionIdle16, ActivityUnavailable,
    PrPending21 = 64, ChecksRunning22 = 65, ChecksFailed23 = 66, CheckFailures24 = 67,
    DecisionNotice26 = 68, DecisionChoices27 = 69, DecisionConfirm27 = 70,
    DecisionWaiting = 71, ReplySent31 = 72, CodexNotice = 73, ApprovalOnPc = 74, EventUnavailable = 75,
    DecisionQueue = 76, WhatsAppSetup = 77
};
enum class EventStage : uint8_t { Notice = 0, Choices = 1, Confirm = 2, Waiting = 3, Failures = 4, Questions = 5 };
enum class EventRetry : uint8_t { None = 0, Reply = 2, Dismiss = 3 };

// route: Stable presentation identity, independent of atlas page numbers or catalog order.
inline bool is_codex_event_route(Route route)
{
    switch (route) {
    case Route::PrPending21:
    case Route::ChecksRunning22:
    case Route::ChecksFailed23:
    case Route::CheckFailures24:
    case Route::DecisionNotice26:
    case Route::DecisionChoices27:
    case Route::DecisionConfirm27:
    case Route::DecisionWaiting:
    case Route::ReplySent31:
    case Route::CodexNotice:
    case Route::ApprovalOnPc:
    case Route::EventUnavailable:
    case Route::DecisionQueue:
        return true;
    default:
        return false;
    }
}

// event: Retained immutable event projection; no hardware or transport access occurs here.
// id: Stable semantic choice identity independent of card ordering.
inline const LUNASHELL::CodexEventChoice *find_choice(
    const LUNASHELL::CodexEventSnapshot &event, const char *id)
{
    if (id == nullptr || event.choice_count > 3) { return nullptr; }
    const LUNASHELL::CodexEventChoice *matched = nullptr;
    for (uint8_t index = 0; index < event.choice_count; ++index) {
        const auto &choice = event.choices[index];
        if (choice.id[0] != '\0' && std::strcmp(choice.id, id) == 0) {
            if (matched != nullptr) { return nullptr; }
            matched = &choice;
        }
    }
    return matched;
}

// event: Retained owner snapshot; terminal outcomes take precedence over local navigation.
// stage: Reversible local event navigation.
// reply_admitted: True only after the owner accepts a locally confirmed reply.
// observation_error: Actual canonical observation failure, displayed as unavailable.
inline Route destination(const LUNASHELL::CodexEventSnapshot &event,
                         EventStage stage, bool reply_admitted, esp_err_t observation_error)
{
    using Kind = LUNASHELL::CodexEventKind;
    using State = LUNASHELL::CodexEventState;
    if (observation_error != ESP_OK) {
        return Route::EventUnavailable;
    }
    if (event.kind == Kind::Question && event.state == State::Delivered) {
        return Route::ReplySent31;
    }
    if (LUNASHELL::codexEventIsTerminal(event.state)) {
        return Route::CodexNotice;
    }
    switch (event.kind) {
    case Kind::Question:
        if (reply_admitted || event.state == State::Sending || event.state == State::Received) {
            return Route::DecisionWaiting;
        }
        if (stage == EventStage::Confirm) {
            return Route::DecisionConfirm27;
        }
        if (stage == EventStage::Questions) { return Route::DecisionQueue; }
        return stage == EventStage::Choices ? Route::DecisionChoices27 : Route::DecisionNotice26;
    case Kind::PrPending: return Route::PrPending21;
    case Kind::ChecksRunning:
    case Kind::ChecksPassed: return Route::ChecksRunning22;
    case Kind::ChecksFailed:
        return stage == EventStage::Failures ? Route::CheckFailures24 : Route::ChecksFailed23;
    case Kind::ApprovalOnPc: return Route::ApprovalOnPc;
    case Kind::Notice:
    case Kind::ReplyReady: return Route::CodexNotice;
    case Kind::None: return Route::Connected15;
    }
    return Route::EventUnavailable;
}

enum class ActionId : uint8_t { None, Open, Choose, Send, Dismiss, Retry, Failures, Back, SelectQuestion };
enum class Effect : uint8_t { None, Render, Reply, Dismiss, Observe, SelectQuestion };
struct Bounds { uint16_t x = 0, y = 0, width = 0, height = 0; };
inline constexpr Bounds kReviewPanel{73, 191, 320, 134};
inline constexpr uint16_t kReviewPanelRadius = 12;
inline constexpr uint16_t kQuestionAccent = Theme::accent_question;

enum class LineStyle : uint8_t { Default, Subject, Detail };

struct Line {
    char text[64]{};
    uint16_t top = 0;
    bool instant = false;
    bool delivery_pulse = false;
    bool pc_heading = false;
    bool chat_waiting = false;
    LineStyle style = LineStyle::Default;
};

inline constexpr uint16_t kChatWaitingDotSize = 10;
inline constexpr uint16_t kChatWaitingDotGap = 8;
inline constexpr uint16_t kChatWaitingDotSpace = kChatWaitingDotSize + kChatWaitingDotGap;
inline constexpr uint16_t kChatWaitingDotColor = Theme::events_waiting_dot;

// text: Prepared title line whose centered group reserves space for the dot.
// strip: Borrowed display tile retaining its stride and byte order.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns the original native capsule drawing error.
inline esp_err_t draw_chat_waiting_dot(const CODY2D::TextLine &text, CODY2D::Surface strip,
                                      uint16_t first_row, uint16_t first_column)
{
    const auto x = static_cast<uint16_t>(text.origin.x - kChatWaitingDotSpace);
    const auto y = static_cast<uint16_t>(text.origin.y + (text.font->height - kChatWaitingDotSize) / 2U);
    const CODY2D::CapsuleControl dot{{x, y, kChatWaitingDotSize, kChatWaitingDotSize}, {},
        kChatWaitingDotColor, kChatWaitingDotColor, true};
    return CODY2D::draw_capsule_rows(dot, strip, first_row, first_column);
}

// line: Shared narrative/status style; only an active delivery wait pulses.
// elapsed_us: Pausable scene time, unrelated to the actual delivery deadline.
inline uint16_t line_color(const Line &line, uint64_t elapsed_us)
{
    if (line.pc_heading) { return Theme::events_pc_heading; }
    if (line.style == LineStyle::Subject) { return Theme::text_bright; }
    if (!line.delivery_pulse) { return line.instant ? Theme::text_subdued : Theme::text_bright; }
    // A 1.6-second breathing cycle stays readable at its darkest point. Quantize
    // to 50 ms so unchanged colors do not request redundant content redraws.
    const uint32_t step = (elapsed_us % 1600000U) / 50000U;
    const uint32_t ramp = (step <= 16U ? step : 32U - step) * 16U;
    const uint32_t blend = ramp * ramp * (768U - 2U * ramp) / 65536U;
    const uint16_t red = 3U + 2U * blend / 256U;
    const uint16_t green = 20U + 16U * blend / 256U;
    const uint16_t blue = 22U + 9U * blend / 256U;
    return static_cast<uint16_t>((red << 11U) | (green << 5U) | blue);
}

// line: Canonically wrapped text with its authored style, position and optional waiting dot.
// text: Retained character span; a firmware frame may own a different copy from the plan.
// elapsed_us: Pausable scene time for the existing delivery pulse.
// prepared: Receives the centered native text line after its slot and circular chord admit it.
// Exception: Preserves glyph and preparation failures and rejects geometry outside the display.
inline esp_err_t prepare_line(const Line &line, CODY2D::TextSpan text, uint64_t elapsed_us,
                              CODY2D::TextLine &prepared)
{
    const uint16_t marker = line.chat_waiting ? kChatWaitingDotSpace : 0;
    const uint16_t available = line.top >= 394 ? 268U : 300U;
    const CODY2D::MonoFont *faces[]{&Typography::system(), &Typography::secondary(), &SceneData::body_font};
    const size_t first = line.style == LineStyle::Subject ? 0 : line.style == LineStyle::Detail ? 1 : 2;
    const CODY2D::MonoFont *font = nullptr;
    uint32_t width = 0;
    for (size_t i = first; i < std::size(faces); ++i) {
        font = faces[i];
        const auto error = CODY2D::measure_text_width(*font, text, width);
        if (error != ESP_OK) return error;
        if (width <= available) break;
    }
    const int group_width = static_cast<int>(width) + marker;
    const int horizontal = (group_width + 1) / 2;
    const int vertical = std::max(std::abs(static_cast<int>(line.top) - 233),
        std::abs(static_cast<int>(line.top + font->height - 1U) - 233));
    if (width > available || line.top + font->height > 419 || horizontal * horizontal + vertical * vertical > 233 * 233)
        return ESP_ERR_INVALID_SIZE;
    return CODY2D::prepare_text_line(*font, text,
        {static_cast<int16_t>((466 - group_width) / 2 + marker), static_cast<int16_t>(line.top)},
        line_color(line, elapsed_us), prepared);
}
struct Action {
    ActionId id = ActionId::None;
    char choice_id[13]{};
    char label[68]{}; // Bounded preview only; full canonical text remains in the event.
    char request_id[33]{};
    LUNASHELL::CodexChoiceTone tone = LUNASHELL::CodexChoiceTone::Neutral;
    Bounds bounds{};
    bool enabled = false;
    bool card = false;
    bool row = false;
    uint16_t colors[4]{}; // Top, bottom, border and icon ink; owned by the shared semantic model.
    CODY2D::ActionIcon icon = CODY2D::ActionIcon::None;
};
struct Navigation {
    EventStage stage = EventStage::Notice;
    char selected_id[13]{};
    uint8_t failure_page = 0;
    uint8_t choice_page = 0;
    uint8_t detail_page = 0;
};
struct Context {
    bool online = false;
    bool reply_admitted = false;
    bool dismiss_admitted = false;
    esp_err_t observation_error = ESP_OK;
    esp_err_t ui_error = ESP_OK;
    EventRetry retry = EventRetry::None;
    bool selection_pending = false;
};
struct Plan {
    Route route = Route::None;
    char scene[24]{};
    char title[32]{};
    Line lines[8]{};
    uint8_t line_count = 0;
    Action actions[3]{};
    uint8_t action_count = 0;
    bool back = false;
    uint8_t page_index = 0;
    uint8_t page_count = 1;
    bool scrollable = false;
    uint16_t title_color = Theme::text_bright;
};

// action: Complete semantic identity and tone receiving production colors.
inline void style(Action &action)
{
    using Tone = LUNASHELL::CodexChoiceTone;
    switch (action.tone) {
    case Tone::Neutral:
        action.colors[0] = Theme::controls_secondary_top;
        action.colors[1] = Theme::controls_secondary_bottom;
        action.colors[2] = Theme::controls_secondary_border;
        action.colors[3] = Theme::controls_secondary_icon;
        break;
    case Tone::Positive:
        action.colors[0] = Theme::controls_primary_top;
        action.colors[1] = Theme::controls_primary_bottom;
        action.colors[2] = Theme::controls_primary_border;
        action.colors[3] = Theme::controls_primary_icon;
        break;
    case Tone::Negative:
        action.colors[0] = Theme::controls_destructive_top;
        action.colors[1] = Theme::controls_destructive_bottom;
        action.colors[2] = Theme::controls_destructive_border;
        action.colors[3] = Theme::controls_destructive_icon;
        break;
    case Tone::Info:
        action.colors[0] = Theme::controls_tertiary_top;
        action.colors[1] = Theme::controls_tertiary_bottom;
        action.colors[2] = Theme::controls_tertiary_border;
        action.colors[3] = Theme::controls_tertiary_icon;
        break;
    }
    switch (action.id) {
    case ActionId::Open:
    case ActionId::Retry:
    case ActionId::Failures:
        action.colors[0] = Theme::controls_attention_top;
        action.colors[1] = Theme::controls_attention_bottom;
        action.colors[2] = Theme::controls_attention_border;
        action.colors[3] = Theme::controls_attention_icon;
        break;
    default: break;
    }
}

// action: The same role and intent that admit the action, independent of its caption.
inline UI::ButtonTone button_tone(const Action &action)
{
    using Tone = LUNASHELL::CodexChoiceTone;
    using UI::ButtonTone;
    if (action.id == ActionId::Retry || action.id == ActionId::Failures) return ButtonTone::Attention;
    if (action.id == ActionId::Open) return ButtonTone::Primary;
    switch (action.tone) {
    case Tone::Neutral: return ButtonTone::Secondary;
    case Tone::Positive: return ButtonTone::Positive;
    case Tone::Negative: return ButtonTone::Destructive;
    case Tone::Info: return ButtonTone::Primary;
    }
    return ButtonTone::Secondary;
}

inline constexpr char kReadConfirmationLabel[] = "OK";

// font: Actual shared Cody body-font glyphs and metrics.
// control: Prepared capsule receiving a centered check mark and OK caption.
// Exception: Returns the original font error or invalid size if the group does not fit.
inline esp_err_t prepare_read_confirmation(const CODY2D::MonoFont &font, CODY2D::CapsuleControl &control)
{
    constexpr uint16_t icon_size = 24;
    constexpr uint16_t icon_gap = 8;
    constexpr CODY2D::TextSpan label{kReadConfirmationLabel, sizeof(kReadConfirmationLabel) - 1};
    uint32_t text_width = 0;
    const esp_err_t error = CODY2D::measure_text_width(font, label, text_width);
    if (error != ESP_OK) { return error; }
    const auto &bounds = control.bounds;
    const uint32_t group_width = icon_size + icon_gap + text_width;
    if (bounds.height < icon_size || bounds.height < font.height || bounds.width < group_width + 20U) {
        return ESP_ERR_INVALID_SIZE;
    }
    const auto left = static_cast<int16_t>(bounds.x + (bounds.width - group_width) / 2);
    control.icon = CODY2D::ActionIcon::Check;
    control.icon_center = {static_cast<int16_t>(left + icon_size / 2),
        static_cast<int16_t>(bounds.y + bounds.height / 2)};
    return CODY2D::prepare_text_line(font, label,
        {static_cast<int16_t>(left + icon_size + icon_gap),
         static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2)},
        control.enabled ? Theme::text_bright : Theme::text_muted, control.caption);
}

// action: Model-owned semantic style, exact bounds and full untimed caption.
// font: Actual shared Cody body-font glyphs and metrics.
// control: Receives native immutable rounded control geometry/style and first caption.
// second: Receives a second caption only for an authored non-list card.
// visual_bounds: Optional inset face. The action retains its full gesture bounds.
// Exception: Returns exact native caption/bounds errors; previews are already bounded.
inline esp_err_t prepare_control(const Action &action, const CODY2D::MonoFont &font,
    CODY2D::CapsuleControl &control, CODY2D::TextLine &second, const Bounds *visual_bounds = nullptr)
{
    const auto &bounds = visual_bounds != nullptr ? *visual_bounds : action.bounds;
    control = {};
    second = {};
    control.bounds = {bounds.x, bounds.y, bounds.width, bounds.height};
    control.enabled = action.enabled;
    control.corner_radius = action.card ? 28 : bounds.height / 2;
    control.top_color = action.colors[0];
    control.bottom_color = action.colors[1];
    control.border_color = action.colors[2];
    control.icon_color = action.colors[3];
    if (action.icon == CODY2D::ActionIcon::Check) {
        const auto error = prepare_read_confirmation(font, control);
        if (error == ESP_OK) UI::style_raised_button(control, UI::ButtonTone::Positive);
        return error;
    }
    const char *label = action.label;
    const char *space = action.card && !action.row ? std::strchr(label, ' ') : nullptr;
    if (space == label || (space != nullptr && space[1] == '\0')) { space = nullptr; }
    const uint16_t length = static_cast<uint16_t>(space != nullptr ? space - label : std::strlen(label));
    if (length == 0 || bounds.width < 20 || bounds.height < font.height) { return ESP_ERR_INVALID_SIZE; }
    const uint16_t text_width = bounds.width - 20;
    const uint16_t width = (length - 1U) * font.advance + font.width;
    if (width > text_width) { return ESP_ERR_INVALID_SIZE; }
    const uint16_t height = space != nullptr ? font.height * 2U + 2U : font.height;
    if (height > bounds.height) { return ESP_ERR_INVALID_SIZE; }
    const uint16_t top = bounds.y + (bounds.height - height) / 2;
    uint16_t left = action.row ? bounds.x + 10U : bounds.x + (bounds.width - width) / 2;
    if (action.icon != CODY2D::ActionIcon::None) {
        constexpr uint16_t icon_size = 24;
        constexpr uint16_t icon_gap = 8;
        if (space != nullptr || bounds.height < icon_size || width + icon_size + icon_gap > text_width)
            return ESP_ERR_INVALID_SIZE;
        const uint16_t group_left = bounds.x + (bounds.width - width - icon_size - icon_gap) / 2;
        control.icon = action.icon;
        control.icon_center = {static_cast<int16_t>(group_left + icon_size / 2),
            static_cast<int16_t>(bounds.y + bounds.height / 2)};
        left = group_left + icon_size + icon_gap;
    }
    esp_err_t error = CODY2D::prepare_text_line(font, {label, length},
        {static_cast<int16_t>(left), static_cast<int16_t>(top)},
        action.enabled ? Theme::text_bright : Theme::text_muted, control.caption);
    if (error == ESP_OK && space != nullptr) {
        const char *text = space + 1;
        const uint16_t count = static_cast<uint16_t>(std::strlen(text));
        const uint16_t width_second = (count - 1U) * font.advance + font.width;
        if (width_second > text_width) { return ESP_ERR_INVALID_SIZE; }
        error = CODY2D::prepare_text_line(font, {text, count},
            {static_cast<int16_t>(bounds.x + (bounds.width - width_second) / 2),
             static_cast<int16_t>(top + font.height + 2U)},
            action.enabled ? Theme::text_bright : Theme::text_muted, second);
    }
    if (error == ESP_OK && !action.row) {
        const auto tone = button_tone(action);
        UI::style_raised_button(control, tone);
        if (second.valid) second.color = UI::raised_button_ink(tone);
    }
    return error;
}

// route: Stable event route mapped to its authored scene identity.
inline const char *scene_name(Route route)
{
    switch (route) {
    case Route::PrPending21: return "pr-pending";
    case Route::ChecksRunning22: return "checks-running";
    case Route::ChecksFailed23: return "checks-failed";
    case Route::CheckFailures24: return "check-failures";
    case Route::DecisionNotice26: return "decision-notice";
    case Route::DecisionChoices27: return "decision-choices";
    case Route::DecisionQueue: return "decision-choices";
    case Route::DecisionConfirm27: return "decision-confirm";
    case Route::DecisionWaiting: return "decision-waiting";
    case Route::ReplySent31: return "reply-sent";
    case Route::CodexNotice: return "codex-notice";
    case Route::ApprovalOnPc: return "approval-on-pc";
    case Route::EventUnavailable: return "event-unavailable";
    default: return nullptr;
    }
}

// plan: Caller-owned bounded projection; this owner never accesses transport or hardware.
// text: Complete bounded ASCII string, preserved without truncation.
// top: Logical line origin advanced only for successfully admitted lines.
// capacity: Exact character capacity derived from the real body font.
// pitch: Authored line spacing.
// instant: Status lines excluded from narrative timing and sound.
// words: Enables bounded word wrapping while retaining the allocated line count.
// style: Distinguishes a subject or supporting detail independently of its reveal timing.
// Exception: Returns INVALID_SIZE for text/viewport/capacity overflow.
inline esp_err_t append_lines(Plan &plan, const char *text, uint16_t &top,
                             size_t capacity, uint16_t pitch = 26,
                             bool instant = false, bool words = true, LineStyle style = LineStyle::Default)
{
    if (text == nullptr || capacity == 0 || capacity >= sizeof(Line::text)) {
        return ESP_ERR_INVALID_SIZE;
    }
    const size_t total = std::strlen(text);
    size_t offset = 0;
    size_t remaining_lines = (total + capacity - 1U) / capacity;
    while (offset < total) {
        if (plan.line_count == 8 || top > 354) {
            return ESP_ERR_INVALID_SIZE;
        }
        size_t count = std::min(capacity, total - offset);
        if (words && offset + count < total) {
            for (size_t index = count; index > 0; --index) {
                if (text[offset + index] == ' ' &&
                    total - (offset + index + 1U) <= (remaining_lines - 1U) * capacity) {
                    count = index;
                    break;
                }
            }
        }
        auto &line = plan.lines[plan.line_count++];
        std::memcpy(line.text, text + offset, count);
        line.text[count] = '\0';
        line.top = top;
        line.instant = instant;
        line.style = style;
        top += pitch;
        offset += count;
        --remaining_lines;
        if (words && offset < total && text[offset] == ' ') {
            ++offset;
        }
    }
    return ESP_OK;
}

// plan: Owner buffer receiving one complete capsule/card.
// id: Semantic input identity independent of its caption.
// label: Reviewed ASCII caption bounded by the caller's contract.
// enabled: Current owner admission policy, separate from reveal/touch timing.
// tone: Semantic gradient identity.
inline void add_action(Plan &plan, ActionId id, const char *label, bool enabled,
                       LUNASHELL::CodexChoiceTone tone = LUNASHELL::CodexChoiceTone::Info)
{
    auto &action = plan.actions[plan.action_count++];
    action.id = id;
    std::strcpy(action.label, label);
    action.enabled = enabled;
    action.tone = tone;
    action.bounds = {113, 352, 240, 72};
}

// action: Retained single-line preview; the complete source stays canonical.
// number: One-based offered position, never used as the response identity.
// label: Original bounded ASCII choice or pending-question title.
// capacity: Exact number of body-font characters admitted by the 300-pixel inset.
// Exception: Returns INVALID_SIZE rather than overflowing or hiding continuation.
inline esp_err_t prepare_row_label(Action &action, uint8_t number, const char *label, size_t capacity)
{
    if (capacity < 7 || capacity >= sizeof(action.label)) { return ESP_ERR_INVALID_SIZE; }
    const size_t length = std::strlen(label);
    if (number == 0 || number > 9 || length + 3U >= sizeof(action.label)) { return ESP_ERR_INVALID_SIZE; }
    action.label[0] = static_cast<char>('0' + number);
    action.label[1] = '.';
    action.label[2] = ' ';
    std::memcpy(action.label + 3, label, length + 1U);
    if (length + 3U > capacity) {
        // A visible ellipsis names a preview. The review page renders every
        // original label/detail character and never sends this shortened text.
        const size_t limit = capacity - 3U;
        size_t end = limit;
        while (end > 4U && limit - end < 4U && action.label[end] != ' ') { --end; }
        if (action.label[end] != ' ') { end = limit; }
        std::memcpy(action.label + end, "...", 4);
    }
    return ESP_OK;
}

// plan: Receives the requested read-only text viewport and its page count.
// sources: Complete source fields, retained by their canonical owner.
// source_count: Number of fields; empty fields are omitted without substitution.
// page: Explicit local page; no owner state is changed while reading.
// capacity: Measured body-font capacity, with no pixel or timing approximation.
// lines_per_page: Rows available to content, after reserving status and controls.
// first_top: Logical top of the first visible line.
// Exception: Returns INVALID_SIZE for an invalid viewport/page or oversized field.
inline esp_err_t prepare_text_page(Plan &plan, const char *const *sources, size_t source_count,
                                  uint8_t page, size_t capacity, uint8_t lines_per_page = 5, uint16_t first_top = 196)
{
    if (capacity < 7 || capacity >= sizeof(Line::text) || lines_per_page == 0 ||
        lines_per_page > std::size(plan.lines)) { return ESP_ERR_INVALID_SIZE; }
    uint16_t line_number = 0;
    for (size_t index = 0; index < source_count; ++index) {
        const char *source = sources[index];
        const size_t length = std::strlen(source);
        size_t offset = 0;
        while (offset < length) {
            size_t count = std::min(capacity, length - offset);
            if (offset + count < length) {
                for (size_t split = count; split > 0; --split) {
                    // Keep an ordinal with a following long word instead of
                    // stranding "3." on a line by itself.
                    if (source[offset + split] == ' ' && split >= capacity / 2U) { count = split; break; }
                }
            }
            if (line_number / lines_per_page == page) {
                auto &line = plan.lines[plan.line_count++];
                std::memcpy(line.text, source + offset, count);
                line.text[count] = '\0';
                line.top = first_top + (line_number % lines_per_page) * 26U;
                // Review scrolling does not replay narration or typewriter audio.
                line.instant = true;
                line.style = index == 0 ? LineStyle::Subject : LineStyle::Detail;
            }
            ++line_number;
            offset += count;
            if (offset < length && source[offset] == ' ') { ++offset; }
        }
    }
    const uint16_t pages = (line_number + lines_per_page - 1U) / lines_per_page;
    if (pages == 0 || pages > UINT8_MAX || page >= pages) { return ESP_ERR_INVALID_SIZE; }
    plan.page_index = page;
    plan.page_count = static_cast<uint8_t>(pages);
    plan.scrollable = pages > 1;
    return ESP_OK;
}

// plan: Receives the selected complete response review page.
// label: Original response label, including its displayed ordinal.
// detail: Original response detail or question body.
// page: Explicit local review position.
// capacity: Measured body-font character capacity.
// Exception: Preserves the original page or glyph-capacity error.
inline esp_err_t prepare_detail_page(Plan &plan, const char *label, const char *detail,
                                    uint8_t page, size_t capacity)
{
    const char *sources[] = {label, detail};
    return prepare_text_page(plan, sources, std::size(sources), page, capacity);
}

// plan: Prepared list viewport receiving one narrow hint below the safe square.
// message: Short ASCII status measured against the lower circular chord.
// Exception: Returns INVALID_SIZE if the fixed footer cannot retain the whole hint.
inline esp_err_t append_list_hint(Plan &plan, const char *message)
{
    const size_t length = std::strlen(message);
    if (plan.line_count >= 8 || length == 0 || length > 24) { return ESP_ERR_INVALID_SIZE; }
    auto &line = plan.lines[plan.line_count++];
    std::memcpy(line.text, message, length + 1U);
    line.top = 394;
    line.instant = true;
    line.style = LineStyle::Detail;
    return ESP_OK;
}

// event: Coherent canonical event on firmware; isolated SIMULATED observation on host.
// navigation: Reversible local choices and read-only paging.
// context: Actual freshness, admissions and errors, never guessed transport success.
// capacity: Body-font character capacity shared with native rendering.
// plan: Presentation-owned output; valid only on ESP_OK.
// Exception: Returns exact route, selection and bounded text errors.
inline esp_err_t prepare(const LUNASHELL::CodexEventSnapshot &event,
                         const Navigation &navigation, const Context &context,
                         size_t capacity, Plan &plan)
{
    using State = LUNASHELL::CodexEventState;
    using Kind = LUNASHELL::CodexEventKind;
    using Tone = LUNASHELL::CodexChoiceTone;
    plan = {};
    if (event.choice_count > 3 || event.failure_count > 6 || event.pending_entry_count > 2) {
        return ESP_ERR_INVALID_SIZE;
    }
    for (uint8_t index = 0; index < event.choice_count; ++index) {
        const auto &choice = event.choices[index];
        if (!LUNASHELL::validCodexChoiceId(choice.id) || choice.label[0] == '\0' ||
            static_cast<uint8_t>(choice.tone) > static_cast<uint8_t>(Tone::Info)) { return ESP_ERR_INVALID_ARG; }
        for (uint8_t preceding = 0; preceding < index; ++preceding) {
            if (std::strcmp(choice.id, event.choices[preceding].id) == 0) { return ESP_ERR_INVALID_ARG; }
        }
    }
    plan.route = destination(event, navigation.stage, context.reply_admitted, context.observation_error);
    const char *identity = scene_name(plan.route);
    if (identity == nullptr) { return ESP_ERR_INVALID_STATE; }
    std::strcpy(plan.scene, identity);
    plan.back = (!context.reply_admitted && !context.dismiss_admitted) ||
        plan.route == Route::DecisionChoices27 || plan.route == Route::DecisionConfirm27 ||
        plan.route == Route::CheckFailures24 || plan.route == Route::DecisionQueue ||
        (plan.route == Route::ApprovalOnPc && !context.dismiss_admitted);
    uint16_t top = 196;
    esp_err_t error = ESP_OK;
    // value: Complete English copy or canonical event text, never shortened here.
    // instant: Excludes status text from narrative timing.
    // pitch: Existing logical line spacing.
    // words: Preserves word boundaries where the fixed line budget permits.
    // style: Chooses the native text role without changing reveal, scrolling or actions.
    const auto text = [&](const char *value, bool instant = false, uint16_t pitch = 26, bool words = true,
                          LineStyle style = LineStyle::Default) {
        if (error == ESP_OK) { error = append_lines(plan, value, top, capacity, pitch, instant, words, style); }
    };
    char status[64]{};
    if (navigation.stage == EventStage::Notice && context.observation_error == ESP_OK &&
        event.kind != Kind::None && !LUNASHELL::codexEventIsTerminal(event.state) &&
        !context.reply_admitted && event.state != State::Sending && event.state != State::Received) {
        // One detail projection serves list selection and incoming notifications.
        // Origin remains separate from body, project and optional speech status.
        std::snprintf(plan.title, sizeof(plan.title), "%s", event.kind == Kind::ReplyReady ?
            "Reply ready" : event.kind == Kind::Question ? "Answer needed" :
            event.kind == Kind::ApprovalOnPc ? "Approval on PC" : event.title);
        plan.title_color = event.kind == Kind::Question ? kQuestionAccent : Theme::text_bright;
        if (context.ui_error != ESP_OK || event.last_error != ESP_OK) {
            std::snprintf(status, sizeof(status), "Error: 0x%08lX", static_cast<unsigned long>(
                context.ui_error != ESP_OK ? context.ui_error : event.last_error));
        } else if (!context.online) {
            std::strcpy(status, "Offline - saved notification");
        } else if (event.progress_valid) {
            std::snprintf(status, sizeof(status), "%u / %u checks passed", unsigned(event.passed), unsigned(event.total));
        }
        const char *origin = event.origin_title[0] != '\0' ? event.origin_title : "Chat title unavailable";
        const char *severity = "";
        switch (event.severity) {
        case LUNASHELL::CodexEventSeverity::Information: severity = "Severity: Information"; break;
        case LUNASHELL::CodexEventSeverity::Warning: severity = "Severity: Warning"; break;
        case LUNASHELL::CodexEventSeverity::Critical: severity = "Severity: Critical"; break;
        case LUNASHELL::CodexEventSeverity::None: break;
        }
        const char *sources[14]{origin,
            std::strcmp(event.title, plan.title) != 0 && std::strcmp(event.title, origin) != 0 ? event.title : "",
            std::strcmp(event.body, origin) != 0 && std::strcmp(event.body, event.title) != 0 ? event.body : "",
            event.context, event.status, status,
            event.kind == Kind::ApprovalOnPc && event.body[0] == '\0' ? "Continue on your PC" : "",
            severity};
        for (uint8_t index = 0; index < event.failure_count; ++index) sources[8U + index] = event.failed_checks[index];
        error = prepare_text_page(plan, sources, 8U + event.failure_count, navigation.detail_page, capacity);
        if (error != ESP_OK) return error;
        if (plan.scrollable) {
            top = 326;
            std::snprintf(status, sizeof(status), "Swipe %u/%u", unsigned(plan.page_index + 1U), unsigned(plan.page_count));
            text(status, true);
        }
        if (event.kind == Kind::Question) {
            add_action(plan, ActionId::Open, "Choose a reply", event.state == State::Pending);
        } else {
            add_action(plan, context.ui_error == ESP_OK ? ActionId::Dismiss : ActionId::Retry,
                context.ui_error == ESP_OK ? "Mark as read" : "Try again", context.online && !context.dismiss_admitted);
        }
    } else if (plan.route == Route::EventUnavailable) {
        std::strcpy(plan.title, "Can't load update");
        plan.title_color = kQuestionAccent;
        std::snprintf(status, sizeof(status), "Error: 0x%08lX", static_cast<unsigned long>(context.observation_error));
        text(status, true);
        add_action(plan, ActionId::Retry, "Try again", true);
    } else if (plan.route == Route::DecisionChoices27) {
        std::strcpy(plan.title, "Choose a reply");
        plan.title_color = kQuestionAccent;
        text(event.title, false, 26, true, LineStyle::Subject);
        text(event.context, true, 26, true, LineStyle::Detail);
        if (event.choice_count < 2 || event.choice_count > 3) { return ESP_ERR_INVALID_SIZE; }
        plan.page_count = (event.choice_count + 1U) / 2U;
        plan.page_index = navigation.choice_page;
        plan.scrollable = plan.page_count > 1;
        if (plan.page_index >= plan.page_count) { return ESP_ERR_INVALID_SIZE; }
        const uint8_t first = plan.page_index * 2U;
        for (uint8_t index = first; index < event.choice_count && index < first + 2U; ++index) {
            const auto &choice = event.choices[index];
            auto &action = plan.actions[plan.action_count++];
            action.id = ActionId::Choose;
            std::memcpy(action.choice_id, choice.id, sizeof(action.choice_id));
            if (error == ESP_OK) { error = prepare_row_label(action, index + 1U, choice.label, capacity); }
            action.tone = choice.tone;
            action.bounds = {73, static_cast<uint16_t>(256U + (index - first) * 72U), 320, 60};
            action.enabled = event.state == State::Pending && !context.reply_admitted;
            action.card = action.row = true;
        }
        if (plan.scrollable) {
            std::strcpy(status, plan.page_index == 0 ? "Swipe up for more" : "Swipe down to go back");
        } else { std::strcpy(status, "Tap a reply to review"); }
        if (error == ESP_OK) { error = append_list_hint(plan, context.online ? status : "Offline - read replies"); }
    } else if (plan.route == Route::DecisionQueue) {
        std::strcpy(plan.title, "Pending questions");
        plan.title_color = kQuestionAccent;
        if (event.pending_entry_count == 0) { return ESP_ERR_INVALID_STATE; }
        std::snprintf(status, sizeof(status), "%u questions need you",
            static_cast<unsigned>(event.pending_question_count));
        text(status, true);
        for (uint8_t index = 0; index < event.pending_entry_count; ++index) {
            const auto &pending = event.pending_questions[index];
            if (pending.request_id[0] == '\0' || pending.title[0] == '\0') { return ESP_ERR_INVALID_ARG; }
            for (uint8_t preceding = 0; preceding < index; ++preceding) {
                if (std::strcmp(pending.request_id, event.pending_questions[preceding].request_id) == 0) {
                    return ESP_ERR_INVALID_ARG;
                }
            }
            auto &action = plan.actions[plan.action_count++];
            action.id = ActionId::SelectQuestion;
            std::memcpy(action.request_id, pending.request_id, sizeof(action.request_id));
            if (error == ESP_OK) { error = prepare_row_label(action, index + 1U, pending.title, capacity); }
            action.tone = Tone::Info;
            action.bounds = {73, static_cast<uint16_t>(256U + index * 72U), 320, 60};
            action.enabled = context.online && !context.reply_admitted && !context.selection_pending &&
                event.state == State::Pending;
            action.card = action.row = true;
        }
        if (error == ESP_OK) {
            error = append_list_hint(plan, context.selection_pending ? "Opening question..." :
                context.ui_error != ESP_OK ? "Selection failed - retry" :
                context.online ? "Tap to open a question" : "Offline - pending");
        }
    } else if (plan.route == Route::DecisionConfirm27) {
        std::strcpy(plan.title, "Review your reply");
        plan.title_color = kQuestionAccent;
        const auto *choice = find_choice(event, navigation.selected_id);
        if (choice == nullptr) { return ESP_ERR_NOT_FOUND; }
        // Only this 68-byte display prefix is copied; full detail stays borrowed
        // from the canonical event. Its ordinal never replaces the stable ID.
        char review_label[68]{};
        const size_t label_length = std::strlen(choice->label);
        if (label_length + 3U >= sizeof(review_label)) { return ESP_ERR_INVALID_SIZE; }
        review_label[0] = static_cast<char>('1' + (choice - event.choices));
        review_label[1] = '.';
        review_label[2] = ' ';
        std::memcpy(review_label + 3, choice->label, label_length + 1U);
        error = prepare_detail_page(plan, review_label,
            choice->detail[0] != '\0' ? choice->detail : event.body, navigation.detail_page, capacity);
        top = 326;
        if (context.ui_error != ESP_OK) {
            std::snprintf(status, sizeof(status), context.online ? "Send error: 0x%08lX" : "Offline: 0x%08lX",
                static_cast<unsigned long>(context.ui_error));
            text(status, true);
        } else if (!context.online) {
            text("Offline - not sent", true);
        } else if (plan.scrollable) {
            std::snprintf(status, sizeof(status), "Tap or swipe %u/%u",
                static_cast<unsigned>(plan.page_index + 1U), static_cast<unsigned>(plan.page_count));
            text(status, true, 26, true, LineStyle::Detail);
        }
        // Earlier pages keep Back and paging so every part of the reply is shown before admission.
        if (error == ESP_OK && plan.page_index + 1U == plan.page_count) {
            add_action(plan, context.ui_error == ESP_OK ? ActionId::Send : ActionId::Retry,
                context.ui_error == ESP_OK ? "Send reply" : "Try again",
                context.online && event.state == State::Pending && !context.reply_admitted, Tone::Positive);
            plan.actions[plan.action_count - 1U].icon = context.ui_error == ESP_OK ?
                CODY2D::ActionIcon::Arrow : CODY2D::ActionIcon::Retry;
        }
    } else if (plan.route == Route::CheckFailures24) {
        if (event.failure_count > 6 || navigation.failure_page > 1) { return ESP_ERR_INVALID_SIZE; }
        plan.page_index = navigation.failure_page;
        plan.page_count = std::max<uint8_t>(1, (event.failure_count + 2U) / 3U);
        plan.scrollable = plan.page_count > 1;
        const uint8_t first = navigation.failure_page * 3U;
        if (event.failure_count == 0) { text("No failure details"); }
        for (uint8_t index = first; index < event.failure_count && index < first + 3U; ++index) {
            top = 196U + (index - first) * 52U;
            text(event.failed_checks[index], true, 25, false);
        }
        top = 354;
        text(!context.online ? "Offline - saved details" : event.failure_count > 3 ?
            "Swipe for more" : "Full details in Codex", true);
    } else if (plan.route == Route::DecisionWaiting) {
        text(event.title, false, 26, true, LineStyle::Subject);
        if (!context.online) text("Offline - reply pending", true, 26, true, LineStyle::Detail);
        else if (event.state == State::Received) text("Reply reached your PC", true, 26, true, LineStyle::Detail);
        // Keep the single delivery indicator below the question and transport
        // status. It is read-only and never enters the action or audio budget.
        top = 320;
        text("Confirming delivery", true);
        if (error == ESP_OK) {
            plan.lines[plan.line_count - 1U].delivery_pulse = context.online && event.last_error == ESP_OK;
        }
        if (event.last_error != ESP_OK) {
            top = 354;
            std::snprintf(status, sizeof(status), "Error: 0x%08lX", static_cast<unsigned long>(event.last_error));
            text(status, true);
        }
    } else if (plan.route == Route::ReplySent31) {
        std::strcpy(plan.title, "Delivered to Codex");
        const auto *choice = find_choice(event, event.selected_id);
        if (choice != nullptr) { text(choice->label, true, 26, true, LineStyle::Subject); }
        text(event.title, true, 26, true, LineStyle::Detail);
        if (context.ui_error != ESP_OK) {
            top = 326;
            std::snprintf(status, sizeof(status), "Done error: 0x%08lX", static_cast<unsigned long>(context.ui_error));
            text(status, true);
        }
        add_action(plan, context.ui_error == ESP_OK ? ActionId::Dismiss : ActionId::Retry,
            context.ui_error == ESP_OK ? "OK" : "Try again", !context.dismiss_admitted, Tone::Positive);
    } else if (plan.route == Route::ApprovalOnPc) {
        // This read-only notice never offers a native permission decision on Cody.
        std::strcpy(plan.title, "Approval needed");
        plan.title_color = Theme::text_bright;
        auto &label = plan.lines[plan.line_count++];
        std::strcpy(label.text, "On your PC:");
        label.top = 120;
        label.instant = true;
        label.pc_heading = true;
        auto &instruction = plan.lines[plan.line_count++];
        const esp_err_t status_error = context.ui_error != ESP_OK ? context.ui_error : event.last_error;
        if (status_error != ESP_OK) {
            std::snprintf(instruction.text, sizeof(instruction.text), "Error: 0x%08lX",
                static_cast<unsigned long>(status_error));
        } else {
            std::strcpy(instruction.text, context.online ? "Continue on your PC" : "Offline - check your PC");
        }
        instruction.top = 393;
        instruction.instant = true;
    } else if (event.kind == Kind::ReplyReady && !LUNASHELL::codexEventIsTerminal(event.state)) {
        // A typed response-ready observation identifies an available reply, never a successful task.
        // Its body belongs to the originating chat; selected Home metadata cannot replace it.
        std::strcpy(plan.title, "Chat waiting");
        plan.title_color = Theme::firmware_home_dashboard_mint;
        top = 214;
        text(event.body, false, 28);
        if (error == ESP_OK && plan.line_count != 0) { plan.lines[0].chat_waiting = true; }
        top = 312;
        const esp_err_t status_error = context.ui_error != ESP_OK ? context.ui_error : event.last_error;
        if (status_error != ESP_OK) {
            std::snprintf(status, sizeof(status), "Error: 0x%08lX", static_cast<unsigned long>(status_error));
            text(status, true);
        } else if (!context.online) {
            text("Offline - saved notice", true);
        } else {
            text(event.context[0] != '\0' ? event.context : "Project unavailable", true);
        }
        if (context.ui_error == ESP_OK) {
            add_action(plan, ActionId::Dismiss, kReadConfirmationLabel, !context.dismiss_admitted);
            plan.actions[plan.action_count - 1U].icon = CODY2D::ActionIcon::Check;
        } else {
            add_action(plan, ActionId::Retry, "Try again", !context.dismiss_admitted);
        }
    } else {
        const bool unconfirmed = plan.route == Route::CodexNotice && event.state == State::Expired &&
            event.selected_id[0] != '\0';
        text(event.title);
        if (unconfirmed || event.kind != Kind::Notice || std::strcmp(event.title, event.body) != 0) {
            text(unconfirmed ? "Delivery unconfirmed" : event.body);
        }
        if (unconfirmed) { text("Check on your PC"); }
        if (plan.route == Route::ChecksRunning22) {
            if (event.progress_valid && context.online) {
                std::snprintf(status, sizeof(status), "%u / %u checks passed",
                    static_cast<unsigned>(event.passed), static_cast<unsigned>(event.total));
                text(status, true);
            } else { text("Progress unavailable", true); }
        }
        if (plan.route == Route::DecisionNotice26) {
            std::strcpy(plan.title, "Answer needed");
            plan.title_color = kQuestionAccent;
            add_action(plan, ActionId::Open, event.pending_question_count > 1 ? "Open questions" : "Open question",
                event.state == State::Pending);
        } else if (plan.route == Route::ChecksFailed23) {
            add_action(plan, ActionId::Failures, "View failures", true);
        } else if (plan.route == Route::CodexNotice) {
            add_action(plan, context.ui_error == ESP_OK ? ActionId::Dismiss : ActionId::Retry,
                context.ui_error == ESP_OK ? "OK" : "Try again", !context.dismiss_admitted);
        } else if (event.kind == Kind::ChecksPassed && context.ui_error != ESP_OK) {
            add_action(plan, ActionId::Retry, "Try again", true);
        }
        const esp_err_t status_error = context.ui_error != ESP_OK ? context.ui_error : event.last_error;
        if (status_error != ESP_OK) {
            top = plan.action_count == 0 ? 354 : 326;
            std::snprintf(status, sizeof(status), context.online ? "Error: 0x%08lX" : "Offline: 0x%08lX",
                static_cast<unsigned long>(status_error));
            text(status, true);
        } else if (context.online && event.context[0] != '\0' && plan.route != Route::ChecksRunning22 &&
                   plan.route != Route::ApprovalOnPc) {
            top = 326;
            text(event.context, true);
        } else if (!context.online) {
            top = plan.action_count == 0 ? 354 : 326;
            text(LUNASHELL::codexEventIsTerminal(event.state) ? "Offline - saved result" : "Offline - pending", true);
        }
    }
    if (event.kind == Kind::ChecksPassed && plan.route == Route::ChecksRunning22) { std::strcpy(plan.title, "Checks passed"); }
    if (plan.route == Route::CodexNotice && LUNASHELL::codexEventIsTerminal(event.state) && event.state != State::Delivered) {
        std::strcpy(plan.title, event.state == State::Expired ? (event.selected_id[0] != '\0' ? "Reply unconfirmed" :
            "Request expired") : event.state == State::Cancelled ? "Request cancelled" : "Reply rejected");
    }
    for (uint8_t index = 0; index < plan.action_count; ++index) { style(plan.actions[index]); }
    return error;
}

// plan: Current complete presentation projection.
// visible_characters: Narrative typewriter budget, excluding status and control labels.
// title_characters: Complete authored/overridden title length.
inline bool controls_ready(const Plan &plan, size_t visible_characters, size_t title_characters)
{
    size_t narrative = title_characters;
    for (uint8_t index = 0; index < plan.line_count; ++index) {
        if (!plan.lines[index].instant) { narrative += std::strlen(plan.lines[index].text); }
    }
    return visible_characters >= narrative;
}

// bounds: Rendered rounded action geometry, with pixel-center coverage semantics.
// x: Logical horizontal coordinate after the single shared orientation transform.
// y: Logical vertical coordinate after the single shared orientation transform.
// radius: Native authored rounded corner radius.
inline bool contains(Bounds bounds, float x, float y, int radius)
{
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= 466 || y >= 466) { return false; }
    CODY2D::CapsuleControl control{};
    control.bounds = {bounds.x, bounds.y, bounds.width, bounds.height};
    control.enabled = true;
    control.corner_radius = static_cast<uint16_t>(radius);
    return CODY2D::capsule_contains(control, {static_cast<int16_t>(x), static_cast<int16_t>(y)});
}

// plan: Current complete controls; hidden controls and Back never admit touch.
// controls_visible: Real reveal state from the drawing owner.
// x: Logical horizontal touch coordinate.
// y: Logical vertical touch coordinate.
inline const Action *hit_action(const Plan &plan, bool controls_visible, float x, float y)
{
    if (!controls_visible) { return nullptr; }
    for (uint8_t index = 0; index < plan.action_count; ++index) {
        const auto &action = plan.actions[index];
        if (action.enabled && contains(action.bounds, x, y, action.card ? 28 : action.bounds.height / 2)) { return &action; }
    }
    return nullptr;
}

// plan: Current route with a real previous destination.
// controls_visible: Complete narrative reveal gate shared with all event controls.
// x: Logical horizontal touch coordinate.
// y: Logical vertical touch coordinate.
// Exception: None. Coordinates outside the logical panel are rejected.
inline bool hit_back(const Plan &plan, bool controls_visible, float x, float y)
{
    return x >= 0.f && x < 466.f && y >= 0.f && y < 466.f &&
        UI::lateral_navigation_button(UI::NavigationDirection::Previous, plan.back && controls_visible)
            .contains({static_cast<int16_t>(x), static_cast<int16_t>(y)});
}

// event: Retained immutable event used to validate semantic choice identity.
// context: Current admission and actual error policy.
// action: Explicit reviewed control, never inferred from a label or card position.
// navigation: Local reversible state mutated only by accepted presentation intent.
// effect: Transport work returned to its original owner; no I/O occurs here.
// Exception: Returns INVALID_STATE/NOT_FOUND for stale or ambiguous selection.
inline esp_err_t activate(const LUNASHELL::CodexEventSnapshot &event, const Context &context,
                          const Action &action, Navigation &navigation, Effect &effect)
{
    effect = Effect::None;
    if (!action.enabled) { return ESP_ERR_INVALID_STATE; }
    switch (action.id) {
    case ActionId::Open:
        navigation.stage = EventStage::Choices;
        navigation.choice_page = navigation.detail_page = 0;
        effect = Effect::Render;
        break;
    case ActionId::Failures: navigation.stage = EventStage::Failures; navigation.failure_page = 0; effect = Effect::Render; break;
    case ActionId::Choose:
        if (event.state != LUNASHELL::CodexEventState::Pending || find_choice(event, action.choice_id) == nullptr) { return ESP_ERR_NOT_FOUND; }
        std::memcpy(navigation.selected_id, action.choice_id, sizeof(navigation.selected_id));
        navigation.stage = EventStage::Confirm;
        navigation.detail_page = 0;
        effect = Effect::Render;
        break;
    case ActionId::Back:
        if (navigation.stage == EventStage::Notice) {
            // The route owner returns to Notifications without changing unread state.
            effect = Effect::Render;
            break;
        }
        if (navigation.stage != EventStage::Confirm && navigation.stage != EventStage::Choices &&
            navigation.stage != EventStage::Failures && navigation.stage != EventStage::Questions) {
            return ESP_ERR_INVALID_STATE;
        }
        navigation.stage = navigation.stage == EventStage::Confirm ? EventStage::Choices :
            navigation.stage == EventStage::Choices && event.pending_question_count > 1 ?
                EventStage::Questions : EventStage::Notice;
        effect = Effect::Render;
        break;
    case ActionId::SelectQuestion:
        if (!context.online || context.reply_admitted || context.selection_pending ||
            event.state != LUNASHELL::CodexEventState::Pending ||
            event.pending_entry_count > 2) { return ESP_ERR_INVALID_STATE; }
        for (uint8_t index = 0; index < event.pending_entry_count; ++index) {
            if (std::strcmp(event.pending_questions[index].request_id, action.request_id) == 0) {
                if (std::strcmp(event.request_id, action.request_id) == 0) {
                    navigation.stage = EventStage::Choices;
                    navigation.choice_page = navigation.detail_page = 0;
                    effect = Effect::Render;
                } else {
                    // Admission requests a source change only. The next canonical
                    // observation supplies that question's complete choices.
                    effect = Effect::SelectQuestion;
                }
                return ESP_OK;
            }
        }
        return ESP_ERR_NOT_FOUND;
    case ActionId::Retry:
        if (context.observation_error != ESP_OK) { effect = Effect::Observe; break; }
        if (context.retry == EventRetry::Dismiss) { effect = Effect::Dismiss; break; }
        if (context.retry != EventRetry::Reply) { return ESP_ERR_INVALID_STATE; }
        [[fallthrough]];
    case ActionId::Send:
        if (!context.online || context.reply_admitted || event.state != LUNASHELL::CodexEventState::Pending ||
            find_choice(event, navigation.selected_id) == nullptr) { return ESP_ERR_INVALID_STATE; }
        effect = Effect::Reply;
        break;
    case ActionId::Dismiss:
        if (context.dismiss_admitted) { return ESP_ERR_INVALID_STATE; }
        effect = Effect::Dismiss;
        break;
    case ActionId::None: return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

// context: Local presentation errors, kept distinct from canonical transport errors.
// effect: Accepted reversible navigation result.
inline void accept_navigation(Context &context, Effect effect)
{
    if (effect == Effect::Render) {
        context.ui_error = ESP_OK;
        context.retry = EventRetry::None;
    }
}

// plan: Measured page limits from the current immutable presentation.
// navigation: Current local page identity.
// controls_visible: Same reveal gate as every other input.
// dx: Released horizontal displacement in logical coordinates.
// dy: Released vertical displacement in logical coordinates.
inline bool scroll(const Plan &plan, Navigation &navigation,
                   bool controls_visible, int dx, int dy)
{
    if (!controls_visible || !plan.scrollable || std::abs(dy) < 36 ||
        std::abs(dy) * 2 <= std::abs(dx) * 3) { return false; }
    uint8_t *page = navigation.stage == EventStage::Choices ? &navigation.choice_page :
        navigation.stage == EventStage::Confirm || navigation.stage == EventStage::Notice ? &navigation.detail_page :
        navigation.stage == EventStage::Failures ? &navigation.failure_page : nullptr;
    if (page == nullptr || *page != plan.page_index) { return false; }
    const uint8_t previous = *page;
    if (dy < 0 && *page + 1U < plan.page_count) { ++*page; }
    else if (dy > 0 && *page > 0) { --*page; }
    return previous != *page;
}

// plan: Retained plan that owned both endpoints; caller cancels on route/source changes.
// navigation: Receives only a bounded read-only page change.
// controls_visible: Actual completed-narrative visibility gate.
// start_x: Logical horizontal contact origin after shared orientation mapping.
// start_y: Logical vertical contact origin after shared orientation mapping.
// end_x: Last pressed logical horizontal coordinate, not a fabricated release sample.
// end_y: Last pressed logical vertical coordinate.
// action: Receives the exact tapped action, or null for scrolling and rejected gestures.
inline Effect release(const Plan &plan, Navigation &navigation, bool controls_visible,
                      int start_x, int start_y, int end_x, int end_y, const Action *&action)
{
    action = nullptr;
    if (!controls_visible ||
        (plan.route == Route::DecisionConfirm27 && navigation.detail_page != plan.page_index)) {
        return Effect::None;
    }
    const int dx = end_x - start_x;
    const int dy = end_y - start_y;
    if (scroll(plan, navigation, controls_visible, dx, dy)) { return Effect::Render; }
    // A diagonal drag must not slip through two independent axis thresholds.
    if (dx * dx + dy * dy >= 144) { return Effect::None; }
    if ((navigation.stage == EventStage::Confirm || navigation.stage == EventStage::Notice) && plan.scrollable &&
        contains(kReviewPanel, start_x, start_y, kReviewPanelRadius) &&
        contains(kReviewPanel, end_x, end_y, kReviewPanelRadius)) {
        navigation.detail_page = (navigation.detail_page + 1U) % plan.page_count;
        return Effect::Render;
    }
    const Action *start = hit_action(plan, controls_visible, start_x, start_y);
    const Action *end = hit_action(plan, controls_visible, end_x, end_y);
    if (start != nullptr && start == end) { action = start; }
    return Effect::None;
}

} // namespace CODY::event_presentation
