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

"""Static contract checks for the Battery UI and its navigation routes."""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path
from typing import Any


ROOT = Path(__file__).resolve().parents[2]
CANONICAL_GUI = ROOT / "cody-device/components/LUNASHELL_app/gui/root.json"
GENERATED_BATTERY = (
    ROOT / "cody-device/components/LUNASHELL_app/package/res/screen_battery.json"
)
POWER_METRIC_TEMPLATE = (
    ROOT / "cody-device/components/LUNASHELL_app/package/res/templates/LUNASHELL_power_metric.json"
)


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def require_contains(text: str, fragment: str, source: str) -> None:
    require(fragment in text, f"{fragment!r} missing from {source}")


def forbid_contains(text: str, fragment: str, source: str) -> None:
    require(fragment not in text, f"{fragment!r} must not appear in {source}")


def require_regex(text: str, pattern: str, source: str) -> re.Match[str]:
    match = re.search(pattern, text, flags=re.DOTALL)
    require(match is not None, f"/{pattern}/ missing from {source}")
    return match


def read(relative: str) -> str:
    return ROOT.joinpath(relative).read_text(encoding="utf-8")


def load_json(path: Path) -> dict[str, Any]:
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as error:
        relative = path.relative_to(ROOT)
        raise AssertionError(
            f"invalid JSON {relative}:{error.lineno}:{error.colno}: "
            f"{error.msg}"
        ) from error
    require(isinstance(document, dict), f"{path.relative_to(ROOT)} is not an object")
    return document


def walk_dicts(value: Any):
    if isinstance(value, dict):
        yield value
        for child in value.values():
            yield from walk_dicts(child)
    elif isinstance(value, list):
        for child in value:
            yield from walk_dicts(child)


def find_asset(document: dict[str, Any], asset_id: str, source: str) -> dict:
    matches = [
        asset
        for asset in document["assets"]
        if isinstance(asset, dict) and asset.get("id") == asset_id
    ]
    require(bool(matches), f"{asset_id!r} missing from {source}")
    require(len(matches) == 1, f"{asset_id!r} is duplicated in {source}")
    return matches[0]


def find_node(root: dict[str, Any], node_id: str, source: str) -> dict:
    matches = [
        node for node in walk_dicts(root) if node.get("id") == node_id
    ]
    require(bool(matches), f"{node_id!r} missing from {source}")
    require(len(matches) == 1, f"{node_id!r} is duplicated in {source}")
    return matches[0]


def require_binding(
    node: dict[str, Any],
    property_name: str,
    binding_name: str,
    source: str,
) -> None:
    actual = node.get("bindings", {}).get(property_name)
    require(
        actual == binding_name,
        f"{source} binding {property_name!r}: "
        f"{actual!r} != {binding_name!r}",
    )


def function_text(text: str, signature: str, source: str) -> str:
    signature_at = text.find(signature)
    require(signature_at >= 0, f"{signature!r} missing from {source}")
    body_at = text.find("{", signature_at + len(signature))
    require(body_at >= 0, f"body for {signature!r} missing from {source}")

    depth = 0
    for index in range(body_at, len(text)):
        token = text[index]
        if token == "{":
            depth += 1
        elif token == "}":
            depth -= 1
            if depth == 0:
                return text[signature_at : index + 1]
    raise AssertionError(f"unterminated body for {signature!r} in {source}")


def initializer_text(text: str, name: str, source: str) -> str:
    match = re.search(
        rf"\b{re.escape(name)}\b\s*=\s*\{{\{{(.*?)\}}\}};",
        text,
        flags=re.DOTALL,
    )
    require(match is not None, f"initializer {name!r} missing from {source}")
    return match.group(1)


def python_function_text(text: str, signature: str, source: str) -> str:
    lines = text.splitlines(keepends=True)
    start = next(
        (index for index, line in enumerate(lines) if signature in line),
        None,
    )
    require(start is not None, f"{signature!r} missing from {source}")
    indentation = len(lines[start]) - len(lines[start].lstrip())
    end = len(lines)
    for index in range(start + 1, len(lines)):
        stripped = lines[index].strip()
        if not stripped:
            continue
        current_indentation = len(lines[index]) - len(lines[index].lstrip())
        if current_indentation <= indentation:
            end = index
            break
    return "".join(lines[start:end])


