# VBWR B
#
# Project: ESP32 Luna Shell
# Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
# Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
#
# VibeWare: Human intent, AI execution, and plenty of tokens
# Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
#
# Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
# Human guidance: Umberto Giacobbi; requested VibeWare branding.
#
# Copyright (c) 2026 Umberto Giacobbi
#
# VBWR E

"""Compile real native event presentation without linking task, socket or device owners."""

import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

from scripts.common.cody_native_checks import compile_command, run_stage


# path: Explicit JSON containing sanitized text from one observed turn.
# destination: Private temporary input for the native renderer. Fields never enter command arguments or logs.
def stage_reply_input(path: Path, destination: Path) -> None:
    with path.open("rb") as source:
        data = source.read(4097)
    if len(data) > 4096:
        raise ValueError("Reply capture input exceeds its bound")
    item = json.loads(data)
    required = {"chat_title", "prompt_preview", "reply_preview", "prompt_truncated", "reply_truncated"}
    if not isinstance(item, dict) or not required <= item.keys() <= required | {"project"}:
        raise ValueError("Reply capture input fields do not match the selected-turn contract")
    fields = []
    for key, limit in (("chat_title", 255), ("project", 24), ("prompt_preview", 128), ("reply_preview", 128)):
        text = item.get(key, "")
        if not isinstance(text, str) or len(text) > limit or any(not 32 <= ord(char) <= 126 for char in text):
            raise ValueError(f"Expected bounded display ASCII for {key}")
        fields.append(text)
    flags = []
    for key in ("prompt", "reply"):
        value = item[key + "_truncated"]
        if type(value) is not bool or (value and not item[key + "_preview"]):
            raise ValueError(f"Invalid continuation flag for {key}")
        flags.append("1" if value else "0")
    destination.write_text("\n".join([*fields, "".join(flags), ""]), encoding="ascii")


