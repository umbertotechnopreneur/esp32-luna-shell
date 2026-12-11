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

"""Run production BSP ownership and UI timeout policy against deterministic host boundaries."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.common.cody_native_checks import resolve_compiler, run_stage


# source: Actual production C source, never a copied implementation in the test.
# signature: Unique function definition prefix including its return type.
# Raises ValueError when the function is missing or its body is unbalanced.
def function_text(source: str, signature: str) -> str:
    # A prior declaration is not executable code; skip signatures ending in a semicolon.
    match = re.search(re.escape(signature) + r"[^;{]*\{", source)
    if not match:
        raise ValueError(f"Missing function definition: {signature}")
    start = match.start()
    body = match.end() - 1
    depth = 0
    for index in range(body, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
    raise ValueError(f"Unbalanced function: {signature}")


# source: Production header/source containing a named anonymous struct typedef.
# name: Exact typedef identity extracted with its original fields.
# Raises ValueError when the requested declaration is absent.
def struct_text(source: str, name: str) -> str:
    match = re.search(r"typedef struct \{[^{}]*\}\s*" + re.escape(name) + r";", source)
    if not match:
        raise ValueError(f"Missing typedef: {name}")
    return match.group()


# source: Device UI source containing both ESP firmware and host-only Studio code.
# Raises ValueError when preprocessor branches are unbalanced.
def firmware_source(source: str) -> str:
    host_guard = re.compile(r"defined\(CODY_HOST_REAL_AUDIO\)\s*&&\s*!defined\(ESP_PLATFORM\)(?:\s*&&\s*\w+)*")
    branches = []
    lines = []
    for line in source.splitlines():
        directive = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if directive:
            kind, condition = directive.groups()
            host_only = host_guard.fullmatch(condition.strip()) is not None
            if kind in {"if", "ifdef", "ifndef"}:
                branches.append(host_only)
            elif not branches:
                raise ValueError("Unbalanced device UI preprocessor branches")
            elif kind == "endif":
                branches.pop()
            else:
                branches[-1] = host_only
        elif not any(branches):
            lines.append(line)
    if branches:
        raise ValueError("Unbalanced device UI preprocessor branches")
    return "\n".join(lines)


# output: Artifact-owned directory for extracted source and SDK boundary headers.
# Raises OSError or ValueError for unavailable sources or changed production boundaries.
def prepare_source(output: Path) -> dict:
    bsp_path = ROOT / "cody-device/components/esp32_s3_touch_amoled_1_75/esp32_s3_touch_amoled_1_75.c"
    bsp = bsp_path.read_text(encoding="utf-8")
    header = (bsp_path.parent / "include/bsp/display.h").read_text(encoding="utf-8")
    declarations = struct_text(bsp, "bsp_display_frame_t") + "\nstatic bsp_display_frame_t display_frame;\n"
    declarations += "typedef uint32_t bsp_display_rgb565_pair_t;\n"
    signatures = (
        "static bool IRAM_ATTR bsp_display_color_transfer_done(",
        "esp_err_t bsp_display_frame_begin(",
        "esp_err_t bsp_display_frame_check_deadline(",
        "static void bsp_display_frame_quarantine(",
        "static esp_err_t bsp_display_frame_retire_transfer(",
        "esp_err_t bsp_display_frame_buffer(",
        "esp_err_t bsp_display_frame_submit_rgb565(",
        "esp_err_t bsp_display_frame_end(",
        "static inline void bsp_display_copy_rgb565_to_panel_order(",
        "static esp_err_t bsp_display_write_rgb565_internal(",
        "esp_err_t bsp_display_write_rgb565(",
    )
    extracted = declarations + "\n\n".join(function_text(bsp, signature) for signature in signatures)
    (output / "driver_under_test.inc").write_text(extracted + "\n", encoding="utf-8")
    stub = output / "stubs/bsp"
    stub.mkdir(parents=True, exist_ok=True)
    constants = "\n".join(line for line in header.splitlines()
                          if re.match(r"#define BSP_LCD_(H_RES|V_RES|BITS_PER_PIXEL)\b", line))
    order = re.search(r"typedef enum \{[^{}]*\}\s*bsp_display_rgb565_byte_order_t;", header)
    if not order:
        raise ValueError("Missing production RGB565 representation enum")
    (stub / "display.h").write_text(
        "#pragma once\n#include <stdint.h>\n#include \"esp_err.h\"\n" + constants + "\n" +
        order.group() + "\n" + struct_text(header, "bsp_display_frame_result_t") + "\n", encoding="utf-8")
    # Error values belong to the host SDK boundary; driver control flow remains unchanged.
    (stub.parent / "esp_err.h").write_text(
        "#pragma once\ntypedef int esp_err_t;\n#define ESP_OK 0\n#define ESP_FAIL -1\n" +
        "\n".join(f"#define {name} {value}" for name, value in (
            ("ESP_ERR_NO_MEM", 0x101), ("ESP_ERR_INVALID_ARG", 0x102),
            ("ESP_ERR_INVALID_STATE", 0x103), ("ESP_ERR_INVALID_SIZE", 0x104),
            ("ESP_ERR_NOT_SUPPORTED", 0x106), ("ESP_ERR_TIMEOUT", 0x107))) + "\n", encoding="utf-8")
    dma = (bsp_path.parent / "bsp_display_dma.c").read_text(encoding="utf-8")
    (output / "dma_owner_under_test.inc").write_text(dma, encoding="utf-8")
    for name in ("sdkconfig.h", "esp_attr.h", "esp_heap_caps.h", "esp_memory_utils.h", "esp_log.h"):
        (stub.parent / name).write_text("#pragma once\n", encoding="utf-8")
    platform = (ROOT / "cody-device/components/LUNASHELL_platform/src/display/LUNASHELL_display_runtime.cpp").read_text(encoding="utf-8")
    end = function_text(platform, 'extern "C" esp_err_t LUNASHELL_display_frame_end(')
    if end.index("bsp_display_frame_end(") >= end.index("LUNASHELL_liveness_watch_end("):
        raise ValueError("Display watchdog ends before the final DMA retires")
    cody = (ROOT / "cody-device/components/CODY_companion/src/runtime/CODY_device_ui.cpp").read_text(encoding="utf-8")
    snapshot = (ROOT / "cody-device/components/LUNASHELL_platform/include/LUNASHELL_device_snapshot.hpp").read_text(encoding="utf-8")
    budget = re.search(r"constexpr\s+uint32_t\s+kFrameBudgetMs\s*=\s*\d+\s*;", cody)
    if not budget:
        raise ValueError("Missing production frame budget")
    retry_signature = "bool can_defer_frame_timeout("
    retry_predicate = function_text(cody, retry_signature)
    admission_type = re.search(r"enum class RenderAdmission\s*:\s*uint8_t\s*\{[^{}]*\};", cody)
    if not admission_type:
        raise ValueError("Missing production render admission policy")
    backoff_signature = "bool frame_retry_pending("
    backoff_predicate = function_text(cody, backoff_signature)
    snapshot_type = function_text(snapshot, "struct DisplayFrameSnapshot") + ";"
    (output / "retry_under_test.inc").write_text(
        "namespace LUNASHELL {\n" + snapshot_type + "\n}\n" +
        budget.group() + "\n" + retry_predicate + "\n" +
        admission_type.group() + "\n" + backoff_predicate + "\n", encoding="utf-8")
    draw = function_text(cody, "esp_err_t render(")
    loop = draw[draw.index("for (uint16_t row = top;"):]
    borrow = loop.index("LUNASHELL_display_frame_buffer(")
    raster = loop.index("CODY2D::clear(strip,")
    submit = loop.index("LUNASHELL_display_frame_submit_rgb565(")
    retire = loop.index("error = LUNASHELL_display_frame_end(error);")
    commit = loop.index("old = {frame.layer")
    if not borrow < raster < submit < retire < commit:
        raise ValueError("Renderer must borrow, rasterize, submit, then retire DMA before committing")
    failed_retirement = function_text(loop[retire:commit], "if (error != ESP_OK)")
    failed_retirement_end = loop.index(failed_retirement, retire) + len(failed_retirement)
    if not re.match(r"if \(error != ESP_OK\)\s*\{\s*old\.valid = false;", failed_retirement):
        raise ValueError("Renderer must invalidate before handling a retirement error")
    certified_deferral = function_text(failed_retirement,
        "if (observation_error == ESP_OK && can_defer_frame_timeout(")
    returns = [value.strip() for value in re.findall(r"\breturn\s+([^;]+);", failed_retirement)]
    if (set(returns) != {"error", "ESP_ERR_NOT_FINISHED"} or
            returns.count("ESP_ERR_NOT_FINISHED") != 1 or
            not re.search(r"\breturn\s+error\s*;\s*}$", failed_retirement) or
            "return ESP_ERR_NOT_FINISHED;" not in certified_deferral):
        raise ValueError("Only certified deferral may replace a retirement failure; no failure may commit")
    if ("if (frame_retry_pending(admission, esp_timer_get_time(), frame_retry_at_us)) return ESP_ERR_NOT_FINISHED;" not in draw or
            "RenderAdmission admission = RenderAdmission::Scheduled" not in draw or
            "frame_retry_at_us = 0;" not in loop[failed_retirement_end:commit]):
        raise ValueError("Retry backoff must be independent from full redraw and reset after successful retirement")
    device_ui = firmware_source(cody)
    command = function_text(device_ui, "esp_err_t apply_command(")
    lifecycle_render = re.compile(r"\brender\s*\([^;]*?\bRenderAdmission::LifecycleHandoff\s*\)")
    if len(lifecycle_render.findall(command)) != 2 or len(lifecycle_render.findall(device_ui)) != 2:
        raise ValueError("Only explicit lifecycle commands may bypass scheduled render backoff")
    for signature in ("esp_err_t advance_branding(", "esp_err_t advance_birth_intro("):
        animation = function_text(cody, signature)
        if "render(frame, true)" not in animation or "RenderAdmission::LifecycleHandoff" in animation:
            raise ValueError("Full redraw animations must retain scheduled retry admission")
    if "ESP_ERR_NOT_FINISHED" in command or "if (error == ESP_OK) ui.state.asleep = true;" not in command:
        raise ValueError("Power handoffs must preserve deferral and only sleep after a retired frame")
    return {"production_source_sha256": hashlib.sha256(bsp.encode()).hexdigest(),
            "production_allocator_sha256": hashlib.sha256(dma.encode()).hexdigest(),
            "retry_policy_source_sha256": hashlib.sha256((retry_predicate + backoff_predicate).encode()).hexdigest(),
            "executed_functions": list(signatures) + [retry_signature, backoff_signature],
            "integration": ["watchdog spans DMA drain", "idle slot reborrow before raster",
                            "presentation state committed only after successful frame retirement",
                            "only fresh certified deadlines defer; power handoffs preserve deferral",
                            "full redraw animations respect backoff; only lifecycle handoffs bypass it"]}


# argv: Literal options supplied through device.ps1 check -Check display-dma.
# Raises original compiler/assertion/filesystem errors after preserving the report.
def main(argv=None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", help="Existing MSVC, Clang or GCC driver; nothing is installed")
    args = parser.parse_args(argv)
    output = ROOT / "artifacts/checks/display-dma"
    output.mkdir(parents=True, exist_ok=True)
    report = {"status": "failed", "scope": "production BSP control flow and UI deadline predicate; physical behavior unverified"}
    try:
        report.update(prepare_source(output))
        compiler = resolve_compiler(args.compiler)
        includes = (output, output / "stubs", ROOT / "cody-device/components/esp32_s3_touch_amoled_1_75")
        report["compiler"] = compiler
        report["contracts"] = []
        for source_name, suffix, language, standard, definitions in (
            ("frame_contract.c", "dma", "c", "c11", ()),
            ("frame_contract.c", "dma-cody", "c", "c11",
             ("CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION=1",)),
            ("retry_contract.cpp", "retry", "c++", "c++17", ()),
        ):
            source = ROOT / "scripts/tests/display_dma" / source_name
            executable = output / f"display-{suffix}-contract.exe"
            if Path(compiler).stem.lower() in ("cl", "cl.exe"):
                command = [compiler, "/nologo", "/TC" if language == "c" else "/TP",
                           f"/std:{standard}", "/O2", "/W4"]
                command += [f"/D{definition}" for definition in definitions]
                command += [f"/I{directory}" for directory in includes]
                command += [str(source), f"/Fo{output}/", f"/Fe{executable}"]
            else:
                command = [compiler, "-x", language, f"-std={standard}", "-O2", "-Wall", "-Wextra"]
                command += [f"-D{definition}" for definition in definitions]
                command += [f"-I{directory}" for directory in includes]
                command += [str(source), "-o", str(executable)]
            run_stage(command, output, f"compile-{suffix}")
            executed = run_stage([str(executable)], output, f"contract-{suffix}")
            report["contracts"].extend(executed.stdout.splitlines())
        report["status"] = "passed"
    except Exception as error:
        report["error"] = f"{type(error).__name__}: {error}"
        raise
    finally:
        (output / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Display DMA contracts passed. Report: {output / 'report.json'}")


if __name__ == "__main__":
    main()
