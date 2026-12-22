> **File name** `layout.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\docs\cody\layout.md`<br>
> **Path relative to the repository root** `docs/cody/layout.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Cody screen layout

**VibeWare · Cody Companion**

**Author:** Umberto Giacobbi · **Created:** 2026-10-11 · **Updated:** 2026-12-15 · **Revision:** 1.12

Use the [Cody design system](design-system.md) for the shared palette,
typography, menu and navigation conventions.

Native `CODY2D` layout consumes the board's
[geometry](../bsp/boards/waveshare-esp32s3-touch-amoled-1.75/display-geometry.md).
The repository contract is in [AGENTS.md](../../AGENTS.md). These coordinates
describe the current 466 x 466 adapter; they are not requirements of every future board.

## Content, actions and Back

Software standby blanks the display while the UI model retains the current
route. Logical placement, clipping and wake use the selected orientation.

The Companion onboarding guide places the animated Muse at (153,113), with a 160 x 160
viewport on the dark canvas. A fixed multicolor perimeter, violet titles and
cyan accents give the first-run, guide, waiting and character-led failure views
a shared visual language. The perimeter is decorative, not a progress measure;
the battery and quota rings do not overlap it. QR screens retain their quiet
zone and reveal perimeter chrome only with the existing temporary reveal.
Its compact instructions begin at y=277; the
optional Skip tour action and page marks keep their lower positions. The final
page offers Replay tutorial and a separate exit. Continue completes first-run
setup. Back to settings returns a replay to Device & help. Voice-input
builds describe the BOOT hold as voice input, and other builds describe Settings.
During a pending local Wi-Fi scan or connection, a smaller animated Muse replaces
the scan hourglass. A compact Muse is also shown during admitted Bluetooth work
without a visible QR and on the Wi-Fi/Bluetooth
failure and Codex retry pages. Particles follow the existing character style only
while an operation is pending; error poses have no particles. QR and pairing-code
areas remain unobstructed. Physical legibility and touch behavior remain to be
verified.

Recoverable failures share the dark canvas and the live Muse error pose after
setup as well as during first run. Settings save, restart, reset and time-sync
failures retain their original error code and supported retry/confirmation
routes. Voice synthesis, voice delivery, missing QR, unavailable statistics and
power-off failures use the same character language. No new recovery capability
is implied by the artwork; voice delivery failures still return on their owner timer.
The main failure viewport is 104 x 104 at (181,130); service/voice messages use
(181,134), with captions below y=250. Connection-choice guidance uses an 80 x 80
viewport above its y=223 caption on the Codex choice screen. Wi-Fi setup and offline recovery use 192 x 192 portraits, enlarging each source pixel to a 3 x 3 block. Errors have no particles. The existing Sweat manga overlay and its matching
sound cue are requested on entry to a failure presentation, subject to audio
and quiet-hour policy, never on repaint.

On Standalone, press **BOOT** and choose **Wi-Fi**. Select **Choose a network**
for local entry or **Use Bluetooth** for phone setup. BOOT closes the password
keyboard. The local connection screen tracks the selected access point for up
to 20 seconds. Muse thinks while the station joins and waits for an address.

| Station event | Display and action |
| --- | --- |
| Protected network rejects authentication | **Login failed** with **Check your password**. Tap **Re-enter password** to open an empty keyboard for the same scan selection, or **Show networks** to choose another network. |
| Security handshake times out | **Login timed out**. Check the signal or password. The same two actions remain available while the selection is current. |
| Associated without a lease | **Waiting for IP address**. If the deadline expires here, Cody reports **No IP address received**. |
| Valid IP | Muse celebrates above the IP and the time status. **Continue** works throughout synchronization. |

Failure pages hide the list and its touch targets. If a new scan replaces
the selected network, choose it again before entering a password. Standalone
uses a 144 x 144 Muse on the local failure page and a 180 x 180 Muse on the
connected page. The IP and clock lines occupy y=299–322 and y=323–346.
**Time synced** requires a confirmed network sample for this association.
After 30 seconds without a reply, **Time sync delayed** leaves the service
running. A failed sample leaves Wi-Fi connected, and **Auto time off** respects
the setting under **Settings > Cody > Time**.

The saved-setup Connecting/Reconnecting scene has its centered title at y=82,
phase caption at y=130 and optional offline hint at y=158. Cody's existing
192 x 192 avatar occupies (137,190); Use offline uses the separate footer
(123,390,220,44). Captions update from real connection phases, and the avatar
animates while the single 30-second connection window remains active. The
scene takes priority over retained Home/Counters presentation and cannot enter
the screensaver during that window. Its footer becomes interactive after the
title reveal, using the same rectangle for drawing and hit testing.

Use the central [73,393) square as a baseline. Expand into the circle only with
local-chord admission of artwork, controls and complete hit bounds. Keep QR
quiet zones intact. Scene content and lower actions have separate rectangles.

The shared navigation control occupies (10,203) for Back and (396,203) for
Next. Both use a circular 60 x 60 touch target and a narrower vertical capsule
with a mint-to-ice-blue fill and a centered dark chevron. Keep the full touch
targets separate from central content and footer actions. Show Back when the
current page admits a return and Next when it offers a forward step. Back
remains available after the status icons fade. On QR pages the navigation
target fits outside the quiet zone.

Ordinary actions use text without a filled background or border and retain
their full touch bounds. The recovery action on **Connection failed** has a
filled button. **Try again** opens Wi-Fi setup when the network is missing.
Existing action icons precede their captions. Device-first pairing uses outline
glyphs to identify the Wi-Fi, QR and Bluetooth actions. The Connections page
uses the Options heading position, a short instruction, and two standalone
glyphs side by side. Codex has a violet link and Wi-Fi has a mint signal icon.
The labels and their PC link and Join network hints share the glyphs' touch
areas. The lateral chevron handles Back. Complete controls appear after the
title and main body lines, with touch admitted at the same time. Captions have
no typewriter timing or character audio.

| Control | Logical rectangle |
| --- | --- |
| Two action targets | (73,260,154,104) and (239,260,154,104) |
| Saved PC management | Three standalone 36-pixel icons. Keep and Forget have 90 x 90 touch areas at x=83 and x=293. Pair again has a 104 x 90 area at x=181. All three start at y=302. |
| Connections actions | 54-pixel glyphs at (148,219) and (318,219), with 140 × 158 touch areas |
| Check relay, when configured | Text-only footer at (123,376,220,42). The latest check replaces the Connections hint at y=136. |
| Options and category rows | Up to four rows at x=93, width 280, height 56, y=130/188/246/304. Destinations and settings use flat rows with semantic icons and separators. |
| BOOT quick menu | Five separate icon-and-label targets for Settings, Notifications, Counters, About and Codex. About and Codex share the bottom row. |
| Options menu | Swipe between pages or tap the right chevron to advance. Page marks show the current position. |
| Restart / factory reset confirmation | Cancel at (93,250,280,56), confirmation at (93,310,280,56); both use icon-and-separator rows |
| Ordinary single action | (113,352,240,72) |
| Numbered reply / pending-question rows | (73,256,320,60) and (73,328,320,60) |
| Question-list hint | (99,394,268,25), separate from the wide content slot |

The outer corners of each control fit within the circular chord at its row.
Coverage is clipped to the rounded control; complete hit bounds remain admitted.

Settings opens on Preferences. The following pages are Device & help and Extras, with three
page marks below the rows. Each page centers its title above the first row.
The right chevron advances through those pages and is absent on Extras.
Section headings use a distinctive pixel font;
long destination labels are ellipsized on one line. Destinations and settings share
flat icon-and-divider rows. Behavior and Display show the canonical setting
value on the second line. Actions such as About, Replay intro, Read aloud
and Retry use the same rows. Restart and factory reset retain separate confirmation
screens; their choices are admitted only after a complete released touch.
Other known multipage views use the same page marks; the dashboard uses compact
marks below its content. Cursor-based views do not invent an unknown page count.

**Preferences > Display**, swipe to the next page, then **Replay intro** schedules Cody's birth
introduction for the next restart. A confirmed write changes the row to
**Next restart**. This action preserves settings and pairing, and does not
restart the device. A failed write is shown with an explicit retry action.

After confirming a local restart, **Restarting...** and **Please wait** share the
display's horizontal center above a 192 x 192 Cody at (137,190). The existing
Muse farewell holds its waving phase while the local restart waits 1.5 seconds
before execution. The terminal page reuses the Wi-Fi mascot buffer on the
display owner, adds no second avatar allocation, and offers no touch actions.
Physical presentation and timing remain to be verified.

A failed background intro/setup save leaves the controls active and uses the
shared status caption at [80,65,386,72) for `Settings not saved: retrying`. The
caption remains until confirmed recovery and has no hit target. A first-boot
music persistence failure instead shows `Boot sound settings not saved`; that
boot stays silent. These captions do not cover a QR quiet zone or boot artwork.

Under **Preferences > Behavior**, swipe to **Alerts & voice**. **Quiet hours** controls
the saved quiet-hours switch, start and end in local wall time. Selecting an
endpoint opens an editor. The Hour and Minute rows each show their own value
between a minus and a plus. Tap either half of a row to change that value.
The **Save time** row shows the complete time that will be saved. Minutes have
one-minute precision and a window may cross midnight. While enabled, start and
end must differ; equal saved values can be edited while disabled but cannot be
enabled. Existing timezone and the other endpoint are preserved. The **Alarms**
page shows the weekly allowance levels that trigger an enabled alert.

Saved PC uses a link glyph above the title, an explicit PC-name-unavailable
caption, and the canonical configured Wi-Fi name. The current link projection has no
human-readable PC name. Printable SSIDs occupy up to two complete rows; stale,
missing or unsupported names are explicit. **Keep**, **Pair again** and **Forget**
use three standalone icons with captions below. The separate **Forget this PC?**
screen explains that the Wi-Fi settings are kept before presenting **Keep** and
**Forget**. **Forgetting PC** and **PC forgotten** distinguish work in progress
from completed removal.
The network label does not infer persistent storage from configured credentials.

An amber heading marks a question that needs attention. The notice names the
question and offers Open question, or Open questions when more than one is
pending. The choice view keeps the question and its source context above the
rows. Reply rows contain one numbered line, with at most two visible rows. A vertical
swipe opens the page containing the third reply. Long row captions show an
explicit ellipsis; the tap opens their complete canonical label and description,
without sending anything. Review uses an unframed, read-only area at
(73,191,320,134) with five 26-pixel-spaced lines at y=196..300.
Swipe moves between pages. A tap in the panel advances a page and returns
to the first page after the last. The last page alone shows the separate
`Send reply` action at (113,352,240,72). Scrolling never
replays text audio. Orientation, source changes and hidden controls cancel
uncompleted gestures.

The pending-question view shows the owner's pending count and up to two
canonical question titles. Selecting
another request asks the event owner for that source and shows `Opening question...`
until its actual event arrives. The retained question can reopen immediately;
neither selection nor Back answers or dismisses a request. Opaque request IDs
remain internal. Queue counts and entries come from the authenticated owner.

`Reply on its way` retains the question and transport status above a single
read-only `Confirming delivery` line at y=320. While online and without a reported
delivery error, that line breathes in electric blue on a 1.6-second cycle. The
firmware animation uses pausable scene time and 50 ms color steps; it changes
neither the recipient acknowledgement requirement nor the request deadline.
Offline/error states retain a steady muted indicator, with any actual error at
y=354. The indicator has no touch target, typewriter cadence or character audio.
Firmware and Studio use the same native color policy. Device-first presents a
complete frame; the legacy Studio inspector retains its animated reveal.

## Notifications and Activity

Notifications is the connected dashboard's starting page. Its authenticated
PC inbox retains pending questions and unread informational events: ready replies,
PC approval notices, pull requests, checks and generic notices. Questions retain
their original answer and delivery lifecycle. Other events remain unread until
the owner explicitly marks the exact event as read; showing a cue, opening its
detail, going Back or confirming speech transport does not read it.

The same list also includes local notifications. Local records are kept in a separate 32-record RAM history, newest
first, before the PC inbox rows. Reading a local record changes its read flag
without removing it. Overflow evicts the oldest local record and increments
the visible dropped count; a device restart clears this local history. Local
records remain accessible without a PC. Remote unread retention belongs to the
broker and does not inherit these local eviction or restart semantics.

The list shows three flat 78-pixel rows in (73,155,320,234), with a typed icon,
a larger event title and a smaller source or originating-chat caption. Both text rows use
pixel-measured `...` when they exceed their bounds. A vertical swipe moves one
row; tapping a row requests its exact event, without guessing from its caption
or the currently followed chat. Stale retained rows are muted and identified as
saved; source errors remain visible, and unavailable rows cannot be opened.
Back from a list detail restores the retained list position. Back from the
inbox restores its opening screen and page.
The Notifications title stays centered above the list and its status. When both
sources confirm an empty inbox, Cody appears in full above **You're all caught up**. Incomplete data and action
failures keep their status visible. There is no divider above an empty list.

List selection and incoming events use one shared detail projection. It shows
the complete admitted originating title first, then the distinct body, project,
optional speech status, transport state and check failures when provided.
The five-line read-only area is (73,191,320,134), with rows at y=196..300.
Swipe vertically to page; a tap in that area advances and wraps to page one.
Long origins remain complete across pages; IDs never become captions. Missing
origin titles are explicit. Speech failures never replace the originating title.
`Reply ready` means a reply is available, not that the task or its checks passed.

Questions offer `Choose a reply`. A tap on a numbered choice opens its full
answer and explanation. **Send reply** submits the reviewed choice. Once the
recipient confirms delivery, **Delivered to Codex** shows the selected answer
and the original question. Other pending notices offer `Mark as
read` in the separate action slot (113,352,240,72). Read dismissal requires the
authenticated owner's confirmation. Back leaves a detail unread. Native PC
permissions still require a decision on the computer; reading their notification
does not grant permission. Offline details retain their source and show their
actual unavailable/error state, with remote actions disabled. Local details use
the same read-only paging and explicit read language without requiring a PC;
an evicted selected record is identified instead of being replaced. Terminal question
outcomes retain their expired, cancelled, rejected or unconfirmed captions.

Optional character reactions are short cues for retained events. An eligible
cue shows the event title above the animated character and a brief origin on a
readable card layered over its lower edge. **Tap Cody to read** appears just
below the card. A single tap opens the detail for the same retained event.
For a PC notice with an authenticated severity, Cody uses a distinct information,
warning or critical pose and motion; a missing severity is never inferred from
the message. The selected PC notice detail keeps the title at y=72, a 96 x 96
animated portrait beneath it, and the first line of the opaque text panel
at y=196. Existing
paging, Back and explicit Mark as read controls retain their original behavior.
The animation itself never creates or reads a notification. If another screen
temporarily prevents a cue, the UI does not consume it merely for being
ineligible. The unread event remains recoverable through Notifications.

Swipe left on Notifications for Activity, and right for statistics. Swipe
horizontally between statistics pages; swipe right from the first page to
return to Notifications. Activity keeps its lateral Back control, followed-chat
heading and one current activity row: the existing semantic glyph plus a short
label, with pixel-measured `...` instead of a scrolling tool description.
Long shell commands use the lower part of Activity and wrap across measured
lines beneath the terminal glyph.
Shell, Web search and Editing retain their glyphs; other observed tools use the
shared generic tool glyph. Compaction retains its separate icon and measured
elapsed time. An active observed tool takes precedence over progress text until
it returns; completed calls are not retained as active or assigned an inferred
outcome. Missing data leaves an explicit state on the selected screen instead
of automatically switching to statistics. A hosted web search without a native
hook remains unavailable. Native route and screen IDs are preserved.

These changes are implemented in source; build, integration, simulator and
physical acceptance remain pending.

## Setup and QR

The mascot Home does not automatically show Wi-Fi or pairing prompts. A tap
interacts with Cody and reveals the status layer. Press BOOT once, open Settings and
choose **Connections** to reach the Wi-Fi and Bluetooth setup journey.

Both **Connections > Wi-Fi** and offline recovery open **Set up Wi-Fi**. The Bluetooth device name appears below the heading. **Use Bluetooth** opens **Bluetooth setup**. Choose a phone type for the app-download QR and tap **Back** to return. When the app is ready, tap **Next** on **Bluetooth setup** to start pairing and show its session QR. **Choose a network** starts a scan. After a network is selected, the filled footer action opens the password keyboard (**Enter password**) or the open-network confirmation (**Connect**).
Back from the list returns to this choice, and Back from the choice returns to
the route from which setup was opened. QR screens reserve the largest fitting
tile, with four quiet modules and integer module scaling. The left arrow sits
outside the tile. A tap on the code reveals status and perimeter temporarily.
The arrow or a right swipe returns to the previous screen after any owned
pairing session finishes cancelling. Status reappears on touch or measured motion.
The compact status shows battery fill, Wi-Fi strength and current Codex app presence. When Counter mode is off, Cody remains full-size on Home;
when enabled, Counter mode presents its three data pages instead.

The offline recovery entry uses this same menu and preserves both the Bluetooth
and local network setup paths. The dark canvas, amber offline glyph and
background-free actions carry across the Wi-Fi setup journey.
Both QR screens keep their white area within the square code tile.

If Wi-Fi drops on the mascot Home during an active Codex connection,
**Wi-Fi disconnected** keeps Cody at the center and offers **Choose a network**.
This action opens the network scan directly. Back returns from the list to
the disconnect message and then to Home. If Wi-Fi remains available,
**Connection lost** offers **Try again** to resume the saved PC pairing.

| Screen | Artwork/content |
| --- | --- |
| 04 | Amber offline glyph above Not connected at y=180, Previous Wi-Fi and up to two rows for the saved name, and Tap to pair at (113,352,240,72) |
| 05 | Set up Wi-Fi, with the observed Bluetooth name below the title and a 192 x 192 Cody portrait at (137,106). Use Bluetooth and Choose a network sit below the character. The Bluetooth setup subpage asks the user to choose their phone type. |
| 06 | Title and installation QR in a 288 x 288 tile at (89,128); swipe right to return to the guide |
| 07 | Title and session QR in the same 288 x 288 tile while ReadyToScan; swipe right closes the owned session and returns |
| 09 / Wi-Fi result | Mint Wi-Fi glyph for a usable connection, amber offline glyph otherwise. Title at y=200, status detail at y=248, and up to two SSID rows from y=280. Continue at (113,352,240,72). |
| 10 / Options | Title at y=82, up to four compact rows, swipe paging, and Back to the opening route |
| 12 / Pair Codex | Title at y=88, link glyph at (205,148,56,56), and the six-character code at y=236 when ready |
| 14 / Waiting for PC | Cody looks to one side during discovery. The 192 x 192 portrait sits at (137,109), with the connection instructions and Later below. |
| 15 / Connected | When the paired PC confirms the same discovery attempt, Cody turns to face the reader, smiles, raises a hand and settles. After 1.5 seconds the setup guide or normal companion view resumes. |
| 42 / Wi-Fi offline | Title at y=67, a 192 x 192 Cody portrait at (137,73) and the instruction at y=250. The title reads Offline for an observed disconnect and Connection unavailable when the status cannot be read. Set up Wi-Fi and Later have separate touch areas. |

During passive reconnect, the 72-pixel signal glyph animates above Wi-Fi
connecting. Its lower rows light up in mint while the device waits for
association and an IP. Each station attempt can reopen the same animation.
Between attempts, the offline page shows the configured name even if the last
association failed. The waiting page has no touch action. A usable Wi-Fi
connection describes local network access. Codex link and relay availability
are independent.

Session QR storage supports version 10: at most 57 x 57 modules, 407 bytes.
Use integer modules and four white quiet modules. Payload/modules belong to the
current attempt; stale data cannot authorize presentation.
The guide starts pairing through its visible action; QR pages use a stationary
tap to reveal chrome and do not show subtitles or footer actions.
The Codex link glyph pulses during code preparation and while searching on a
usable LAN. The pulse repaints only its small display region. A ready code
stays visible above its instructions. A pairing error replaces the link with
an amber retry glyph and preserves the reported error.

## Companion panels, status and Debug

When Codex is the current source, Home uses four lower panels: Tokens,
Model & Context, Device, and Chat & Activity.
Their typed identities are Home (0), ModelContext (2), SessionLink (3), and
ChatActivity (4); the retired Activity identity (1) remains unavailable.
Panels rotate after at least eight visible seconds. Device and Chat extend their
dwell when needed to show complete metadata or the chat title, including readable
start/end holds. A short released tap advances
immediately and restarts that interval; a deliberate canonical-IMU shake returns
to the default token panel. The character remains at (233,122), scale 73, with
the state title at y=190 and the model row in (73,236), 320 x 28. Only the lower
panel changes; there is no full-screen Activity page, page counter or Back control.
Setup and questions retain their existing routes and action controls. Hidden
views, standby and current compaction pause automatic panel rotation.

Source selection requires fresh authenticated Codex MCP presence and a current
READY connection, even without an active chat. Otherwise Cody presents the local
companion. Account usage, LAN connectivity and app presence are independent
observations. The local MCP stops when its PC stops.

Local Home says `Here with you`. It keeps one calm panel
instead of rotating empty Codex measurements. A tap toggles that panel and Device;
a deliberate shake returns Home. Genuine source gaps remain explicit once, and
Device retains connection diagnostics. Local mode never replays the finite
Codex command footer. Returning devices resume Home during optional connection
failure, and an explicit Later choice completes first setup through the settings
owner. Setup and pending remote questions retain their routes.

The selected context-arc proposal
is implemented with native text and antialiased strokes. The dashboard damage
envelope is (40,268)-(426,393); actual ink follows the local circular chords,
not the entire enclosing rectangle. Tokens show a large Free value, secondary
Last and Window values; timer and IMU do not appear on this panel. The arc length
represents consumed context, growing from an empty track at zero usage to a full
arc at 100%; the Free value still reports remaining tokens. Both colors reflect actual
occupancy: white below 25%, cyan from 25% to below 65%, orange from 65% to below
85%, and red from 85% onward. Full context shows a complete red arc and a red zero
Free value. Active compaction retains its orange indeterminate
accent regardless of occupancy. Missing, stale, invalid and over-limit data
retain explicit states and never produce an invented percentage.
Unavailable context uses one descriptive row and no empty decorative arc.
A connected Codex without a selected chat shows `No active chat` instead of
repeating missing title, elapsed-time and activity fields.

The Device panel's IMU label prefers `Still` only when the acquisition owner's independent
stillness result is valid, successful and no older than 200 ms at its original
measurement timestamp. It remains available when the separate HAR classifier
rejects a cadence gap or reports a model error; those errors remain in the
canonical snapshot. Stale, future, invalid or moving observations remove `Still`
and retain the explicit HAR result or failure. `Still` means measured absence of
motion; it does not identify Sitting, Standing or another posture.

Model & Context contains the qualitative Standard catalog price text and
thinking effort; the model name appears once in the shared header. Device contains
the PC connection state at y=268, the device's own canonical Wi-Fi IP at y=288,
and device ID with IMU status at y=308. Compilation date/time occupies y=335;
the compiling computer's actual timezone and hostname scroll in separate
320 x 18 viewports at (73,355) and (73,375). These values come from immutable
captured build metadata, with explicit unavailable, unsupported or error states.
They are not the device clock, the connected PC's live settings, or invented UTC.
Long ID/status combinations use a clipped 320 x 25 row; ordinary states fit
without movement. No firmware version or PC IP is displayed.

Chat & Activity contains the actual title without a Chat prefix or GUID in
(73,276), 320 x 28, followed by the reported current-turn elapsed time at y=316.
The genuine current activity description scrolls in (73,354), 320 x 28; absent
descriptions use the real phase or an explicit unavailable state. No command or
chat age is inferred. Repeated tool descriptions may restart their own text
window, but their reading deadline remains relative to panel entry, so working
activity cannot indefinitely prevent rotation. Unchanged source refreshes do
not restart title or immutable metadata scrolling.

Independent source validity remains visible. Model prices are green Cheap,
orange Reasonable price and red Expensive; they are not monetary chat spending.
The first complete presentation of an Expensive price after a model change
requests one five-plink notice. Rotation and repeated taps never replay it.

Home uses the `TT` unit and decimal whole thousands with `K`, truncating the last
three digits: `Free 319K TT`. Periods group every three displayed digits; counts
below 1000 remain exact, including zero. Canonical and protocol counters retain
their full precision. Excessively wide secondary captions alternate within their
bounded row; the source values and timestamps do not change.

The footer says `Use @CCP in Codex and ask for the available commands` in one
clipped right-to-left marquee at (113,408), 240 x 25, without a heading. It begins
on the first healthy connected, visible Home presentation and makes exactly three
complete passes, each entering from the right and leaving fully on the left.
The existing active scene clock moves it two pixels every 50 ms. It then stays
hidden for the remainder of the display-owner boot/session; no personalization
hint replaces it. Chat changes, panel rotation, tool updates and reconnection do
not restart the message. Standby, source gaps, setup, questions, attention and
compaction pause the retained position and pass count. Final removal damages the
entire footer viewport so old glyphs are erased. Current compaction turns the
title orange and the token arc
into an indeterminate accent, preserving the character cue and sound admission.
The body faces derive from the vendored OFL Telex face. Screen headings use the
shared arcade glyph treatment. No bitmap/video playback or polling task is added.

Three status icons share a centered row below both perimeter arcs, within x=171..294 and y=38..60. Battery, Wi-Fi and Codex have 22 pixels of clear space between their full glyphs. The cloud terminal carries a mint check when the PC reports current Codex app presence and a minus when disconnected. Battery status uses muted blue-gray, coral, apricot and mint, with a bolt while charging. The active screensaver shows the local weekday, day and full month below the globe, then the local 24-hour time on a separate line. An unavailable clock suppresses the digits.

The battery icon and perimeter reflect the current charge around the 50%
milestone. From 20% down, eligible data pages keep their place and show a
compact Cody with the observed level and a request to plug in. On Home, the
large Cody takes the same tired expression. Starting measured charging shows
a brief smile. The power message has no touch target.

Flash row masks and canonical projections require no LVGL or hardware reads.
Touch and valid measured IMU movement reveal the layer; inactivity starts its fade.
The original boot animation and blank standby remain unchanged.
Home translates its personality symbols twelve pixels downward from the standard
anchor, retaining their scale and the complete status exclusion. A change between
standard and Home layouts re-primes position even while animation is paused;
it does not restart the cue's fade, hold or sound. Wi-Fi and compaction symbols
therefore use the same reserved geometry in firmware and the native Studio bridge.

Debug Pause/Play at (158,47), Skeleton at (308,47), Screenshot and debug-view Back
retain authored IDs but are hidden and noninteractive by default. Raster and hit
testing share visibility. Setup Back/Cancel is a separate control. Release keeps
the informational layer while omitting Debug controls.

The Cody Device diagnostics card displays measured CPU utilization and free
heap. The character HUD uses the lower arc for FPS/CPU, IPv4 and free internal
RAM/PSRAM. For the GPS prototype, the character HUD also has card access and
free-space rows. Its SD probe failure is UNCONFIRMED without a card-detect pin.

## Reset countdown

The counter titled **Weekly limit reset** shows when the weekly allowance renews. Four large split
tiles show days, hours, minutes and seconds. A tile that changes
folds its old upper half toward the hinge for 100 ms, then unfolds its new
lower half for 100 ms. The date sits
below the tiles in the smaller system face and shows a short month, local time
and its UTC offset. UTC and the configured local offset alternate when both
are available. The percentage below shows `0% left - limit reached` only for a
measured, current zero. A passed reset shows that Cody is waiting for the new
limit. Awake informational and action pages
share the outer gradient perimeter when the weekly sample is valid. An inner
battery ring uses a green-to-yellow fill over a graphite track while a valid
charge reading is available. A one-pixel radial gap separates the rings, and
navigation draws above them. The optional globe screensaver hides both rings.
A full allowance or charge fills its circumference. Both rings start at twelve
o'clock and retain their filled portion counterclockwise. The empty portion
grows clockwise from twelve o'clock.

The reset instant and percentage come from the Codex App Server through the
paired companion link. The countdown uses valid clock observations from
Cody. Clock corrections and skipped seconds update the tiles directly. An
admitted saved observation keeps the countdown available while the PC is off.
The amber `Saved` timestamp uses UTC. The saved percentage remains a historical
value, and the live perimeter requires a current weekly observation. An expired
window requires a fresh reset observation before showing a new countdown.

## Codex statistics

Swipe between enabled statistics pages. The open page and the selected history
range remain in place if data expires. Each page then shows its stale or
unavailable state. In **BOOT → Counters**, the right
chevron advances through the available pages and disappears on the last one.
Double-tap the content of a Counter page to pin it. A mint pin beside the status
icons marks the saved page. The brief confirmation explains that a second
double tap unpins it. On the pinned page, ordinary swipes leave the page in
place. The arrows and BOOT still work. When Counter mode is active, the saved
page also opens on startup. Opening Counters from BOOT restores that page.
The persistent left chevron returns
to the source of a drill-down, including the Codex browser. About is also available from
Settings > Device & help. It traverses System, Memory and Firmware, then VibeWare and
the **Cody on GitHub** QR. Back from System returns to the opening page. A tap on the
QR briefly reveals its controls. Swipe right to return to VibeWare. The QR uses integer
modules with a four-module quiet zone. A shake returns
to the first enabled statistics screen. Rasterization and touch share the
current logical rotation.

Device groups the observed Codex, Wi-Fi and battery states into three flat
icon rows. The followed chat and Record voice appear when their observations
and controls are current.

Account and Token activity empty states use a colored icon, a mixed-case status
and short guidance. Stale, saved, unavailable and collecting observations remain
distinct. The history range control says Show 1 hour, Show 5 hours or Show 24 hours
and retains the same cycling action. Missing intervals remain gaps.

Reset uses four flip tiles while it has a valid duration. A clock glyph and a
single status occupy that area when it has no duration. Limits centers a single
reported window, and Credits centers the balance if voucher data is unavailable. Last 7 Days labels
partial coverage and distinguishes a measured zero from a missing day.

Credits places **Reset Vouchers** below the balance, with a 38 x 22 gold ticket
at the right. The viewport holds three complete numbered rows and moves one row
per vertical swipe when there are multiple vouchers. A slim position mark stays
within that viewport. Lateral arrows continue to change statistics pages. Each
row uses the configured timezone at the actual expiry instant, with a caption
such as `11 March 2027`. Equal dates retain separate rows. Unavailable local
dates, missing expiry details and explicit non-expiring vouchers are distinct.

Token History uses a linear scale with labels at zero, the midpoint and the
rounded upper bound. The trace connects only adjacent measured 15-minute
intervals. Its central control cycles through 1, 5 and 24 hours and starts at
5 hours. Missing intervals are gaps and measured zero is a point at the baseline. The labels use the configured local zone when both
endpoints can be projected. ACCOUNT identifies changes in the service-reported
account counter, preferring lifetime tokens to a daily bucket. Provider lag
can shift when these changes are observed. The grid appears only when the
selected range contains a real point. In other cases a clock glyph and the
collection, stale or missing state occupy the plot area. Context measurements
are separate from the account series. On **Context**, the bar represents the
occupied share of the chat window, matching the Home arc. Remaining tokens
are the main value. **Used** and **Capacity** report the current window, with
**Chat total** shown independently when its cumulative counter is current.

## System information

The three Info pages use a small outline icon and the same title baseline,
with a `1/3`, `2/3` or `3/3` indicator at the right of the title and a divider
at y=125. Their subpage identity belongs to the device model.

System presents measured CPU usage for both processor cores, current and last
observed uptime, and used/total values for internal RAM and PSRAM. The values
come from the canonical diagnostics observation; unavailable or stale
measurements retain their reported state.

Memory separates Internal RAM and PSRAM. Each block shows used/total in KiB,
then a bar segmented into occupied, largest free block and remaining free
space. Free and largest-free captions retain exact measured heap values.
The totals describe allocatable heaps, not physical RAM or attribution to
Wi-Fi, graphics or audio. Flash is not included in the RAM total. Unavailable
or stale sections omit their numerical bars.

Firmware uses four label/value pairs: version at y=135/160, compilation
timestamp at y=197/222, timezone at y=259/284 and build host at y=321/346.
All CPU and memory fields come from the existing canonical diagnostics
observation. Presentation does not sample hardware or create another collector.

The following VibeWare page shows the logo and umbertogiacobbi.biz. The next
page contains a title and a QR linking to the GitHub repository. A right swipe returns
to VibeWare.

## Optional screensaver

**Preferences > Behavior > Wake & idle** contains the Screensaver setting, initially
Off. **Alerts & voice > Read aloud** groups the speech controls. Voice availability depends on
the selected firmware feature. [Settings navigation](navigation.md#dashboard-and-options)

After fifteen idle seconds on an unobstructed dashboard or after the Home waking
animation, a 256-pixel globe sits above the centered local date and time on the black display. The shared
status layer appears temporarily on touch or measured motion. The globe is
rendered into a small grid and enlarged by repeating cells, without a per-pixel
interpolation pass. It pulses from 50% to 100% of
its full color intensity over eight seconds, with two seconds at the minimum.
The animation targets 25 frames per second and does not renew the power owner's
inactivity time.

The first touch is consumed to restore the retained surface. Shake returns
to the first enabled statistics page when the separate shake standby/wake
option is off. When enabled, that option instead toggles standby; its default
for an absent preference is off. Pairing, the project QR, options, voice,
Codex questions, battery notices and connection loss on the mascot Home preempt
the screensaver. On Standalone, measured device motion also dismisses the globe
and blocks it through a short settling period. The configured idle delay starts
once movement settles. Dimming and standby remain owned by the existing power
policy.
The later Settings page is expected to expose on/off, brightness and the idle
delay; brightness and delay controls are not implemented here.

## Standalone navigation

Press **BOOT** for Settings and Wi-Fi on the top row, a central **Mode**
selector, then About and Pairing. Each round icon is 64 pixels across with
its label below. The mode icon and value share a 248 x 64 capsule. Both
rows of icons retain their 151 x 97 touch areas and the mode selector
retains its 318 x 97 touch area. Standalone has no inbox.
**About** shows the product, firmware version and publisher on a single page.
Open **Settings > Cody > Time and zone** for clock settings.
Open **Settings > Cody > Display > Side buttons** to enable both edge
chevrons. They start off and have no touch targets while hidden. A swipe
right returns to the parent from a first list page. In the color and Wi-Fi
setup steps it returns to the preceding step. Use **BOOT** to leave the name,
password or transcript keyboard. The four shortcuts for case, numbers,
symbols and delete each use 87 pixels, with six pixels between adjacent keys.

Swipe left in **Settings** to reach **Device & help**. **Quick guide**
has six short lessons. Tap to advance, swipe in either direction or tilt
to turn a page. **Close guide** on the shake lesson returns to **Device &
help**. **Reset setup** opens two choices.

- **Replay tour** opens the five first-run illustrations with the same
  music when sounds are enabled. Meet Cody, try tilting, personalize Muse,
  connect Wi-Fi and link Codex. Tap or swipe left to advance. Swipe right
  to go back. Skip or finish to return to **Reset setup**. Replay leaves
  the stored tour position and profile unchanged.
- **Restart setup** restarts Cody at the beginning of the tour, followed
  by the Muse greeting and setup steps. The saved name and appearance
  remain editable. Wi-Fi, Codex credentials and device preferences are
  retained. If the power request fails after setup has been scheduled,
  choose **Retry restart** or restart later.

For a page turn, steady the device, then hold a lateral tilt for 650 ms.
The growing arrow shows which page will open. Level the device before
turning again. The illustrated tour reserves a slot below the title for
the arrow and always hides side buttons. Tilt can turn a page but cannot
skip or finish the tour. Quick guide, Settings, themes, mixer pages,
Speaker and Microphone and the two Meter pages also support tilt.

**Pairing** requests a device code over Wi-Fi. Tap **Show QR** and scan
with the phone camera. The timer below the QR counts down from 30 seconds.
Tap Cody or swipe right to see the device code immediately. Enter the full
code on the phone and approve access. Tap **Done** to see Muse thinking
while Cody waits for confirmation. Tap Muse to see the same code again.
**Show QR again** restarts the display timer within the same authorization.
**Menu** leaves the request pending. Reopening Pairing resumes the active
request. Muse dances on success and looks sad on failure.

With an existing login, **Keep current** returns to Menu. **Pair again**
requests a new code. Cody replaces the previous login only when the new
credentials have been accepted and stored.

Choose **Meter** in **Mode** to open the quota reels. Meter requires an
authenticated response over the current Wi-Fi connection. When Codex is
unavailable, the Mode picker stays open and presents a dismissible notice.
If an already selected Meter loses its connection, its recovery page offers
the applicable pairing, Wi-Fi or retry action and returns to the reels when
usage can be verified again.

**Quota left** appears above the weekly allowance, followed by the reset
countdown and the full reset date and time. The date and time use the device
time zone when available and label UTC otherwise. The bright outer arc starts
at twelve and spans the same remaining quota shown in the reels. The inner
ring shows battery charge. A verified zero quota keeps the empty track.
Cody reads usage automatically every minute on external power or every ten
minutes on battery. When **Weekly limit alerts** are enabled, crossing 50%,
25%, 20%, 10% or 5% remaining in Meter brings the quota page into view,
plays a short beep and flashes the percentage reel for one minute. The beep
uses the Alerts volume and follows quiet hours.

Swipe left to reach **Credits**. The balance reel shows whole credits without
grouping separators. **Vouchers** shows the confirmed count and up to two
expiry dates, earliest first. A reported zero is shown separately from
unavailable voucher data. The current direct Codex usage response provides
the credit balance. Voucher details require an authenticated voucher snapshot.

Scroll down to **Model costs**, where **GPT-6.2 SOL = 1x** is the reference
multiplier. Models are ordered from highest to lowest multiplier. Each rate
uses five right-aligned Nixie tubes and shows one decimal place. Unused
positions stay dark. A second row appears when a model has a second rate.
Qualifiers such as **out** and **cached in** appear beside that rate.
Use Back, swipe right or press BOOT to return to quota. The multipliers are
compiled into the firmware. The highest multiplier determines each model's
position.
[Model costs catalog and renderer](../../cody-device/components/CODY_companion/include/CODY_model_costs.hpp)

Mascot Home uses the reusable Mascot page. Cody's visible figure is centered
on the round display. One tap fades in the battery, connection indicators and
perimeter in half a second. They stay visible for five seconds, fade out in
half a second and accept a new reveal tap after 20 seconds. With a verified
Codex connection, a tap also reveals the filled **Live** and **Record**
buttons below Cody for three seconds. A second tap can activate a visible
button. Without the link, the indicators give way to one short invitation to
connect in the cloud above Cody.
A battery notice or a settings error takes priority. A recorded message stays
in review until the user taps **Send**. An in-progress recording or draft keeps
its review controls if Wi-Fi drops.

### Standalone movement on the Waveshare 1.75C

| Action | What happens |
| --- | --- |
| Rest | Cody breathes, blinks, shifts its gaze and keeps the existing pet reactions and naps. |
| Listen | Live uses the microphone level. Record keeps the waveform and adds a small listening portrait above it. |
| Think | Cody looks aside while waiting for a reply and uses the busy hand pose during transcription. |
| Speak | Played audio drives the mouth, hands, brows and nods. After 280 ms of silence the hands relax. A pause over 520 ms brings a closed-eye smile after speech. |
| Error | A brief head shake, crossed eyes and a sweat mark accompany the original error. |
| Place face down | After 600 ms at rest, the speaker goes quiet. Turn the glass back up to hear the current point in playback. Microphone, session, quiet hours and stored volume stay unchanged. |
| Pick up | After a stable rest, turn toward a reading angle or lift from an already readable position. Two distinct readings at least 40 ms apart confirm the movement. A downward impulse blocks wake until the device settles for 600 ms. |

Face-down quiet and lift are automatic on Standalone. Lift wakes a visible nap
or ordinary software standby. Power-key-only desk mode, offline standby and
full power-off retain their existing wake rules. The existing standby motion
observer runs at 10 Hz while lift is enabled. An invalid sample or an IMU gap
over 350 ms clears the temporary quiet state and any pending pickup. Pickup
does not start recording.

The [choreography service](../../cody-device/components/CODY_companion/src/model/CODY_choreography.cpp)
selects the pose and audio source. The [motion gesture service](../../cody-device/components/LUNASHELL_platform/include/LUNASHELL_motion_gestures.hpp)
handles paging and shake. Its [posture recognizer](../../cody-device/components/LUNASHELL_platform/include/LUNASHELL_posture.hpp)
uses the same acquisition timestamps. The display and power workers keep separate
histories across sleep transitions.

A deliberate shake uses three opposing motion peaks to return to the selected
Home mode. Audio settings, speaker and microphone tests, and voice sessions
keep their current screen during motion. On the first shake back to Mascot,
Cody explains the gesture in the cloud. The next eligible shake after a
random 24 to 48 hours of uptime can show that reminder again. A restart begins
a new reminder interval.

Clock uses a single split-flap face for the weekday, date, and time. The
weekday has the largest calendar tiles. The date spans the next row with
a wider gap between day and month. The time sits lower with a colon between
hours and minutes. Minute and midnight boundaries animate individual tiles.
The UTC offset sits on the bottom line. The smaller text inside the
calendar and Meter reels uses the shared 16-pixel font.

## Standalone audio

Press **BOOT**, then open **Settings > Audio**. Tap a round minus or plus button
to change one setting. The center label and the corners outside the circle
have no action. Quiet hours uses the same buttons. Swipe between mixer pages
or use the side buttons. A failed write offers a retry.

| Page | Controls | Range and effect |
| --- | --- | --- |
| Speaker & mic | Speaker, Microphone | Speaker 0 to 100% in steps of 5. Shared input gain 0 to 30 dB in steps of 3. The two microphone meters show separate peaks in dBFS when available. |
| Mixer 1 | Local voice, Replies, Live, Listen | Each source has its own 0 to 100% level in steps of 5. Listen controls local draft playback. |
| Mixer 2 | Muse, Alerts, Touch, Keyboard | Independent levels for character sounds, notices, interaction cues and keystrokes. |
| Mixer 3 | Auto boost, Low cut, Presence, High cut | Only the Listen copy changes. The original recording remains available to Send and Transcribe. |
| Local voice | Speed, Pitch, Say hello | 80 to 240 words per minute and pitch 0 to 100. eSpeak also offers Pitch range. Test the greeting with Sounds enabled, an audible local voice and speaker, and outside quiet hours. |
| Sounds & hours | Sounds, Tour music, Quiet hours | The tutorial loop has its own 0 to 100% trim. Existing sound and schedule policies still apply. |

Source trims start at 100% of the authored levels. The speaker sets the overall
output. A zero trim silences that source. Local synthesis starts at 145 words
per minute and pitch 40. eSpeak starts with a pitch range of 20. Live and
recorded replies use their own voices. A level change applies to the next
playback or Live call.

**Say hello** plays an English greeting through the local engine selected
when the firmware is built. The 1.75C Standalone wake-word profile accepts
`-TtsEngine pico` for the offline PicoTTS English voice and `-TtsEngine espeak`
for the default engine. Use the same engine for configuration, build and flash.
PicoTTS calibration adds 10 words per minute and 10 pitch points to the stored
controls within the engine's supported range.

Open **Speaker & mic**. A short line marks the selected speaker or microphone
icon. In the speaker tab, tap the triangle for a 1.2 second local chime.
In the microphone tab, tap the red circle, speak, then tap the square or
wait up to 10 seconds. Tap the triangle to listen and the square to stop.
The two numbered meters show the individual inputs. The test clip
contains the processed mono signal at 16 kHz. Playback follows Sounds, quiet
hours and the speaker level. Voice playback also uses the Listen level.

Leaving the page stops recording or playback. The sample stays in RAM while
you change Listen filters and return for another comparison. Recording again
replaces it. Standby or a restart clears it. This test has no network request
and shares no audio with the conversation draft.

For a listening comparison, use the same short phrase and speaker setting.
Start with **Auto boost** off to hear the captured level, or cap its automatic
gain at 2x, 4x or the original 8x. **Low cut** reduces rumble below 80, 120 or
180 Hz. **Presence** adds 2, 4 or 6 dB above 2 kHz. **High cut** softens treble
at 6, 4.5 or 3.2 kHz. These three filters start off. Try one change at a time.

## Voice recording

Confirmed dictation uses the same character slot with a heart, the delivery outcome and the frozen destination chat title. A PC rejection keeps its original cause.

The native recording route uses centered captions and explicit Send and Cancel
controls. The display shows the confirmed destination title above the animation
band during preparation, listening and transfer. Long titles keep both ends.
Only a completely retired Preparing frame with the destination admits the owner's
start countdown. Both countdowns show a centered 3, 2 or 1 below the confirmed
destination. The audio owner supplies the seconds and determines when to advance.
The red Cancel button stays below the number. The ribbon animates during
preparation, listening and sending; while listening, it responds to current
microphone levels. When START is still pending after the countdown, Waiting for PC
keeps the destination and Cancel visible without opening the microphone. Cancel
is also available during preparation and both countdowns. Send and Cancel are
available while listening.

Failure distinguishes a microphone failure, an audio link failure and an
authenticated PC rejection. The screen keeps the hexadecimal error and returns
automatically after three seconds. A PC rejection points to the PC audio setup,
where the native readiness failure is recorded. The transport determines whether
the recipient confirmed the recording.

## Boot

Cold-boot title Cody AI Companion is at y=60 and subtitle A distraction-free
sidekick at y=110, centered using their actual fonts. The complete floppy artwork
is (137,164), 192 x 219, with the original 42-frame/3500-ms cycle. Firmware and
Studio share decoder, serialized source-row ownership and text composition.

## Native control rasterization

Current rounded radii use immutable 8 x 8 coverage masks; 24 x 24 semantic vector
icons use 4 x 4 coverage sampling. Whole cells bypass sampling. RGB565 composition
respects borrowed stride, byte order and background. Borders have a two-pixel
inset; gradients use eight-bit row weights. Masks are flash data, with no per-frame
supersampling/cache. Other supported primitive radii compute the same sampling
rule when requested. Hit testing preserves pixel-center geometry.

Home's committed Telex coverage uses 4bpp. Its small and heading faces now derive
immutable per-glyph advances from the existing coverage; numbers retain tabular
spacing. Measurement, clipping, reveal and marquees share these metrics. Existing
scene fonts keep their fixed advances. No bitmap regeneration or new font import
is required for this spacing change. Source preparation does not establish
physical quality. Rendering and retired-frame damage include old/new content
and action bounds.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `layout.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\docs\cody\layout.md`<br>
> **Path relative to the repository root** `docs/cody/layout.md`
