#pragma once

#include <algorithm>
#include <array>
#include <limits>
#include <string_view>

#include "CODY_vertical_scroll.hpp"
#include "CODY_meter_credits.hpp"
#include "CODY_nixie_cell.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"

namespace CODY {

inline constexpr CODY2D::Rect kModelCostsViewport{73, 82, 320, 310};

namespace ModelCosts {

inline constexpr size_t kTubeCount = 5;

struct Rate {
    static constexpr uint16_t kUnavailable = std::numeric_limits<uint16_t>::max();

    uint16_t hundredths = kUnavailable;
    const char *qualifier = nullptr;
    std::array<char, kTubeCount> glyphs{};

    constexpr Rate() = default;

    constexpr Rate(uint16_t exact, const char *label = nullptr) : hundredths(exact), qualifier(label)
    {
        const unsigned tenths = (exact + 5U) / 10U;
        const unsigned whole = tenths / 10U;
        glyphs = {whole < 10 ? ' ' : static_cast<char>('0' + whole / 10U),
            static_cast<char>('0' + whole % 10U), '.', static_cast<char>('0' + tenths % 10U), 'x'};
    }

    constexpr bool available() const { return hundredths != kUnavailable; }
};

struct Model {
    const char *label;
    Rate first;
    Rate second{};
};

// Rates are exact hundredths of a multiplier. Only the tube display rounds them.
inline constexpr Model kModels[]{
    {"GPT-6 ASTRA", {500}},
    {"GPT-6.3 ASTRA", {400}},
    {"GPT-6.2 ASTRA", {400}},
    {"GPT-5.6 SOL", {250, "in"}, {300, "out"}},
    {"GPT-6 SOL", {100, "uncached"}, {200, "cached in"}},
    {"GPT-5.6 TERRA", {100, "in"}, {120, "out"}},
    {"GPT-6.2 SOL", {100}},
    {"GPT-6.1 SOL", {100}},
    {"GPT-6.1 TERRA", {50}},
    {"GPT-6 LUNA", {5}},
};

constexpr unsigned highest_rate(const Model &model)
{
    return model.second.available() ? std::max(model.first.hundredths, model.second.hundredths)
                                    : model.first.hundredths;
}

static_assert([] {
    for (size_t i = 0; i < std::size(kModels); ++i) {
        const auto &model = kModels[i];
        if (!model.first.available() || highest_rate(model) >= 9995U) return false;
        if (i > 0 && highest_rate(kModels[i - 1]) < highest_rate(model)) return false;
    }
    return true;
}(), "Model costs must fit five tubes at one decimal and be ordered by their highest exact rate");

inline constexpr uint16_t kRateTop = 7;
inline constexpr uint16_t kRateStep = NixieCell::kHeight + 6;
inline constexpr uint16_t kSingleRateHeight = kRateTop + NixieCell::kHeight + 9;
inline constexpr uint16_t kCatalogHeaderHeight = 34;

constexpr uint16_t row_height(const Model &model)
{
    return kSingleRateHeight + (model.second.available() ? kRateStep : 0);
}

inline constexpr uint16_t kCatalogHeight = [] {
    uint16_t height = kCatalogHeaderHeight;
    for (const auto &model : kModels) height += row_height(model);
    return height;
}();
inline constexpr uint16_t kTextLeft = 83;
inline constexpr uint16_t kTubeLeft = 252;
inline constexpr uint16_t kTextWidth = kTubeLeft - kTextLeft - 8;

inline constexpr size_t kVisibleRows = kModelCostsViewport.height / kSingleRateHeight + 2U;

using UI::ElectricBlue::rgb565;

struct VisibleRow {
    const Model *model = nullptr;
    uint16_t top = 0;
    CODY2D::TextLine name{};
    CODY2D::TextLine qualifiers[2]{};
};

} // namespace ModelCosts

inline uint16_t model_costs_scroll_limit(const MeterCredits::Reading &account)
{
    return UI::VerticalScroll::limit(MeterCredits::height(account) + ModelCosts::kCatalogHeight,
        kModelCostsViewport.height);
}

struct ModelCostsView {
    std::array<ModelCosts::VisibleRow, ModelCosts::kVisibleRows> rows{};
    CODY2D::TextLine catalog_label{};
    CODY2D::TextLine baseline{};
    CODY2D::Rect header_divider{};
    MeterCredits::View credits{};
    MeterCredits::Reading reading{};
    LUNASHELL::ClockTimezone timezone = LUNASHELL::ClockTimezone::Utc;
    int16_t utc_offset_minutes = 0;
    bool timezone_valid = false;
    uint32_t revision = 0;
    uint16_t offset = 0;
    uint16_t max_scroll = 0;
    uint8_t count = 0;
};
static_assert(sizeof(ModelCostsView) <= 2048, "Meter retains only visible rows and bounded account readouts");

namespace ModelCosts {

// entry: Current visible row. Backed by flash strings and retained by the display owner.
// strip: Borrowed native tile, already clipped to the list viewport.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: Preserves the first text or separator raster error.
inline esp_err_t draw_model_row(const VisibleRow &entry, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    auto error = CODY2D::draw_text_rows(entry.name, entry.name.text.length, strip, row, column);
    const Rate *rates[]{&entry.model->first, &entry.model->second};
    for (size_t rate = 0; error == ESP_OK && rate < std::size(rates); ++rate) {
        const auto &value = *rates[rate];
        if (!value.available()) continue;
        const CODY2D::Point origin{kTubeLeft, static_cast<int16_t>(entry.top + kRateTop + rate * kRateStep)};
        NixieCell::draw_bank({value.glyphs.data(), value.glyphs.size()}, kTubeCount, origin, strip, row, column);
        const auto &label = entry.qualifiers[rate];
        if (label.valid) error = CODY2D::draw_text_rows(label, label.text.length, strip, row, column);
    }
    if (error == ESP_OK) error = UI::fill_rows(strip, row, column,
        {83, static_cast<uint16_t>(entry.top + row_height(*entry.model) - 1), 295, 1}, UI::ElectricBlue::surface);
    return error;
}

// state: Prepared native view retained until frame retirement.
// strip: Borrowed logical RGB565 tile.
// first_row: Logical top of the tile.
// column: Logical left of the tile.
// Exception: Returns the original surface, text or primitive drawing error.
inline esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t column)
{
    if (state == nullptr) return ESP_ERR_INVALID_ARG;
    const auto &view = *static_cast<const ModelCostsView *>(state);
    auto error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) return error;
    const auto tile = UI::clip_tile(kModelCostsViewport, strip, first_row, column);
    if (tile.strip.height == 0) return ESP_OK;
    strip = tile.strip;
    const auto first = tile.row;
    const auto bottom = first + strip.height;
    column = tile.column;
    error = MeterCredits::draw(view.credits, tile);
    for (const auto *caption : {&view.catalog_label, &view.baseline}) {
        if (error == ESP_OK && caption->valid)
            error = CODY2D::draw_text_rows(*caption, caption->text.length, strip, first, column);
    }
    if (error == ESP_OK && view.header_divider.height != 0)
        error = UI::fill_rows(strip, first, column, view.header_divider, UI::ElectricBlue::surface);
    for (uint8_t index = 0; error == ESP_OK && index < view.count; ++index) {
        const auto &entry = view.rows[index];
        if (entry.top < bottom && entry.top + row_height(*entry.model) > first)
            error = draw_model_row(entry, strip, first, column);
    }
    constexpr uint16_t track_top = kModelCostsViewport.y + 5U;
    constexpr uint16_t track_height = kModelCostsViewport.height - 10U;
    const uint16_t thumb_height = track_height * kModelCostsViewport.height /
        (kModelCostsViewport.height + view.max_scroll);
    constexpr CODY2D::Rect track{381, track_top, 2, track_height};
    if (error == ESP_OK) error = UI::fill_rows(strip, first, column, track, UI::ElectricBlue::surface);
    if (error == ESP_OK) error = UI::fill_rows(strip, first, column,
        UI::VerticalScroll::thumb(track, thumb_height, view.offset, view.max_scroll), rgb565(0x9e6b39));
    return error;
}

