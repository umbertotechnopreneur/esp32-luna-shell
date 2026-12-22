> **File name** `ORIGIN.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\components\CODY_companion\third_party\muse\ORIGIN.md`<br>
> **Path relative to the repository root** `cody-device/components/CODY_companion/third_party/muse/ORIGIN.md`

# Muse avatar

The renderer and its headers come from [Muse Gadget SDK](https://github.com/facebookincubator/muse-gadget-sdk)
revision d0a65abf70a99647aacea18ed8a0159a824fabe7. The source paths are
esp32/avatar/muse_pixel.c and esp32/components/muse/{muse_pixel,muse_speaking,muse_state}.h.

Cody adds a frame snapshot function so its display owner can retain the indexed
grid and both RGB565 palettes across clipped display transfers. Cody supplies
state, time, touch and optional audio energy. Playback uses Cody's audio service.
Cody's artwork parameters provide a downturned mouth and a pair of animated
pixel tears for the sadness and crying expressions.
Cody also exposes a seeded animation reset for authored scenarios. It resets
palette blending, gaze and blink, speech gestures and hand transitions without
changing the default startup sequence. The seed is only for artistic behavior.
On ESP builds that enable external BSS, Cody places the non-sensitive frame and
mask scratch grids in PSRAM. They are composed by the display task, not an ISR
or DMA owner; host and non-PSRAM builds keep the original internal storage.
The GCC/Clang printf annotation is guarded for the Windows Studio compiler.
Cody exports checked semantic palette slots for its optional character themes;
the Cody adapter recolors the copied frame after rendering. Theme zero leaves
the upstream palette unchanged. Mode glows and original state colors remain
owned by Muse; character appearance stays separate from the device UI palette.

The Standalone voice portrait adapts the smaller automatic mouth and pause
smile from the [Meta renderer](https://github.com/meta/muse-gadget-sdk/blob/main/esp32/avatar/muse_pixel.c).
Cody keeps the manual mouth range, suppresses caption motion during real
playback silence and releases the playback envelope more slowly between syllables.
The [Meta motion model](https://github.com/meta/muse-gadget-sdk/blob/main/esp32/components/muse/muse_motion_core.c)
informs the pickup and face-down thresholds. The Cody implementation consumes
the existing snapshot service using SI acceleration and microsecond timestamps.

The bundled [Apache 2.0 license](LICENSE) applies to the imported source.

> **File name** `ORIGIN.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\components\CODY_companion\third_party\muse\ORIGIN.md`<br>
> **Path relative to the repository root** `cody-device/components/CODY_companion/third_party/muse/ORIGIN.md`
