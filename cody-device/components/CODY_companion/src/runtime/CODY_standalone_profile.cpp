/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_standalone_profile.hpp"

#include <cstring>
#include <mutex>

#include "CODY_settings_model.hpp"
#include "LUNASHELL_settings.hpp"
#include "esp_log.h"

namespace CODY {
namespace {
constexpr char kTag[] = "CODY_profile";
constexpr char kProfileKey[] = "pet_profile";
constexpr char kPreviousGreetingKey[] = "pet_greeting";
constexpr uint8_t kProfileVersion = 1;

// Byte fields keep the flash format independent of compiler padding and byte order.
struct StoredProfile {
    uint8_t version;
    uint8_t step;
    uint8_t hue_low;
    uint8_t hue_high;
    uint8_t saturation;
    uint8_t monochrome;
    char name[kMuseNameCapacity + 1];
};
static_assert(sizeof(StoredProfile) == 31);

// NVS can take time. Readers only take the shorter publication lock.
std::mutex s_writer;
std::mutex s_publication;
StandaloneProfile s_confirmed;
esp_err_t s_load_error = ESP_ERR_NOT_FINISHED;

// profile: An in-memory proposal or a decoded, bounded flash record.
// Exception: None. Only the stable wizard steps and the representable picker values are allowed.
bool valid_profile(const StandaloneProfile &profile)
{
    return profile.step <= MuseSetupStep::Complete && profile.appearance.hue_degrees < 360 &&
        profile.appearance.saturation_percent <= 100 && valid_muse_name(profile.name);
}

// profile: Already validated candidate from the sole writer.
// Exception: Returns the original NVS error or a mismatch against the exact committed bytes.
esp_err_t write_profile(const StandaloneProfile &profile)
{
    const auto &look = profile.appearance;
    StoredProfile record{kProfileVersion, static_cast<uint8_t>(profile.step),
        static_cast<uint8_t>(look.hue_degrees), static_cast<uint8_t>(look.hue_degrees >> 8),
        look.saturation_percent, static_cast<uint8_t>(look.monochrome), {}};
    std::memcpy(record.name, profile.name, std::strlen(profile.name) + 1);
    auto &store = LUNASHELL::UserSettingsService::instance();
    auto error = store.setBlob(kProfileKey, &record, sizeof(record));
    StoredProfile stored{};
    if (error == ESP_OK) error = store.getBlobExact(kProfileKey, &stored, sizeof(stored));
    if (error == ESP_OK && std::memcmp(&stored, &record, sizeof(record)) != 0)
        error = ESP_ERR_INVALID_RESPONSE;
    if (error != ESP_OK) ESP_LOGE(kTag, "Write/readback '%s' failed (%s)", kProfileKey, esp_err_to_name(error));
    return error;
}

// profile: A default-initialized candidate owned by the boot worker.
// Exception: Defaults only an absent record; preserves malformed records and storage errors.
esp_err_t load_record(StandaloneProfile &profile)
{
    auto &store = LUNASHELL::UserSettingsService::instance();
    StoredProfile stored{};
    auto error = store.getBlobExact(kProfileKey, &stored, sizeof(stored));
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        // A completed 1A/1B meeting starts at the name. Birth/music keep their independent receipts.
        uint32_t old_step = 0;
        error = store.getUInt32(kPreviousGreetingKey, &old_step);
        if (error == ESP_OK) {
            OnboardingTourStep step{};
            if (!decode_onboarding_tour_step(old_step, step)) {
                ESP_LOGE(kTag, "Invalid prior greeting '%s'=%lu", kPreviousGreetingKey, static_cast<unsigned long>(old_step));
                return ESP_ERR_INVALID_RESPONSE;
            }
            if (step == OnboardingTourStep::Completed) profile.step = MuseSetupStep::Name;
        } else if (error != ESP_ERR_NVS_NOT_FOUND) {
            ESP_LOGE(kTag, "Read prior greeting '%s' failed (%s)", kPreviousGreetingKey, esp_err_to_name(error));
            return error;
        }
        ESP_LOGI(kTag, "First boot: '%s' absent; saving Cody, original color and setup step=%u",
            kProfileKey, static_cast<unsigned>(profile.step));
        return write_profile(profile);
    }
    if (error != ESP_OK) return error;
    if (stored.version != kProfileVersion || stored.monochrome > 1) return ESP_ERR_INVALID_RESPONSE;
    profile.step = static_cast<MuseSetupStep>(stored.step);
    profile.appearance.hue_degrees = static_cast<uint16_t>(stored.hue_low | (stored.hue_high << 8));
    profile.appearance.saturation_percent = stored.saturation;
    profile.appearance.monochrome = stored.monochrome != 0;
    std::memcpy(profile.name, stored.name, sizeof(stored.name));
    return valid_profile(profile) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}
} // namespace

// name: Candidate name from the native keyboard or the fixed-size stored record.
// Exception: None. Validation reads at most the 25 bytes of the profile's name field.
bool valid_muse_name(const char *name)
{
    if (name == nullptr) return false;
    bool visible = false;
    for (std::size_t i = 0; i <= kMuseNameCapacity; ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c == 0) return visible;
        if (c < ' ' || c > '~') return false;
        if (c != ' ') visible = true;
    }
    return false;
}

// profile: Set only after the on-device settings record is read or an absent default is confirmed.
// Exception: Preserves the storage error so that startup cannot silently replace invalid settings.
esp_err_t load_standalone_profile(StandaloneProfile &profile)
{
    std::lock_guard<std::mutex> writer(s_writer);
    StandaloneProfile loaded{};
    const auto error = load_record(loaded);
    if (error != ESP_OK) ESP_LOGE(kTag, "Load '%s' failed (%s)", kProfileKey, esp_err_to_name(error));
    std::lock_guard<std::mutex> publish(s_publication);
    s_load_error = error;
    if (error == ESP_OK) {
        s_confirmed = loaded;
        profile = loaded;
    }
    return error;
}

// profile: Receives a coherent, small copy with no flash access or allocation.
// Exception: An unavailable initial record leaves the destination unchanged.
esp_err_t read_standalone_profile(StandaloneProfile &profile)
{
    std::lock_guard<std::mutex> publish(s_publication);
    if (s_load_error == ESP_OK) profile = s_confirmed;
    return s_load_error;
}

// profile: Worker-owned candidate, with the next step and its confirmed values together.
// Exception: Invalid values and storage errors leave the previous confirmed presentation intact.
esp_err_t save_standalone_profile(const StandaloneProfile &profile)
{
    if (!valid_profile(profile)) {
        ESP_LOGE(kTag, "Rejected '%s' proposal: step=%u hue=%u saturation=%u or invalid name",
            kProfileKey, static_cast<unsigned>(profile.step), static_cast<unsigned>(profile.appearance.hue_degrees),
            static_cast<unsigned>(profile.appearance.saturation_percent));
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> writer(s_writer);
    // A failed initial read must never become an implicit repair or overwrite.
    {
        std::lock_guard<std::mutex> publish(s_publication);
        if (s_load_error != ESP_OK) return s_load_error;
    }
    const auto error = write_profile(profile);
    if (error == ESP_OK) {
        std::lock_guard<std::mutex> publish(s_publication);
        s_confirmed = profile;
    }
    return error;
}

} // namespace CODY
