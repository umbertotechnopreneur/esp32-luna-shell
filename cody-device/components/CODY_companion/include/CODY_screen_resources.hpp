#pragma once

#include "CODY2D.hpp"
#include "sdkconfig.h"

namespace CODY::ScreenText {

inline constexpr char kBatteryLevel[] = "Battery %u%%";
inline constexpr char kBatteryPlugIn[] = "Please plug me in";
inline constexpr char kBatteryChargingThanks[] = "Thanks! Recharging.";

inline constexpr char kActivity[] = "Activity";
inline constexpr char kCodex[] = "Codex";
inline constexpr char kCodyNow[] = "Cody now";
inline constexpr char kActivityDetails[] = "View details";
inline constexpr char kBuildingCody[] = "Building Cody";
inline constexpr char kCodyBuildCommand[] = "device.ps1 build";
inline constexpr char kNotifications[] = "Notifications";
inline constexpr char kBackToSettings[] = "Back to settings";
inline constexpr char kCounterPinned[] = "Pinned: double-tap to unpin";
inline constexpr char kCounterUnpinned[] = "Unpinned";
inline constexpr char kCounterPinSaveFailed[] = "Could not save page pin";
inline constexpr char kSoundsLabel[] = "Sounds";
inline constexpr char kVoiceTestEnableSounds[] = "Turn on Sounds to test";
inline constexpr char kVoiceTestSoundsUnknown[] = "Sounds setting unavailable";
inline constexpr char kVoiceTestUnavailable[] = "Voice test unavailable here";
inline constexpr char kWifiNetworks[] = "Wi-Fi networks";
inline constexpr char kWifiPassword[] = "Wi-Fi password";
inline constexpr char kOpenNetwork[] = "Open network";
inline constexpr char kConnecting[] = "Connecting";
inline constexpr char kConnect[] = "Connect";
inline constexpr char kEnterPassword[] = "Enter password";
inline constexpr char kShowNetworks[] = "Show networks";
inline constexpr char kScanForNetworks[] = "Scan for networks";
inline constexpr char kSelectWifiNetwork[] = "Select a network";
inline constexpr char kNearbyWifiNetworks[] = "Nearby networks";
inline constexpr char kOpenWifiHelp[] = "No password required";
inline constexpr char kUnsecuredNetwork[] = "Unsecured network";
inline constexpr char kCodexConnectionLost[] = "Connection lost";
inline constexpr char kCodexReconnectHint[] = "Open Codex on your PC";
inline constexpr char kWifiDisconnected[] = "Wi-Fi disconnected";
inline constexpr char kWifiRecoveryHint[] = "Use Cody offline";
inline constexpr char kWifiReconnecting[] = "Wi-Fi reconnecting";
inline constexpr char kWifiReconnectingHint[] = "Waiting for Wi-Fi";
inline constexpr char kWifiStatusUnavailable[] = "Can't check Wi-Fi";
inline constexpr char kTryAgain[] = "Try again";

} // namespace CODY::ScreenText

namespace CODY::ScreenLayout {

inline constexpr CODY2D::Rect kCounterPinIcon{318, 38, 20, 24};

inline constexpr uint16_t kConnectionRecoveryCaptionTop = 300;

namespace CodyNow {
inline constexpr CODY2D::Rect kTitle{73, 77, 320, 44};
inline constexpr CODY2D::Rect kPortrait{145, 153, 176, 176};
inline constexpr CODY2D::Rect kPreviewPortrait{165, 154, 136, 136};
inline constexpr CODY2D::Rect kStatus{79, 330, 308, 25};
inline constexpr CODY2D::Rect kAction{91, 356, 284, 22};
inline constexpr CODY2D::Rect kDetails{116, 378, 234, 36};
inline constexpr CODY2D::Rect kImageStatus{79, 291, 308, 25};
inline constexpr uint16_t kThumbnailSize = 56;
inline constexpr uint16_t kThumbnailTop = 323;
inline constexpr uint16_t kThumbnailGap = 8;
} // namespace CodyNow

namespace BatteryNotice {

inline constexpr CODY2D::Rect kPanel{105, 320, 256, 98};
inline constexpr CODY2D::Rect kPanelPortrait{110, 327, 84, 84};
inline constexpr CODY2D::Rect kPanelLevel{194, 344, 160, 28};
inline constexpr CODY2D::Rect kPanelHint{194, 373, 160, 22};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
inline constexpr CODY2D::Rect kHomeArea{73, 73, 320, 280};
inline constexpr CODY2D::Rect kHomePortrait{125, 90, 216, 216};
inline constexpr CODY2D::Rect kHomeLevel{103, 307, 260, 21};
inline constexpr CODY2D::Rect kHomeHint{103, 329, 260, 21};
#else
inline constexpr CODY2D::Rect kHomeArea{73, 73, 320, 320};
inline constexpr CODY2D::Rect kHomePortrait{105, 75, 256, 256};
inline constexpr CODY2D::Rect kHomeLevel{103, 331, 260, 28};
inline constexpr CODY2D::Rect kHomeHint{103, 361, 260, 22};
#endif

} // namespace BatteryNotice

inline constexpr uint16_t kMenuRowLeft = 93;
inline constexpr uint16_t kMenuRowWidth = 280;

namespace BootMenu {

inline constexpr CODY2D::Rect kSettings{153, 103, 160, 97};
inline constexpr CODY2D::Rect kStandaloneSettings{74, 103, 151, 97};
inline constexpr CODY2D::Rect kWifi{241, 103, 151, 97};
inline constexpr CODY2D::Rect kNotifications{74, 200, 151, 97};
inline constexpr CODY2D::Rect kCounters{241, 200, 151, 97};
inline constexpr CODY2D::Rect kAbout{74, 297, 151, 97};
inline constexpr CODY2D::Rect kCodex{241, 297, 151, 97};

} // namespace BootMenu

namespace Wifi {

inline constexpr uint8_t kRowsPerPage = 3;
inline constexpr uint16_t kNetworkRowStep = 56;
inline constexpr uint16_t kRowCornerRadius = 14;
inline constexpr uint16_t kPageMarksY = 320;

inline constexpr CODY2D::Rect kHeading{83, 75, 300, 25};
inline constexpr CODY2D::Rect kFirstNetworkRow{kMenuRowLeft, 145, kMenuRowWidth, 52};
inline constexpr CODY2D::Rect kShowNetworks{kMenuRowLeft, 290, kMenuRowWidth, 46};
inline constexpr CODY2D::Rect kScan{kMenuRowLeft, 342, kMenuRowWidth, 48};
inline constexpr CODY2D::Rect kSelectedScan{127, 380, 212, 44};
inline constexpr CODY2D::Rect kSelectionAction{109, 326, 248, 48};
inline constexpr CODY2D::Rect kOpenConfirmation{103, 260, 260, 51};
inline constexpr CODY2D::Rect kPagingGesture{73, kFirstNetworkRow.y, 320, 153};
inline constexpr CODY2D::Rect kContent{73, 73, 320, 317};

// index: Zero-based row position on the current Wi-Fi list page.
constexpr CODY2D::Rect network_row(unsigned index)
{
    auto row = kFirstNetworkRow;
    row.y = static_cast<uint16_t>(row.y + index * kNetworkRowStep);
    return row;
}

} // namespace Wifi
} // namespace CODY::ScreenLayout
