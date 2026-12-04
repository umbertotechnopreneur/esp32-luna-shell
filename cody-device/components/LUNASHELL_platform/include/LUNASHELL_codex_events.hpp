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

#include <cstddef>
#include <cstdint>
#include <new>
#include "esp_err.h"

namespace LUNASHELL {

enum class CodexEventKind : uint8_t {
    None = 0, Notice = 1, Question = 2, ApprovalOnPc = 3, PrPending = 4,
    ChecksRunning = 5, ChecksFailed = 6, ChecksPassed = 7, ReplyReady = 8,
};
enum class CodexEventState : uint8_t {
    None, Pending, Sending, Received, Delivered, Cancelled, Expired, Rejected,
};
enum class CodexChoiceTone : uint8_t { Neutral, Positive, Negative, Info };
// None is reserved for legacy events which did not carry an explicit PC severity.
enum class CodexEventSeverity : uint8_t { None = 0, Information = 1, Warning = 2, Critical = 3 };

// state: Device transaction state independent of connection/activity freshness.
[[nodiscard]] constexpr bool codexEventIsOpen(CodexEventState state)
{
    return state == CodexEventState::Pending || state == CodexEventState::Sending ||
        state == CodexEventState::Received;
}

// state: Actual retired device state; none is absence, not a closed transaction.
[[nodiscard]] constexpr bool codexEventIsTerminal(CodexEventState state)
{
    return state == CodexEventState::Delivered || state == CodexEventState::Cancelled ||
        state == CodexEventState::Expired || state == CodexEventState::Rejected;
}

// state: Actual question state reported in the authenticated FIND observation.
[[nodiscard]] constexpr const char *codexEventStateToken(CodexEventState state)
{
    switch (state) {
    case CodexEventState::None: return "none";
    case CodexEventState::Pending: return "pending";
    case CodexEventState::Sending: return "sending";
    case CodexEventState::Received: return "received";
    case CodexEventState::Delivered: return "delivered";
    case CodexEventState::Cancelled: return "cancelled";
    case CodexEventState::Expired: return "expired";
    case CodexEventState::Rejected: return "rejected";
    }
    return nullptr;
}

// state: Actual retired state carried by the authenticated device acknowledgement.
// Returns nullptr for a live or absent transaction; never manufactures closure.
[[nodiscard]] constexpr const char *codexEventTerminalToken(CodexEventState state)
{
    return codexEventIsTerminal(state) ? codexEventStateToken(state) : nullptr;
}

struct CodexEventChoice {
    char id[13]{};
    char label[64]{};
    char detail[256]{};
    CodexChoiceTone tone = CodexChoiceTone::Neutral;
};

struct CodexPendingQuestion {
    char request_id[33]{};
    char context[25]{};
    char title[25]{};
};

inline constexpr size_t kCodexReplySpeechBytes = 400;

inline constexpr size_t kCodexPreviewBytes = 128;
inline constexpr size_t kCodexPreviewWireBytes = 3 + 2 * kCodexPreviewBytes;

struct CodexReplyPreview {
    char prompt_preview[kCodexPreviewBytes + 1];
    char reply_preview[kCodexPreviewBytes + 1];
    bool prompt_truncated;
    bool reply_truncated;
};

// Worker-owned encrypted scratch, excluded from event snapshots.
template <size_t Limit>
struct CodexSealedText {
    uint16_t length = 0;
    uint8_t nonce[12]{};
    uint8_t ciphertext[Limit + 16]{};
};

using CodexEncryptedPreview = CodexSealedText<kCodexPreviewWireBytes>;
struct CodexEncryptedReply : CodexSealedText<kCodexReplySpeechBytes> {
    uint16_t segment_index = 0;
    uint16_t segment_count = 0;
};

// Payloads are bounded UI data. Context is a declared label, never a chat identity.
struct CodexEventPayload {
    CodexEventKind kind = CodexEventKind::None;
    CodexEventSeverity severity = CodexEventSeverity::None;
    char context[25]{};
    char title[25]{};
    // ApprovalOnPc carries the complete originating title; other bodies retain 63 bytes.
    char body[256]{};
    // Display metadata stays separate from immutable content and transport errors.
    char origin_title[256]{};
    char status[64]{};
    // Decrypted only after authenticated EVENT admission; never used as display text.
    char reply_speech[kCodexReplySpeechBytes + 1]{};
    bool has_reply_preview = false; // Occupies the original segment alignment byte.
    uint16_t reply_segment_index = 0;
    uint16_t reply_segment_count = 0;
    uint8_t choice_count = 0;
    CodexEventChoice choices[3]{};
    char selected_id[13]{};
    uint8_t failure_count = 0;
    // The protocol admits failure rows and reply excerpts on mutually exclusive event kinds.
    union {
        char failed_checks[6][49]{};
        CodexReplyPreview private_preview;
    };
    static_assert(sizeof(private_preview) <= sizeof(failed_checks));