def verify_documents() -> None:
    canonical = load_json(CANONICAL_GUI)
    generated = load_json(GENERATED_BATTERY)
    metric_document = load_json(POWER_METRIC_TEMPLATE)
    require(
        isinstance(canonical.get("assets"), list),
        "canonical GUI has no assets array",
    )
    require(
        isinstance(generated.get("assets"), list),
        "generated Battery document has no assets array",
    )

    canonical_screen = find_asset(
        canonical,
        "LUNASHELL_battery",
        "canonical GUI",
    )
    generated_screen = find_asset(
        generated,
        "LUNASHELL_battery",
        "generated Battery document",
    )
    require(
        canonical_screen == generated_screen,
        "generated LUNASHELL_battery screen has drifted from the canonical GUI",
    )
    require(
        canonical_screen.get("mountMode") == "dynamic",
        "LUNASHELL_battery must remain a dynamic lazy screen",
    )
    battery_labels = [
        node.get("labelProps", {}).get("text", "")
        for node in walk_dicts(canonical_screen)
        if isinstance(node.get("labelProps", {}).get("text"), str)
    ]
    require(
        all("\u00b7" not in text for text in battery_labels),
        "Battery labels must avoid the unsupported middle-dot glyph",
    )
    require(
        "templates/LUNASHELL_power_metric.json" in generated["assets"],
        "generated Battery document does not import LUNASHELL_power_metric",
    )

    content_flow = find_asset(canonical, "LUNASHELL_content", "canonical GUI")
    require(
        "LUNASHELL_battery" in content_flow.get("screens", []),
        "LUNASHELL_content does not register LUNASHELL_battery",
    )
    transitions = content_flow.get("transitions", [])
    require(
        any(
            isinstance(transition, dict)
            and transition.get("action") == "LUNASHELL.open.battery"
            and transition.get("to") == "LUNASHELL_battery"
            for transition in transitions
        ),
        "canonical LUNASHELL.open.battery transition is missing",
    )

    scroller = find_node(
        canonical_screen,
        "battery_scroller",
        "LUNASHELL_battery",
    )
    require(
        scroller.get("commonProps", {}).get("scrollable") is True,
        "battery_scroller must be scrollable",
    )
    require(
        any(
            event.get("type") == "scroll"
            and event.get("action") == "LUNASHELL.chrome.activity.battery"
            for event in scroller.get("events", [])
            if isinstance(event, dict)
        ),
        "battery_scroller does not forward activity to Adaptive Chrome",
    )

    state = find_node(canonical_screen, "state", "LUNASHELL_battery")
    percent = find_node(canonical_screen, "percent", "LUNASHELL_battery")
    charge = find_node(canonical_screen, "charge", "LUNASHELL_battery")
    level = find_node(canonical_screen, "level", "LUNASHELL_battery")
    health = find_node(canonical_screen, "health", "LUNASHELL_battery")
    require_binding(state, "labelProps.text", "text", "battery state")
    require_binding(state, "style.textColor", "color", "battery state")
    require_binding(percent, "labelProps.text", "text", "battery percent")
    require_binding(percent, "style.textColor", "color", "battery percent")
    require_binding(charge, "commonProps.hidden", "hidden", "charge glyph")
    require_binding(charge, "style.textColor", "color", "charge glyph")
    require_binding(level, "commonProps.hidden", "hidden", "battery level")
    require_binding(level, "rangeProps.value", "value", "battery level")
    require_binding(
        level,
        "partStyles.indicator.style.bgColor",
        "color",
        "battery level",
    )
    require_binding(health, "labelProps.text", "text", "PMIC health")
    require_binding(health, "style.textColor", "color", "PMIC health")
    require(
        level.get("type") == "progressBar"
        and level.get("rangeProps", {}).get("min") == 0
        and level.get("rangeProps", {}).get("max") == 100,
        "battery level must be a 0..100 progress bar",
    )

    expected_bands = {
        "critical_band": "#ff3859",
        "warning_band": "#f0b44d",
        "normal_band": "#20dfc1",
    }
    for band_id, expected_color in expected_bands.items():
        band = find_node(canonical_screen, band_id, "LUNASHELL_battery")
        require(
            band.get("style", {}).get("bgColor") == expected_color,
            f"{band_id} must use {expected_color}",
        )
        require(
            band.get("placement", {}).get("width"),
            f"{band_id} must occupy a visible range",
        )

    for metric_id in (
        "cell_voltage",
        "usb_input",
        "system_rail",
        "pmic_die",
        "charge_policy",
        "charger_phase",
        "pmic_flags",
        "device_power",
        "pwr_key",
        "sample",
    ):
        metric = find_node(canonical_screen, metric_id, "LUNASHELL_battery")
        require(
            metric.get("type") == "templateRef"
            and metric.get("templateId") == "LUNASHELL_power_metric",
            f"{metric_id} must use LUNASHELL_power_metric",
        )

    truth_note = find_node(canonical_screen, "truth_note", "LUNASHELL_battery")
    require(
        re.search(
            r"\bno\s+estimat(?:e|es|ed|ion|ions)\b",
            truth_note.get("labelProps", {}).get("text", ""),
            flags=re.IGNORECASE,
        )
        is not None,
        "Battery UI must state that values are not estimated",
    )

    require(
        metric_document.get("type") == "viewTemplate"
        and metric_document.get("id") == "LUNASHELL_power_metric",
        "LUNASHELL_power_metric template has the wrong type or id",
    )
    metric_template = metric_document
    template_root = metric_template.get("node")
    require(
        isinstance(template_root, dict),
        "LUNASHELL_power_metric template has no root node",
    )
    accent = find_node(template_root, "accent", "LUNASHELL_power_metric")
    value = find_node(template_root, "value", "LUNASHELL_power_metric")
    detail = find_node(template_root, "detail", "LUNASHELL_power_metric")
    require_binding(accent, "style.bgColor", "color", "power metric accent")
    require_binding(value, "labelProps.text", "text", "power metric value")
    require_binding(value, "style.textColor", "color", "power metric value")
    require_binding(detail, "labelProps.text", "text", "power metric detail")


