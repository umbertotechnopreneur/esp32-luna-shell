/* Copyright (c) 2026 Umberto Giacobbi */
#include "LUNASHELL_codex_compact_chats.hpp"
#include <cstring>
#include <stdexcept>

namespace {
using namespace LUNASHELL::compact_chats;
using namespace CODY::Domain;

void expect(bool value, const char *failure) { if (!value) throw std::runtime_error(failure); }

// page, events, anchored: Reference frames encoded by the PC producer.
void exercise(const char *page, const char *events, const char *anchored)
{
    constexpr int64_t now = 10000000;
    StateQuery directory{};
    directory.kind = StateQueryKind::ActiveChats;
    StateQueryResult result{};
    expect(query(directory, result, now) == ESP_ERR_NOT_FINISHED, "unobserved directory must load");
    Request req{};
    expect(next_request(now, req) && req.seq && req.view == View::Chats, "directory request");
    Request wrong = req;
    ++wrong.seq;
    expect(receive(wrong,page,now) == ESP_ERR_INVALID_STATE, "crossed sequence");
    expect(receive(req,"!",now) == ESP_ERR_INVALID_RESPONSE, "malformed must keep request open");
    expect(receive(req,page,now) == ESP_OK, "decode PC directory");
    expect(receive(req,page,now) == ESP_ERR_INVALID_STATE, "duplicate response");
    expect(query(directory,result,now) == ESP_OK, "directory ready");
    const auto &first = std::get<StateChatPage>(result.page);
    expect(first.count == 3 && first.rows[0].pending_question && result.next.after == 3, "rows 1 through 3");
    directory.cursor = result.next;
    const auto generation = result.generation;
    expect(query(directory,result,now) == ESP_OK && result.generation == generation, "same committed page");
    const auto &second = std::get<StateChatPage>(result.page);
    expect(second.count == 2 && second.rows[1].id.value == 5 && !result.next.after, "rows 4 and 5");
    const ChatId selected = second.rows[1].id;
    expect(validate_selection(selected,now) == ESP_OK && project_color("Cody","Chat 5") == 4, "authentic selection and palette");
    directory.cursor = {};
    expect(query(directory,result,now+1600000) == ESP_OK && next_request(now+1600000,req), "refresh directory");
    expect(receive(req,page,now+1600000) == ESP_OK && query(directory,result,now+1600000) == ESP_OK &&
        result.generation == generation, "identical page keeps generation");
    StateQuery feed{};
    feed.kind = StateQueryKind::ChatActivity;
    feed.chat = selected;
    expect(query(feed,result,now+2000000) == ESP_ERR_NOT_FINISHED && next_request(now+2000000,req), "explicit chat feed request");
    expect(req.chat == 5 && !req.anchor && receive(req,events,now+2000000) == ESP_OK, "PC feed scoped to chat");
    expect(query(feed,result,now+2000000) == ESP_OK, "read feed");
    const auto &rows = std::get<StateCallPage>(result.page);
    expect(rows.count == 3 && rows.rows[0].activity_key == 91 && rows.rows[0].command_count == 2 &&
        result.next.after == 93, "PC group identities and counts");
    feed.cursor = result.next;
    expect(query(feed,result,now+2000000) == ESP_ERR_NOT_FINISHED && next_request(now+2000000,req) &&
        req.anchor == 93 && req.offset == 1, "next page requests exclusive stable anchor");
    expect(receive(req,anchored,now+2000000) == ESP_OK && query(feed,result,now+2000000) == ESP_OK,
        "last event page");
    const auto key = std::get<StateCallPage>(result.page).rows[0].activity_key;
    feed.cursor = {};
    feed.activity_anchor = key;
    expect(query(feed,result,now+2000010) == ESP_OK && std::get<StateCallPage>(result.page).rows[0].activity_key == 94,
        "immediate return to identical first row");
    expect(next_request(now+2000010,req) && req.anchor == key && !req.offset, "inclusive anchor refresh");
    invalidate();
    expect(!project_color("Cody","Chat 5") && receive(req,anchored,now+2000020) == ESP_ERR_INVALID_STATE,
        "disconnected association loses pending requests and metadata");
}
}

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    exercise(argv[1],argv[2],argv[3]);
    return 0;
}
