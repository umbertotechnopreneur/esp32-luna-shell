#include "CODY_audio_view.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_title_style.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include "CODY_onboarding.hpp"
#include "CODY_recorded_voice.hpp"
#endif
#include "LUNASHELL_audio_controls.h"
#include "home_dashboard_fonts.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include "esp_log.h"

namespace CODY {
namespace {

constexpr char kTag[] = "CODY_audio_view";
constexpr DamageRect kContentBounds{73, 90, 393, 383};
constexpr CODY2D::Rect kHeading{73, 90, 320, 38};
constexpr CODY2D::Rect kLegend{73, 130, 320, 22};
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
constexpr CODY2D::Rect kClose{89, 321, 110, 60};
constexpr CODY2D::Rect kVoiceTools{201, 321, 178, 60};
#else
constexpr CODY2D::Rect kClose{113, 321, 240, 60};
#endif
constexpr std::array<CODY2D::Rect, 3> kBars{{{143, 183, 180, 14}, {143, 233, 180, 14}, {143, 283, 180, 14}}};
constexpr std::array<CODY2D::Rect, 4> kAdjustments{{{93, 174, 40, 40}, {333, 174, 40, 40},
    {93, 224, 40, 40}, {333, 224, 40, 40}}};
constexpr std::array<CODY2D::Rect, 7> kSplitButtons{{
    {83, 135, 139, 50}, {230, 135, 153, 50},
    {89, 328, 56, 56}, {306, 195, 72, 44}, {321, 328, 56, 56},
    {152, 328, 77, 56}, {237, 328, 77, 56}}};
constexpr std::array<CODY2D::Rect, 3> kSplitBars{{
    {153, 291, 180, 10}, {153, 277, 164, 10}, {153, 303, 164, 10}}};
constexpr DamageRect kSplitBounds{73, 90, 393, 391};
constexpr uint16_t kInnerWidth = 178;
constexpr int8_t kSilentDbfs = std::numeric_limits<int8_t>::min();
constexpr int kMicrophoneMeterFloorDbfs = -60;
constexpr uint32_t kPcmFullScale = 32768;
constexpr uint16_t kWhite = UI::Palette::text;
constexpr uint16_t kMuted = UI::Palette::muted;
constexpr uint16_t kCyan = UI::Palette::cyan;
constexpr uint16_t kMint = UI::Palette::positive;
constexpr uint16_t kAmber = UI::Palette::warning;

// operation: Native presentation operation that may fail.
// error: Original failure preserved for the display owner.
esp_err_t result(const char *operation, esp_err_t error)
{
    if (error != ESP_OK) ESP_LOGE(kTag, "%s failed (%s)", operation, esp_err_to_name(error));
    return error;
}

// font: Immutable native glyphs.
// text: ASCII caption retained through frame retirement.
// bounds: Admitted logical text slot.
// color: Native RGB565 foreground.
// line: Receives the measured centered caption.
// Exception: Preserves glyph failures and rejects text that cannot fit.
esp_err_t prepare_line(const CODY2D::MonoFont &font, const char *text, CODY2D::Rect bounds,
    uint16_t color, CODY2D::TextLine &line)
{
    return UI::prepare_text(font, text, bounds, color, line, 28);
}

// magnitude: Validated absolute PCM16 amplitude, from digital silence to full scale.
// Exception: None. Zero has no finite level in dBFS.
int8_t pcm_dbfs(uint32_t magnitude)
{
    if (magnitude == 0) return kSilentDbfs;
    const float relative = static_cast<float>(magnitude) / static_cast<float>(kPcmFullScale);
    return static_cast<int8_t>(std::lround(20.0F * std::log10(relative)));
}

// dbfs: Measured level relative to digital full scale.
// width: Meter's drawable width in pixels.
// Exception: None. Values below the display floor remain valid measurements.
uint16_t microphone_meter_width(int8_t dbfs, uint16_t width)
{
    const auto visible_db = std::max(0, dbfs - kMicrophoneMeterFloorDbfs);
    return static_cast<uint16_t>(visible_db * width / -kMicrophoneMeterFloorDbfs);
}

// audio: Canonical observation; no aggregate-to-channel substitution is permitted.
// channel: Physical channel index within the two published channel slots.
// read_error: Original snapshot or microphone-demand error.
// now_us: Current monotonic time after the snapshot read.
// page: The split Microphone page displays its levels in dBFS.
// Exception: None. Invalid, unavailable and stale observations remain explicit states.
AudioView::Level project_level(const LUNASHELL::AudioSnapshot &audio, size_t channel,
    esp_err_t read_error, int64_t now_us, AudioPage page)
{
    AudioView::Level level{};
    const auto &sample = audio.microphone;
    if (read_error != ESP_OK) {
        level.state = read_error == ESP_ERR_NOT_FINISHED ? MicrophoneLevelState::Waiting :
            read_error == ESP_ERR_NOT_SUPPORTED ? MicrophoneLevelState::Unavailable : MicrophoneLevelState::Failed;
        level.error = read_error;
    } else if (sample.health == LUNASHELL::DeviceHealth::Missing || sample.last_error == ESP_ERR_NOT_SUPPORTED) {
        level.state = MicrophoneLevelState::Unavailable;
    } else if (sample.data_stale) {
        level.state = MicrophoneLevelState::Stale;
    } else if (sample.last_error != ESP_OK) {
        level.state = sample.last_attempt_at_us == 0 ? MicrophoneLevelState::Waiting : MicrophoneLevelState::Failed;
        level.error = sample.last_error;
    } else if (!sample.data_valid || sample.last_success_at_us == 0) {
        level.state = MicrophoneLevelState::Waiting;
    } else if (sample.last_success_at_us < 0 || sample.last_success_at_us > now_us ||
        audio.channel_count > 2) {
        level.state = MicrophoneLevelState::Failed;
        level.error = ESP_ERR_INVALID_STATE;
    } else if (sample.health != LUNASHELL::DeviceHealth::Ready || channel >= audio.channel_count) {
        level.state = MicrophoneLevelState::Unavailable;
    } else {
        const uint32_t mean = audio.channel_mean_level[channel];
        const uint32_t peak = audio.channel_peak_level[channel];
        if (mean > peak || peak > kPcmFullScale) {
            level.state = MicrophoneLevelState::Failed;
            level.error = ESP_ERR_INVALID_STATE;
        } else {
            level.state = MicrophoneLevelState::Current;
            level.peak_percent = static_cast<uint8_t>(peak * 100U / kPcmFullScale);
            if (page == AudioPage::Microphone) {
                const auto meter_width = static_cast<uint16_t>(kSplitBars[channel + 1U].width - 2U);
                level.peak_dbfs = pcm_dbfs(peak);
                level.mean_width = microphone_meter_width(pcm_dbfs(mean), meter_width);
                level.peak_offset = microphone_meter_width(level.peak_dbfs, static_cast<uint16_t>(meter_width - 1U));
            } else {
                level.mean_width = static_cast<uint16_t>(mean * kInnerWidth / kPcmFullScale);
                level.peak_offset = static_cast<uint16_t>(peak * (kInnerWidth - 1U) / kPcmFullScale);
                level.mean_percent = static_cast<uint8_t>(mean * 100U / kPcmFullScale);
            }
        }
    }
    return level;
}

// audio: Canonical playback snapshot with level supplied by the successful write owner.
// read_error: Original enclosing snapshot read result.
// now_us: Monotonic time after the snapshot read.
AudioView::Level project_playback(const LUNASHELL::AudioSnapshot &audio, esp_err_t read_error, int64_t now_us)
{
    AudioView::Level level{};
    const auto &playback = audio.playback;
    if (read_error != ESP_OK) {
        level.state = MicrophoneLevelState::Failed;
        level.error = read_error;
    } else if (playback.data_stale) {
        level.state = MicrophoneLevelState::Stale;
    } else if (playback.last_error != ESP_OK) {
        level.state = MicrophoneLevelState::Failed;
        level.error = playback.last_error;
    } else if (!playback.data_valid || playback.last_success_at_us <= 0) {
        level.state = MicrophoneLevelState::Unavailable;
    } else if (playback.last_success_at_us > now_us || playback.mean_level > kPcmFullScale) {
        level.state = MicrophoneLevelState::Failed;
        level.error = ESP_ERR_INVALID_STATE;
    } else if (playback.state != LUNASHELL::PlaybackState::Playing || !playback.level_valid) {
        level.state = MicrophoneLevelState::Waiting;
    } else {
        level.state = MicrophoneLevelState::Current;
        level.mean_width = static_cast<uint16_t>(playback.mean_level * kInnerWidth / kPcmFullScale);
        level.mean_percent = static_cast<uint8_t>(playback.mean_level * 100U / kPcmFullScale);
    }
    return level;
}

// first: Current display projection.
// second: Previous fully prepared projection.
// Exception: None. Comparison uses the values presented by the active meter.
bool same_level(const AudioView::Level &first, const AudioView::Level &second)
{
    return first.state == second.state && first.error == second.error &&
        first.mean_width == second.mean_width && first.peak_offset == second.peak_offset &&
        first.mean_percent == second.mean_percent && first.peak_percent == second.peak_percent &&
        first.peak_dbfs == second.peak_dbfs;
}

using UI::fill_rows;

// view: Retired audio view; the same controls drive drawing and hit testing.
// index: Internal slot within kSplitButtons.
// Exception: None. Hidden controls have empty geometry and reject touch.
CODY2D::CapsuleControl split_control(const AudioView &view, size_t index)
{
    const bool mic = view.page == AudioPage::Microphone;
    auto bounds = kSplitButtons[index];
    const auto accent = view.captions[1].color;
    const auto mask = static_cast<uint8_t>((index == 2 ? 1U : 2U) << (mic ? 2U : 0U));
    bool enabled = index < 2 || (view.enabled_controls & mask) != 0;
    bool selected = index == (mic ? 1U : 0U);
    uint16_t color = index == 3 ? kAmber : accent;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto phase = view.test.phase;
    if (index == 5) {
        if (!mic) bounds.width = 162;
        enabled = phase == AudioTestPhase::Recording || phase == AudioTestPhase::Chime ||
            (phase == AudioTestPhase::Idle && !view.settings_pending);
        selected = enabled;
        if (mic) color = UI::ElectricBlue::rgb565(0xff7588);
    } else if (index == 6) {
        if (!mic) return {};
        enabled = phase == AudioTestPhase::Playing ||
            (phase == AudioTestPhase::Idle && view.test.ready && !view.settings_pending);
        selected = enabled;
    } else if (index >= 2 && phase != AudioTestPhase::Idle) enabled = false;
#else
    if (index >= 5) return {};
    if (index == 3) bounds = {176, 328, 114, 56};
#endif
    if (index == 2 || index == 4) return UI::adjustment_button(bounds, accent, enabled);
    auto button = UI::ElectricBlue::menu_tile(bounds, color, selected);
    button.enabled = enabled;
    return button;
}

// view: Borrowed native content prepared by the display owner.
// strip: Borrowed native tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns the first layout or native draw failure.
esp_err_t draw_split_rows(const AudioView &view, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const bool mic = view.page == AudioPage::Microphone;
    for (size_t i = 1; i < 5; ++i) {
        const auto &line = view.captions[i];
        if (line.text.length == 0) continue;
        const auto error = CODY2D::draw_text_rows(line, line.text.length, strip, first_row, first_column);
        if (error != ESP_OK) return error;
    }
    const uint16_t accent = view.captions[1].color;
    for (size_t channel = mic ? 1 : 0; channel < (mic ? 3 : 1); ++channel) {
        const auto &level = view.levels[channel];
        const auto &bar = kSplitBars[channel];
        const auto meter_width = static_cast<uint16_t>(bar.width - 2U);
        auto error = fill_rows(strip, first_row, first_column, bar, Theme::audio_meter_border);
        if (error == ESP_OK) error = fill_rows(strip, first_row, first_column,
            {static_cast<uint16_t>(bar.x + 1U), static_cast<uint16_t>(bar.y + 1U), meter_width, 8}, Theme::audio_meter_track);
        if (error == ESP_OK && level.state == MicrophoneLevelState::Current) {
            error = fill_rows(strip, first_row, first_column,
                {static_cast<uint16_t>(bar.x + 1U), static_cast<uint16_t>(bar.y + 1U), level.mean_width, 8}, accent);
            if (error == ESP_OK && mic) error = fill_rows(strip, first_row, first_column,
                {static_cast<uint16_t>(bar.x + 1U + std::min<uint16_t>(meter_width - 2U, level.peak_offset)),
                 static_cast<uint16_t>(bar.y + 1U), 2, 8},
                level.peak_percent >= 90 ? kAmber : kWhite);
        }
        if (error != ESP_OK) return error;
        const auto &status = view.captions[5U + channel];
        error = CODY2D::draw_text_rows(status, status.text.length, strip, first_row, first_column);
        if (error != ESP_OK) return error;
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    using Icon = CODY2D::ActionIcon;
    const auto phase = view.test.phase;
    const bool stopping = phase == AudioTestPhase::Recording || phase == AudioTestPhase::Chime;
    const std::array icons{Icon::Sound, Icon::Microphone, Icon::None, Icon::None, Icon::None,
        stopping ? Icon::Stop : mic ? Icon::Dot : Icon::Play,
        phase == AudioTestPhase::Playing ? Icon::Stop : Icon::Play};
#else
    constexpr std::array labels{"Speaker", "Microphone", "", "Max", "", "", ""};
#endif
    for (size_t i = 0; i < kSplitButtons.size(); ++i) {
        auto button = split_control(view, i);
        const auto &bounds = button.bounds;
        if (first_row >= bounds.y + bounds.height || first_row + strip.height <= bounds.y ||
            first_column >= bounds.x + bounds.width || first_column + strip.width <= bounds.x) continue;
        if (i == 2 || i == 4) {
            const auto error = UI::draw_adjustment_button(button, i == 4, strip, first_row, first_column);
            if (error != ESP_OK) return error;
            continue;
        }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (!bounds.width) continue;
        const bool selected = i == (mic ? 1U : 0U);
        const bool active = selected || i == 5 || i == 6;
        const auto ink = !button.enabled ? UI::ElectricBlue::tint(accent, 90) :
            i == 5 && mic ? UI::ElectricBlue::rgb565(0xff647d) :
            active ? accent : UI::ElectricBlue::muted;
        if (i == 3) {
            if (!button.enabled) continue;
            auto error = UI::prepare_text(Typography::secondary(), "Max", bounds, ink, button.caption, 3);
            if (error == ESP_OK) error = CODY2D::draw_text_rows(button.caption, 3, strip, first_row, first_column);
            if (error != ESP_OK) return error;
            continue;
        }
        const auto cx = static_cast<int16_t>(bounds.x + bounds.width / 2);
        const auto cy = static_cast<int16_t>(bounds.y + bounds.height / 2);
        button.icon = icons[i];
        button.icon_center = {cx, cy};
        button.icon_color = ink;
        auto error = UI::draw_action_icon(button, strip, first_row, first_column, i < 2 ? 32 : 36);
        if (error == ESP_OK && selected)
            error = fill_rows(strip, first_row, first_column,
                {static_cast<uint16_t>(cx - 18), static_cast<uint16_t>(cy + 21), 36, 3}, accent);
#else
        const auto &font = i == 0 ? Typography::system() : Typography::secondary();
        auto error = UI::prepare_text(font, labels[i], bounds,
            button.enabled ? UI::ElectricBlue::ink : UI::ElectricBlue::muted, button.caption, 12);
        if (error == ESP_OK) error = UI::draw_text_action(button, strip, first_row, first_column);
#endif
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

// view: Display-owned storage with no in-flight renderer.
// page: Either the speaker or microphone controls.
// value: Selected setting, valid only when available is true.
// available: Indicates confirmed preference readback.
// settings_error: Original preference error, if any.
// levels: Meter values and freshness from the snapshot owner.
// Exception: Returns the first text layout error.
esp_err_t prepare_split_audio(AudioView &view, AudioPage page, uint8_t value, bool available,
    esp_err_t settings_error, const std::array<AudioView::Level, 3> &levels)
{
    const bool mic = page == AudioPage::Microphone;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto accent = CODY2D::blend_rgb565(UI::ElectricBlue::ink, standalone_ui_accent(), 66);
#else
    const auto accent = mic ? kMint : kCyan;
#endif
    auto &number = view.labels[0];
    if (available) std::snprintf(number.data(), number.size(), "%u", static_cast<unsigned>(value));
    const auto &font = available ? HomeFonts::value_font : Typography::monospace_large();
    auto error = prepare_line(font, available ? number.data() : "--", {73, 194, 320, 46}, accent, view.captions[1]);
    const bool missing = settings_error == ESP_ERR_NOT_SUPPORTED;
    const char *detail = missing ? (mic ? "Microphone unavailable" : "Speaker unavailable") :
        settings_error != ESP_OK ? "Could not apply setting" :
        !available ? "Setting unavailable" : mic ? "Gain (dB)" : "Volume (%)";
    uint16_t detail_color = settings_error == ESP_OK || missing ? kMuted : kAmber;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto &test = view.test;
    if (test.error != ESP_OK) {
        detail = test.error == kRecordedVoicePlaybackMuted ? "Sound muted" :
            test.error == ESP_ERR_NOT_SUPPORTED ? "Input unavailable" :
            test.error == ESP_ERR_NOT_FINISHED ? "Audio busy" :
            test.error == ESP_ERR_NO_MEM ? "Low memory" :
            test.error == ESP_ERR_TIMEOUT ? "Audio timeout" : "Audio test failed";
        detail_color = kAmber;
    } else if (test.phase == AudioTestPhase::Chime || test.phase == AudioTestPhase::Playing) {
        detail = "Playing...";
        detail_color = accent;
    } else if (mic && (test.phase == AudioTestPhase::Recording || (test.ready && settings_error == ESP_OK))) {
        const bool recording = test.phase == AudioTestPhase::Recording;
        std::snprintf(view.legend.data(), view.legend.size(), recording ? "Rec  %u.%u / 10 s" : "Gain (dB)  %u.%u s",
            unsigned(test.tenths / 10), unsigned(test.tenths % 10));
        detail = view.legend.data();
        detail_color = recording ? UI::ElectricBlue::rgb565(0xff7588) : accent;
    }
#endif
    if (error == ESP_OK) error = prepare_line(Typography::secondary(), detail, {73, 244, 320, 22},
        detail_color, view.captions[2]);

    for (size_t channel = mic ? 1 : 0; error == ESP_OK && channel < (mic ? 3 : 1); ++channel) {
        const auto &level = levels[channel];
        const auto &bar = kSplitBars[channel];
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        constexpr std::array labels{"Level", "1", "2"};
#else
        constexpr std::array labels{"Signal", "Mic 1", "Mic 2"};
#endif
        const CODY2D::Rect label_bounds{88, static_cast<uint16_t>(bar.y - 5U), 65, 20};
        error = UI::prepare_text(Typography::secondary(), labels[channel], label_bounds, kMuted,
            view.captions[channel == 2 ? 4 : 3], 6);
        auto &status = view.readouts[channel];
        const bool current = level.state == MicrophoneLevelState::Current;
        if (current) {
            if (mic && level.peak_dbfs == kSilentDbfs)
                std::snprintf(status.data(), status.size(), "-inf dBFS");
            else if (mic)
                std::snprintf(status.data(), status.size(), "%d dBFS", static_cast<int>(level.peak_dbfs));
            else std::snprintf(status.data(), status.size(), "%u%%", static_cast<unsigned>(level.mean_percent));
        } else {
            const char *text = level.state == MicrophoneLevelState::Failed ? "Error" :
                level.state == MicrophoneLevelState::Stale ? "Stale" :
                level.state == MicrophoneLevelState::Waiting ? (mic ? "Wait" : "Idle") : "N/A";
            std::snprintf(status.data(), status.size(), "%s", text);
        }
        const auto status_x = static_cast<uint16_t>(bar.x + bar.width + (mic ? 2U : 0U));
        const CODY2D::Rect status_bounds{status_x, static_cast<uint16_t>(bar.y - 5U),
            static_cast<uint16_t>(kSplitBounds.right - status_x), 20};
        if (error == ESP_OK) error = prepare_line(Typography::secondary(), status.data(), status_bounds,
            current ? accent : kMuted, view.captions[5U + channel]);
    }
    return error;
}

// state: Immutable display-owned view borrowed through frame retirement.
// strip: Borrowed native RGB565 tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Preserves the first raster failure.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const auto *view = static_cast<const AudioView *>(state);
    if (view == nullptr || !view->valid) return result("draw state", ESP_ERR_INVALID_STATE);
    if (view->page != AudioPage::Combined) return result("draw Audio", draw_split_rows(*view, strip, first_row, first_column));
    for (size_t index = 0; index < view->captions.size(); ++index) {
        const auto &line = view->captions[index];
        const auto error = index == 0 ? ESP_OK :
            CODY2D::draw_text_rows(line, line.text.length, strip, first_row, first_column);
        if (error != ESP_OK) return result("draw caption", error);
    }
    for (size_t channel = 0; channel < view->levels.size(); ++channel) {
        const auto &level = view->levels[channel];
        const auto &bar = kBars[channel];
        auto error = fill_rows(strip, first_row, first_column, bar, Theme::audio_meter_border);
        if (error == ESP_OK) error = fill_rows(strip, first_row, first_column,
            {static_cast<uint16_t>(bar.x + 1U), static_cast<uint16_t>(bar.y + 1U), kInnerWidth, 12}, Theme::audio_meter_track);
        if (error == ESP_OK && level.state == MicrophoneLevelState::Current) {
            error = fill_rows(strip, first_row, first_column,
                {static_cast<uint16_t>(bar.x + 1U), static_cast<uint16_t>(bar.y + 1U), level.mean_width, 12},
                channel == 0 ? kCyan : kMint);
            if (error == ESP_OK && channel != 0) error = fill_rows(strip, first_row, first_column,
                {static_cast<uint16_t>(bar.x + 1U + level.peak_offset), static_cast<uint16_t>(bar.y + 1U), 1, 12},
                level.peak_percent >= 90 ? kAmber : kWhite);
        }
        if (error != ESP_OK) return result("draw level", error);
    }
    for (size_t index = 0; index < kAdjustments.size(); ++index) {
        const auto &bounds = kAdjustments[index];
        const auto button = UI::adjustment_button(bounds, kCyan, (view->enabled_controls & (1U << index)) != 0);
        const auto error = UI::draw_adjustment_button(button, (index & 1U) != 0, strip, first_row, first_column);
        if (error != ESP_OK) return result("draw audio adjustment", error);
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    const auto tools_error = CODY2D::draw_text_rows(view->voice_tools, view->voice_tools.text.length, strip, first_row, first_column);
    if (tools_error != ESP_OK) return tools_error;
#endif
    return result("draw Close", UI::draw_text_action(view->close, strip, first_row, first_column));
}

// view: Persistent prepared view with stable caption storage.
// content: Receives the renderer and its complete damage envelope.
esp_err_t attach_content(const AudioView &view, SceneContent &content)
{
    content = {};
    content.bounds = view.page == AudioPage::Combined ? kContentBounds : kSplitBounds;
    content.state = &view;
    content.revision = view.revision;
    content.draw_rows = draw_rows;
    return prepare_styled_title(view.captions[0].text, kHeading, content.heading, 3, true);
}

} // namespace

// audio: Canonical audio observation, never a direct hardware read.
// read_error: Original read or microphone-demand admission error.
// playback_error: Original enclosing snapshot read result, independently of microphone demand.
// preferences: Canonical audio control settings.
// preferences_error: Original settings projection error.
// settings_pending: One settings operation is still being applied.
// settings_error: Original result of the last operation.
// now_us: Monotonic timestamp obtained after the canonical read.
// title_font: Immutable native heading glyphs.
// body_font: Immutable native caption glyphs.
// page: Requested audio control page.
// view: Persistent display storage updated after the previous frame retires.
// content: Receives the prepared borrowed renderer.
// Exception: Preserves original layout errors and rejects revision overflow.
esp_err_t prepare_audio_view(const LUNASHELL::AudioSnapshot &audio, esp_err_t read_error, esp_err_t playback_error,
    const LUNASHELL::CodyPreferencesSnapshot &preferences, esp_err_t preferences_error,
    bool settings_pending, esp_err_t settings_error,
    int64_t now_us, const CODY2D::MonoFont &title_font, const CODY2D::MonoFont &body_font,
    AudioPage page, AudioView &view, SceneContent &content)
{
    const std::array<AudioView::Level, 3> levels{
        project_playback(audio, playback_error, now_us), project_level(audio, 0, read_error, now_us, page),
        project_level(audio, 1, read_error, now_us, page)};
    const bool volume_valid = preferences_error == ESP_OK && preferences.playback_volume_valid &&
        preferences.playback_volume_error == ESP_OK && preferences.playback_volume_percent <= LUNASHELL::kSpeakerVolumeMax;
    const bool gain_valid = preferences_error == ESP_OK && preferences.microphone_gain_valid &&
        preferences.microphone_gain_error == ESP_OK && preferences.microphone_gain_db <= LUNASHELL::kMicrophoneGainMax &&
        preferences.microphone_gain_db % 3 == 0;
    uint8_t controls = 0;
    if (!settings_pending && volume_valid) {
        if (preferences.playback_volume_percent > 0) controls |= 1U;
        if (preferences.playback_volume_percent < LUNASHELL::kSpeakerVolumeMax) controls |= 2U;
    }
    if (!settings_pending && gain_valid) {
        if (preferences.microphone_gain_db > 0) controls |= 4U;
        if (preferences.microphone_gain_db < LUNASHELL::kMicrophoneGainMax) controls |= 8U;
    }
    esp_err_t shown_error = settings_error != ESP_OK ? settings_error : preferences_error;
    if (page != AudioPage::Microphone && shown_error == ESP_OK && !volume_valid &&
        preferences.playback_volume_error != ESP_ERR_NOT_FINISHED)
        shown_error = preferences.playback_volume_error != ESP_OK ? preferences.playback_volume_error : ESP_ERR_INVALID_RESPONSE;
    if (page != AudioPage::Speaker && shown_error == ESP_OK && !gain_valid &&
        preferences.microphone_gain_error != ESP_ERR_NOT_FINISHED)
        shown_error = preferences.microphone_gain_error != ESP_OK ? preferences.microphone_gain_error : ESP_ERR_INVALID_RESPONSE;
    const uint8_t volume = volume_valid ? preferences.playback_volume_percent : 0;
    const uint8_t gain = gain_valid ? preferences.microphone_gain_db : 0;
    const bool output_unchanged = page == AudioPage::Microphone || same_level(levels[0], view.levels[0]);
    const bool input_unchanged = page == AudioPage::Speaker ||
        (same_level(levels[1], view.levels[1]) && same_level(levels[2], view.levels[2]));
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const auto test = read_audio_test();
    if (!(view.test == test)) view.valid = false;
    view.test = test;
#endif
    if (view.valid && view.page == page && output_unchanged && input_unchanged &&
        view.playback_volume == volume && view.microphone_gain == gain && view.enabled_controls == controls &&
        view.playback_volume_valid == volume_valid && view.microphone_gain_valid == gain_valid &&
        view.settings_pending == settings_pending && view.settings_error == shown_error &&
        view.title_font == &title_font && view.body_font == &body_font) {
        return attach_content(view, content);
    }
    if (view.revision == std::numeric_limits<uint32_t>::max()) return result("view revision", ESP_ERR_INVALID_STATE);
    view.valid = false;
    view.captions = {};
    view.captions[0].text = {"Audio", 5};
    esp_err_t error = ESP_OK;
    if (page != AudioPage::Combined) {
        const bool mic = page == AudioPage::Microphone;
        error = prepare_split_audio(view, page, mic ? gain : volume, mic ? gain_valid : volume_valid, shown_error, levels);
    } else {
        if (shown_error != ESP_OK) {
            std::snprintf(view.legend.data(), view.legend.size(), "Error 0x%lx",
                static_cast<unsigned long>(static_cast<uint32_t>(shown_error)));
        } else {
            const char *legend = settings_pending ? "Applying..." :
                (!volume_valid || !gain_valid) ? "Settings unavailable" : "Out% In dB | VU";
            std::snprintf(view.legend.data(), view.legend.size(), "%s", legend);
        }
        const CODY2D::MonoFont *legend_face = nullptr;
        if (error == ESP_OK) error = Typography::label_font(view.legend.data(), kLegend, body_font, legend_face);
        if (error == ESP_OK) error = prepare_line(*legend_face, view.legend.data(), kLegend,
            shown_error == ESP_OK ? kMuted : kAmber, view.captions[1]);
        for (size_t channel = 0; error == ESP_OK && channel < levels.size(); ++channel) {
            const auto &level = levels[channel];
            auto &readout = view.readouts[channel];
            int written = 0;
            switch (level.state) {
            case MicrophoneLevelState::Current:
                written = channel == 0 ? std::snprintf(readout.data(), readout.size(), "%u",
                    static_cast<unsigned>(level.mean_percent)) :
                    std::snprintf(readout.data(), readout.size(), "%u/%u",
                        static_cast<unsigned>(level.mean_percent), static_cast<unsigned>(level.peak_percent));
                break;
            case MicrophoneLevelState::Failed:
                written = std::snprintf(readout.data(), readout.size(), "Error");
                break;
            default: {
                const char *status = level.state == MicrophoneLevelState::Waiting ? "Wait" :
                    level.state == MicrophoneLevelState::Stale ? "Stale" : "N/A";
                written = std::snprintf(readout.data(), readout.size(), "%s", status);
                break;
            }
            }
            if (written <= 0 || static_cast<size_t>(written) >= readout.size()) return result("format level", ESP_ERR_INVALID_SIZE);
            const uint16_t top = static_cast<uint16_t>(156U + channel * 50U);
            auto &label_storage = view.labels[channel];
            if (channel == 0 && volume_valid) std::snprintf(label_storage.data(), label_storage.size(), "O %u%%",
                static_cast<unsigned>(volume));
            else if (channel == 0) std::snprintf(label_storage.data(), label_storage.size(), "O --");
            else if (channel == 1 && gain_valid) std::snprintf(label_storage.data(), label_storage.size(), "I %udB",
                static_cast<unsigned>(gain));
            else if (channel == 1) std::snprintf(label_storage.data(), label_storage.size(), "I --");
            else std::snprintf(label_storage.data(), label_storage.size(), "Mic2");
            const char *label = label_storage.data();
            const CODY2D::Rect label_bounds{143, top, 85, 25};
            const CODY2D::MonoFont *label_face = nullptr;
            error = Typography::label_font(label, label_bounds, body_font, label_face);
            if (error == ESP_OK) error = prepare_line(*label_face, label, label_bounds,
                channel == 0 ? kCyan : kMint, view.captions[2U + channel * 2U]);
            if (error == ESP_OK) error = prepare_line(Typography::monospace(), readout.data(), {228, top, 95, 25},
                level.state == MicrophoneLevelState::Current ? kWhite : kMuted, view.captions[3U + channel * 2U]);
        }
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        if (error == ESP_OK) error = UI::prepare_text(body_font, "Voice tools", kVoiceTools, kCyan, view.voice_tools, 28);
#endif
        view.close = {kClose, {}, 0, 0, true};
        view.close.icon = CODY2D::ActionIcon::Close;
        constexpr auto close_tone = UI::ButtonTone::Secondary;
        UI::style_raised_button(view.close, close_tone);
        // Center the icon and caption as one group while keeping the original touch rectangle.
        const CODY2D::Rect close_text{static_cast<uint16_t>(kClose.x + 28U), kClose.y,
            static_cast<uint16_t>(kClose.width - 28U), kClose.height};
        if (error == ESP_OK) error = UI::prepare_text(body_font, "Close", close_text,
            UI::raised_button_ink(close_tone), view.close.caption, 28);
        if (error == ESP_OK) view.close.icon_center = {
            static_cast<int16_t>(view.close.caption.origin.x - 16),
            static_cast<int16_t>(kClose.y + kClose.height / 2U)};
    }
    if (error != ESP_OK) return result("prepare Audio", error);
    view.levels = levels;
    view.page = page;
    view.playback_volume = volume;
    view.microphone_gain = gain;
    view.playback_volume_valid = volume_valid;
    view.microphone_gain_valid = gain_valid;
    view.enabled_controls = controls;
    view.settings_pending = settings_pending;
    view.settings_error = shown_error;
    view.title_font = &title_font;
    view.body_font = &body_font;
    ++view.revision;
    view.valid = true;
    return attach_content(view, content);
}

// view: Last fully presented Audio page.
// point: Logical touch position matching the visible Close control.
bool audio_close_at(const AudioView &view, CODY2D::Point point)
{
    return view.valid && view.page == AudioPage::Combined && CODY2D::capsule_contains(view.close, point);
}

#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
// view: Retired Audio page; the renderer and hit test share the same bounds.
// point: Logical touch position.
bool audio_voice_tools_at(const AudioView &view, CODY2D::Point point)
{
    return view.valid && view.page == AudioPage::Combined && point.x >= kVoiceTools.x && point.x < kVoiceTools.x + kVoiceTools.width &&
        point.y >= kVoiceTools.y && point.y < kVoiceTools.y + kVoiceTools.height;
}
#endif

// view: Last retired Audio presentation and its admitted adjustment controls.
// point: Logical touch position in the same rotation.
AudioAdjustment audio_adjustment_at(const AudioView &view, CODY2D::Point point)
{
    if (!view.valid) return AudioAdjustment::None;
    if (view.page != AudioPage::Combined) {
        const bool mic = view.page == AudioPage::Microphone;
        std::array actions{mic ? AudioAdjustment::ShowSpeaker : AudioAdjustment::None,
            mic ? AudioAdjustment::None : AudioAdjustment::ShowMicrophone,
            mic ? AudioAdjustment::GainDown : AudioAdjustment::VolumeDown,
            mic ? AudioAdjustment::GainMax : AudioAdjustment::VolumeMax,
            mic ? AudioAdjustment::GainUp : AudioAdjustment::VolumeUp,
            mic ? AudioAdjustment::Record : AudioAdjustment::TestSound, AudioAdjustment::Play};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (view.test.phase == AudioTestPhase::Recording || view.test.phase == AudioTestPhase::Chime)
            actions[5] = AudioAdjustment::Stop;
        if (view.test.phase == AudioTestPhase::Playing) actions[6] = AudioAdjustment::Stop;
#endif
        for (size_t i = 0; i < kSplitButtons.size(); ++i) {
            if (CODY2D::capsule_contains(split_control(view, i), point)) return actions[i];
        }
        return AudioAdjustment::None;
    }
    for (size_t index = 0; index < kAdjustments.size(); ++index) {
        const auto &bounds = kAdjustments[index];
        const auto button = UI::adjustment_button(bounds, kCyan, (view.enabled_controls & (1U << index)) != 0);
        if (CODY2D::capsule_contains(button, point))
            return static_cast<AudioAdjustment>(index + 1U);
    }
    return AudioAdjustment::None;
}

} // namespace CODY