# No parameters: inspect the current Battery route and bounded canonical BLE projection.
# Raises OSError or AssertionError for missing sources or rejected Battery contracts.
def verify_firmware_contract() -> None:
    app = read("cody-device/components/LUNASHELL_app/src/runtime/LUNASHELL_app.cpp")
    app_header = read("cody-device/components/LUNASHELL_app/include/LUNASHELL_app.hpp")
    app_documents = read(
        "cody-device/components/LUNASHELL_app/src/documents/LUNASHELL_app_documents.cpp"
    )
    navigation = read(
        "cody-device/components/LUNASHELL_app/include/LUNASHELL_navigation_service.hpp"
    )
    status_bar = read("cody-device/components/LUNASHELL_app/src/chrome/LUNASHELL_status_bar.cpp")
    radios = read("cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_radios.cpp")

    require_regex(
        navigation,
        r"enum\s+class\s+Route\s*\{[^}]*\bBattery\s*,",
        "navigation Route enum",
    )
    require_regex(
        app_documents,
        r"ScreenDocument\s*\{\s*Screen::Battery\s*,\s*\{\s*"
        r'"res/screen_battery\.json"\s*,\s*"/LUNASHELL_battery"\s*\}\s*\}',
        "Battery lazy screen descriptor",
    )
    require_regex(
        app,
        r'if\s*\(\s*action\s*==\s*"LUNASHELL\.open\.battery"\s*\)\s*\{\s*'
        r"return\s+open_screen\(\s*context\s*,\s*Screen::Battery\s*,\s*"
        r"action\s*\);",
        "Battery action route",
    )

    welcome_commands = initializer_text(
        app,
        "kWelcomeCommands",
        "LUNASHELL_app.cpp",
    )
    require_contains(
        welcome_commands,
        '"LUNASHELL.open.battery"',
        "Welcome commands",
    )
    forbid_contains(
        welcome_commands,
        '"LUNASHELL.open.logs"',
        "Welcome commands",
    )

    settings_commands = initializer_text(
        app,
        "kSettingsCommandLayout",
        "LUNASHELL_app.cpp",
    )
    require_contains(
        settings_commands,
        '"LUNASHELL.open.logs"',
        "Settings commands",
    )

    hardware_details = function_text(
        app,
        "std::expected<void, std::string> App::show_hardware_details(",
        "LUNASHELL_app.cpp",
    )
    require_regex(
        hardware_details,
        r"if\s*\(\s*component_index\s*==\s*0U\s*\)\s*\{\s*"
        r"return\s+open_screen\(\s*context\s*,\s*Screen::Battery\s*,\s*"
        r'"LUNASHELL\.open\.battery"\s*\);',
        "Battery hardware row redirect",
    )

    refresh = function_text(
        app,
        "std::expected<void, std::string> App::refresh_battery(",
        "LUNASHELL_app.cpp",
    )
    cache_factory = function_text(
        app,
        "LUNASHELL::app_detail::BatteryBindingCache "
        "make_battery_binding_cache()",
        "LUNASHELL_app.cpp",
    )
    metric_factory = function_text(
        app,
        "void append_battery_metric_bindings(",
        "LUNASHELL_app.cpp",
    )
    assign_values = function_text(
        app,
        "std::expected<void, std::string> assign_battery_binding_values(",
        "LUNASHELL_app.cpp",
    )
    root_match = require_regex(
        app,
        r'constexpr\s+char\s+kBatteryBindingRoot\[\]\s*=\s*"([^"]+)"\s*;',
        "Battery binding root",
    )
    binding_root = root_match.group(1)
    metric_ids = re.findall(
        r'BatteryMetricBindingSpec\{"([^"]+)",\s*\d+,\s*\d+\}',
        app,
    )
    require(
        len(metric_ids) == 10 and len(set(metric_ids)) == 10,
        f"Battery binding cache must define 10 unique metric groups; "
        f"found {metric_ids}",
    )
    hero_bindings = re.findall(
        r'\{\s*"(/[^"]+)",\s*"([^"]+)",\s*\d+\s*\}',
        cache_factory,
    )
    require(
        len(hero_bindings) == 13,
        f"Battery hero group must define 13 bindings; found {len(hero_bindings)}",
    )
    metric_binding_specs = (
        ("/accent", "color"),
        ("/value", "text"),
        ("/value", "color"),
        ("/detail", "text"),
    )
    for suffix, key in metric_binding_specs:
        require_contains(
            metric_factory,
            f'add_binding("{suffix}", "{key}"',
            "Battery metric binding factory",
        )
    binding_keys = [
        (binding_root + suffix, key) for suffix, key in hero_bindings
    ]
    binding_keys.extend(
        (f"{binding_root}/{metric_id}{suffix}", key)
        for metric_id in metric_ids
        for suffix, key in metric_binding_specs
    )
    require(
        len(binding_keys) == 53 and len(set(binding_keys)) == 53,
        "Battery cache must define exactly 53 unique path/key bindings",
    )
    for fragment in (
        "constexpr std::size_t kBatteryHeroBindingCount = 13;",
        "constexpr std::size_t kBatteryMetricBindingCount = 4;",
        "kBatteryHeroBindingCount +",
        "kBatteryMetricBindingSpecs.size() * kBatteryMetricBindingCount;",
        "cache.updates.reserve(kBatteryBindingCount);",
    ):
        require_contains(app, fragment, "Battery cache exact sizing")
    require_contains(
        app,
        "struct BatteryBindingCache {",
        "Battery cache storage",
    )
    require_contains(
        refresh,
        "const BatterySnapshot &battery = snapshot.battery;",
        "refresh_battery",
    )
    require_contains(
        refresh,
        "const bool pmic_ready = component_ready(battery);",
        "refresh_battery",
    )
    require_regex(
        refresh,
        r"const\s+bool\s+level_valid\s*=\s*"
        r"pmic_ready\s*&&\s*battery\.battery_present\s*&&\s*"
        r"battery\.level_percent_valid\s*&&\s*"
        r"battery\.battery_mv_valid\s*&&\s*"
        r"battery\.level_percent\s*>=\s*0\s*&&\s*"
        r"battery\.level_percent\s*<=\s*100\s*&&\s*"
        r"battery\.battery_mv\s*>\s*0",
        "Battery screen percentage/voltage validity gate",
    )
    require_contains(
        refresh,
        'std::string_view(battery.power_state) == "charging"',
        "refresh_battery charging state",
    )
    require_contains(
        refresh,
        '"%d%%",',
        "PMIC percentage text",
    )
    require_contains(
        refresh,
        "battery.level_percent",
        "PMIC percentage source",
    )
    require_contains(
        refresh,
        "level_valid ? battery.level_percent : 0",
        "PMIC progress source",
    )
    require_contains(
        refresh,
        "std::snprintf(",
        "allocation-free PMIC progress formatting",
    )
    forbid_contains(
        refresh,
        "std::to_string(battery.level_percent)",
        "Battery refresh allocation hot path",
    )
    for fragment in (
        "namespace app_detail {",
        "struct BatteryBindingCache;",
        "~App() override;",
        "std::unique_ptr<app_detail::BatteryBindingCache> "
        "battery_binding_cache_;",
    ):
        require_contains(app_header, fragment, "App-owned Battery cache")
    for fragment in (
        "App::~App() = default;",
        "battery_binding_cache_.reset();",
    ):
        require_contains(app, fragment, "Battery cache lifecycle")
    require_regex(
        refresh,
        r"if\s*\(\s*battery_binding_cache_\s*==\s*nullptr\s*\)\s*\{\s*"
        r"try\s*\{\s*battery_binding_cache_\s*=\s*"
        r"std::make_unique<app_detail::BatteryBindingCache>\(\s*"
        r"make_battery_binding_cache\(\)\s*\)\s*;\s*\}\s*"
        r"catch\s*\(\s*const\s+std::bad_alloc\s*&\s*\)\s*\{[^}]*"
        r"return\s+std::unexpected\([^}]*\)\s*;\s*\}\s*\}\s*"
        r"app_detail::BatteryBindingCache\s*&\s*binding_cache\s*=\s*"
        r"\*battery_binding_cache_\s*;",
        "Battery cache guarded initialization",
    )
    forbid_contains(app, "static BatteryBindingCache", "Battery cache lifecycle")
    forbid_contains(app, "group.pending", "Battery binding retry semantics")
    require_regex(
        assign_values,
        r"values\.size\(\)\s*!=\s*expected_count\s*\|\|\s*"
        r"offset\s*>\s*cache\.updates\.size\(\)\s*\|\|\s*"
        r"expected_count\s*>\s*cache\.updates\.size\(\)\s*-\s*offset",
        "Battery binding cache bounds",
    )
    for fragment in (
        "auto update = cache.updates.begin() + offset;",
        "for (const std::string_view value : values)",
        "update->value.clear();",
        "update->value.assign(value.data(), value.size());",
        "++update;",
    ):
        require_contains(assign_values, fragment, "Battery value population")
    hero_values = (
        "level_color",
        "level_color",
        "state_text.data()",
        "level_color",
        "percent_text.data()",
        "level_color",
        'charging ? "false" : "true"',
        "palette::kStatusCharge",
        'level_valid ? "false" : "true"',
        "level_value.data()",
        "level_color",
        "health_text.data()",
        "level_color",
    )
    hero_pattern = r"\s*,\s*".join(re.escape(value) for value in hero_values)
    require_regex(
        refresh,
        r"assign_battery_binding_values\(\s*binding_cache\s*,\s*0\s*,\s*"
        r"kBatteryHeroBindingCount\s*,\s*\{\s*" + hero_pattern +
        r"\s*,?\s*\}\s*\)",
        "Battery hero value order",
    )
    require_regex(
        refresh,
        r"assign_battery_binding_values\(\s*binding_cache\s*,\s*"
        r"kBatteryHeroBindingCount\s*\+\s*"
        r"index\s*\*\s*kBatteryMetricBindingCount\s*,\s*"
        r"kBatteryMetricBindingCount\s*,\s*\{\s*"
        r"metric\.color\s*,\s*metric\.value\s*,\s*metric\.color\s*,\s*"
        r"metric\.detail\s*\}\s*\)",
        "Battery metric value order",
    )
    require_contains(
        refresh,
        "set_binding_values(context, binding_cache.updates)",
        "Battery full binding update",
    )
    require(
        refresh.count("set_binding_values(context, binding_cache.updates)") == 1,
        "Battery refresh must dispatch its complete cached vector exactly once",
    )
    hero_assign_at = refresh.index("assign_battery_binding_values(")
    metric_assign_at = refresh.index(
        "assign_battery_binding_values(",
        hero_assign_at + 1,
    )
    dispatch_at = refresh.index(
        "set_binding_values(context, binding_cache.updates)"
    )
    require(
        hero_assign_at < metric_assign_at < dispatch_at,
        "Battery values must be fully populated before the cached batch dispatch",
    )
    require_contains(
        refresh,
        "Failed to refresh Battery telemetry: ",
        "Battery update error propagation",
    )
    require_contains(
        app,
        '"/LUNASHELL_battery/surface/battery_scroller"',
        "Battery binding root",
    )
    for wording in ("UNAVAILABLE", "ERROR", "STALE"):
        require_contains(
            refresh,
            wording,
            "Battery unavailable/error presentation",
        )
    for field in (
        "battery.battery_mv",
        "battery.usb_mv",
        "battery.system_mv",
        "battery.die_temperature_c",
        "battery.last_error",
        "battery.last_success_at_us",
        "battery.data_stale",
        "battery.charger_phase",
        "battery.vbus_good",
        "battery.batfet_enabled",
        "battery.battery_active_mode",
        "battery.thermal_regulation_active",
        "battery.input_current_limit_active",
        "snapshot.power.state",
        "snapshot.power.reason",
        "snapshot.input.power_short_press_count",
        "snapshot.input.power_long_press_count",
    ):
        require_contains(refresh, field, "Battery PMIC telemetry")

    forbidden_derivations = (
        r"\blevel_percent\s*=\s*[^;]*battery_mv",
        r"\b(?:percent|level)[A-Za-z0-9_]*\s*=\s*"
        r"[^;]*battery\.battery_mv\s*[-+*/%]",
        r"\bbattery\.battery_mv\s*[-+*/%]\s*[^;]*"
        r"(?:percent|level)",
        r"\b(?:map|interpolat|estimat|deriv)[A-Za-z0-9_]*\s*\("
        r"[^;]*battery\.battery_mv",
    )
    for pattern in forbidden_derivations:
        require(
            re.search(pattern, refresh, flags=re.IGNORECASE | re.DOTALL)
            is None,
            f"refresh_battery derives percentage from voltage: /{pattern}/",
        )

    require_regex(
        hardware_details,
        r"snapshot\.battery\.battery_present\s*&&\s*"
        r"snapshot\.battery\.level_percent_valid\s*&&\s*"
        r"snapshot\.battery\.battery_mv_valid\s*&&\s*"
        r"snapshot\.battery\.level_percent\s*>=\s*0\s*&&\s*"
        r"snapshot\.battery\.level_percent\s*<=\s*100\s*&&\s*"
        r"snapshot\.battery\.battery_mv\s*>\s*0",
        "hardware detail percentage/voltage validity gate",
    )

    battery_charging = function_text(
        status_bar,
        "bool battery_charging(",
        "LUNASHELL_status_bar.cpp",
    )
    require_contains(
        battery_charging,
        'std::string_view(battery.power_state) == "charging"',
        "status-bar charging predicate",
    )

    battery_icon = function_text(
        status_bar,
        "std::string_view battery_icon(",
        "LUNASHELL_status_bar.cpp",
    )
    require_contains(
        battery_icon,
        "!battery.level_percent_valid",
        "status-bar percentage validity gate",
    )
    status_update = function_text(
        status_bar,
        "std::expected<void, std::string> LUNASHELLStatusBar::update(",
        "LUNASHELL_status_bar.cpp",
    )
    require_contains(
        status_update,
        "!battery.level_percent_valid",
        "status-bar percentage color validity gate",
    )

    gatt_access = function_text(
        radios,
        "static int LUNASHELL_gatt_access(",
        "LUNASHELL_radios.cpp",
    )
    require_contains(gatt_access, "BleTelemetryObservation snapshot;", "bounded BLE telemetry owner")
    require_contains(gatt_access, ".readBleTelemetryObservation(snapshot)", "canonical BLE projection read")
    require_contains(gatt_access, "return BLE_ATT_ERR_INSUFFICIENT_RES;", "BLE canonical read failure")
    require_regex(
        gatt_access,
        r"const\s+bool\s+battery_valid\s*=\s*"
        r"has_fresh_data\(snapshot\.battery\)\s*&&\s*"
        r"snapshot\.battery_level_percent_valid\s*&&\s*"
        r"snapshot\.battery_level_percent\s*>=\s*0\s*&&\s*"
        r"snapshot\.battery_level_percent\s*<=\s*100",
        "BLE percentage validity gate",
    )
    require_contains(
        battery_charging,
        "battery.battery_present",
        "status-bar charging predicate",
    )
    forbid_contains(
        battery_charging,
        ".find(",
        "status-bar charging predicate",
    )
    forbid_contains(
        battery_charging,
        "strstr(",
        "status-bar charging predicate",
    )


