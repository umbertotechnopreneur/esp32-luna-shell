/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstddef>
#include <cstdint>
#include "CODY_muse_appearance.hpp"
#include "esp_err.h"

namespace CODY {

// Persisted identities are independent of screen and menu order.
enum class MuseSetupStep : uint8_t { Greeting = 0, Name = 1, Color = 2, Pairing = 3, Complete = 4 };
inline constexpr std::size_t kMuseNameCapacity = 24;

struct StandaloneProfile {
    char name[kMuseNameCapacity + 1] = "Cody";
    MuseAppearance appearance{};
    MuseSetupStep step = MuseSetupStep::Greeting;
};

// name: A bounded printable ASCII nickname, with at least one non-space character.
// Exception: None. A missing terminator inside the nickname capacity is invalid.
bool valid_muse_name(const char *name);

// profile: Receives the confirmed profile. Only the settings boot worker loads from NVS.
// Exception: Returns original storage errors or rejects invalid persisted data.
esp_err_t load_standalone_profile(StandaloneProfile &profile);

// profile: Receives the last confirmed profile from RAM, including the resume step.
// Exception: Returns the initial loading or storage error until a record is confirmed.
esp_err_t read_standalone_profile(StandaloneProfile &profile);

// profile: Complete next record from the serialized onboarding worker.
// Exception: Returns the original write/readback failure. Only verified records become visible.
esp_err_t save_standalone_profile(const StandaloneProfile &profile);

} // namespace CODY
