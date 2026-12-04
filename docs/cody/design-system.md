> **File name** `design-system.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\design-system.md`<br>
> **Path relative to the repository root** `docs/cody/design-system.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Cody design system

**VibeWare · Cody Companion**

**Author:** Umberto Giacobbi · **Created:** 2026-11-11 · **Updated:** 2026-12-04 · **Revision:** 1.3

This is the shared visual and interaction language for the native Cody device
UI and its Studio preview. Apply it to new screens and to revisions of existing
ones. The physical display uses a 466 x 466 circular logical canvas; see
[display geometry](../bsp/boards/waveshare-esp32s3-touch-amoled-1.75/display-geometry.md)
and [Cody layout](layout.md) for admission and touch bounds.

## Palette and typography

The semantic source is [theme.json](../../cody-device/assets/cody/palette/theme.json).
It defines device RGB565 colors, authored Studio RGB colors, status roles,
surfaces, controls, text gradients and the independent assistant-quota and
battery arcs. Use semantic roles for new UI rather than introducing local color
constants. Allowance windows, technical panels and device information reuse the
shared dashboard roles for secondary metrics, positive states, tracks,
separators, attention and errors. The indexed artwork palette remains an
asset-format concern.

Use the shared pixel glyphs and violet title gradient seen on **Set up Wi-Fi**. Write headings in sentence case and retain the spelling of names such as Wi-Fi and GitHub. When a title exceeds its viewport, keep its font and
size and scroll it horizontally, pausing at each end. Center titles that fit.
Pass the complete title and its admitted viewport to the renderer. Reserve
room for adjacent icons and QR quiet zones when defining that viewport.
Subtitles use a consistent, smaller glyph treatment.
Use the proportional system face for a row title and the smaller proportional face for its source, hint or value. Keep the existing icon aligned with the row. Set measurements and codes in monospace where aligned digits help the reader. Reserve status
colors for actual state and errors. Keep dynamic labels readable; never truncate
an identity without a way to inspect the full value.

Some existing dynamic or space-constrained labels retain their former font when
neither system size fits their admitted bounds. Their full conversion remains
open until their scrolling, status and layout behavior can be verified.

## Menus and navigation

Ordinary actions use text without filled cards, gradient backgrounds or borders.
The primary retry on the Codex connection error has a filled background. The
shared Back and Next control uses a vertical mint-to-ice-blue capsule and a
dark chevron facing the destination. Both directions use the same control.
Keep existing action icons before their captions and retain their complete touch
areas. When an additional icon would improve an action, ask the owner before
adding it. Unavailable and selected actions remain visually distinguishable.

Settings and Wi-Fi use the same flat row control with an icon, a primary
label, an optional value beneath it, and a thin separator. The whole row is the
touch target. Selected and unavailable states remain distinguishable without
changing the row's meaning. Settings actions, retries and confirmation choices
also use icon-and-separator rows in the content area. Destructive actions retain
a separate confirmation screen and require an explicit released touch.

Swipe horizontally to navigate pages. Multipage views show the shared position
marks where the total is known; an incomplete cursor must not invent a total.
Swipe down from the top status area to return Home, subject to the existing
pairing and pending-operation exit rules. Keep a Back control only for a real
parent route and preserve its full touch bounds.

Wi-Fi rows give the network name first, followed by the strength of its observed signal in everyday words. Display an unknown signal explicitly. Allow horizontal paging and preserve access to the full selected network name and access-point details.
The selected network admits a filled primary action. **Enter password** opens
the keyboard and **Connect** opens the confirmation for an open network.
**Scan for networks** remains a separate text action.

The Wi-Fi keyboard uses a light, inset text field and raised pastel keys.
Each character has a filled face, a dark label and a distinct touch area.
Keep the controls for changing modes and deleting in the same row across pages.
Reserve the bottom chord for the mint **Connect** button. The field shows
the typed password and scrolls horizontally as it fills.

## Setup, QR and device information

First-run, guide, waiting and character-led error views use a decorative pastel
perimeter in mint, apricot, lavender and ice blue. QR pages reveal that
perimeter only with the temporary chrome. Elsewhere the violet setup animation
indicates setup has not yet completed; it clears when both Wi-Fi and the Codex
connection are observed connected. Later disconnects do not restore the
first-run indicator. Factory reset restores first-run behavior.

QR screens prioritize a title and a readable code with its complete quiet zone.
Tap the code to reveal status and the perimeter. Tap the left arrow or swipe
right to return through the prior route, including pairing cleanup when applicable.

Settings opens on **Preferences**, followed by **Device & help** and **Extras**. Put everyday choices first. Use ordinary verbs for actions, such as **Read aloud** for speech and **Link your PC** for the Codex connection. Keep detailed network identifiers in the selected network view.

**Settings > Device & help > About** opens the existing System, Memory,
Firmware, VibeWare and project QR pages. Hardware data must come from the
canonical snapshot and must retain unavailable, stale and error states.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `design-system.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\design-system.md`<br>
> **Path relative to the repository root** `docs/cody/design-system.md`
