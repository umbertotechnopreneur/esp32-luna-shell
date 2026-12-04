> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\README.md`<br>
> **Path relative to the repository root** `README.md`

# ESP32 Luna Shell / Cody Companion

![Platform: ESP32-S3](https://img.shields.io/badge/platform-ESP32--S3-0078D4)
[![License: MIT](https://img.shields.io/badge/license-MIT-2EA44F)](LICENSE)

**Cody Companion** is a round, dedicated terminal for Codex. Keep it on your desk
or bedside table to see when a turn is ready, answer a question sent to Cody,
and check usage without picking up a phone. The device talks to the Codex plugin
on the same local Wi-Fi network.

## Start here

- [Use Cody](docs/cody/navigation.md) to find controls, read notifications and check usage.
- [Connect Cody to Codex](cody-desktop/plugins/cody-codex-plugin/README.md#get-started) to set up the PC plugin and pair Cody.
- [Try the simulator](cody-device/simulator/windows/README.md) to explore Cody's screens on your computer.
- [Build or contribute](docs/README.md#develop-cody-or-luna-shell) to find the source and build guides.

Press **BOOT** once to open the menu. Choose **Settings → Connections** for
Wi-Fi or PC pairing. Press **PWR** to sleep or wake Cody. Tap Muse for a
reaction when it appears.

**Luna Shell** is the other interface in this repository. It uses Espressif's
ESP-Brookesia and shares the same hardware layer.

## Why I built Cody

This project started independently of Muse as a shared shell for a few projects
in my studio. Almost for fun, it grew into Cody. Along the way, Cody also
benefited from Muse's ideas and code, credited in the [third-party notices](THIRD_PARTY_NOTICES.md).

I wanted a small terminal I could make my own. Much larger companies
are exploring similar ideas. I built Cody so that the person who owns the
device gets to decide what software it runs, what it connects to, and what
else the hardware can be used for.

When a single vendor controls the firmware and integrations, it can set the
limits on what you do with hardware you already own. I keep Cody open source
so those decisions stay with the people who use it. You can inspect and change
the firmware and plugin, flash your own build onto the ESP32, adapt the
integrations to your tools, or reuse the board for a project of your own.

## The little round thing

The default target is the **Waveshare ESP32-S3-Touch-AMOLED-1.75 GPS** with
16 MB of flash. For the **1.75C** with 32 MB of flash and the aluminum case
pictured below, select `-Board waveshare-esp32s3-touch-amoled-1.75c`. Both
use a round 466 × 466 display. Their pin assignments and onboard peripherals
differ. The **1.43C** has a hardware reference only. [Board comparison](docs/bsp/boards/purchased-amoled-comparison.md) · [Open hardware checks](TODO.md)

<p align="center">
  <img src="cody-device/hardware/references/waveshare/ESP32-S3-Touch-AMOLED-1.75C/images-product/product-photo-2.jpg" alt="Waveshare 1.75C front view with aluminum case and wrist strap" width="300">
  <img src="cody-device/hardware/references/waveshare/ESP32-S3-Touch-AMOLED-1.75C/images-product/product-photo-6.jpg" alt="Waveshare 1.75C angled front view" width="300"><br>
  <img src="cody-device/hardware/references/waveshare/ESP32-S3-Touch-AMOLED-1.75C/images-product/product-photo-4.jpg" alt="Waveshare 1.75C side view with USB cover and button" width="300">
  <img src="cody-device/hardware/references/waveshare/ESP32-S3-Touch-AMOLED-1.75C/images-product/product-photo-7.jpg" alt="Waveshare 1.75C aluminum case from the rear" width="300"><br>
  <em>Official Waveshare product photos. Image rights belong to their respective owners.</em>
</p>

Standby, wake and battery behavior are described in the
[power guide](docs/bsp/services/power-management.md).

## Checkout layout

- [cody-device/](cody-device/) contains the ESP32 firmware, hardware references, assets and host simulator.
- [cody-desktop/](cody-desktop/) contains the Cody Codex plugin.
- [docs/](docs/README.md) contains user guides, engineering references and the screen catalog.
- [scripts/](scripts/README.md) contains the device console. Run `scripts/device.ps1` from the repository root.
- `artifacts/` holds generated local output.
- `.agents/` contains repository agent plugin configuration, and `.github/` contains GitHub rulesets.

Cody Cloud is a separate private Git checkout, kept beside this repository as `cody-cloud`.

Development uses **ESP-IDF 6.0.2**. Cody uses a native 2D renderer. Luna uses
**ESP-Brookesia 0.8** with LVGL. See the [working agreements](AGENTS.md) for
development and device access.

## The small print, kept small

I'm not affiliated with, sponsored by, or employed by **Espressif** or
**Waveshare**. This is my independent project, not an official product from
either company. All third-party names, trademarks, logos and images belong to
their respective owners.

My source and documentation use the [MIT License](LICENSE). Third-party code,
models and assets keep their [own licenses and notices](THIRD_PARTY_NOTICES.md);
the VibeWare identity has its own [reuse guidance](https://github.com/umbertotechnopreneur/VibeWare/blob/main/PRESS-KIT.md).

On first import of a compiled library or prebuilt executable, verify its
official source and version before use.

---

### This is VibeWare · [Manifesto](https://umbertogiacobbi.biz/vibeware/manifesto?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=readme-manifesto)

ESP32 Luna Shell / Cody Companion participates in the **VibeWare initiative**,
an open movement for developers who build useful software with AI under human
direction. VibeWare describes participation; it is not the project's author
or publisher.

I am [Umberto Giacobbi](https://umbertogiacobbi.biz/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=readme-author).
I guide this project's development and remain responsible for checking the
result. The project keeps its own identity, license and release status.

To learn what VibeWare means and why I started it, read the manifesto above.

[ESP32 Luna Shell on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) ·
[VibeWare on GitHub](https://github.com/umbertotechnopreneur/VibeWare) ·
[umbertogiacobbi.biz](https://umbertogiacobbi.biz/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=readme-website)

*Explore, adapt and reuse the project materials under their applicable licenses.*

[Terms](https://umbertogiacobbi.biz/terms/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=readme-terms) ·
[Privacy](https://umbertogiacobbi.biz/privacy/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=readme-privacy)

<p align="right">
  <a href="https://umbertogiacobbi.biz/vibeware/manifesto?utm_source=github&amp;utm_medium=referral&amp;utm_campaign=esp32-luna-shell&amp;utm_content=readme-logo">
    <img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="160">
  </a><br>
  <em>Human Intent, AI Execution, Plenty of Token</em>
</p>

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\README.md`<br>
> **Path relative to the repository root** `README.md`
