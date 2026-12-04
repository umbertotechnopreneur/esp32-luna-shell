> **File name** `navigation.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\navigation.md`<br>
> **Path relative to the repository root** `docs/cody/navigation.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Getting around Cody

**VibeWare · Cody Companion**

**Author:** Umberto Giacobbi · **Created:** 2026-10-11 · **Updated:** 2026-12-04 · **Revision:** 1.6

Press **BOOT** once to open the menu. From there you can [connect Cody to Wi-Fi
and Codex](#connect-wi-fi-and-your-pc), [read your notifications](#read-a-notification-or-answer-a-question)
or [check usage and credits](#codex-and-counters).

## Open the menu and move around

| To… | Do this |
| --- | --- |
| Open Settings, Notifications, Counters, About or Codex | Press **BOOT** once, then tap the item. |
| Go back | Tap the left arrow when it is visible. |
| Browse pages | Tap the right arrow or swipe sideways. When shown, the dots mark your current page. |
| Return Home | Swipe down from the top edge. Finish or cancel any active pairing first. |
| See the status icons again | Touch the screen or gently move Cody. The battery, Wi-Fi and Codex icons fade back in. After ten seconds without either interaction, they fade out. |
| Sleep or wake Cody | Press **PWR** once. Hold it for three seconds to request power off. |

The standard build also opens Settings when you hold **BOOT** for two seconds. Builds with voice input use that hold for voice instead.

## Connect Wi-Fi and your PC

### Join a Wi-Fi network

1. Follow **Welcome** on a new Cody, or open **BOOT → Settings → Connections**.
   Choose **Later** during Welcome to continue offline.
2. Open **Wi-Fi**, choose **Choose a network** and select yours. Use **Scan for networks**
   if the one you need is missing.
3. For a protected network, choose **Enter password** and type it. Tap **Connect**.
   For an open network, **Connect** opens the confirmation.

The password field shows what you type and scrolls as needed. Use the arrow to
switch between **a–m** and **n–z**. The keypad also has capitals, numbers,
punctuation, spaces and a delete key. **Back** discards the password draft.

### Link your PC

1. Connect Cody and your PC to the same local network and open Codex.
2. On Cody, open **Settings → Connections → Codex**.
3. Use the on-screen code to [pair with the Codex plugin](../../cody-desktop/plugins/cody-codex-plugin/README.md#pair-or-retain-cody).
   Wait for pairing confirmation before leaving the screen.

During first-time setup, **Connect Codex** starts pairing and **Not now** finishes the tour without pairing.
If Cody is already connected, it goes straight to the last page. Tap **Continue** to open Home.

### Set up with your phone or replay the tour

For phone setup, choose **Use Bluetooth**, select your phone type and scan the
pairing code in the Espressif app. On setup QR pages, use the left arrow or swipe
right to go back. Leaving the Bluetooth QR ends that attempt. Tapping the QR
briefly shows status. In the tour, tap the project QR to reveal the forward arrow.
In **About**, the project QR opens Cody’s GitHub repository on your phone.

Cody remembers its place in the tour. To replay it, choose **Settings → Device
& help → Replay tutorial**. **Back to settings** on the last page returns to
**Device & help**.

## Read a notification or answer a question

An incoming question or event opens over the current screen. Cody finishes a
touch already in progress before opening it. The interrupted page keeps its
navigation state.

- **New question** shows an amber question mark, then opens the question and
  its choices automatically. Tap a choice to review it. Tap **Send reply** on
  the last review page. **Waiting for Codex** covers the delivery interval.
  **Delivered to Codex** appears after the recipient confirms the answer, then
  Cody returns to your page.
- An informational event shows its source and detail. Tap **Got it** to
  acknowledge it and return. An **Approval on PC** notice directs you to the
  computer for the permission decision.
- If another event arrives during a reply, finish the reply first. Cody shows
  the interrupted page before presenting the next event.

To revisit messages, press **BOOT**, open **Notifications** and tap a message.
Swipe up or tap the text to read more.

Back from a detail opened in the list returns to that list position. Back from
**Notifications** returns to the screen that opened it, including the same
statistics page when you arrived from the dashboard.

- **From history**, tap **Got it** to mark an unread message as read. **Back** returns to the list with its read state preserved. A local message already marked **Read** stays available in history.
- Going back from reply review lets you choose a different answer before sending.

Cody can show local messages while your PC is offline.

## Codex and Counters

| To… | Open… |
| --- | --- |
| See the followed chat or what Codex is doing | **BOOT → Codex → Cody now**. Tap **View details** to read the command on several lines. Long commands also scroll below Cody. |
| Read or follow one chat's events | **BOOT → Notifications** or **Codex → Chats**. Tap a chat to inspect its activity, then **Follow** to keep it selected on Cody. |
| Reopen the followed feed or change chat | Open **BOOT → Notifications**. From the activity page, Back opens the picker. **Other notices** opens the notification inbox. |
| See tools running together | **Codex → Active tools**. |
| Find questions or updates from Codex | **Codex → Notifications**. |
| See the weekly reset, context or model | **BOOT → Counters**. Swipe or use the right arrow to browse. |
| See your remaining credits and budget percentage | **BOOT → Counters**. Advance past **Model**. |
| See usage, token history, account details or reset vouchers | **BOOT → Counters**. Continue past the balance pages to the available statistics. Use **Credits** for vouchers. |

**Codex** is available from BOOT in Counter mode. Back from turn details
returns to **Cody now**, then to the Codex menu. Closing BOOT restores the page
you were viewing.

Double-tap the center of a Counter page to pin or unpin it. A pin holds the
page during a swipe. Arrows and BOOT still open other pages. Choose
**Counters** again to return to your pin.

**Context** counts tokens in the followed chat. **Weekly limit** shows the
allowance for your account. On **Model**, the Standard credit rate comes
from the Codex pricing catalog.

In **Counters**, **Remaining credits** follows **Model**. **Remaining credits
percentage** follows it when a positive budget is saved. The balance carries the age of its source observation. If the PC disconnects, **Last seen** keeps the previous balance visible. **Waiting for first balance** appears until the first value arrives. The percentage dots show how
much of the budget is left. Set or clear the budget under **Settings →
Preferences → Behavior**. Swipe to **Credits** and open **Credit budget**.
At zero, **Remaining credits** is the last page in **Counters**.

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

| What Cody says | What to do |
| --- | --- |
| **Connection failed → Connect Wi-Fi first** | Tap **Try again** to open Wi-Fi setup. The left arrow returns to the previous choice. |
| **Wi-Fi disconnected** on Home | Tap **Choose a network** to scan. Back from the list returns to the message. Back again returns to Home. |
| **Connection lost** while Wi-Fi is still connected | Open Codex with the plugin running on the same network. Tap **Try again** to use the saved pairing. Back returns to Home while offline. |

A saved PC can reconnect when it becomes available. Pair again to replace it.

```mermaid
flowchart LR
    Origin["Tour or Connections"] -->|Link the PC while offline| Error["Connection failed"]
    Error -->|Left arrow| Origin
    Error -->|Try again while offline| WiFi["Set up Wi-Fi"]
    WiFi -->|Left arrow| Error
    WiFi -->|Network connected| PC["Continue connecting to Codex"]
    Error -->|Try again after Wi-Fi returns| PC
```

**Restart device** keeps saved settings. **Factory reset** asks you to confirm before clearing Cody's saved setup and preferences. Forgetting a PC on Cody leaves the PC's own record in place.

For build-specific details, see [notifications](notifications.md), [voice input](runtime.md#one-way-voice-input-source-increment) and the [screen catalog](screen-catalog.md).

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `navigation.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\navigation.md`<br>
> **Path relative to the repository root** `docs/cody/navigation.md`
