/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_standalone_pet.hpp"

#include <algorithm>
#include <cstring>

#include "CODY_battery_alerts.hpp"
#include "CODY_petting_config.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "personality_rules.hpp"

namespace CODY {
namespace {
using Expression = StandalonePetExpression;
using Energy = StandalonePetEnergy;

constexpr int64_t kSecond = 1000000;
constexpr int64_t kSoundCooldownUs = 6 * kSecond;
constexpr int64_t kShakeCooldownUs = 2 * kSecond;
constexpr int64_t kRecentEventUs = kSecond;
constexpr int64_t kNightDozeUs = 15 * kSecond;
constexpr int64_t kDayDozeUs = 25 * kSecond;
constexpr int64_t kNightSleepUs = 35 * kSecond;
constexpr int64_t kDaySleepUs = 50 * kSecond;

// expression: The active reaction. Zero denotes a steady or idle-selected expression.
int64_t reaction_duration(Expression expression)
{
    switch (expression) {
    case Expression::Startled: return 2 * kSecond;
    case Expression::Content: return PettingConfig::affection_us;
    case Expression::Playful: return 900000;
    case Expression::Waking: return 1500000;
    default: return 0;
    }
}

// stamp: Original detected event timestamp. Repeated projections retain the same identity.
// previous: Most recent accepted event of this kind.
// since: The current uninterrupted eligible Home interval.
// now: Monotonic frame time following acquisition.
// cooldown: Minimum interval between admitted reactions of this kind.
bool admit_event(int64_t stamp, int64_t previous, int64_t since, int64_t now, int64_t cooldown)
{
    return stamp > since && stamp > previous && stamp <= now && now - stamp <= kRecentEventUs &&
        (previous == 0 || stamp - previous >= cooldown);
}
} // namespace

// No parameters. The personality catalog owns the starting value and the gain/decay rules.
StandalonePet::StandalonePet() : affection_{PersonalityData::happiness.initial, 0} {}

// expression: The visible state selected by one accepted interaction or the idle clock.
// now_us: Start of this expression on the display owner's monotonic timeline.
// restart: True when a distinct accepted action renews the same afterglow.
void StandalonePet::set_expression(Expression expression, int64_t now_us, bool restart)
{
    if (!restart && view_.expression == expression && view_.expression_started_at_us != 0) return;
    view_.expression = expression;
    view_.expression_started_at_us = now_us;
}

// sampled_at_us: The accepted touch preserves current fear until a stroke or its natural timeout.
void StandalonePet::touch(int64_t sampled_at_us)
{
    if (sampled_at_us <= 0 || sampled_at_us < last_activity_us_) return;
    last_activity_us_ = sampled_at_us;
    if (view_.expression == Expression::Sleeping || view_.expression == Expression::Dozing) {
        set_expression(Expression::Waking, sampled_at_us);
    } else if (view_.expression == Expression::WantsAffection) {
        set_expression(Expression::Calm, sampled_at_us);
    }
}

// sampled_at_us: A particular physical stroke may be delivered to the mood only once.
// Exception: A failed gain leaves the previous mood and its event identities intact.
esp_err_t StandalonePet::caress(int64_t sampled_at_us)
{
    if (sampled_at_us <= 0) return ESP_ERR_INVALID_ARG;
    if (sampled_at_us <= last_caress_us_ || sampled_at_us < last_activity_us_) return ESP_OK;
    const esp_err_t error = apply_happiness_event(PersonalityData::happiness, PettingConfig::event, affection_);
    if (error != ESP_OK) return error;
    last_caress_us_ = sampled_at_us;
    last_activity_us_ = sampled_at_us;
    set_expression(Expression::Content, sampled_at_us, true);
    return ESP_OK;
}

// now_us: The time a deliberate wake reached the display. Time spent off-screen earns no decay.
void StandalonePet::wake(int64_t now_us)
{
    if (now_us <= 0 || now_us < last_activity_us_) return;
    last_activity_us_ = now_us;
    eligible_since_us_ = 0; // A suspended worker may never see a final hidden frame.
    set_expression(Expression::Waking, now_us);
}

// battery: Borrowed aged PMU source, or null after a failed snapshot read.
// now_us: Only samples already acquired by this frame can affect the character.
void StandalonePet::update_energy(const LUNASHELL::BatterySnapshot *battery, int64_t now_us)
{
    if (!battery || !current_battery_level(*battery) ||
        battery->last_success_at_us > now_us || battery->last_success_at_us < last_battery_us_) {
        view_.energy = Energy::Unknown;
        return;
    }
    if (battery->last_success_at_us != last_battery_us_) {
        last_battery_us_ = battery->last_success_at_us;
        const bool charging = std::strcmp(battery->power_state, "charging") == 0;
        const bool full = (battery->usb_present || battery->vbus_good) &&
            std::strcmp(battery->charger_phase, "done") == 0;
        if (full || battery->level_percent >= kLowBatteryPercent + kBatteryRechargeHysteresis) hungry_ = false;
        else if (battery->level_percent <= kLowBatteryPercent) hungry_ = true;
        measured_energy_ = charging && !full ? Energy::Feeding : hungry_ ? Energy::Hungry : Energy::Satisfied;
    }
    view_.energy = measured_energy_;
}

// now_us: Frame timestamp; monotonic ordering keeps idle and event ages meaningful.
// eligible_home: A false value releases the idle clock and excludes hidden interactions.
// hardware: Snapshot owner's borrowed and aged battery/clock; null suspends both interpretations.
// shake_at_us: Source identity of the gesture already recognized by the motion owner.
// external_sound_at_us: Qualified local onset, inhibited upstream during playback and capture.
// Exception: Returns invalid clock or the original affection model error.
esp_err_t StandalonePet::advance(int64_t now_us, bool eligible_home, const LUNASHELL::HardwareStatus *hardware,
                                 int64_t shake_at_us, int64_t external_sound_at_us)
{
    if (now_us <= 0 || now_us < previous_frame_us_) return ESP_ERR_INVALID_ARG;
    const int64_t delta = previous_frame_us_ > 0 ? now_us - previous_frame_us_ : 0;
    previous_frame_us_ = now_us;
    if (!eligible_home) {
        eligible_since_us_ = 0;
        return ESP_OK;
    }
    const bool entering = eligible_since_us_ == 0;
    if (entering) {
        eligible_since_us_ = now_us;
        if (view_.expression != Expression::Waking || now_us - last_activity_us_ >= reaction_duration(Expression::Waking))
            set_expression(Expression::Calm, now_us);
        last_activity_us_ = now_us;
    }
    update_energy(hardware ? &hardware->battery : nullptr, now_us);
    view_.night = hardware && LUNASHELL::clock_observation_current(hardware->clock) &&
        hardware->clock.last_success_at_us <= now_us &&
        ((hardware->clock.routines_enabled && hardware->clock.period == LUNASHELL::RoutinePeriod::Night) ||
         (hardware->clock.quiet_hours_enabled && hardware->clock.quiet));

    if (!entering && view_.expression != Expression::Sleeping && view_.expression != Expression::Dozing) {
        const esp_err_t error = advance_happiness(PersonalityData::happiness, delta, affection_);
        if (error != ESP_OK) return error;
    }

    // A deliberate shake may also make a mechanical sound. Keep the hop through its landing.
    if (admit_event(shake_at_us, last_hop_us_, eligible_since_us_, now_us, kShakeCooldownUs) &&
        shake_at_us > last_activity_us_ && view_.expression != Expression::Startled) {
        last_hop_us_ = shake_at_us;
        last_activity_us_ = now_us;
        set_expression(Expression::Playful, now_us);
    } else if (admit_event(external_sound_at_us, last_startle_us_, eligible_since_us_, now_us, kSoundCooldownUs) &&
               external_sound_at_us > last_activity_us_ &&
               (last_hop_us_ == 0 || external_sound_at_us - last_hop_us_ > reaction_duration(Expression::Playful)) &&
               view_.expression != Expression::Sleeping) {
        last_startle_us_ = external_sound_at_us;
        last_activity_us_ = now_us;
        set_expression(Expression::Startled, now_us);
    }

    const int64_t phase_us = now_us - view_.expression_started_at_us;
    if (phase_us < reaction_duration(view_.expression) || view_.expression == Expression::Sleeping) return ESP_OK;
    const int64_t idle_us = std::max<int64_t>(0, now_us - last_activity_us_);
    if (idle_us >= (view_.night ? kNightSleepUs : kDaySleepUs)) {
        set_expression(Expression::Sleeping, now_us);
    } else if (idle_us >= (view_.night ? kNightDozeUs : kDayDozeUs) || view_.expression == Expression::Dozing) {
        set_expression(Expression::Dozing, now_us);
    } else if (!view_.night && affection_.happiness <= PersonalityData::happiness.initial &&
               idle_us >= 12 * kSecond && (idle_us - 12 * kSecond) % (30 * kSecond) < 3 * kSecond) {
        set_expression(Expression::WantsAffection, now_us);
    } else {
        set_expression(Expression::Calm, now_us);
    }
    return ESP_OK;
}
} // namespace CODY
