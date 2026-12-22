#pragma once

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

#include "CODY_account_dashboard.hpp"
#include "CODY_flip_face.hpp"
#include "CODY_typography.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY::MeterCredits {

inline constexpr uint8_t kMaximumRows = 2;
inline constexpr uint16_t kVoucherTop = 106;
inline constexpr uint16_t kVoucherStep = 40;

struct Reading {
    std::array<uint32_t, kMaximumRows> expiries{};
    uint64_t whole_credits = 0;
    uint32_t vouchers = 0;
    LUNASHELL::CodexCreditKind credit_kind = LUNASHELL::CodexCreditKind::Unavailable;
    uint8_t known_dates = 0;
    bool voucher_count_valid = false;

    bool operator==(const Reading &other) const
    {
        return whole_credits == other.whole_credits && credit_kind == other.credit_kind &&
            vouchers == other.vouchers && voucher_count_valid == other.voucher_count_valid &&
            known_dates == other.known_dates && expiries == other.expiries;
    }

    // A single row shows the total or the unavailable state when there are no dates.
    uint8_t rows() const
    {
        if (known_dates == 0) return 1;
        return voucher_count_valid && vouchers >= kMaximumRows ? kMaximumRows : known_dates;
    }
};

// account: Aged account data from the current Meter session.
// vouchers: Independently aged, authenticated voucher observation.
inline Reading project(const LUNASHELL::CodexAccountSnapshot &account,
    const LUNASHELL::CodexVoucherSnapshot &vouchers)
{
    const auto current = [](const LUNASHELL::ComponentSnapshot &source) {
        return source.data_valid && !source.data_stale &&
            source.health == LUNASHELL::DeviceHealth::Ready && source.last_error == ESP_OK;
    };
    Reading reading{};
    if (current(account)) {
        reading.credit_kind = account.credits_kind;
        if (reading.credit_kind == LUNASHELL::CodexCreditKind::Finite)
            reading.whole_credits = account.credit_milliunits / 1000U + (account.credit_milliunits % 1000U >= 500U);
        reading.voucher_count_valid = account.reset_vouchers_valid;
        if (reading.voucher_count_valid) reading.vouchers = account.reset_vouchers;
    }
    if (!current(vouchers) || vouchers.series == 0) return reading;
    if (vouchers.available_valid) {
        reading.voucher_count_valid = true;
        reading.vouchers = vouchers.available;
    }
    if (!vouchers.expiries_valid || vouchers.expiry_count > vouchers.kMaximumExpiries ||
        (reading.voucher_count_valid && vouchers.expiry_count > reading.vouchers)) return reading;
    std::array<uint32_t, LUNASHELL::CodexVoucherSnapshot::kMaximumExpiries> dates{};
    std::copy_n(vouchers.expiries_unix_seconds, vouchers.expiry_count, dates.begin());
    std::sort(dates.begin(), dates.begin() + vouchers.expiry_count, [](uint32_t left, uint32_t right) {
        return right == 0 ? left != 0 : left != 0 && left < right;
    });
    reading.known_dates = std::min(kMaximumRows, vouchers.expiry_count);
    std::copy_n(dates.begin(), reading.known_dates, reading.expiries.begin());
    return reading;
}

inline uint16_t height(const Reading &reading)
{
    return kVoucherTop + reading.rows() * kVoucherStep + 2;
}

struct Reel {
    CODY2D::Rect bounds{};
    CODY2D::TextLine line{};
    char text[32]{};
};

struct View {
    Reel balance{};
    std::array<Reel, kMaximumRows> voucher_numbers{};
    CODY2D::TextLine credits_label{};
    CODY2D::TextLine vouchers_label{};
    std::array<CODY2D::TextLine, kMaximumRows> expiry_lines{};
    char expiry_text[kMaximumRows][32]{};
    char voucher_heading[32]{};
};

