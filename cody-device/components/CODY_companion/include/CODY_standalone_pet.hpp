/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstdint>

#include "CODY_happiness.hpp"

namespace LUNASHELL {
struct BatterySnapshot;
struct HardwareStatus;
}

namespace CODY {

enum class StandalonePetExpression : uint8_t {
    Calm, WantsAffection, Content, Startled, Playful, Dozing, Sleeping, Waking
};
enum class StandalonePetEnergy : uint8_t { Unknown, Satisfied, Hungry, Feeding };

struct StandalonePetView {
    StandalonePetExpression expression = StandalonePetExpression::Calm;
    StandalonePetEnergy energy = StandalonePetEnergy::Unknown;
    int64_t expression_started_at_us = 0;
    bool night = false;
};

// The display worker owns this session state. Power, sensors and the mixer keep their own lifecycles.
class StandalonePet {
public:
    // No parameters. Use the existing authored starting affection on each new session.
    StandalonePet();

    // now_us: Monotonic frame time taken after the observations.
    // eligible_home: The owner admits play and rest on the visible, awake, unoccupied Home.
    // hardware: Current borrowed hardware projection, or null when the source read failed.
    // shake_at_us: Original canonical time of an admitted, debounced shake, or zero.
    // external_sound_at_us: Original acquisition time of a qualified external sound, or zero.
    // Exception: Returns an invalid clock or original affection model error.
    esp_err_t advance(int64_t now_us, bool eligible_home, const LUNASHELL::HardwareStatus *hardware,
                      int64_t shake_at_us, int64_t external_sound_at_us);

    // sampled_at_us: Original time of an intentional Home touch; a tap only wakes or draws attention.
    void touch(int64_t sampled_at_us);

    // sampled_at_us: Original time of one recognized stroke on the retired character.
    // Exception: Returns an invalid time or the original authored happiness error.
    esp_err_t caress(int64_t sampled_at_us);

    // now_us: Time of a deliberate local wake, including restoration by the power owner.
    void wake(int64_t now_us);

    // No parameters. Returns the current expression and battery-derived energy without advancing time.
    const StandalonePetView &view() const { return view_; }

private:
    void set_expression(StandalonePetExpression expression, int64_t now_us, bool restart = false);
    void update_energy(const LUNASHELL::BatterySnapshot *battery, int64_t now_us);

    StandalonePetView view_{};
    HappinessState affection_{};
    int64_t previous_frame_us_ = 0;
    int64_t last_activity_us_ = 0;
    int64_t eligible_since_us_ = 0;
    int64_t last_caress_us_ = 0;
    int64_t last_startle_us_ = 0;
    int64_t last_hop_us_ = 0;
    int64_t last_battery_us_ = 0;
    StandalonePetEnergy measured_energy_ = StandalonePetEnergy::Unknown;
    bool hungry_ = false;
};

} // namespace CODY