# compiler: Existing compiler resolved by the explicitly requested parent suite.
# output: Parent artifact directory; all compilation and result files stay beneath it.
# voice_admission: Compile the TTS-enabled Test voice route with a captured speech-request boundary.
# capture_reply_ready: Save the incoming reply from the production interrupt presenter with sample event data.
# reply_input: Optional sanitized source for the captured turn, passed via the launcher only.
# Raises original compiler/runtime failures; this fixture never represents physical touch evidence.
def check_event_ui(compiler: str, output: Path, *, voice_admission: bool = False,
                   capture_reply_ready: bool = False, reply_input: Path | None = None) -> None:
    case = "voice-admission" if voice_admission else "event-ui"
    executable = output / f"{case}-contract.exe"
    includes = ("scripts/tests/cody_event_ui_stubs", "scripts/tests/cody_native",
                "cody-device/components/CODY2D/include", "cody-device/components/CODY_companion/include",
                "cody-device/components/CODY_companion/src/scenes",
                "cody-device/components/LUNASHELL_platform/include", "cody-device/assets/cody/rig/generated",
                "cody-device/assets/cody/scenes/generated", "cody-device/assets/cody/appearance/jelly-scanline/generated",
                "cody-device/assets/cody/audio/codex-actions/generated", "cody-device/assets/cody/personality/generated")
    includes += ("cody-device/assets/cody/home-dashboard-fonts/generated",)
    sources = ("scripts/tests/cody_native/event_ui_contract.cpp",
               "scripts/tests/cody_native/event_ui_owner_boundary.cpp",
               "scripts/tests/shared_event_presentation.cpp",
               "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_events.cpp",
               "cody-device/components/CODY2D/src/CODY2D.cpp", "cody-device/components/CODY2D/src/CODY2D_paths.cpp",
               "cody-device/components/CODY2D/src/CODY2D_text.cpp", "cody-device/components/CODY2D/src/CODY2D_controls.cpp",
               "cody-device/components/CODY_companion/src/model/CODY_rig.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_scene.cpp",
               "cody-device/components/CODY_companion/src/model/CODY_settings_view.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_guide_presenter.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_wifi_list_presenter.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_text_entry.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_technical_panels.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_home_dashboard.cpp",
               "cody-device/components/CODY_companion/src/scenes/CODY_home_identity.cpp",
               "cody-device/assets/cody/home-dashboard-fonts/generated/home_dashboard_fonts.cpp",
               "cody-device/assets/cody/scenes/generated/scene_font.cpp",
               "cody-device/assets/cody/scenes/generated/scene_body_font.cpp")
    definitions = ("CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX=1", "CODY_ENABLE_PEARL_JELLY=0")
    if voice_admission:
        includes += ("cody-device/components/LUNASHELL_tts/include",)
        definitions += ("CODY_TEST_VOICE_ADMISSION=1", "CODY_DEVICE_UI_ONLY=1", "EXT_RAM_BSS_ATTR=",
                        "CONFIG_LUNASHELL_BUILD_ENABLE_TTS=1", "CONFIG_LUNASHELL_BUILD_ENABLE_AUDIO=1",
                        "CONFIG_LUNASHELL_BUILD_AUDIO_OUTPUT_DRIVER_ES8311=1")
    if not voice_admission:
        # Link the foreground independently of onboarding. Its test doubles capture only
        # explicit Send, read and terminal retirement calls for the original identity.
        interrupt_executable = output / "interrupt-contract.exe"
        interrupt_sources = (
            "scripts/tests/cody_native/interrupt_contract.cpp",
            "cody-device/components/CODY_companion/src/scenes/CODY_interrupt.cpp",
            "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_events.cpp",
            "cody-device/components/CODY2D/src/CODY2D.cpp",
            "cody-device/components/CODY2D/src/CODY2D_text.cpp",
            "cody-device/components/CODY2D/src/CODY2D_controls.cpp",
            "cody-device/components/CODY2D/src/CODY2D_paths.cpp",
            "cody-device/assets/cody/home-dashboard-fonts/generated/home_dashboard_fonts.cpp",
            "cody-device/assets/cody/scenes/generated/scene_font.cpp",
            "cody-device/assets/cody/scenes/generated/scene_body_font.cpp",
        )
        interrupt = compile_command(compiler, includes, interrupt_sources, interrupt_executable, cxx_standard=20)
        run_stage(interrupt, output, "interrupt-compile")
        if capture_reply_ready:
            # Use Studio's actual RGB565 conversion and preserve the display's native resolution.
            sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
            from array import array
            from cody_native_rgb565 import native_rgb565_to_image

            with TemporaryDirectory(dir=output) as staging:
                directory = Path(staging)
                name = "reply-ready-observed" if reply_input else "reply-ready"
                frames = [directory / (name + ".rgb565"), directory / (name + "-details.rgb565")]
                command = [str(interrupt_executable), *(str(raw) for raw in frames)]
                if reply_input:
                    text_input = directory / "selected-turn.txt"
                    stage_reply_input(reply_input, text_input)
                    command.append(str(text_input))
                run_stage(command, output, "reply-ready-capture")
                for raw in frames:
                    pixels = array("H")
                    pixels.frombytes(raw.read_bytes())
                    native_rgb565_to_image(pixels).save(raw.with_suffix(".png"))
                for raw in frames:
                    png = raw.with_suffix(".png")
                    target = output / png.name
                    png.replace(target)
                    source = "supplied turn" if reply_input else "demonstration data"
                    print(f"Native ReplyReady foreground ({source}): {target}", flush=True)
            return
        run_stage([str(interrupt_executable)], output, "interrupt")

    command = compile_command(compiler, includes, sources, executable, definitions=definitions, cxx_standard=20)
    # Every excluded owner aborts if actually called. This also keeps MSVC's
    # symbol resolution strict before its unused-function removal takes place.
    if Path(compiler).stem.lower() == "cl":
        command.insert(1, "/Gy")
        command.extend(("/link", "/OPT:REF", "/INCREMENTAL:NO"))
    else:
        command[1:1] = ["-ffunction-sections", "-fdata-sections"]
        command.append("-Wl,--gc-sections")
    run_stage(command, output, f"{case}-compile")
    result = run_stage([str(executable)], output, case)
    if voice_admission and result.stdout:
        print(result.stdout, end="", flush=True)
