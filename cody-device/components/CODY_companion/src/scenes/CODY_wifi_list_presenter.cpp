#include "CODY_wifi_list_presenter.hpp"
#include "CODY_flat_menu_row.hpp"
#include "CODY_status_overlay.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_typography.hpp"
#include <cstdio>
#include <cstring>

namespace CODY {

// ssid: Complete printable name retained by the Wi-Fi controller.
// selection: Selected AP's immutable security and BSSID.
// caption: Bounded output; no borrowed mutable snapshot pointer escapes.
// Exception: Preserves unsupported-security and truncation failures.
esp_err_t format_wifi_selection_caption(const char *ssid, const LUNASHELL_wifi_selection_t &selection,
    char (&caption)[65])
{
    if (ssid == nullptr) return ESP_ERR_INVALID_ARG;
    const char *security = nullptr;
    switch (selection.security) {
    case LUNASHELL_WIFI_SELECTED_OPEN: security = "Open"; break;
    case LUNASHELL_WIFI_SELECTED_WPA2: security = "WPA2"; break;
    case LUNASHELL_WIFI_SELECTED_WPA3: security = "WPA3"; break;
    case LUNASHELL_WIFI_SELECTED_WPA2_WPA3: security = "WPA2/WPA3"; break;
    default: return ESP_ERR_INVALID_STATE;
    }
    const auto *mac = selection.bssid;
    const int length = std::snprintf(caption, sizeof(caption),
        "%s %s %02X:%02X:%02X:%02X:%02X:%02X", ssid, security,
        static_cast<unsigned>(mac[0]), static_cast<unsigned>(mac[1]), static_cast<unsigned>(mac[2]),
        static_cast<unsigned>(mac[3]), static_cast<unsigned>(mac[4]), static_cast<unsigned>(mac[5]));
    return length > 0 && static_cast<size_t>(length) < sizeof(caption) ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

// network: Immutable canonical SSID and RSSI; sanitization is presentation-only.
// control: Owner-prepared row bounds and availability; receives its icon and caption.
// label: Retained display buffer, distinct from the complete selected SSID.
// signal: Secondary text line borrowing an immutable description of measured strength.
// selected: Whether the row shows a check for the access point chosen by the Wi-Fi controller.
// Exception: Returns the original text/layout error; invalid geometry is not clipped silently.
esp_err_t prepare_wifi_network_row(const LUNASHELL::WifiScanNetwork &network,
    CODY2D::CapsuleControl &control, char (&label)[34], CODY2D::TextLine &signal, bool selected)
{
    char printable[33]{};
    size_t length = 0;
    while (length < sizeof(network.ssid) - 1U && network.ssid[length] != '\0') {
        const auto character = static_cast<unsigned char>(network.ssid[length]);
        printable[length] = character >= 32U && character <= 126U ? static_cast<char>(character) : '?';
        ++length;
    }
    if (length == 0) std::memcpy(printable, "Hidden", sizeof("Hidden"));
    FlatMenuRow::prepare_icon(control, selected ? CODY2D::ActionIcon::Check : CODY2D::ActionIcon::Wifi,
        selected ? Theme::secondary_bright : Theme::secondary_default);
    const auto error = FlatMenuRow::prepare_title(control, Typography::system(), printable, label, sizeof(label), true);
    if (error != ESP_OK) return error;
    static constexpr const char *signal_labels[]{"Signal unknown", "Weak signal", "Fair signal", "Strong signal"};
    const char *description = signal_labels[wifi_signal_bars(network.rssi)];
    return FlatMenuRow::prepare_detail(control, Typography::secondary(), description, Theme::text_detail, signal);
}

} // namespace CODY
