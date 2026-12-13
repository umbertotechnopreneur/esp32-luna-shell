// RTC and SNTP are unavailable by default. Only an explicitly staged synthetic
// Wi-Fi journey can supply a sample to the production callback.
#include "CODY_host_wifi.hpp"
#include "CODY_host_time_compat.hpp"
#include "LUNASHELL_platform.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include <atomic>

namespace {
std::atomic<bool> s_netif_initialized{false};
using SyncCallback = void (*)(timeval *);
std::atomic<SyncCallback> s_callback{nullptr};
std::atomic<bool> s_admit_sample{false};
std::atomic<bool> s_simulated_client{false};
}

// No parameters: initialize the isolated simulated interface registry only.
extern "C" esp_err_t esp_netif_init()
{
    return s_netif_initialized.exchange(true) ? ESP_ERR_INVALID_STATE : ESP_OK;
}

// config: Deferred callback supplied by the time owner.
// Exception: Reject missing configuration without enabling the transport.
extern "C" esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config)
{
    if (!config) return ESP_ERR_INVALID_ARG;
    s_callback = config->sync_cb;
    return ESP_OK;
}

// No parameters. Only the explicit DHCP fixture can admit a synthetic start.
// Exception: All other starts preserve the simulator's unsupported result.
extern "C" esp_err_t esp_netif_sntp_start()
{
    if (!s_admit_sample.exchange(false) || !s_callback.load()) return ESP_ERR_NOT_SUPPORTED;
    s_simulated_client = true;
    return ESP_OK;
}

// No parameters. Retire the borrowed callback with its client.
// Exception: None.
extern "C" void esp_netif_sntp_deinit()
{
    s_simulated_client = false;
    s_callback = nullptr;
}

// association_count: Synthetic association just granted a lease.
// Exception: Returns the real time owner's admission error.
esp_err_t CODY::host_onboarding::start_simulated_network_time(uint32_t association_count)
{
    s_simulated_client = false;
    s_admit_sample = true;
    const auto error = LUNASHELL_time_notify_wifi_online(association_count);
    s_admit_sample = false;
    return error;
}

// epoch: Explicit synthetic UTC seconds, or zero to deliver an invalid sample without touching UTC.
// Exception: Reject absent clients and virtual-clock write failures. Never change Windows time.
CODY_HOST_WIFI_API esp_err_t cody_host_simulated_sntp_sample(int64_t epoch)
{
    const auto callback = s_callback.load();
    if (!s_simulated_client.load() || !callback) return ESP_ERR_INVALID_STATE;
    if (epoch < 0) return ESP_ERR_INVALID_ARG;
    timeval sample{};
    sample.tv_sec = epoch;
    if (epoch != 0 && cody_host_settimeofday(&sample, nullptr) != 0) return ESP_FAIL;
    callback(&sample);
    return ESP_OK;
}

// time: Receives no value because no physical or scenario RTC is available.
// sampled_at_us: Receives no timestamp on failure.
extern "C" esp_err_t LUNASHELL_rtc_read(LUNASHELL_calendar_time_t *time, int64_t *sampled_at_us)
{ return time && sampled_at_us ? ESP_ERR_NOT_SUPPORTED : ESP_ERR_INVALID_ARG; }

// time: Explicit UTC calendar supplied by the real time owner.
// Exception: No host RTC is advertised or written.
extern "C" esp_err_t LUNASHELL_rtc_write(const LUNASHELL_calendar_time_t *time)
{ return time ? ESP_ERR_NOT_SUPPORTED : ESP_ERR_INVALID_ARG; }
