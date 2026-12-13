> **Nome file** `README.md`<br>
> **Percorso completo** `E:\Cody\worktrees\codi-standalone\cody-device\assets\cody\onboarding\README.md`<br>
> **Percorso relativo alla radice del repository** `cody-device/assets/cody/onboarding/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Onboarding artwork

The `source` PNGs are the high-resolution generated originals. The native
display uses the `generated` 466 x 466 backgrounds and a 136 x 136 button
illustration. Each contains a 256-entry big-endian RGB565 palette followed by
one byte per pixel. The button illustration preserves the full square image;
it occupies the right side of the button guide, while instructions remain on
the left. Text and the project QR are rendered independently by the firmware.

Regenerate the panel resources from the retained sources with
`scripts/device.ps1 generate -Generator cody-onboarding-art`.
Regenerate the button illustration with
`scripts/device.ps1 generate -Generator cody-onboarding-button`.

The built-in ImageGen prompts for the original images were:

> Use case: illustration-story. Asset type: high resolution atmospheric background for Cody's round 466x466 device onboarding. Create a warm retro-futurist deep indigo star field with a delicate 1980s rainbow light trail and a gentle golden glow suggesting a new companion awakening. Quiet central area reserved for the real animated character and readable UI drawn separately. Rich but restrained, premium playful VibeWare aesthetic. Square composition, no character, no device, no icons, no letters, no text, no logo, no watermark.

> Use case: illustration-story. Asset type: high resolution atmospheric background for Cody's round 466x466 device onboarding. Create a warm retro-futurist night sky with subtle cyan and amber concentric sound ripples and tiny stars, evoking a friendly voice listening experience. Quiet dark central area reserved for accessible UI drawn separately. Cohesive playful 1980s rainbow-accented aesthetic. Square composition, no character, no device, no icons, no letters, no text, no logo, no watermark.

## Tutorial Standalone

The firmware embeds five opaque 233 × 233 slides, each using 54,801 bytes including its palette. It expands them to the full 466 × 466 panel and draws captions and controls over the art.

The built-in ImageGen prompt set used a square composition for the round panel, a dark background, blue lighting, and dark space for the heading and captions. The subjects were a [touch ripple](source/oobe-controls.png), [color swatches](source/oobe-personalize.png), a [glass Wi-Fi symbol](source/oobe-wifi.png), and a [phone linking to a round device](source/oobe-codex.png).

The second slide uses a dedicated [tilt illustration](source/oobe-tilt.png). The simulator and firmware load the same indexed artwork. The built-in ImageGen prompt for this slide follows.

> Square full-bleed illustration asset for the tilt gesture tutorial of a tiny round-display device. No words, letters, digits, logo, outer UI ring or UI labels. A single elegant circular dark glass puck, viewed from slightly above, visibly tilted to the right like a coin tipping on a table with the right edge lower, subtle violet rim, warm glint and a very simple luminous periwinkle blue right arrow partially filled with cyan on its glass face. 2 slim curved violet motion trails on its high left side show rotation. Restrained premium 3D product icon, subtle purple diffused pool of light behind it on an almost black very dark indigo backdrop #080812. Perfectly horizontal centered composition. The entire single small illuminated object including highlights sits ONLY between 30 percent and 62 percent down the image and between 22 and 78 percent of image width, at image center. Top 28 percent AND bottom 36 percent are empty uninterrupted flat near-black negative space for later type. Clear silhouette at 120 pixels. No straps, no hands, no people, no other objects, no text, no buttons or captions.

Regenerate the five slides with `scripts/device.ps1 generate -Generator cody-onboarding-art -ToolArguments @('--standalone')`.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **Nome file** `README.md`<br>
> **Percorso completo** `E:\Cody\worktrees\codi-standalone\cody-device\assets\cody\onboarding\README.md`<br>
> **Percorso relativo alla radice del repository** `cody-device/assets/cody/onboarding/README.md`