// view: Storage for the visible credit and voucher lines until frame retirement.
// reading: Confirmed credits and up to two expiry instants.
// clock: Current zone preference for the shared voucher date formatter.
// top: Signed panel origin while it scrolls above the viewport.
// viewport_top: Logical clip edge. Rows already above the edge are skipped.
inline esp_err_t prepare(View &view, const Reading &reading, const LUNASHELL::ClockSnapshot &clock,
    int top, uint16_t viewport_top)
{
    view = {};
    using UI::TextAlignment;
    const auto visible_y = [&](int offset, uint16_t height) {
        return top + offset + height > viewport_top;
    };
    auto error = ESP_OK;
    if (visible_y(0, 22))
        error = UI::prepare_text(Typography::secondary(), "Credits",
            {83, static_cast<uint16_t>(top), 295, 22}, UI::Palette::muted, view.credits_label, 7);
    if (error == ESP_OK && visible_y(26, 42)) {
        auto &balance = view.balance;
        const bool finite = reading.credit_kind == LUNASHELL::CodexCreditKind::Finite;
        if (finite) {
            const auto length = std::snprintf(balance.text, sizeof(balance.text), "%llu",
                static_cast<unsigned long long>(reading.whole_credits));
            if (length <= 0 || static_cast<size_t>(length) >= sizeof(balance.text)) return ESP_ERR_INVALID_SIZE;
            const auto width = static_cast<uint16_t>(std::clamp(length * 18 + 22, 94, 295));
            balance.bounds = {static_cast<uint16_t>((466 - width) / 2), static_cast<uint16_t>(top + 26), width, 42};
            error = UI::prepare_text_with_fallback(Typography::system(), balance.text, balance.bounds,
                FlipFace::kInk, balance.line, sizeof(balance.text) - 1, &Typography::secondary());
        } else {
            const char *text = reading.credit_kind == LUNASHELL::CodexCreditKind::Unlimited ? "Unlimited" : "Unavailable";
            error = UI::prepare_text(Typography::secondary(), text, {83, static_cast<uint16_t>(top + 26), 295, 42},
                UI::Palette::muted, balance.line, 11);
        }
    }
    if (error == ESP_OK && visible_y(76, 24)) {
        const char *heading = "Vouchers";
        if (reading.voucher_count_valid && reading.vouchers > kMaximumRows && reading.known_dates != 0) {
            std::snprintf(view.voucher_heading, sizeof(view.voucher_heading), "Vouchers (%lu)",
                static_cast<unsigned long>(reading.vouchers));
            heading = view.voucher_heading;
        }
        error = UI::prepare_text(Typography::secondary(), heading,
            {83, static_cast<uint16_t>(top + 76), 295, 24}, UI::Palette::muted, view.vouchers_label, 22,
            TextAlignment::Left);
    }
    for (uint8_t row = 0; error == ESP_OK && row < reading.rows(); ++row) {
        const auto offset = kVoucherTop + row * kVoucherStep;
        if (!visible_y(offset, 32)) continue;
        const auto y = static_cast<uint16_t>(top + offset);
        const auto date = row < reading.known_dates;
        auto &reel = view.voucher_numbers[row];
        auto &expiry = view.expiry_text[row];
        if (reading.known_dates != 0 || reading.voucher_count_valid) {
            const auto number = reading.known_dates != 0 ? row + 1U : reading.vouchers;
            std::snprintf(reel.text, sizeof(reel.text), "%lu", static_cast<unsigned long>(number));
            const auto width = static_cast<uint16_t>(std::max<size_t>(42, std::strlen(reel.text) * 12 + 12));
            reel.bounds = {83, y, width, 32};
            error = UI::prepare_text(Typography::small_roller(), reel.text, reel.bounds, FlipFace::kInk,
                reel.line, sizeof(reel.text) - 1);
        }
        if (error != ESP_OK) return error;
        if (date) {
            format_voucher_date(reading.expiries[row], clock, expiry);
        } else if (!reading.voucher_count_valid || reading.vouchers != 0) {
            std::strcpy(expiry, reel.line.valid ? "Expiry unavailable" : "Unavailable");
        }
        if (expiry[0] != '\0') {
            const auto left = static_cast<uint16_t>(reel.line.valid ? reel.bounds.x + reel.bounds.width + 12 : 83);
            error = UI::prepare_text(Typography::secondary(), expiry,
                {left, y, static_cast<uint16_t>(378 - left), 32}, UI::Palette::muted, view.expiry_lines[row],
                sizeof(expiry) - 1, TextAlignment::Left);
        }
    }
    return error;
}

// view: Prepared text owned by the scrolling Meter scene.
// tile: Native destination already clipped to the scroll viewport.
inline esp_err_t draw(const View &view, const UI::ClippedTile &tile)
{
    auto error = ESP_OK;
    for (const auto *caption : {&view.credits_label, &view.vouchers_label, &view.expiry_lines[0],
            &view.expiry_lines[1]}) {
        if (error == ESP_OK && caption->valid)
            error = CODY2D::draw_text_rows(*caption, caption->text.length, tile.strip, tile.row, tile.column);
    }
    if (error == ESP_OK && view.balance.line.valid) {
        error = view.balance.bounds.width != 0
            ? FlipFace::draw_settled(view.balance.line, view.balance.bounds, tile.strip, tile.row, tile.column)
            : CODY2D::draw_text_rows(view.balance.line, view.balance.line.text.length, tile.strip, tile.row, tile.column);
    }
    for (const auto &reel : view.voucher_numbers) {
        if (error == ESP_OK)
            error = FlipFace::draw_settled(reel.line, reel.bounds, tile.strip, tile.row, tile.column);
    }
    return error;
}

} // namespace CODY::MeterCredits
