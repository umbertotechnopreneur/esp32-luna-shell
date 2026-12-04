> **File name** `navigation.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\navigation.md`<br>
> **Path relative to the repository root** `docs/cody/navigation.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Getting around Cody

**VibeWare · Cody Companion**

**Author:** Umberto Giacobbi · **Created:** 2026-10-11 · **Updated:** 2026-12-04 · **Revision:** 1.5

## Open the menu and move around

| To… | Do this |
| --- | --- |
| Open Settings, Notifications, Counters, About or Codex | Press **BOOT** once, then tap the item. |
| Go to the previous page | Tap the blue and lavender arrow on the left edge. It stays visible while you can go back. |
| See another page in a group | Tap the right arrow when it appears, or swipe sideways. Dots show your position in groups that have them. |
| Return Home | Swipe down from the top edge. Finish or cancel any active pairing first. |
| See the controls again | Tap the screen once after they fade. |
| Sleep or wake Cody | Press **PWR** once. Hold it for three seconds to request power off. |

The standard build also opens Settings when you hold **BOOT** for two seconds. Builds with voice input use that hold for voice instead.

## Connect Wi-Fi and your PC

1. On a new Cody, follow **Welcome** to set up Wi-Fi, or choose **Later** to use Cody offline. To connect later, press **BOOT** and choose **Settings** → **Connections**.
2. Choose **Wi-Fi**. On **Set up Wi-Fi**, tap **Choose a network** and select the network name. For a protected network, tap **Enter password**, type the password and tap **Connect**. For an open network, tap **Connect** to open the confirmation. **Scan for networks** refreshes the list. To use your phone, tap **Use Bluetooth**, choose your phone type and follow the prompts. Scan the pairing QR inside the Espressif app.
3. To receive updates from Codex, connect the PC and Cody to the same local network. Under **Connections**, choose **Codex** and use the code shown on Cody to pair with the PC plugin. Wait for confirmation before leaving the pairing flow. [PC pairing instructions](../../cody-desktop/plugins/cody-codex-plugin/README.md#pair-or-retain-cody)

If **Connection failed** says **Connect Wi-Fi first**, tap **Try again** to open Wi-Fi setup. You can also tap the left arrow to return to the choice you came from.

When Wi-Fi drops during an established connection on the mascot Home,
**Wi-Fi disconnected** offers **Choose a network** to scan right away. Back
from the network list returns to the message. Back again returns to Home.
If Wi-Fi stays available and the PC stops responding, Cody shows
**Connection lost**. Open Codex on the PC and tap **Try again** to reuse the
saved pairing. The left arrow returns to Home while offline.

On the password keypad, tap a letter once to enter it. The field shows each
character as you type and scrolls to keep the newest characters visible.
The alphabet has two pages, **a–m** and **n–z**. Use the page arrow to switch
between them. You can also switch case, enter numbers, or open the symbols
pages for punctuation and spaces. Use the delete key to correct the last
character. **Connect** uses the password. **Back** discards the draft and
returns to the network list.

```mermaid
flowchart LR
    Origin["Tour or Connections"] -->|Link the PC while offline| Error["Connection failed"]
    Error -->|Left arrow| Origin
    Error -->|Try again while offline| WiFi["Set up Wi-Fi"]
    WiFi -->|Left arrow| Error
    WiFi -->|Network connected| PC["Continue connecting to Codex"]
    Error -->|Try again after Wi-Fi returns| PC
```

On an app-download or Bluetooth setup QR, tap the left arrow or swipe right to go back. Leaving the Bluetooth pairing QR closes that pairing attempt. Tapping the code briefly shows status. In the tour, tap the project QR to reveal the forward arrow. In **About**, the project QR opens Cody’s GitHub repository on your phone.

Cody remembers the tour page once setup has been chosen. To see the tour again, open **Settings**, swipe to **Device & help** and choose **Replay tutorial**. **Back to settings** on the last page returns to **Device & help**.

## Read a notification or answer a question

Press **BOOT** and open **Notifications**. Tap a row to read the message. Its title identifies the event and the line below identifies the chat or source when available. Swipe vertically or tap the text to read further.

Back from a detail opened in the list returns to that list position. Back from
**Notifications** returns to the screen that opened it, including the same
statistics page when you arrived from the dashboard.

- **Informational messages.** Choose **Mark as read** when you are finished. Going back leaves the message unread. Take any requested PC approval on the computer.
- **Questions.** Open the question, choose a reply and review the full answer. Tap **Send reply**, then wait for delivery confirmation. Going back before sending lets you choose a different answer.

Cody can show local messages while your PC is offline. Press **BOOT** → **Codex** to open the hub, including when **Counter mode** is on. **Cody now** shows the followed chat and the current Codex activity. **View details** opens the turn, including the available command. Back returns to Cody now and then to the hub. Choose **Chats** to browse chats, **Active tools** for simultaneous calls, or **Notifications** for questions and updates. Saving a chat bookmarks it on Cody. Closing BOOT returns to the page you were viewing.

In **Counters**, tap the right arrow or swipe to advance through the available pages. **Weekly limit reset** shows when your weekly allowance renews.

Double-tap the center of a Counter page to pin it. The confirmation tells you
how to unpin it with another double tap. Swipe stays on the pinned page.
The arrows and the BOOT menu still let you open other pages. Opening
**Counters** again brings you back to your pin.

Under **Codex** → **Statistics**, **Credits** presents the remaining balance
and any reported reset vouchers. The percentage and its light strip need an
explicit reference total for that balance. Studio can supply a reference in
a labeled synthetic case.

## Dashboard and Options

Press **BOOT** → **Settings** to open **Preferences**. Swipe through the three pages,
or tap the right arrow to advance when it is visible.

| Page | What you can do |
| --- | --- |
| **Preferences** | Connect to a network or PC, change the display and sounds, or choose a character theme under **Cody**. |
| **Device & help** | Replay the tutorial, open About, restart the device or request a factory reset. |
| **Extras** | View third-party credits and look up model prices. |

In **Model prices**, tap the right arrow or swipe left when another page is
available. Swipe right for the previous list page. Back from a model returns to
the same list page. Back from the list returns to **Extras**. The detail shows
separate input and output prices in USD per million tokens.

Under **Behavior**, swipe to **Wake & idle** to set what appears after a pause. On **Alerts & voice**, choose **Quiet hours** to set a period of silence or **Read aloud** for voice settings supported by your build.
On **Read aloud**, turn on **Sounds** before tapping **Test voice**.

In **About**, use the right arrow to go through **System**, **Memory**, **Firmware**, **VibeWare** and the project QR. The last page has a left arrow to go back. On **System**, Back returns to the BOOT menu or **Device & help**, depending on where you opened About.

## Check the battery

The battery icon and perimeter show the latest available level. At 50% you
can keep reading or handling a notification. When the battery is low, Cody asks
you to plug it in. A short reaction confirms that charging has started. The
current Home or Counter page stays in place.

## Recover a connection or restart

When Cody shows Wi-Fi connected but the PC is missing, check that the paired PC is on the same network and its plugin is running. A saved PC can reconnect when it becomes available. Re-pair when you want to replace the association.

**Restart device** keeps saved settings. **Factory reset** asks you to confirm before clearing Cody's saved setup and preferences. Forgetting a PC on Cody leaves the PC's own record in place.

For build-specific details, see [notifications](notifications.md), [voice input](runtime.md#one-way-voice-input-source-increment) and the [screen catalog](screen-catalog.md).

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `navigation.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\navigation.md`<br>
> **Path relative to the repository root** `docs/cody/navigation.md`