    // No parameters. A legacy or unrelated event exposes an empty projection.
    // Exception: None.
    const CodexReplyPreview &replyPreview() const
    {
        static constexpr CodexReplyPreview empty{};
        return kind == CodexEventKind::ReplyReady && has_reply_preview ? private_preview : empty;
    }

    // preview: Validated display excerpts belonging to this ReplyReady ticket.
    // Exception: None. Construction activates the preview member of the union.
    void setReplyPreview(const CodexReplyPreview &preview)
    {
        new (&private_preview) CodexReplyPreview(preview);
        has_reply_preview = true;
    }
    bool progress_valid = false;
    uint16_t passed = 0;
    uint16_t total = 0;
    uint8_t pending_question_count = 0;
    uint8_t pending_entry_count = 0;
    CodexPendingQuestion pending_questions[2]{};
};

inline constexpr uint8_t kCodexInboxRows = 3;
inline constexpr uint8_t kCodexInboxCapacity = 128;

struct CodexInboxRow {
    CodexEventKind kind = CodexEventKind::None;
    char request_id[33]{};
    char label[25]{};
    char title[64]{};
    char preview[64]{};
};

struct CodexInboxPage {
    uint8_t total = 0;
    uint8_t offset = 0;
    uint8_t count = 0;
    CodexInboxRow rows[kCodexInboxRows]{};
};

// hex: Complete authenticated INBOX summary body.
// length: Exact length in ASCII bytes.
// page: Network-owned scratch; publish only after the complete page validates.
// Exception: Returns the first structural or semantic error.
esp_err_t decodeCodexInboxPage(const char *hex, size_t length, CodexInboxPage &page);

// hex: Complete lowercase hexadecimal payload, without the EVENT envelope.
// length: Exact character count, bounded before any decoding or writes.
// candidate: Untrusted scratch; publish only after this function succeeds.
// encrypted_reply: Optional owner storage for the independent speech trailer.
// encrypted_preview: Optional owner storage supplied only for negotiated v7.
// Exception: Returns INVALID_SIZE for bounds, INVALID_ARG for schema/identity failures.
esp_err_t decodeCodexEventPayload(const char *hex, size_t length, CodexEventPayload &candidate,
    CodexEncryptedReply *encrypted_reply = nullptr, CodexEncryptedPreview *encrypted_preview = nullptr);

// bytes: Authenticated plaintext of one display trailer.
// length: Exact plaintext length before any terminator.
// candidate: Validated ReplyReady scratch receiving both excerpts together.
// Exception: Returns a schema or bounds error before publishing either excerpt.
esp_err_t decodeCodexReplyPreview(const uint8_t *bytes, size_t length, CodexEventPayload &candidate);

// text: Authenticated plaintext held by the network owner.
// length: Exact UTF-8 byte length, excluding the terminator.
// Exception: None; rejects malformed UTF-8 and control characters.
bool validCodexReplySpeech(const char *text, size_t length);

// value: Null-terminated semantic choice identifier, independent of display order.
bool validCodexChoiceId(const char *value);

// confirmation_code: Literal human confirmation, including its leading zero; not a password.
bool validCodexResetCode(const char *confirmation_code);

} // namespace LUNASHELL
