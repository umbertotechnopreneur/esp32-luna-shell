#!/usr/bin/env python3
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

"""Validate the versioned firmware-profile and dependency-closure contract."""

import json
import argparse
from pathlib import Path

import sys
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from common.source_contracts import read_component_source
import re


ROOT = Path(__file__).resolve().parents[2]
CATALOG_PATH = ROOT / "cody-device/config" / "sdkconfig" / "v1" / "catalog.json"


# relative: Requested source; split implementation families are read together.
# Raises OSError or UnicodeError when a required source is unavailable.
def read(relative: str) -> str:
    return read_component_source(ROOT / relative)


def require(text: str, fragment: str, label: str) -> None:
    if fragment not in text:
        raise AssertionError(f"{label} is missing {fragment!r}")


def resolve_relative(relative: object, label: str) -> Path:
    if not isinstance(relative, str) or not relative or Path(relative).is_absolute():
        raise AssertionError(f"{label} must be a non-empty repository-relative path")
    path_root = ROOT if Path(relative).parts[0] == "artifacts" else ROOT / "cody-device"
    resolved = (path_root / relative).resolve(strict=False)
    try:
        resolved.relative_to(path_root)
    except ValueError as error:
        raise AssertionError(f"{label} escapes the repository: {relative}") from error
    return resolved


