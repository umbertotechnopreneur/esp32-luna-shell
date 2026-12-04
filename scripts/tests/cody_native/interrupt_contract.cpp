#include "CODY_interrupt.hpp"
#include "CODY_title_style.hpp"
#include "scene_data.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace {
using Kind = LUNASHELL::CodexEventKind;
using State = LUNASHELL::CodexEventState;
constexpr char kQuestion[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr char kNotice[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
int reply_count = 0, question_closed = 0, notice_read = 0, local_read = 0;
int notice_release_attempts = 0, question_releases = 0;
std::array<uint16_t, 466 * 466> pixels{};

// condition: Invariant verified through the production interrupt API and the native raster.
// message: Identifies the specific gesture, transaction or lifecycle that failed.
void require(bool condition, const char *message)
{
    if (condition) return;
    std::fprintf(stderr, "Interrupt contract: %s\n", message);
    std::exit(1);
}

// kind: Real wire kind for a synthetic notification or a three-choice question.
LUNASHELL::CodexEventSnapshot make_event(Kind kind)
{
    LUNASHELL::CodexEventSnapshot event{};
    event.data_valid = true;
    event.last_error = ESP_OK;
    event.kind = kind;
    event.revision = 1;
    event.state = State::Pending;
    std::strcpy(event.request_id, kind == Kind::Question ? kQuestion : kNotice);
    std::strcpy(event.origin_title, "Firmware review");
    std::strcpy(event.title, kind == Kind::Question ? "Which build?" : "Checks passed");
    std::strcpy(event.body, kind == Kind::Question ? "Choose a build." : "All checks passed.");
    if (kind == Kind::Question) {
        event.choice_count = 3;
        constexpr const char *ids[] = {"debug", "release", "both"};
        constexpr const char *labels[] = {"Debug", "Release", "Both builds"};
        for (unsigned i = 0; i != event.choice_count; ++i) {
            std::strcpy(event.choices[i].id, ids[i]);
            std::strcpy(event.choices[i].label, labels[i]);
            std::strcpy(event.choices[i].detail, "Use this selection.");
        }
    }
    return event;
}

// now: Monotonic completion time to report after all rows have rasterized.
// retire: False simulates a prepared frame that the display never finished.
// Returns the presentation revision for comparisons between successive native frames.
uint32_t present(int64_t now, bool retire = true)
{
    CODY::SceneContent content{};
    require(CODY::prepare_remote_interrupt(content) == ESP_OK && content.draw_rows, "prepare the full screen");
    require(content.bounds.left == 0 && content.bounds.top == 0 &&
        content.bounds.right == 466 && content.bounds.bottom == 466, "interrupt covers the full display");
    pixels.fill(0);
    CODY2D::Surface surface{pixels.data(), 466, 466, 466, static_cast<uint32_t>(pixels.size())};
    require(content.draw_rows(content.state, surface, 0, 0) == ESP_OK, "rasterize the foreground");
    require(std::any_of(pixels.begin(), pixels.end(), [](uint16_t pixel) { return pixel != 0; }), "foreground has ink");
    if (retire) CODY::remote_interrupt_presented(now);
    return content.revision;
}

// No parameters. Measure the visible action in the most recently rasterized footer.
void require_compact_notice_button()
{
    int left = 466, top = 466, right = -1, bottom = -1;
    for (int y = 352; y < 424; ++y) {
        for (int x = 113; x < 353; ++x) {
            if (pixels[y * 466 + x] == 0) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    require(left == 173 && right == 292 && top == 368 && bottom == 407,
        "Got it must draw a centered 120 by 40 pixel capsule");
}

// text: Literal public caption expected in the most recent native frame.
// top and color: Its authored baseline slot and foreground role.
void require_body_line(const char *text, uint16_t top, uint16_t color)
{
    std::array<uint16_t, 466 * 25> expected{};
    const auto &font = CODY::SceneData::body_font;
    require(font.height == 25, "ready notice keeps the full body font");
    CODY2D::Surface strip{expected.data(), 466, 25, 466, static_cast<uint32_t>(expected.size())};
    if (*text != '\0') {
        const CODY2D::TextSpan span{text, static_cast<uint16_t>(std::strlen(text))};
        CODY2D::TextLine line{};
        uint32_t width = 0;
        require(CODY2D::measure_text_width(font, span, width) == ESP_OK &&
            CODY2D::prepare_text_line(font, span, {static_cast<int16_t>((466 - width) / 2), 0}, color, line) == ESP_OK &&
            CODY2D::draw_text_rows(line, span.length, strip, 0, 0) == ESP_OK, "rasterize the expected caption");
    }
    for (int y = 0; y < 25; ++y) {
        const auto left = expected.begin() + y * 466 + 61;
        require(std::equal(left, left + 344, pixels.begin() + (top + y) * 466 + 61), "ready notice caption mismatch");
    }
}

// Compare the visible title viewport, including the clipped tail of a scrolling chat name.
void require_reply_title(const char *text, CODY2D::Rect bounds, uint8_t scale, bool subtitle, uint16_t offset = 0)
{
    std::array<uint16_t, 466 * 42> expected{};
    CODY::StyledTitle title{};
    require(bounds.height <= 42 && CODY::prepare_styled_title({text, static_cast<uint16_t>(std::strlen(text))},
        bounds, title, scale, subtitle) == ESP_OK, "prepare expected reply heading");
    CODY2D::Surface strip{expected.data(), 466, bounds.height, 466, static_cast<uint32_t>(expected.size())};
    require(CODY::draw_styled_title_rows(title, strip, bounds.y, 0, title.text.length, subtitle, offset) == ESP_OK,
        "draw expected reply heading");
    for (unsigned y = 0; y < bounds.height; ++y) {
        const auto left = expected.begin() + y * 466 + bounds.x;
        require(std::equal(left, left + bounds.width, pixels.begin() + (bounds.y + y) * 466 + bounds.x),
            "ready reply heading mismatch");
    }
}

void require_reply_heading(const char *text)
{
    require_reply_title(text, {73, 130, 320, 42}, 3, false);
}

// from: Original contact position in logical display coordinates.
// to: Last measured position before release, equal to from for an ordinary tap.
void gesture(CODY2D::Point from, CODY2D::Point to)
{
    require(CODY::touch_remote_interrupt(from, true) == ESP_OK &&
        CODY::touch_remote_interrupt(to, true) == ESP_OK &&
        CODY::touch_remote_interrupt(to, false) == ESP_OK, "route complete contact to its original owner");
}

// event: Authoritative current transaction, which may differ from the retained interrupt.
// now: Synthetic monotonic clock.
// receipt: Optional read receipt, supplied only when the test explicitly simulates the PC.
void observe(const LUNASHELL::CodexEventSnapshot &event, int64_t now, const LUNASHELL::CodexInboxSnapshot *receipt = nullptr)
{
    require(CODY::update_remote_interrupt(event, true, now, receipt) == ESP_OK, "observe authenticated update");
}
}

// request_id: Exact question for which the user has released Send.
// choice_id: Stable selected choice ID rather than a display position.
extern "C" esp_err_t LUNASHELL_codex_event_reply(const char *request_id, const char *choice_id)
{
    require(!std::strcmp(request_id, kQuestion) && !std::strcmp(choice_id, "both"), "send exact third choice");
    ++reply_count;
    return ESP_OK;
}

// request_id: Informational event for which the user released Got it.
extern "C" esp_err_t LUNASHELL_codex_inbox_dismiss(const char *request_id)
{
    require(!std::strcmp(request_id, kNotice), "read the original notice only");
    ++notice_read;
    return ESP_OK;
}

// request_id: Exact selection being parked unread. Simulate one failure to exercise the retry action.
extern "C" esp_err_t LUNASHELL_codex_event_release_selection(const char *request_id)
{
    if (!std::strcmp(request_id, kNotice)) return ++notice_release_attempts == 1 ? ESP_ERR_TIMEOUT : ESP_OK;
    require(!std::strcmp(request_id, kQuestion), "release the displayed history identity only");
    ++question_releases;
    return ESP_OK;
}

// request_id: Retire a confirmed terminal projection. This never confirms its delivery.
extern "C" esp_err_t LUNASHELL_codex_event_dismiss(const char *request_id)
{
    if (!std::strcmp(request_id, kQuestion)) ++question_closed;
    else require(!std::strcmp(request_id, kNotice), "retire only the displayed projection");
    return ESP_OK;
}

// id: Stable notification owner ID retained when the local arrival interrupted the display.
esp_err_t CODY::mark_notification_read(uint32_t id)
{
    require(id == 74, "acknowledge exact local WhatsApp message");
    ++local_read;
    return ESP_OK;
}

// path: Capture the currently retired native interrupt as RGB565 without re-entering the UI.
void save_frame(const char *path)
{
    std::ofstream raw(path, std::ios::binary);
    raw.write(reinterpret_cast<const char *>(pixels.data()), sizeof(pixels));
    raw.close();
    require(raw.good(), "save the full native reply frame");
}

// input: Printable ASCII fields encoded by the host capture launcher, one field per line.
// field: Destination with the exact firmware wire bound, including the terminating NUL.
template<size_t N> void read_capture_field(std::ifstream &input, char (&field)[N])
{
    input.getline(field, N);
    require(!input.fail() && std::all_of(field, field + std::strlen(field),
        [](char ch) { return ch >= 32 && ch <= 126; }), "invalid capture input field");
}

// Optional paths receive the first two frames of the same incoming reply.
int main(int argc, char **argv)
{
    require(argc == 1 || argc == 3 || argc == 4, "expected two framebuffer destinations and an optional input");
    if (argc >= 3) {
        auto reply = make_event(Kind::ReplyReady);
        LUNASHELL::CodexReplyPreview preview{};
        std::strcpy(reply.title, "Chat waiting");
        reply.body[0] = '\0';
        if (argc == 4) {
            std::ifstream input(argv[3]);
            char flags[3]{};
            read_capture_field(input, reply.origin_title);
            read_capture_field(input, reply.context);
            read_capture_field(input, preview.prompt_preview);
            read_capture_field(input, preview.reply_preview);
            read_capture_field(input, flags);
            require(std::strlen(flags) == 2 && std::strspn(flags, "01") == 2, "invalid preview flags");
            preview.prompt_truncated = flags[0] == '1';
            preview.reply_truncated = flags[1] == '1';
        } else {
            std::strcpy(reply.origin_title, "Audio review");
            std::strcpy(reply.context, "Cody");
            std::strcpy(preview.prompt_preview, "Which take should I keep?");
            std::strcpy(preview.reply_preview, "Keep take 2. The voice is clearer and the room is quieter.");
        }
        reply.setReplyPreview(preview);
        require(CODY::open_remote_interrupt(reply, 1000000) == ESP_OK, "admit the sample incoming reply");
        present(1000000);
        require_compact_notice_button();
        require_reply_heading("Your message");
        if (argc == 3) require_body_line("Which take should I keep?", 178, CODY::Theme::text_bright);
        save_frame(argv[1]);
        gesture({220, 285}, {220, 196});
        present(1050000);
        require_compact_notice_button();
        require(notice_read == 0 && CODY::remote_interrupt_active(), "swiping leaves the same notice unread");
        require_reply_heading("Codex replied");
        if (argc == 3) require_body_line("Keep take 2. The voice is", 178, CODY::Theme::text_bright);
        save_frame(argv[2]);
        return 0;
    }
    auto question = make_event(Kind::Question);
    auto notice = make_event(Kind::Notice);
    constexpr CODY2D::Point first_row{216, 280}, send{233, 384};
    require(CODY::open_remote_interrupt(question, 0) == ESP_OK, "admit a question");
    const auto introduction = present(0, false);
    observe(question, 8000000);
    require(present(8000000) == introduction, "unretired question mark must not expire");
    gesture(first_row, first_row);
    observe(question, 9100000);
    require(present(9100000) == introduction, "keep question mark visible before its full dwell");
    observe(question, 9300000);
    const auto choices = present(9300000);
    require(choices != introduction && reply_count == 0, "automatically expose first two choices");
    require(CODY::open_remote_interrupt(notice, 9300000) == ESP_ERR_INVALID_STATE, "pending question owns the screen");
    gesture({226, 330}, {226, 245});
    require(present(9350000) != choices && reply_count == 0, "swipe to the third choice without sending");
    gesture(first_row, first_row);
    const auto review = present(9400000);
    require(reply_count == 0, "selecting a row opens review only");
    gesture(send, send);
    require(reply_count == 1 && present(9500000) != review, "explicit Send starts delivery");
    gesture(send, send);
    require(reply_count == 1 && notice_read == 0, "repeated touch cannot send twice or read a queued notice");
    std::strcpy(question.selected_id, "both");
    question.state = State::Received;
    ++question.revision;
    observe(question, 10000000);
    present(10000000);
    observe(question, 18000000);
    require(CODY::remote_interrupt_active() && question_closed == 0, "receipt alone cannot report delivered");
    question.state = State::Delivered;
    ++question.revision;
    observe(question, 20000000);
    present(20000000, false);
    observe(notice, 28000000);
    require(CODY::remote_interrupt_active() && notice_read == 0, "later notice cannot interrupt delivered confirmation");
    present(28000000);
    observe(question, 29000000);
    present(29000000);
    require(CODY::remote_interrupt_active(), "completed confirmation frame owns its dwell");
    observe(question, 31000000);
    require(!CODY::remote_interrupt_active() && question_closed == 1, "confirmed question releases the original function");

    require(CODY::open_remote_interrupt(notice, 33000000) == ESP_OK, "admit deferred event after return");
    present(33000000);
    require_compact_notice_button();
    require(notice_read == 0, "presentation alone does not read a notification");
    gesture({106,388}, {106,388});
    require(notice_read == 0, "a tap beyond the original footer stays outside the target");
    gesture({140,388}, {140,388});
    require(notice_read == 1 && CODY::remote_interrupt_active(), "one Got it requests authenticated read");
    LUNASHELL::CodexInboxSnapshot receipt{};
    receipt.data_valid = true;
    receipt.last_error = ESP_OK;
    std::strcpy(receipt.acknowledged_reply, kQuestion);
    observe(notice, 34000000, &receipt);
    require(CODY::remote_interrupt_active(), "foreign read receipt cannot close the event");
    std::strcpy(receipt.acknowledged_reply, kNotice);
    observe(notice, 35000000, &receipt);
    require(!CODY::remote_interrupt_active() && notice_read == 1, "matching read receipt closes once");

    CODY::Notification local{};
    local.id = 74;
    std::strcpy(local.source, "WhatsApp");
    std::strcpy(local.title, "New message");
    require(CODY::open_local_interrupt(local, 37000000) == ESP_OK, "admit an actual local notification record");
    present(37000000);
    require_compact_notice_button();
    require(local_read == 0, "opening a local notification does not mark it read");
    gesture({233,416}, {233,416});
    require(!CODY::remote_interrupt_active() && local_read == 1, "local Got it restores without the PC");
    constexpr CODY2D::Point back{40, 233};
    require(CODY::open_local_interrupt(local, 38000000, true) == ESP_OK, "open local history deliberately");
    present(38000000);
    gesture(back, back);
    require(!CODY::remote_interrupt_active() && local_read == 1, "Back leaves the local entry unread");

    auto ready = make_event(Kind::ReplyReady);
    std::strcpy(ready.title, "Chat waiting");
    std::strcpy(ready.origin_title, "Analizza notifiche e richieste di risposta");
    std::strcpy(ready.body, "Open Codex to read the reply");
    std::strcpy(ready.reply_speech, "Private synthetic speech");
    require(CODY::open_remote_interrupt(ready, 39000000, true) == ESP_OK, "open ready reply from history");
    present(39000000);
    require_compact_notice_button();
    constexpr uint16_t bright = CODY::Theme::text_bright, secondary = CODY::Theme::text_secondary;
    require_reply_title("Analizza notifiche e", {83, 53, 300, 24}, 2, true);
    require_reply_title("richieste di risposta", {65, 77, 336, 24}, 2, true);
    require_body_line("Codex replied", 104, secondary);
    require_reply_heading("Your message");
    require_body_line("Message preview unavailable", 178, bright);
    require_body_line("Swipe for Codex's reply", 326, secondary);
    gesture({220,285}, {220,196});
    present(39005000);
    require_reply_heading("Codex replied");
    require_body_line("Reply preview unavailable", 178, bright);
    require_body_line("Read the reply in Codex.", 204, secondary);

    LUNASHELL::CodexReplyPreview preview{};
    std::strcpy(preview.prompt_preview, "Compare every take before choosing. Please check the background noise and "
        "the clarity of each voice for me. Include all notes.");
    preview.prompt_truncated = true;
    ready.setReplyPreview(preview);
    ++ready.revision;
    observe(ready, 39010000);
    present(39010000);
    require_body_line("Reply preview unavailable", 178, bright);
    gesture({220,196}, {220,285});
    present(39015000);
    require_body_line("Compare every take before", 178, bright);
    require_body_line("clarity of each voice for me.", 256, bright);
    require_body_line("Include all notes.", 282, bright);
    require_body_line("More text - swipe for reply", 326, secondary);

    std::strcpy(ready.body, "The build is ready");
    std::strcpy(ready.title, "Flashed Cody");
    std::strcpy(ready.status, "Checked all counters");
    std::strcpy(ready.context, "Cody");
    std::strcpy(preview.reply_preview, "Take two sounds clearer.");
    preview.reply_truncated = true;
    ready.setReplyPreview(preview);
    ++ready.revision;
    observe(ready, 39020000);
    present(39020000);
    gesture({220,285}, {220,196});
    present(39030000);
    require_reply_heading("Codex replied");
    require_body_line("Take two sounds clearer.", 178, bright);
    require_body_line("Reply continues in Codex.", 204, secondary);
    require_compact_notice_button();
    gesture({220,285}, {220,196});
    present(39035000);
    require_reply_heading("Your message");
    require_body_line("Full message in Codex.", 178, secondary);
    gesture({220,285}, {220,196});
    present(39040000);
    require_reply_heading("Reply details");
    require_body_line("Project Cody", 178, bright);
    require_body_line("The build is ready", 204, secondary);
    require_body_line("Flashed Cody", 230, secondary);
    require_body_line("Checked all counters", 256, secondary);
    require_compact_notice_button();
    require(CODY::update_remote_interrupt(ready, false, 39060000) == ESP_OK, "disconnect while reading details");
    present(39060000);
    require_body_line("PC offline", 295, secondary);
    gesture(back, back);
    require(CODY::remote_interrupt_active() && notice_release_attempts == 1 && notice_read == 1,
        "failed release leaves the row unread and available to retry");
    present(39100000);
    gesture(send, send);
    require(!CODY::remote_interrupt_active() && notice_release_attempts == 2 && notice_read == 1,
        "retry releases the remote selection without a read receipt");

    question = make_event(Kind::Question);
    require(CODY::open_remote_interrupt(question, 40000000, true) == ESP_OK, "open a question from history");
    const auto history_intro = present(40000000);
    CODY::remote_interrupt_hidden();
    observe(question, 50000000);
    require(present(50000000) == history_intro, "hidden time does not skip the question mark after wake");
    observe(question, 51000000);
    require(present(51000000) == history_intro, "grant a full visible dwell after wake");
    observe(question, 51300000);
    require(present(51300000) != history_intro, "history question automatically exposes its choices");
    gesture(back, back);
    require(!CODY::remote_interrupt_active() && question_releases == 1 && reply_count == 1,
        "Back from history choices releases only that pending question without a reply");
    std::strcpy(ready.origin_title, "Review all notification changes for Cody and for its round display");
    require(CODY::open_remote_interrupt(ready, 60000000, false) == ESP_OK, "open a reply with a long chat name");
    present(60000000);
    constexpr char tail[] = "changes for Cody and for its round display";
    constexpr CODY2D::Rect first{83, 53, 300, 24}, second{65, 77, 336, 24};
    require_reply_title("Review all notification", first, 2, true);
    require_reply_title(tail, second, 2, true);
    observe(ready, 66000000);
    present(66000000);
    require_reply_title("Review all notification", first, 2, true);
    const auto tail_offset = CODY::TitleStyleDetail::width(sizeof(tail) - 1, 2) - second.width;
    require_reply_title(tail, second, 2, true, static_cast<uint16_t>(tail_offset));
    std::puts("Full-screen interrupt: question mark, reviews, delivery, Got it, history Back and sleep passed.");
}
