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

#include "LUNASHELL_codex_events.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
static_assert(static_cast<uint8_t>(LUNASHELL::CodexEventKind::Notice) == 1 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::Question) == 2 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::ApprovalOnPc) == 3 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::PrPending) == 4 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::ChecksRunning) == 5 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::ChecksFailed) == 6 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::ChecksPassed) == 7 &&
    static_cast<uint8_t>(LUNASHELL::CodexEventKind::ReplyReady) == 8,
    "ReplyReady appends a wire identity without renumbering existing events");
struct GuardedPayload {
    uint64_t before = 0x12345678abcdef90ULL;
    LUNASHELL::CodexEventPayload payload{};
    uint64_t after = 0x9876543210abcdefULL;
};

// hex: Host-encoded payload or deliberately malformed wire data.
// expected_valid: Independent fixture verdict, not inferred from this decoder.
// Exception: Throws a descriptive fixture failure without treating partial output as valid.
void check_payload(const std::string &hex, bool expected_valid)
{
    GuardedPayload guarded{};
    const esp_err_t result = LUNASHELL::decodeCodexEventPayload(hex.data(), hex.size(), guarded.payload);
    if (guarded.before != 0x12345678abcdef90ULL || guarded.after != 0x9876543210abcdefULL) {
        throw std::runtime_error("Payload decoder crossed its output boundary");
    }
    if ((result == ESP_OK) != expected_valid) {
        throw std::runtime_error("Firmware verdict differs from independent host fixture");
    }
    if (!expected_valid) {
        return;
    }
    // Every strict prefix lacks part of the declared message, including the
    // final progress word. No truncated UDP body may become a valid snapshot.
    for (size_t length = 0; length < hex.size(); ++length) {
        if (LUNASHELL::decodeCodexEventPayload(hex.data(), length, guarded.payload) == ESP_OK) {
            throw std::runtime_error("Truncated payload was accepted");
        }
    }
    const std::string trailing = hex + "00";
    if (LUNASHELL::decodeCodexEventPayload(trailing.data(), trailing.size(), guarded.payload) == ESP_OK) {
        throw std::runtime_error("Trailing payload byte was accepted");
    }
}
// No parameters. Exercise negotiated display-only and combined display/speech envelopes.
// Exception: Throws on a malformed trailer, invalid plaintext or loss of the size boundary.
void check_reply_preview()
{
    using namespace LUNASHELL;
    GuardedPayload output{};
    CodexEncryptedPreview preview{};
    CodexEncryptedReply speech{};
    const std::string base = "0708" "00" "0154" "0142" "00" "00" "00" "00"
        "0000" "0000" "00" "00" "00" "00";
    // A structural fixture contains a four-byte ciphertext and a placeholder GCM tag.
    const std::string display = base + "0004" + std::string(2 * (12 + 4 + 16), '0');
    const std::string voice = "000000010001" + std::string(2 * (12 + 1 + 16), '0');
    const auto decode = [&](const std::string &value) {
        return decodeCodexEventPayload(value.data(), value.size(), output.payload, &speech, &preview);
    };
    if (decode(display) != ESP_OK || preview.length != 4 || speech.length || output.payload.has_reply_preview ||
        decode(display + voice) != ESP_OK || speech.length != 1 || speech.segment_count != 1 ||
        decode(display + voice.substr(0, voice.size() - 2)) == ESP_OK || decode(display + "00") == ESP_OK ||
        decode(display.substr(0, display.size() - 2)) == ESP_OK || decode(base + "0104") == ESP_OK ||
        decode("0701" + display.substr(4)) == ESP_OK ||
        decodeCodexEventPayload(display.data(), display.size(), output.payload, &speech, nullptr) == ESP_OK)
        throw std::runtime_error("Invalid admission or boundaries for negotiated reply previews");

    output.payload.kind = CodexEventKind::ReplyReady;
    std::array<uint8_t, kCodexPreviewWireBytes> bytes{};
    bytes.fill('p');
    bytes[0] = 3;
    bytes[1] = bytes[2] = kCodexPreviewBytes;
    bytes.back() = 'r';
    if (decodeCodexReplyPreview(bytes.data(), bytes.size(), output.payload) != ESP_OK ||
        std::strlen(output.payload.replyPreview().prompt_preview) != kCodexPreviewBytes ||
        std::strlen(output.payload.replyPreview().reply_preview) != kCodexPreviewBytes ||
        output.payload.replyPreview().reply_preview[kCodexPreviewBytes - 1] != 'r' ||
        !output.payload.replyPreview().prompt_truncated || !output.payload.replyPreview().reply_truncated)
        throw std::runtime_error("Maximum authenticated excerpts did not survive decoding");
    const uint8_t reply_only[] = {0, 0, 1, 'R'};
    if (decodeCodexReplyPreview(reply_only, sizeof(reply_only), output.payload) != ESP_OK ||
        *output.payload.replyPreview().prompt_preview || std::strcmp(output.payload.replyPreview().reply_preview, "R"))
        throw std::runtime_error("Missing prompt must stay empty");
    for (const auto &invalid : std::array<std::array<uint8_t, 4>, 6>{{
        {{1, 0, 1, 'R'}}, {{2, 1, 0, 'P'}}, {{4, 1, 0, 'P'}},
        {{0, 2, 0, 'P'}}, {{0, 1, 0, 31}}, {{0, 1, 0, 127}} }}) {
        if (decodeCodexReplyPreview(invalid.data(), invalid.size(), output.payload) == ESP_OK ||
            std::strcmp(output.payload.replyPreview().reply_preview, "R"))
            throw std::runtime_error("Invalid preview modified the previously admitted excerpts");
    }
    if (output.before != 0x12345678abcdef90ULL || output.after != 0x9876543210abcdefULL)
        throw std::runtime_error("Reply preview decoder crossed its output boundary");
}
} // namespace

// argc: Must contain exactly one fixture-file argument.
// argv: Executable name and generated fixture path under artifacts/checks/.
// Exception: Converts fixture/file errors into a failed process exit with the line number.
int main(int argc, char **argv)
{
    size_t line_number = 0;
    try {
        check_reply_preview();
        if (!LUNASHELL::validCodexResetCode("043533477") ||
            LUNASHELL::validCodexResetCode(nullptr) || LUNASHELL::validCodexResetCode("") ||
            LUNASHELL::validCodexResetCode("43533477") || LUNASHELL::validCodexResetCode("043533478") ||
            LUNASHELL::validCodexResetCode("043533477 ") || LUNASHELL::validCodexResetCode(" 043533477")) {
            throw std::runtime_error("Reset requires exactly the human confirmation code, including its leading zero");
        }
        if (argc != 2) {
            throw std::runtime_error("Expected the cross-language fixture file");
        }
        std::ifstream input(argv[1]);
        if (!input) {
            throw std::runtime_error("Cannot open cross-language fixture file");
        }
        std::string line;
        while (std::getline(input, line)) {
            ++line_number;
            if (line.size() < 2 || line[1] != '\t' || (line[0] != '0' && line[0] != '1')) {
                throw std::runtime_error("Invalid fixture record");
            }
            check_payload(line.substr(2), line[0] == '1');
        }
        if (!input.eof() || line_number == 0) {
            throw std::runtime_error("Incomplete or empty fixture file");
        }
        std::cout << "CCP native payload fixtures passed: " << line_number << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "CCP native fixture " << line_number << ": " << error.what() << '\n';
        return 1;
    }
}
