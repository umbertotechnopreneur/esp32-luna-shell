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

"""Build the PC graphics driver from Cody's production C++ sources."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))
from scripts.common.cody_native_checks import compile_command, resolve_compiler, run_stage
from scripts.common.cody_host_compiler import prepare_host_compiler, simulator_library_flags
from runtime_paths import QR_DIRECTORY, QR_INPUT_HASHES, read_native_build_input, simulator_library_path
from scripts.generators.generate_cody_simulator_audio import PET_ASSETS, select_pet_compiler, write_pet_assembler
from scripts.generators.cody_host_device_assets import IMAGES, write_device_image_assembler
from scripts.generators.generate_tts_assets import SOURCE as TTS_ASSETS, generate as generate_tts_assets

SOURCES = (
    "cody-device/simulator/native/CODY_host_graphics.cpp",
    "cody-device/simulator/native/CODY_host_display.cpp",
    "cody-device/simulator/native/CODY_host_bsp_display.cpp",
    "cody-device/simulator/native/CODY_host_qrcode.cpp",
    "cody-device/simulator/native/CODY_host_pairing.cpp",
    "cody-device/simulator/native/CODY_host_wifi.cpp",
    "cody-device/simulator/native/CODY_host_codex_services.cpp",
    "cody-device/simulator/native/CODY_host_optional_services.cpp",
    "cody-device/simulator/native/CODY_host_input.cpp",
    "cody-device/simulator/native/CODY_host_power.cpp",
    "cody-device/simulator/native/CODY_host_orientation_unavailable.cpp",
    "cody-device/simulator/native/CODY_host_time_owner.cpp",
    "cody-device/simulator/native/CODY_host_time_compat.cpp",
    "cody-device/simulator/native/CODY_host_time_io.cpp",
    "cody-device/simulator/native/CODY_host_personality_behavior.cpp",
    "cody-device/simulator/native/CODY_host_nvs.cpp",
    "cody-device/simulator/native/CODY_host_settings_bootstrap.cpp",
    "cody-device/simulator/native/CODY_host_liveness.cpp",
    "cody-device/components/LUNASHELL_platform/src/runtime/LUNASHELL_settings.cpp",
    "cody-device/components/LUNASHELL_platform/src/display/LUNASHELL_display_settings.cpp",
    "cody-device/simulator/native/CODY_host_ccp.cpp",
    "cody-device/simulator/native/CODY_host_event_presentation.cpp",
    "cody-device/simulator/native/CODY_host_standby.cpp",
    "cody-device/simulator/native/CODY_host_snapshot.cpp",
    "cody-device/simulator/native/CODY_host_onboarding_snapshot.cpp",
    "cody-device/simulator/native/CODY_host_studio_domain.cpp",
    "cody-device/simulator/native/CODY_host_plugin_display.cpp",
    "cody-device/simulator/native/CODY_host_boot_branding.cpp",
    "cody-device/simulator/native/CODY_host_muse.cpp",
    "cody-device/components/CODY_companion/src/rendering/CODY_muse_frame.cpp",
    "cody-device/components/CODY_companion/src/rendering/CODY_pixel_avatar.cpp",
    "cody-device/components/CODY_companion/src/scenes/CODY_pixel_demo.cpp",
    "cody-device/components/CODY_companion/src/scenes/CODY_guide_presenter.cpp",
    "cody-device/components/CODY_companion/src/runtime/CODY_settings.cpp",
    "cody-device/components/CODY_companion/src/runtime/CODY_settings_service.cpp",
    "cody-device/components/CODY_domain/src/CODY_state_receive.cpp",
    "cody-device/components/CODY_domain/src/CODY_state_json.cpp",
    "cody-device/components/CODY_domain/src/CODY_state_store.cpp",
    "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_events.cpp",
    "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_transaction.cpp",
    "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_pairing_service.cpp",
    "cody-device/components/LUNASHELL_platform/src/power/LUNASHELL_standby_resources.cpp",
    "cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_rtc_calendar.cpp",
    "cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_snapshot_aging.cpp",
    "cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_snapshot_names.cpp",
    "cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_snapshot_reports.cpp",
    "cody-device/components/LUNASHELL_platform/src/runtime/LUNASHELL_clock_policy.cpp",
    "cody-device/components/LUNASHELL_platform/src/http/LUNASHELL_http_json.cpp",
    "cody-device/components/CODY2D/src/CODY2D.cpp",
    "cody-device/components/CODY2D/src/CODY2D_paths.cpp",
    "cody-device/components/CODY2D/src/CODY2D_controls.cpp",
    "cody-device/components/CODY2D/src/CODY2D_text.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_rig.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_expression_catalog.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_response.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_character_direction.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_happiness.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_petting.cpp",
    "cody-device/components/CODY_companion/src/model/CODY_connection_personality.cpp",
    "cody-device/components/CODY_companion/src/rendering/CODY_dirty_plan.cpp",
    "cody-device/components/CODY_companion/src/rendering/CODY_personality.cpp",
    "cody-device/components/CODY_companion/src/rendering/CODY_jelly.cpp",
    "cody-device/components/CODY_companion/src/diagnostics/CODY_debug_views.cpp",
    "cody-device/components/CODY_companion/src/scenes/CODY_scene.cpp",
    "cody-device/components/CODY_companion/src/scenes/CODY_technical_panels.cpp",
    "cody-device/components/CODY_companion/src/scenes/CODY_home_dashboard.cpp",
    "cody-device/components/CODY_companion/src/scenes/CODY_home_identity.cpp",
    "cody-device/assets/cody/home-dashboard-fonts/generated/home_dashboard_fonts.cpp",
    "cody-device/assets/cody/personality-icons/generated/personality_icons.cpp",
    "cody-device/assets/cody/appearance/jelly-scanline/generated/cody_jelly_data.cpp",
    "cody-device/assets/cody/scenes/generated/scene_font.cpp",
    "cody-device/assets/cody/scenes/generated/scene_body_font.cpp",
)
MUSE_DIR = "cody-device/components/CODY_companion/third_party/muse"
MUSE_SOURCE = f"{MUSE_DIR}/muse_pixel.c"
INCLUDES = (
    "cody-device/simulator/native/platform",
    "cody-device/components/CODY2D/include",
    "cody-device/components/CODY_companion/include",
    "cody-device/components/CODY_domain/include",
    MUSE_DIR,
    "cody-device/components/CODY_companion/src/scenes",
    "cody-device/components/CODY_companion/src/runtime",
    "cody-device/components/LUNASHELL_boot/include",
    "cody-device/components/LUNASHELL_logger/include",
    "cody-device/components/LUNASHELL_platform/include",
    "cody-device/components/LUNASHELL_platform/src/snapshot",
    "cody-device/components/LUNASHELL_platform/src/power",
    "cody-device/assets/cody/rig/generated",
    "cody-device/assets/cody/scenes/generated",
    "cody-device/assets/cody/home-dashboard-fonts/generated",
    "cody-device/assets/cody/personality/generated",
    "cody-device/assets/cody/personality-icons/generated",
    "cody-device/assets/cody/appearance/jelly-scanline/generated",
    "cody-device/assets/branding/VibeWare/generated",
)
DEVICE_ONLY = frozenset((
    "cody-device/simulator/native/CODY_host_display.cpp",
    "cody-device/simulator/native/CODY_host_bsp_display.cpp",
    "cody-device/simulator/native/CODY_host_qrcode.cpp",
    "cody-device/simulator/native/CODY_host_pairing.cpp",
    "cody-device/simulator/native/CODY_host_wifi.cpp",
    "cody-device/simulator/native/CODY_host_codex_services.cpp",
    "cody-device/simulator/native/CODY_host_optional_services.cpp",
    "cody-device/simulator/native/CODY_host_input.cpp",
    "cody-device/simulator/native/CODY_host_power.cpp",
    "cody-device/simulator/native/CODY_host_orientation_unavailable.cpp",
    "cody-device/simulator/native/CODY_host_time_owner.cpp",
    "cody-device/simulator/native/CODY_host_time_compat.cpp",
    "cody-device/simulator/native/CODY_host_time_io.cpp",
    "cody-device/simulator/native/CODY_host_nvs.cpp",
    "cody-device/simulator/native/CODY_host_settings_bootstrap.cpp",
    "cody-device/simulator/native/CODY_host_liveness.cpp",
    "cody-device/simulator/native/CODY_host_onboarding_snapshot.cpp",
    "cody-device/simulator/native/CODY_host_studio_domain.cpp",
    "cody-device/simulator/native/CODY_host_plugin_display.cpp",
    "cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_snapshot_reports.cpp",
    "cody-device/components/LUNASHELL_platform/src/runtime/LUNASHELL_settings.cpp",
    "cody-device/components/LUNASHELL_platform/src/display/LUNASHELL_display_settings.cpp",
    "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_pairing_service.cpp",
    "cody-device/components/CODY_companion/src/runtime/CODY_settings.cpp",
    "cody-device/components/CODY_companion/src/runtime/CODY_settings_service.cpp",
))
BASE_DEFINITIONS = ("CODY_ENABLE_PEARL_JELLY=1", "CODY_HOST_SIMULATOR=1")
DEVICE_DEFINITIONS = ("CODY_HOST_DEVICE_RUNTIME=1",
    "CODY_DEVICE_UI_ONLY=1", "CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION=1",
    "CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY=1", "CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH=1",
    "CONFIG_LUNASHELL_BUILD_ENABLE_POWER_INPUTS=1",
    "CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD=1",
    "CONFIG_LUNASHELL_BUILD_ENABLE_WIFI=1", "CONFIG_LUNASHELL_BUILD_ENABLE_PROVISIONING=1",
    "CONFIG_LUNASHELL_BUILD_ENABLE_BLUETOOTH=1", "CODY_HOST_REAL_AUDIO=1",
    "CONFIG_LWIP_SNTP_MAX_SERVERS=3",
    "CONFIG_LUNASHELL_BUILD_ENABLE_AUDIO=1", "CONFIG_LUNASHELL_BUILD_AUDIO_OUTPUT_DRIVER_ES8311=1",
    "CONFIG_LUNASHELL_BUILD_AUDIO_INPUT_DRIVER_NONE=1")
DEVICE_AUDIO_SOURCES = (
    "cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_audio.cpp",
    "cody-device/components/CODY_companion/src/runtime/CODY_pet_audio.cpp",
    "cody-device/simulator/native/CODY_host_audio_codec.cpp",
    "cody-device/simulator/native/CODY_host_audio_winmm.cpp",
    "cody-device/simulator/native/CODY_host_audio_alsa.cpp",
    "cody-device/simulator/native/CODY_host_audio_afe.cpp",
    "cody-device/simulator/native/CODY_host_audio_runtime.cpp",
)
PC_VOICE_SOURCES = (
    "cody-device/simulator/native/CODY_host_voice.cpp",
    "cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_voice_input.cpp",
    "cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_voice_reply.cpp",
)
TTS_COMPONENT = ROOT / "cody-device/components/LUNASHELL_tts"
TTS_VENDOR = ROOT / "cody-device/third_party/espeak-ng"
TTS_HOST_DIR = ROOT / "cody-device/simulator/native/speech_platform"
TTS_FLASH_PROFILE = ROOT / "cody-device/config/sdkconfig/v1/features/tts-flash.defaults"
TTS_VENDOR_LIST = TTS_COMPONENT / "espeak-sources.txt"
TTS_OWNER = TTS_COMPONENT / "src/LUNASHELL_tts.cpp"
TTS_INCLUDES = (TTS_COMPONENT / "include", TTS_COMPONENT / "src", TTS_VENDOR,
                TTS_VENDOR / "libespeak-ng", TTS_VENDOR / "ucd/include", TTS_HOST_DIR,
                ROOT / "cody-device/components/esp32_s3_touch_amoled_1_75/include")


def speech_c_sources():
    return (*[TTS_COMPONENT / "src" / name for name in
              ("native_assets.c", "native_engine.c", "native_memory.c", "native_text.c")],
            *(TTS_VENDOR / name for name in TTS_VENDOR_LIST.read_text(encoding="utf-8").splitlines()),
            TTS_HOST_DIR / "CODY_host_espeak_compat.c")


def speech_definitions():
    flash = dict(line.split("=", 1) for line in TTS_FLASH_PROFILE.read_text(encoding="utf-8").splitlines()
                 if line.startswith("CONFIG_LUNASHELL_TTS_") and "=" in line)
    return ("CONFIG_LUNASHELL_BUILD_ENABLE_TTS=1", "CONFIG_LUNASHELL_TTS_LANGUAGE_ENGLISH=1",
            *(f"{name}={1 if value == 'y' else value}" for name, value in flash.items()))


DEVICE_UI_SOURCES = tuple("cody-device/components/CODY_companion/" + source for source in (
    "src/runtime/CODY_device_ui.cpp", "src/runtime/CODY_pet_service.cpp",
    "src/runtime/CODY_device_model.cpp", "src/runtime/CODY_device_effects.cpp",
    "src/model/CODY_battery_alerts.cpp", "src/scenes/CODY_onboarding.cpp",
    "src/scenes/CODY_device_view.cpp", "src/scenes/CODY_mascot_page.cpp", "src/scenes/CODY_codex_panels.cpp",
    "src/scenes/CODY_codex_browser.cpp", "src/scenes/CODY_system_info.cpp",
    "src/scenes/CODY_audio_view.cpp", "src/scenes/CODY_prices_view.cpp",
    "src/scenes/CODY_text_entry.cpp", "src/scenes/CODY_screensaver.cpp",
    "src/scenes/CODY_reset_countdown.cpp", "src/scenes/CODY_reset_countdown_screen.cpp",
    "src/model/CODY_settings_view.cpp", "src/scenes/CODY_wifi_list_presenter.cpp",
    "src/runtime/CODY_codex_audio.cpp", "src/runtime/CODY_notifications.cpp",
    "src/scenes/CODY_account_dashboard.cpp", "src/scenes/CODY_token_history.cpp",
    "src/diagnostics/CODY_status_overlay.cpp",
)) + ("cody-device/assets/cody/audio/codex-actions/generated/codex_audio_assets.cpp",)


# path: Exact source or library file whose byte identity is recorded.
# Raises OSError for unreadable inputs; absence is never replaced with a digest.
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


# device_runtime: Whether the full native simulator uses its hardware-facing sources.
# audio_sources: Playback and optional PC voice files selected for this device profile.
# ui_sources: Native display and pet sources admitted by this profile.
# Raises OSError for unreadable inputs or ValueError for escaped sources or unpinned managed QR bytes.
def source_provenance(device_runtime=False, audio_sources=(), ui_sources=DEVICE_UI_SOURCES):
    paths = {ROOT / source for source in (*SOURCES, MUSE_SOURCE)}
    paths.add(ROOT / "cody-device/simulator/native/CODY_host_settings.cpp")
    if device_runtime:
        paths.update(ROOT / source for source in QR_INPUT_HASHES)
        paths.update(ROOT / source for source in audio_sources)
        paths.update((ROOT / "cody-device/components/LUNASHELL_platform/src/audio").glob("*.hpp"))
        paths.update(ROOT / source for source in ui_sources)
        paths.update(ROOT / path for path in (
            "cody-device/simulator/native/CODY_host_device_bootstrap.hpp",
            "cody-device/simulator/native/CODY_host_audio_codec.hpp",
            "cody-device/simulator/native/CODY_host_studio_statistics.hpp",
            "cody-device/simulator/native/CODY_host_time_compat.hpp",
            "cody-device/simulator/native/CODY_host_bsp_display.hpp",
            "cody-device/components/LUNASHELL_platform/src/runtime/LUNASHELL_time.cpp",
        ))
        paths.update(ROOT / path for _, path in PET_ASSETS)
        paths.update(ROOT / path for _, path, _ in IMAGES)
        paths.add(ROOT / "scripts/generators/cody_host_device_assets.py")
        paths.add(ROOT / "scripts/generators/generate_cody_simulator_audio.py")
        paths.update(path for path in (ROOT / "cody-device/simulator/native/audio_platform").rglob("*")
                     if path.is_file() and path.suffix in (".h", ".hpp"))
        if sys.platform == "win32":
            paths.update((TTS_OWNER, TTS_VENDOR_LIST, TTS_FLASH_PROFILE,
                          ROOT / "scripts/generators/generate_tts_assets.py"))
            paths.update(speech_c_sources())
            paths.update(path for path in TTS_ASSETS.rglob("*") if path.is_file())
            paths.update(path for directory in TTS_INCLUDES for path in directory.rglob("*.h"))
            paths.update((TTS_COMPONENT / "include").glob("*.hpp"))
    for directory in INCLUDES:
        paths.update(path for path in (ROOT / directory).rglob("*")
                     if path.is_file() and path.suffix in (".h", ".hpp"))
    paths.update(ROOT / name for name in (
        "cody-device/assets/cody/palette/theme.json",
        "cody-device/assets/cody/cody.yaml", "cody-device/assets/cody/scenes/scenes.json",
        "cody-device/assets/cody/navigation.json", "cody-device/assets/cody/personality.yaml",
        "cody-device/assets/cody/appearance/jelly-scanline/skins.json",
        "scripts/generators/generate_cody_simulator_graphics.py",
        "cody-device/simulator/native/CODY_host_snapshot.hpp",
        "cody-device/simulator/native/CODY_host_onboarding_snapshot.hpp",
        "cody-device/simulator/native/CODY_host_pairing.hpp",
        "cody-device/simulator/native/CODY_host_wifi.hpp",
        "cody-device/simulator/native/CODY_host_display.hpp",
        "cody-device/components/LUNASHELL_boot/src/ui/VIBEWARE_boot_animation.c",
        "cody-device/assets/branding/VibeWare/generated/vibeware_boot_data.c",
        "scripts/common/cody_native_checks.py",
        "scripts/common/cody_host_compiler.py",
        "cody-device/simulator/windows/runtime_paths.py",
    ))
    sources = sorted(path.relative_to(ROOT).as_posix() for path in paths)
    return {source: hashlib.sha256(read_native_build_input(ROOT, source)).hexdigest()
            for source in sources}


# destination: Build-private compiler include path; nothing in the managed store is modified.
# Raises OSError on missing/unwritable inputs or ValueError if a pinned QR file changed.
def stage_qr_sources(destination):
    for relative in QR_INPUT_HASHES:
        output = destination / Path(relative).relative_to(QR_DIRECTORY)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_bytes(read_native_build_input(ROOT, relative))


# compiler: Existing native host driver.
# output: Artifact-owned temporary object to link into the C++ library.
def muse_compile_command(compiler, output):
    source = str(ROOT / MUSE_SOURCE)
    include = str(ROOT / MUSE_DIR)
    if Path(compiler).stem.lower() == "cl":
        return [compiler, "/nologo", "/TC", "/std:c11", "/O2", "/MD", "/c",
                f"/I{include}", source, f"/Fo{output}"]
    return [compiler, "-x", "c", "-std=c11", "-O2", *(["-fPIC"] if sys.platform != "win32" else []), "-c",
            f"-I{include}", source, "-o", str(output)]


# compiler: Existing host C compiler driver.
# inputs: Build-private copy of the hash-verified Espressif QR component inputs.
# output: Artifact-owned QR object; links Espressif's unmodified C encoder.
# Exception: None. This describes a command without invoking the compiler.
def qr_compile_command(compiler, inputs, output):
    source = str(inputs / "qrcodegen.c")
    include = str(inputs)
    if Path(compiler).stem.lower() == "cl":
        return [compiler, "/nologo", "/TC", "/std:c11", "/O2", "/MD", "/c",
                f"/I{include}", source, f"/Fo{output}"]
    return [compiler, "-x", "c", "-std=c11", "-O2", *(["-fPIC"] if sys.platform != "win32" else []), "-c",
            f"-I{include}", source, "-o", str(output)]


# staged_library: Successfully linked output owned by this unique build directory.
# library: Public mutable driver path; readers copy bytes before loading native code.
# manifest_path: Public provenance document, replaced only after complete serialization.
# inputs: Source hashes collected before compilation and checked again before publication.
# commands: Stable command descriptions independent of this build's staging directory.
# Raises original filesystem errors; incomplete publication is rejected by loader hashes.
def publish_runtime_build(staged_library, library, manifest_path, inputs, commands):
    manifest = {"schema": "cody.host-graphics.v1", "inputs": inputs,
                "command": commands, "library_sha256": digest(staged_library)}
    staged_manifest = staged_library.parent / "manifest.json"
    staged_manifest.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    # A reader between these two replacements rejects the mismatched pair.
    # Both files are complete; no reader can observe a partially written JSON file.
    os.replace(staged_library, library)
    os.replace(staged_manifest, manifest_path)


# argv: Optional host compiler, native device profile and explicit cache rebuild request.
# Raises original compiler, file, timeout or build errors; no simulator is executed.
def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler")
    parser.add_argument("--force", action="store_true")
    parser.add_argument("--device-runtime", action="store_true",
                        help="Build the isolated, experimental native device-owner variant")
    parser.add_argument("--standalone", action="store_true", help="Compile the 1.75C standalone device profile")
    args = parser.parse_args(argv)
    if args.standalone and not args.device_runtime:
        parser.error("--standalone requires --device-runtime")
    driver = "graphics-device" if args.device_runtime else "graphics"
    library = simulator_library_path(ROOT, "graphics-standalone" if args.standalone else driver)
    output = library.parent
    manifest_path = output / "manifest.json"
    compiler = select_pet_compiler(args.compiler) if args.device_runtime else (
        resolve_compiler(args.compiler) if args.compiler else prepare_host_compiler())
    audio_sources = ()
    if args.device_runtime:
        audio_sources = DEVICE_AUDIO_SOURCES if args.standalone else DEVICE_AUDIO_SOURCES + PC_VOICE_SOURCES
    ui_sources = DEVICE_UI_SOURCES if args.device_runtime else ()
    if args.standalone:
        ui_sources += (
            "cody-device/components/CODY_companion/src/model/CODY_standalone_pet.cpp",
            "cody-device/components/CODY_companion/src/model/CODY_choreography.cpp",
            "cody-device/components/CODY_companion/src/runtime/CODY_standalone_profile.cpp",
            "cody-device/components/CODY_companion/src/runtime/CODY_openai_setup_portal.cpp",
            "cody-device/components/CODY_companion/src/runtime/CODY_recorded_voice.cpp",
            "cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_voice_reply.cpp",
            "cody-device/simulator/native/CODY_host_standalone_live.cpp",
            "cody-device/components/CODY_companion/src/scenes/CODY_openai_setup_view.cpp",
        )
    inputs = source_provenance(args.device_runtime, audio_sources, ui_sources)
    output.mkdir(parents=True, exist_ok=True)
    muse_object = output / "muse_pixel.obj"
    qr_object = output / "qrcodegen.obj"
    muse_command = muse_compile_command(compiler, muse_object)
    qr_inputs = output / "qr-inputs"
    qr_command = qr_compile_command(compiler, qr_inputs, qr_object)
    legacy_only = frozenset((
        "cody-device/simulator/native/CODY_host_graphics.cpp",
        "cody-device/simulator/native/CODY_host_personality_behavior.cpp",
        "cody-device/simulator/native/CODY_host_event_presentation.cpp",
        "cody-device/components/CODY_companion/src/model/CODY_expression_catalog.cpp",
        "cody-device/components/CODY_companion/src/rendering/CODY_jelly.cpp",
    ))
    sources = tuple(source for source in SOURCES if source not in legacy_only) if args.device_runtime else tuple(source for source in SOURCES if source not in DEVICE_ONLY) + (
        "cody-device/simulator/native/CODY_host_settings.cpp",)
    # Stable artifact paths are remapped into the private staging directory.
    pet_assembly = output / "cody_host_pet.S"
    image_assembly = output / "cody_host_images.S"
    pet_object = pet_assembly.with_suffix(".obj")
    image_object = image_assembly.with_suffix(".obj")
    objects = (muse_object, qr_object, pet_object, image_object) if args.device_runtime else (muse_object,)
    compile_stages = [("muse", muse_command)]
    if args.device_runtime:
        compile_stages.extend((
            ("qr", qr_command),
            ("pet-assembly", [compiler, "-x", "assembler", "-c", str(pet_assembly), "-o", str(pet_object)]),
            ("image-assembly", [compiler, "-x", "assembler", "-c", str(image_assembly), "-o", str(image_object)]),
        ))
    definitions = BASE_DEFINITIONS
    if args.device_runtime:
        definitions = ("CODY_ENABLE_PEARL_JELLY=0", "CODY_HOST_SIMULATOR=1") + DEVICE_DEFINITIONS
        definitions += (f"CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX={int(not args.standalone)}",
                        f"CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT={int(not args.standalone)}")
        if args.standalone:
            definitions += ("CONFIG_LUNA_SHELL_CODY_STANDALONE=1", "CONFIG_LUNASHELL_BUILD_ENABLE_IMU=1")
    includes = (("cody-device/simulator/native/audio_platform",) + INCLUDES +
                ("cody-device/assets/cody/audio/codex-actions/generated", qr_inputs, qr_inputs / "include")) if args.device_runtime else INCLUDES
    speech_enabled = args.device_runtime and sys.platform == "win32"
    if speech_enabled:
        definitions += speech_definitions()
        includes += TTS_INCLUDES
        speech_sources = speech_c_sources()
        speech_objects = tuple(output / "speech" / source.with_suffix(".obj").name for source in speech_sources)
        c_flags = ["-x", "c", "-std=gnu17", "-O2", "-D_USE_MATH_DEFINES"]
        c_flags += [f"-D{definition}" for definition in definitions]
        c_flags += [f"-I{ROOT / directory}" for directory in includes]
        compile_stages.extend((f"speech-{obj.stem}", [compiler, *c_flags, "-c", str(source), "-o", str(obj)])
                              for source, obj in zip(speech_sources, speech_objects, strict=True))
        sources += (TTS_OWNER, output / "speech/tts_assets.cpp")
        objects += speech_objects
    native_sources = (*sources, *audio_sources, *ui_sources)
    forced_include = []
    if args.device_runtime and sys.platform == "win32":
        forced_include = ["-include", str(ROOT / "cody-device/simulator/native/platform/cody_host_posix_time.h")]
    parallel_standalone = args.standalone and sys.platform == "win32"
    if parallel_standalone:
        native_objects = []
        for index, source in enumerate(native_sources):
            obj = output / f"unit-{index:03d}-{Path(source).stem}.obj"
            native_objects.append(obj)
            unit_command = compile_command(compiler, includes, (source,), obj, definitions, cxx_standard=20)
            unit_command[1:1] = ["-c", *forced_include]
            compile_stages.append((obj.stem, unit_command))
        template_command = [compiler, *map(str, (*native_objects, *objects)), "-o", str(library)]
    else:
        template_command = compile_command(compiler, includes, (*native_sources, *objects), library,
                                           definitions, cxx_standard=20)
        template_command[1:1] = forced_include
    template_command += simulator_library_flags(compiler, library)
    if args.device_runtime:
        template_command += (["-lwinmm", "-Wl,/errorlimit:0"] if sys.platform == "win32" else ["-ldl"])
    commands = [command for _, command in compile_stages] + [template_command]
    # A cached library is usable only when both its sources and its binary agree.
    if not args.force and manifest_path.is_file() and library.is_file():
        previous = json.loads(manifest_path.read_text(encoding="utf-8"))
        if (previous.get("schema") == "cody.host-graphics.v1" and
                previous.get("inputs") == inputs and previous.get("command") == commands and
                previous.get("library_sha256") == digest(library)):
            print(f"Cody C++ graphics driver already current: {library}")
            return
    # Compile into a unique directory. Failed or interrupted tools cannot truncate
    # the previous driver, overwrite another build's objects or replace provenance.
    staging = output / "staging" / uuid.uuid4().hex
    staging.mkdir(parents=True)
    # original: Stable command whose artifact-owned paths are scoped to this build.
    def staged_command(original):
        return [part.replace(str(output), str(staging)) for part in original]

    if args.device_runtime:
        write_pet_assembler(staging / pet_assembly.name)
        write_device_image_assembler(staging / image_assembly.name)
        stage_qr_sources(staging / qr_inputs.name)
    if speech_enabled:
        generate_tts_assets("flash", staging / "speech")
    link_command = staged_command(template_command)
    if parallel_standalone:
        workers = min(8, os.cpu_count() or 1)
        with ThreadPoolExecutor(max_workers=workers) as pool:
            pending = [pool.submit(run_stage, staged_command(command), staging, name)
                       for name, command in compile_stages]
            try:
                for completed in as_completed(pending):
                    completed.result()
            except BaseException:
                for future in pending:
                    future.cancel()
                raise
        # Keep a long list of object paths out of the Windows process command line.
        response = staging / "link.rsp"
        arguments = [part.replace("\\", "/") for part in link_command[1:]]
        response.write_text(subprocess.list2cmdline(arguments) + "\n", encoding="utf-8")
        run_stage([compiler, f"@{response}"], staging, "link")
    else:
        for name, command in compile_stages:
            run_stage(staged_command(command), staging, name)
        run_stage(link_command, staging, "compile", timeout_seconds=480 if args.standalone else 240)
    if source_provenance(args.device_runtime, audio_sources, ui_sources) != inputs:
        raise ValueError("Native runtime inputs changed during compilation; previous build retained")
    publish_runtime_build(staging / library.name, library, manifest_path, inputs, commands)
    print(f"Cody C++ graphics driver compiled: {library}")


if __name__ == "__main__":
    main()
