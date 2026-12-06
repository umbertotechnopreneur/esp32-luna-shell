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

"""Shared output ownership and native driver paths for desktop simulators."""

from __future__ import annotations

import hashlib
import sys
from pathlib import Path


QR_DIRECTORY = "cody-device/managed_components/espressif__qrcode"
# The ESP-IDF lock pins espressif/qrcode 0.1.0~2. Verify the exact three compiler
# inputs independently of the location of the component manager's local store.
QR_INPUT_HASHES = {
    f"{QR_DIRECTORY}/qrcodegen.c": "2e050dfb5d86a2e22842546efb034d27b5b5f56d29651c1e2eb5c5402870fb9c",
    f"{QR_DIRECTORY}/qrcodegen.h": "d21849bb5509aa515cf3a61907dcc2e5f00245eb284a228dbab88043df8da743",
    f"{QR_DIRECTORY}/include/qrcode.h": "f6fb6a1b439a6097fed128ad079b48040d20a25063678e81f78daaeb623ee636",
}


# root: Canonical checkout directory that owns the native build.
# relative: Exact source identity from the generator or build manifest.
# Raises ValueError for escaped sources or unexpected managed QR bytes, and OSError on read failure.
def read_native_build_input(root: Path, relative: str) -> bytes:
    path = (root / relative).resolve(strict=True)
    qr_digest = QR_INPUT_HASHES.get(relative)
    if qr_digest is None and not path.is_relative_to(root):
        raise ValueError(f"Native build input escapes the checkout: {relative}")
    data = path.read_bytes()
    if qr_digest is not None and hashlib.sha256(data).hexdigest() != qr_digest:
        raise ValueError(f"Native build input differs from the pinned QR component: {relative}")
    return data


# No parameters: source runs use checkout/artifacts; packaged runs use the executable location.
def simulator_artifacts_root() -> Path:
    if getattr(sys, "frozen", False):
        executable = Path(sys.executable).resolve()
        for directory in executable.parents:
            if directory.name.casefold() == "artifacts":
                return directory
        # A distributed executable owns artifacts beside itself, never inside extraction temp.
        return (executable.parent / "artifacts").resolve()
    return (Path(__file__).resolve().parents[3] / "artifacts").resolve()


# root: Checkout that owns the simulator's artifacts.
# driver: Host library identity for graphics, a full device profile, or audio.
# Raises RuntimeError for an unsupported host and ValueError for an unknown driver.
def simulator_library_path(root, driver):
    if driver not in ("graphics", "graphics-device", "graphics-standalone", "audio"):
        raise ValueError(f"Unknown Cody Studio driver: {driver}")
    if sys.platform == "win32":
        build_suffix, extension = "", ".dll"
    elif sys.platform == "linux":
        build_suffix, extension = "-linux", ".so"
    else:
        raise RuntimeError(f"Cody Studio native drivers support Windows and Linux, found {sys.platform}.")
    stem = "cody_fake_audio" if driver == "audio" else "cody_host_graphics"
    return Path(root) / "artifacts" / f"build-cody-simulator-{driver}{build_suffix}" / (stem + extension)


# requested is an output name, explicit artifacts-relative path, or absolute path within artifacts.
# Raises ValueError for drive-relative paths, traversal outside artifacts, or a directory destination.
# Raises OSError or RuntimeError if the filesystem cannot resolve the requested path.
def resolve_runtime_output(requested: Path) -> Path:
    requested = Path(requested)
    artifacts = simulator_artifacts_root()
    if requested.drive and not requested.is_absolute():
        raise ValueError(f"Simulator output must not use a drive-relative path: {requested}")
    if requested.is_absolute():
        destination = requested.resolve()
    elif requested.parts and requested.parts[0].casefold() == "artifacts":
        destination = (artifacts.parent / requested).resolve()
    else:
        destination = (artifacts / "simulator" / requested).resolve()
    if not destination.is_relative_to(artifacts) or destination == artifacts:
        raise ValueError(f"Simulator output must stay inside {artifacts}: {requested}")
    if destination.is_dir():
        raise ValueError(f"Simulator output must name a file: {requested}")
    return destination