# argv: Optional explicit variant selection; absence validates the entire catalog.
# Raises AssertionError when a selected profile or its dependency lock violates the contract.
def main(argv=None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant", choices=(
        "headless", "display-touch", "cody-companion", "leg-edition", "ui-minimal",
        "connected", "full", "full-distance", "cody-companion-wake-word", "cody-standalone-wake-word", "full-wake-word",
        "cody-companion-tts-sd", "cody-companion-tts-flash", "full-tts-sd", "full-tts-flash",
    ))
    args = parser.parse_args(argv)
    catalog = json.loads(CATALOG_PATH.read_text(encoding="utf-8"))
    if catalog.get("schema_version") != 1:
        raise AssertionError("profile catalog schema_version must be 1")
    if catalog.get("default_variant") != "cody-companion":
        raise AssertionError("cody-companion must be the default firmware variant in this branch")
    variants = catalog.get("variants")
    if not isinstance(variants, dict) or set(variants) != {
        "headless",
        "display-touch",
        "cody-companion",
        "leg-edition",
        "ui-minimal",
        "connected",
        "full",
        "full-distance",
        "cody-companion-wake-word",
        "cody-standalone-wake-word",
        "full-wake-word",
        "cody-companion-tts-sd",
        "cody-companion-tts-flash",
        "full-tts-sd",
        "full-tts-flash",
    }:
        raise AssertionError("profile catalog variants are incomplete or unexpected")

    identities: set[tuple[str, str]] = set()
    lock_owners: dict[Path, str] = {}
    sdkconfigs: set[Path] = set()
    build_dirs: set[str] = set()
    for variant_name, variant in variants.items():
        if args.variant is not None and variant_name != args.variant:
            continue
        if not isinstance(variant, dict):
            raise AssertionError(f"variant {variant_name} must be an object")
        profile_name = variant.get("profile")
        identity = (profile_name, variant.get("feature"))
        expected_name = (
            identity[0] if identity[1] == "none" else f"{identity[0]}-{identity[1]}"
        )
        if expected_name != variant_name or identity in identities:
            raise AssertionError(f"variant identity mismatch: {variant_name}")
        identities.add(identity)

        defaults = variant.get("defaults")
        if not isinstance(defaults, list) or len(defaults) < 4:
            raise AssertionError(f"variant {variant_name} has no complete defaults chain")
        for index, default in enumerate(defaults):
            path = resolve_relative(default, f"{variant_name}.defaults[{index}]")
            if not path.is_file() or "cody-device/config/sdkconfig/v1/" not in path.as_posix():
                raise AssertionError(f"missing versioned defaults file: {default}")

        roots = variant.get("component_roots")
        if not isinstance(roots, list) or "main" not in roots or len(roots) != len(set(roots)):
            raise AssertionError(f"variant {variant_name} has invalid component roots")
        native_cody = profile_name in {"cody-companion", "cody-standalone"}
        cody_wake_word = native_cody and identity[1] == "wake-word"
        tts_backend = (identity[1] if identity[1] in {"tts-sd", "tts-flash"}
                       else "tts-flash" if cody_wake_word else None)
        tts_enabled = tts_backend is not None
        if ("LUNASHELL_tts" in roots) != tts_enabled:
            raise AssertionError(f"{variant_name} must admit TTS only through explicit opt-in")
        if tts_enabled and not (native_cody or profile_name == "full"):
            raise AssertionError(f"{variant_name} has an unsupported TTS composition")
        backend_layers = {backend: f"config/sdkconfig/v1/features/{backend}.defaults"
                          for backend in ("tts-sd", "tts-flash")}
        selected_backends = [layer for layer in defaults if layer in backend_layers.values()]
        expected_backends = [backend_layers[tts_backend]] if tts_enabled else []
        if selected_backends != expected_backends:
            raise AssertionError(f"{variant_name} must select exactly its declared TTS backend defaults")
        voice_layer = "config/sdkconfig/v1/features/cody-voice-input.defaults"
        if identity == ("cody-companion", "wake-word"):
            ordered_layers = ("config/sdkconfig/v1/features/wake-word.defaults",
                              backend_layers["tts-flash"], voice_layer)
            if any(defaults.count(layer) != 1 for layer in ordered_layers):
                raise AssertionError("Cody wake-word requires one recognition, flash TTS and voice-input layer")
            positions = [defaults.index(layer) for layer in ordered_layers]
            if positions != sorted(positions):
                raise AssertionError("Cody wake-word must apply recognition, flash TTS and voice input in order")
            flash_defaults = resolve_relative(backend_layers["tts-flash"], "Cody wake-word flash TTS").read_text(encoding="utf-8")
            require(flash_defaults, "CONFIG_LUNASHELL_BUILD_ENABLE_TTS=y", "Cody wake-word speech opt-in")
            require(flash_defaults, "CONFIG_LUNASHELL_TTS_DATA_FLASH=y", "Cody wake-word speech backend")
            voice_defaults = resolve_relative(voice_layer, "Cody wake-word voice input").read_text(encoding="utf-8")
            require(voice_defaults, "CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT=y", "Cody wake-word PC voice handoff")
        elif voice_layer in defaults:
            raise AssertionError(f"{variant_name} must exclude the Cody wake-word voice-input layer")
        if profile_name == "cody-standalone":
            layer = "config/sdkconfig/v1/profiles/cody-standalone.defaults"
            if layer not in defaults or defaults.index(layer) <= defaults.index("config/sdkconfig/v1/profiles/cody-companion.defaults"):
                raise AssertionError("Cody Standalone must override the shared native Cody defaults")
            standalone = resolve_relative(layer, "standalone profile").read_text(encoding="utf-8")
            require(standalone, "CONFIG_LUNA_SHELL_CODY_STANDALONE=y", "standalone first meeting")
            require(standalone, "CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX=n", "standalone offline startup")
        if profile_name == "headless" and roots != ["main"]:
            raise AssertionError("headless must admit only the main transitive root")
        if profile_name in {"connected", "full"}:
            for required_root in ("esp_http_server", "espressif__network_provisioning"):
                if required_root not in roots:
                    raise AssertionError(f"{variant_name} is missing root {required_root}")
        if native_cody:
            if "espressif__network_provisioning" not in roots:
                raise AssertionError("Cody requires the provisioning owner")
            http_enabled = False
            for default in defaults:
                default_path = resolve_relative(default, f"{variant_name}.defaults")
                for line in default_path.read_text(encoding="utf-8").splitlines():
                    if line == "CONFIG_LUNASHELL_BUILD_ENABLE_HTTP_API=y":
                        http_enabled = True
                    elif line == "CONFIG_LUNASHELL_BUILD_ENABLE_HTTP_API=n":
                        http_enabled = False
            if ("esp_http_server" in roots) != http_enabled:
                raise AssertionError(f"{variant_name} HTTP root disagrees with its ordered profile defaults")
        if not native_cody and profile_name not in {"headless", "display-touch"} and "espressif__esp_board_manager" not in roots:
            raise AssertionError(f"{variant_name} is missing the HAL board-manager root")
        if native_cody or profile_name == "display-touch":
            if "esp32_s3_touch_amoled_1_75" not in roots:
                raise AssertionError(f"{variant_name} must admit the physical BSP")
            if any("lvgl" in root or "brookesia" in root or root == "LUNASHELL_app" for root in roots):
                raise AssertionError(f"{variant_name} must not admit a GUI root")
        if native_cody and not {"CODY2D", "CODY_companion"}.issubset(roots):
            raise AssertionError("cody-companion must admit its local renderer and consumer")

        component_dirs = variant.get("component_dirs")
        if not isinstance(component_dirs, list) or len(component_dirs) != len(
            set(component_dirs)
        ):
            raise AssertionError(f"variant {variant_name} has invalid component dirs")
        resolved_component_dirs = [
            resolve_relative(path, f"{variant_name}.component_dirs")
            for path in component_dirs
        ]
        if any(not (path / "CMakeLists.txt").is_file() for path in resolved_component_dirs):
            raise AssertionError(f"variant {variant_name} has a non-component directory")
        tts_dir = (ROOT / "cody-device/components/LUNASHELL_tts").resolve()
        if (tts_dir in resolved_component_dirs) != tts_enabled:
            raise AssertionError(f"{variant_name} must discover the TTS component only when selected")
        expected_base_dirs = {
            (ROOT / "cody-device/main").resolve(),
            (ROOT / "cody-device/components/LUNASHELL_logger").resolve(),
            (ROOT / "cody-device/components/LUNASHELL_platform").resolve(),
        }
        if not expected_base_dirs.issubset(resolved_component_dirs):
            raise AssertionError(f"variant {variant_name} is missing a base component dir")
        app_dir = (ROOT / "cody-device/components/LUNASHELL_app").resolve()
        bsp_dir = (ROOT / "cody-device/components/esp32_s3_touch_amoled_1_75").resolve()
        if profile_name == "headless" and (
            app_dir in resolved_component_dirs or bsp_dir in resolved_component_dirs
        ):
            raise AssertionError("headless must not discover app or BSP manifests")
        if (native_cody or profile_name == "display-touch") and (
            bsp_dir not in resolved_component_dirs or app_dir in resolved_component_dirs
        ):
            raise AssertionError(f"{variant_name} must discover the BSP without the Luna app")

        lock = resolve_relative(variant.get("dependency_lock"), f"{variant_name}.lock")
        if not lock.is_file() or lock.stat().st_size == 0:
            raise AssertionError(f"missing canonical dependency lock: {lock}")
        lock_text = lock.read_text(encoding="utf-8")
        lock_dependencies = set(
            re.findall(r"(?m)^  ([^ \r\n][^:]*):\s*$", lock_text)
        )
        if profile_name == "headless":
            if lock_dependencies != {"idf"}:
                raise AssertionError("headless dependency lock must contain only ESP-IDF")
        elif native_cody or profile_name == "display-touch":
            if not {"idf", "espressif/esp_lcd_co5300", "waveshare/esp_lcd_touch_cst9217"}.issubset(lock_dependencies):
                raise AssertionError(f"{variant_name} lock must contain display and touch drivers")
            if any("lvgl" in dependency or "brookesia" in dependency for dependency in lock_dependencies):
                raise AssertionError(f"{variant_name} lock must not contain the GUI stack")
            if native_cody and not {
                "espressif/network_provisioning", "espressif/esp_codec_dev",
                "waveshare/qmi8658", "cube32esp/xpowerslib",
            }.issubset(lock_dependencies):
                raise AssertionError("cody-companion lock is missing selected connected hardware")
        else:
            required_dependencies = {
                "espressif/esp_board_manager",
                "joltwallet/littlefs",
            }
            if not required_dependencies.issubset(lock_dependencies):
                raise AssertionError(f"{variant_name} lock is missing its UI closure")
            connected_dependency = "espressif/network_provisioning"
            full_dependencies = {"waveshare/qmi8658", "cube32esp/xpowerslib"}
            if profile_name == "ui-minimal" and (
                connected_dependency in lock_dependencies
                or full_dependencies.intersection(lock_dependencies)
            ):
                raise AssertionError("ui-minimal lock contains connected/full hardware")
            if profile_name == "connected":
                if connected_dependency not in lock_dependencies:
                    raise AssertionError("connected lock is missing provisioning")
                if full_dependencies.intersection(lock_dependencies):
                    raise AssertionError("connected lock contains full hardware")
            if profile_name == "full" and not (
                {connected_dependency} | full_dependencies
            ).issubset(lock_dependencies):
                raise AssertionError(f"{variant_name} lock is missing full hardware")
        if variant.get("feature") == "wake-word":
            if "espressif__esp-sr" not in roots or "espressif/esp-sr" not in lock_dependencies:
                raise AssertionError(f"{variant_name} must resolve ESP-SR in its isolated dependency closure")
            if "config/sdkconfig/v1/features/wake-word.defaults" not in defaults:
                raise AssertionError(f"{variant_name} must use the shared wake-word defaults")
        elif "espressif__esp-sr" in roots:
            raise AssertionError(f"{variant_name} must keep opt-in ESP-SR out of its root list")
        sdkconfig = resolve_relative(
            variant.get("generated_sdkconfig"), f"{variant_name}.sdkconfig"
        )
        build_dir = variant.get("default_build_dir")
        if not isinstance(build_dir, str) or not (
            build_dir == "artifacts"
            or build_dir.startswith("artifacts/")
            or build_dir.startswith("artifacts\\")
        ):
            raise AssertionError(
                f"variant {variant_name} build output must remain under artifacts/"
            )
        # The canonical lock is a read-only input copied to each build directory.
        # Both native wake-word images consume the same pinned third-party packages.
        lock_owner = "cody-companion-wake-word" if cody_wake_word else variant_name
        if lock_owners.setdefault(lock, lock_owner) != lock_owner:
            raise AssertionError(f"variant {variant_name} reuses an unrelated dependency lock")
        if sdkconfig in sdkconfigs or build_dir in build_dirs:
            raise AssertionError(f"variant {variant_name} reuses mutable build state")
        sdkconfigs.add(sdkconfig)
        build_dirs.add(build_dir)

    for removed in ("sdkconfig.defaults", "sdkconfig.distance.defaults"):
        for candidate in (ROOT / removed, ROOT / "cody-device" / removed):
            if candidate.exists():
                raise AssertionError(f"obsolete monolithic defaults remain: {candidate.relative_to(ROOT)}")

    standalone_defaults = read("cody-device/config/sdkconfig/v1/profiles/display-touch.defaults")
    for flag in (
        "CONFIG_LUNASHELL_BUILD_PROFILE_DISPLAY_TOUCH=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_UI=n",
    ):
        require(standalone_defaults, flag, "standalone mandatory display/touch contract")

    cody_defaults = read("cody-device/config/sdkconfig/v1/profiles/cody-companion.defaults")
    for flag in (
        "CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_WIFI=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_BLUETOOTH=y",
        "CONFIG_LUNASHELL_BUILD_ENABLE_UI=n",
        "CONFIG_LUNASHELL_BUILD_ENABLE_GNSS=n",
    ):
        require(cody_defaults, flag, "Cody mandatory hardware and GUI exclusion contract")

    selectors = {
        "full": "CONFIG_LUNASHELL_BUILD_PROFILE_FULL=y",
        "connected": "CONFIG_LUNASHELL_BUILD_PROFILE_CONNECTED=y",
        "ui-minimal": "CONFIG_LUNASHELL_BUILD_PROFILE_UI_MINIMAL=y",
        "headless": "CONFIG_LUNASHELL_BUILD_PROFILE_HEADLESS=y",
    }
    for profile, selector in selectors.items():
        text = read(f"cody-device/config/sdkconfig/v1/profiles/{profile}.defaults")
        if [line for line in text.splitlines() if line.startswith("CONFIG_")] != [selector]:
            raise AssertionError(f"profile {profile} must select exactly {selector}")

    base_defaults = read("cody-device/config/sdkconfig/v1/base.defaults")
    require(
        base_defaults,
        "CONFIG_COMPILER_CXX_EXCEPTIONS=y",
        "shared settings allocation-error policy",
    )

    entrypoint = read("scripts/device.ps1")
    require(entrypoint, "Invoke-DeviceCommand -RequestedAction $Action -Options $dispatch",
            "public device command delegation")
    dispatcher = read("scripts/common/Commands.ps1")
    require(dispatcher, "& (Join-Path $ProjectRoot 'scripts/commands/firmware.ps1') @firmwareOptions",
            "private firmware command delegation")
    firmware = read("scripts/commands/firmware.ps1")
    for fragment in (
        '$FirmwareRoot = Join-Path $ProjectRoot "cody-device"',
        '$profileCatalogPath = Join-Path $FirmwareRoot "config/sdkconfig/v1/catalog.json"',
        "$SelectedProfileVariant.defaults",
        "$SelectedProfileVariant.component_roots",
        "$SelectedProfileVariant.component_dirs",
        "$SelectedProfileVariant.dependency_lock",
        "$SelectedProfileVariant.generated_sdkconfig",
        "$SelectedProfileVariant.default_build_dir",
        "$env:LUNASHELL_PROFILE_COMPONENT_ROOTS",
        "$env:LUNASHELL_PROFILE_COMPONENT_DIRS",
        '"-DSDKCONFIG=$ProfileSdkconfigPath"',
        '"-DLUNASHELL_DEPENDENCIES_LOCK=',
        "Initialize-WorkingDependencyLock",
        "Invoke-ProfileConfiguration",
        "Invoke-ProfileConfiguration $BuildDir $true",
        '"-DIDF_TARGET=esp32s3"',
        "Assert-WorkingDependencyLock",
        "Publish-WorkingDependencyLock",
        '"schema=1"',
        '"profile=$Profile"',
        '"feature=$Feature"',
    ):
        require(firmware, fragment, "catalog-driven firmware profile owner")
    if "ExtraDefaults" in firmware:
        raise AssertionError("free-form defaults can alias canonical profile state")

    kconfig = read("cody-device/main/Kconfig.projbuild")
    for symbol in (
        "LUNASHELL_BUILD_PROFILE_SCHEMA_VERSION",
        "LUNASHELL_BUILD_BOARD_PROFILE_WAVESHARE_ESP32S3_TOUCH_AMOLED_1_75",
        "LUNASHELL_BUILD_PROFILE_FULL",
        "LUNASHELL_BUILD_PROFILE_CONNECTED",
        "LUNASHELL_BUILD_PROFILE_UI_MINIMAL",
        "LUNASHELL_BUILD_PROFILE_HEADLESS",
        "LUNASHELL_BUILD_PROFILE_DISPLAY_TOUCH",
        "LUNASHELL_BUILD_PROFILE_CODY_COMPANION",
        "LUNASHELL_BUILD_ENABLE_DISPLAY",
        "LUNASHELL_BUILD_ENABLE_TOUCH",
        "LUNASHELL_BUILD_ENABLE_REMOVABLE_STORAGE",
        "LUNASHELL_BUILD_ENABLE_HTTP_API",
    ):
        require(kconfig, symbol, "Kconfig profile contract")

    root_cmake = read("cody-device/CMakeLists.txt")
    for fragment in (
        "LUNASHELL_PROFILE_COMPONENT_ROOTS",
        "LUNASHELL_PROFILE_COMPONENT_DIRS",
        'set(COMPONENTS "$ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS}")',
        '"$ENV{IDF_PATH}/components;$ENV{LUNASHELL_PROFILE_COMPONENT_DIRS}"',
        "LUNASHELL_DEPENDENCIES_LOCK",
        "idf_build_set_property(\n    DEPENDENCIES_LOCK",
    ):
        require(root_cmake, fragment, "pre-Kconfig profile roots and lock")

    main_manifest = read("cody-device/main/idf_component.yml")
    for dependency in (
        "esp_board_manager",
        "brookesia_hal_adaptor",
        "brookesia_service_device",
        "brookesia_gui_lvgl",
        "brookesia_system_core",
        "brookesia_lib_utils",
        "littlefs",
    ):
        match = re.search(
            rf"(?ms)^  [^\n]*{re.escape(dependency)}:[^\n]*\n"
            rf"(?:(?:    .*\n)*)?    rules:\n"
            rf"      - if: \"\$CONFIG\{{LUNASHELL_BUILD_ENABLE_UI\}} == True\"",
            main_manifest,
        )
        if match is None:
            raise AssertionError(f"main manifest dependency is not UI-gated: {dependency}")

    platform_cmake = read("cody-device/components/LUNASHELL_platform/CMakeLists.txt")
    for fragment in (
        "LUNASHELL_platform_uses_waveshare_bsp OFF",
        '"src/storage/LUNASHELL_storage_stub.cpp"',
        "CONFIG_LUNASHELL_BUILD_ENABLE_REMOVABLE_STORAGE",
        "CONFIG_LUNASHELL_BUILD_ENABLE_HTTP_API",
    ):
        require(platform_cmake, fragment, "platform profile closure")
    platform_manifest = read("cody-device/components/LUNASHELL_platform/idf_component.yml")
    require(
        platform_manifest,
        '$CONFIG{LUNASHELL_BUILD_ENABLE_PROVISIONING} == True',
        "provisioning dependency gate",
    )

    storage_stub = read("cody-device/components/LUNASHELL_platform/src/storage/LUNASHELL_storage_stub.cpp")
    require(storage_stub, "reportStorage(report)", "disabled storage snapshot")
    if storage_stub.count("ESP_ERR_NOT_SUPPORTED") < 3:
        raise AssertionError("disabled storage operations must remain explicitly unsupported")

    power_stub = read("cody-device/components/LUNASHELL_platform/src/power/LUNASHELL_power_stub.cpp")
    require(
        power_stub,
        "LUNASHELL_power_manager_note_ui_standby_result",
        "disabled power UI acknowledgement",
    )
    provisioning_stub = read(
        "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_provisioning_stub.cpp"
    )
    require(
        provisioning_stub,
        "LUNASHELL_provisioning_failure_reason",
        "disabled provisioning failure state",
    )

    hardware = read("cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_hardware.cpp")
    require(hardware, "Shared BSP I2C: not required by build profile", "headless I2C gate")
    require(
        hardware,
        "unavailable_publication_error",
        "disabled IMU publication scope",
    )

    time_source = read("cody-device/components/LUNASHELL_platform/src/runtime/LUNASHELL_time.cpp")
    for fragment in (
        "#if CONFIG_LUNASHELL_BUILD_ENABLE_WIFI\n#include \"esp_netif.h\"",
        "#if !CONFIG_LUNASHELL_BUILD_ENABLE_WIFI",
        "return ESP_ERR_NOT_SUPPORTED;",
    ):
        require(time_source, fragment, "headless time-service network gate")

    print(f"Firmware build profile verification passed ({args.variant or 'entire catalog'})")


if __name__ == "__main__":
    main()