// entry: Retained visible row with prepared caption storage.
// model: Fixed catalog row with immutable strings.
// top: Logical y of the row before viewport clipping.
// Exception: Returns the original text or slot failure.
inline esp_err_t prepare_row(VisibleRow &entry, const Model &model, uint16_t top)
{
    entry = {};
    entry.top = top;
    entry.model = &model;
    const auto primary_top = static_cast<uint16_t>(top + kRateTop);
    using UI::TextAlignment;
    const bool has_primary_qualifier = model.first.qualifier != nullptr;
    const auto name_top = static_cast<uint16_t>(top + (has_primary_qualifier ? 3 : 7));
    const uint16_t name_height = has_primary_qualifier ? 24 : NixieCell::kHeight;
    auto error = UI::prepare_text(Typography::secondary(), model.label,
        {kTextLeft, name_top, kTextWidth, name_height},
        UI::Palette::text, entry.name, 24, TextAlignment::Left);
    if (error == ESP_OK && has_primary_qualifier)
        error = UI::prepare_text(Typography::secondary(), model.first.qualifier,
            {kTextLeft, static_cast<uint16_t>(top + 25), kTextWidth, 18},
            UI::Palette::muted, entry.qualifiers[0], 12, TextAlignment::Left);
    if (error == ESP_OK && model.second.available() && model.second.qualifier)
        error = UI::prepare_text(Typography::secondary(), model.second.qualifier,
            {kTextLeft, static_cast<uint16_t>(primary_top + kRateStep), kTextWidth, NixieCell::kHeight},
            UI::Palette::muted, entry.qualifiers[1], 12, TextAlignment::Left);
    return error;
}

} // namespace ModelCosts

