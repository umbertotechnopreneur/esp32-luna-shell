> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\simulator\windows\README.md`<br>
> **Path relative to the repository root** `cody-device/simulator/windows/README.md`

# Cody desktop simulator

The simulator runs Cody's native C++ display code. Use the mouse as a finger.
The window can provide simulated Wi-Fi, battery and clock readings for practice.

## Use the simulator

Open the simulator from the repository root in PowerShell 7.

```powershell
./scripts/device.ps1 simulator
```

The command prepares the runtime before opening. Press **b** for BOOT or
**F12** to save the visible screen. For other inputs and controls, see the
[live simulator guide](native.md).

## Open a particular screen in Studio

Prepare the native runtime the first time you use Studio and after changing
the source. The second command saves the Display settings screen.

```powershell
./scripts/device.ps1 generate -Generator cody-simulator-graphics -ToolArguments '--device-runtime'
./scripts/device.ps1 simulator -StudioCase P04 -StudioCapture
```

Omit `-StudioCapture` to open the Studio window. Catalog captures go under
`artifacts/simulator/studio/`. Use `-DeviceScenario` for a live device scenario
and `-StudioScenario` for a Studio case.

For real account and chat data, use [Live Codex in Studio](studio.md#live-codex-on-windows).
To verify how you reach a screen, follow its controls in the live simulator or
use a [route replay](studio.md#replay-and-time-contracts).

## Host requirements

- **Windows x64.** Use PowerShell 7, x64 Python with Tk, Pillow including ImageTk, and PyYAML. The Windows native runtime was built here with LLVM `clang++` 23.1.7 targeting `x86_64-pc-windows-msvc`, Visual Studio C++ Build Tools 14.44 and Windows SDK 10.0.26100. Make the compatible compiler available on `PATH` for the two commands above.
- **Linux.** Use PowerShell 7, a host C++20 compiler and Python with Tk, Pillow ImageTk and PyYAML. Ubuntu provides `g++`, `python3-tk`, `python3-pil.imagetk` and `python3-yaml`. The interactive window needs a graphical session. Live audio uses ALSA on Linux and WinMM on Windows.
- **Source dependency.** Both platforms need the pinned official `espressif/qrcode` release `0.1.0~2` restored under `cody-device/managed_components/espressif__qrcode`. The firmware and host renderer build their QR code from this source.
- **Interpreter selection.** On Windows the console first checks `artifacts/python/simulator/Scripts/python.exe` and then `PATH`. Use `-PythonExecutable` to select an installed host interpreter explicitly. [Console reference](../../../scripts/README.md#host-tools-and-output-ownership)

## Other development tools

`simulator-preview` opens the older Python artwork and loopback CCP inspector. Run `./scripts/device.ps1 simulator-preview -Screen greeting` to study artwork or `./scripts/device.ps1 simulator-preview -Ccp` to exercise its endpoint. For visual reviews of Cody's product screens, use the native commands above. Luna has its own `simulator-luna` preview. [Preview tools](preview.md)

## Find the details

| Guide | Owns |
| --- | --- |
| [Live native device](native.md) | First boot, synthetic Wi-Fi, input keys, snapshot editor and F12 captures |
| [Controlled Studio](studio.md) | Catalog, scenarios, timeline, audio audition, baselines, comparisons and atlas export |
| [Preview tools](preview.md) | Legacy CCP/artwork controls, Muse, material studies and Luna |
| [Architecture](architecture.md) | Python/C++ ownership, source map, scenario formats and artifact lifetimes |
| [Shared contracts and checks](checks.md) | Native bindings, Luna fixtures, HTTP simulation and verification commands |

[done.md](../../../done.md) holds the latest validation summary;
[TODO.md](../../../TODO.md) holds open work and acceptance gates. A host capture
or successful test does not establish physical display, audio, power or timing
behavior. Generated artifacts are retained; cleanup is manual and requires an
explicit request.

---

## This is VibeWare

[Manifesto](https://umbertogiacobbi.biz/vibeware/manifesto?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=simulator-manifesto) ·
[Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) ·
[VibeWare on GitHub](https://github.com/umbertotechnopreneur/VibeWare) ·
[Umberto Giacobbi](https://umbertogiacobbi.biz/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=simulator-author) ·
[Terms](https://umbertogiacobbi.biz/terms/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=simulator-terms) ·
[Privacy](https://umbertogiacobbi.biz/privacy/?utm_source=github&utm_medium=referral&utm_campaign=esp32-luna-shell&utm_content=simulator-privacy)

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\simulator\windows\README.md`<br>
> **Path relative to the repository root** `cody-device/simulator/windows/README.md`
