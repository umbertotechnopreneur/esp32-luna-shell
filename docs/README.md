> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\README.md`<br>
> **Path relative to the repository root** `docs/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Documentation

Choose the task first. Each guide has one owner; commands, installation and wire
formats stay in their canonical guides.

| I want to... | Start here |
| --- | --- |
| Use Cody, finish setup or recover a connection | [Cody navigation](cody/navigation.md) |
| Develop the native character or its screens | [Cody](cody/README.md) |
| Develop the LVGL/Brookesia application | [Luna Shell](luna-shell/README.md) |
| Work on display/touch or integrate a board | [BSP](bsp/README.md) |
| Select a firmware profile, feature or build mode | [Toolchain and profiles](bsp/toolchain-and-profiles.md) |
| Build, generate assets, capture logs or run an authorized check | [Public console](../scripts/README.md) |
| Install CCP and review its hooks | [CCP installation and operation](../cody-desktop/plugins/cody-codex-plugin/README.md) |
| Understand the Cody relay, Dot reachability and publication boundaries | [Cody remote integration](cody/runtime.md#remote-connections) |
| Explore Cody's firmware screens on a computer | [Cody simulator](../cody-device/simulator/windows/README.md) |
| Understand simulator modules, scenario formats and evidence boundaries | [Simulator architecture](../cody-device/simulator/windows/architecture.md) |

## Three documentation areas

- **Cody** owns the native 2D interface, character, routes and presentation.
- **Luna Shell** owns LVGL below Brookesia System Super/Core and declarative UI.
- **BSP** owns the display/touch baseline, shared service contracts and board
  details. Optional services do not become requirements of the minimal baseline.

Select the physical board independently of the interface, services and build
mode. The shared BSP supports the Waveshare 1.75 GPS (16 MB) and 1.75C
(32 MB). The 1.43C entry documents hardware compatibility only.
[Board comparison](bsp/boards/purchased-amoled-comparison.md)

## Source map

| Area | Responsibility |
| --- | --- |
| [main](../cody-device/main/README.md) | Profile composition and startup |
| [CODY_companion](../cody-device/components/CODY_companion/README.md) | Character, scenes, model and diagnostics |
| [CODY2D](../cody-device/components/CODY2D/README.md) | Native graphics, text and controls |
| [LUNASHELL_platform](../cody-device/components/LUNASHELL_platform/README.md) | Hardware, snapshots and services |
| [LUNASHELL_app](../cody-device/components/LUNASHELL_app/README.md) | Luna documents and navigation |
| [LUNASHELL_boot](../cody-device/components/LUNASHELL_boot/README.md) | Boot UI and audio |
| [LUNASHELL_logger](../cody-device/components/LUNASHELL_logger/README.md) | Logging and readback |
| [LUNASHELL_tof400f](../cody-device/components/LUNASHELL_tof400f/README.md) | Optional distance transport |
| `plugins/`, `assets/`, `config/`, `scripts/` | PC integration, resources, composition and tools |

## Cody screen references

| What do you need? | Where to look |
| --- | --- |
| Connect Wi-Fi and pair a PC | [Getting around Cody](cody/navigation.md#connect-wi-fi-and-your-pc) |
| Find a screen by its development ID | [Screen catalog](cody/screen-catalog.md) |
| Compare how screens are drawn | [Native captures in Studio](../cody-device/simulator/windows/studio.md#generate-and-export-an-atlas) |
| Prepare a print atlas from captured frames | [Native atlas standard](cody/native-atlas-standard.md) |

## Current work

| Record | Purpose |
| --- | --- |
| [AGENTS.md](../AGENTS.md) | Repository rules and authorization |
| [TODO.md](../TODO.md) | Open work and remaining validation |
| [planned-todo.md](../planned-todo.md) | Deferred work and activation conditions |
| [done.md](../done.md) | Latest validation round only |
| [lessons.md](../lessons.md) | Causes and practical lessons from recurring errors |

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\README.md`<br>
> **Path relative to the repository root** `docs/README.md`