def verify_simulator_contract() -> None:
    pages = read("cody-device/simulator/windows/lunashell_device_pages.py")
    navigation = read("cody-device/simulator/windows/lunashell_navigation.py")
    cli = read("cody-device/simulator/windows/lunashell_cli.py")
    battery_demo = python_function_text(
        pages,
        "    def show_battery_demo(",
        "Luna device pages",
    )
    logs_demo = python_function_text(
        pages,
        "    def show_logs_demo(",
        "Luna device pages",
    )
    on_click = python_function_text(
        navigation,
        "    def _on_click(",
        "Luna navigation",
    )
    redraw = python_function_text(
        navigation,
        "    def _redraw_current_screen(",
        "Luna navigation",
    )
    back = python_function_text(
        navigation,
        "    def back(",
        "Luna navigation",
    )
    run_cli = python_function_text(
        cli,
        "def run_cli(",
        "Luna command-line routes",
    )

    require_contains(
        battery_demo,
        'self.screen = "battery"',
        "show_battery_demo",
    )
    require_contains(
        battery_demo,
        "SYNTHETIC",
        "visible Battery simulator disclosure",
    )
    require_contains(
        battery_demo,
        "AXP2101",
        "Battery simulator PMIC identity",
    )
    require_contains(
        battery_demo,
        "self.canvas.create_text",
        "Battery simulator telemetry rendering",
    )
    require_contains(logs_demo, 'self.screen = "logs"', "show_logs_demo")

    require(
        len(re.findall(r"self\.show_battery_demo\(", on_click)) >= 2,
        "Welcome and Hardware row 0 must both route to show_battery_demo",
    )
    require_regex(
        on_click,
        r'self\.screen\s*==\s*"home"[\s\S]{0,500}'
        r"self\.show_battery_demo\(",
        "Welcome Battery click route",
    )
    require_regex(
        on_click,
        r'self\.screen\s*==\s*"hardware"[\s\S]{0,900}'
        r"self\.show_battery_demo\(",
        "Hardware Battery row click route",
    )
    require_regex(
        on_click,
        r'self\.screen\s*==\s*"settings"[\s\S]{0,1500}'
        r"self\.show_logs_demo\(\)",
        "Settings Logs click route",
    )

    require_regex(
        redraw,
        r'["\']battery["\']\s*:\s*self\.show_battery_demo',
        "Battery redraw route",
    )
    require_regex(
        redraw,
        r'["\']logs["\']\s*:\s*self\.show_logs_demo',
        "Logs redraw route",
    )
    require_contains(back, '"battery"', "simulator Back routes")
    require_contains(back, '"logs"', "simulator Back routes")

    require_contains(run_cli, '"battery",', "simulator --screen choices")
    require_contains(run_cli, '"logs",', "simulator --screen choices")
    require_regex(
        run_cli,
        r'["\']battery["\']\s*:\s*simulator\.show_battery_demo',
        "Battery capture route",
    )
    require_regex(
        run_cli,
        r'["\']logs["\']\s*:\s*simulator\.show_logs_demo',
        "Logs capture route",
    )


def main() -> int:
    try:
        verify_documents()
        verify_firmware_contract()
        verify_simulator_contract()
    except (AssertionError, OSError) as error:
        print(f"battery UI verification: FAIL: {error}", file=sys.stderr)
        return 1

    print("battery UI verification: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