// view: Caller-owned cache retained through native frame retirement.
// scroll_offset: Vertical offset of the credit, voucher and catalog sections.
// reading: Independently confirmed credit and voucher values.
// clock: Zone preference used by the voucher dates.
// content: Destination for the scrolling Meter page.
// Exception: Preserves the first text layout or revision overflow error.
inline esp_err_t prepare_model_costs(ModelCostsView &view, uint16_t &scroll_offset,
    const MeterCredits::Reading &reading, const LUNASHELL::ClockSnapshot &clock, SceneContent &content)
{
    using namespace ModelCosts;
    using UI::TextAlignment;
    const auto max_scroll = model_costs_scroll_limit(reading);
    const auto offset = std::min(scroll_offset, max_scroll);
    if (view.revision == 0 || view.offset != offset || !(view.reading == reading) ||
        view.timezone != clock.timezone || view.timezone_valid != clock.preferences_valid ||
        view.utc_offset_minutes != clock.utc_offset_minutes) {
        if (view.revision == std::numeric_limits<uint32_t>::max()) return ESP_ERR_INVALID_STATE;

        const int page_top = kModelCostsViewport.y - offset;
        auto error = MeterCredits::prepare(view.credits, reading, clock, page_top, kModelCostsViewport.y);
        if (error != ESP_OK) return error;

        view.catalog_label = {};
        view.baseline = {};
        view.header_divider = {};
        const int header_top = page_top + MeterCredits::height(reading);
        const int catalog_top = header_top + kCatalogHeaderHeight;
        if (header_top + 28 > kModelCostsViewport.y) {
            const auto y = static_cast<uint16_t>(header_top);
            error = UI::prepare_text(Typography::system(), "Model costs", {83, y, 128, 28},
                UI::Palette::text, view.catalog_label, 11, TextAlignment::Left);
            if (error == ESP_OK)
                error = UI::prepare_text(Typography::secondary(), "GPT-6.2 SOL = 1x", {211, y, 167, 28},
                    UI::Palette::muted, view.baseline, 20, TextAlignment::Right);
            if (error != ESP_OK) return error;
        }
        if (header_top + 31 >= kModelCostsViewport.y)
            view.header_divider = {83, static_cast<uint16_t>(header_top + 31), 295, 1};

        view.count = 0;
        constexpr int viewport_bottom = kModelCostsViewport.y + kModelCostsViewport.height;
        int top = catalog_top;
        for (const auto &model : kModels) {
            if (top >= viewport_bottom) break;
            const auto bottom = top + row_height(model);
            if (bottom > kModelCostsViewport.y) {
                error = prepare_row(view.rows[view.count], model, static_cast<uint16_t>(top));
                if (error != ESP_OK) return error;
                ++view.count;
            }
            top = bottom;
        }
        view.offset = offset;
        view.max_scroll = max_scroll;
        view.reading = reading;
        view.timezone = clock.timezone;
        view.timezone_valid = clock.preferences_valid;
        view.utc_offset_minutes = clock.utc_offset_minutes;
        ++view.revision;
    }
    scroll_offset = offset;
    return ScreenContent::attach(content, {73, 82, 393, 392}, &view, view.revision, ModelCosts::draw_rows, {});
}
} // namespace CODY

