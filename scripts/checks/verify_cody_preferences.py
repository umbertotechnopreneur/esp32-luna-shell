"""Run the real Cody preference persistence contract on a host fixture."""

import argparse
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.common.cody_native_checks import compile_command, resolve_compiler, run_stage
from scripts.common.cody_host_compiler import prepare_host_compiler


# argv: Explicit options forwarded by scripts/device.ps1; no device is accessed.
# Exception: Propagates the original compiler, contract or filesystem failure.
def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", help="Existing host clang++, g++ or initialized MSVC cl")
    args = parser.parse_args(argv)
    compiler = resolve_compiler(args.compiler) if args.compiler else prepare_host_compiler()
    parent = ROOT / "artifacts/checks"
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="cody-preferences-", dir=parent))
    includes = ("scripts/tests/cody_native", "cody-device/components/CODY2D/include",
                "cody-device/components/CODY_companion/include",
                "cody-device/components/LUNASHELL_platform/include",
                "cody-device/assets/cody/rig/generated", "cody-device/assets/cody/runtime/generated",
                "cody-device/assets/cody/appearance/jelly-scanline/generated",
                "cody-device/assets/cody/personality-icons/generated",
                "cody-device/assets/cody/personality/generated")
    sources = ("scripts/tests/cody_native/preferences_contract.cpp",
               "cody-device/components/CODY_companion/src/runtime/CODY_settings.cpp",
               "cody-device/components/CODY_companion/src/runtime/CODY_settings_service.cpp",
               "cody-device/components/CODY_companion/src/model/CODY_settings_view.cpp")
    definitions = ("CONFIG_LUNASHELL_BUILD_ENABLE_POWER_INPUTS=1",
                   "CONFIG_LUNASHELL_BUILD_ENABLE_AUDIO=1",
                   "CONFIG_LUNASHELL_BUILD_AUDIO_OUTPUT_DRIVER_ES8311=1",
                   "CONFIG_LUNASHELL_CODY_FORCE_FIRST_BOOT=0")
    executable = output / "preferences-contract.exe"
    command = compile_command(compiler, includes, sources, executable,
                              definitions=definitions, cxx_standard=20)
    run_stage(command, output, "compile")
    result = run_stage([str(executable)], output, "preferences")
    print(result.stdout, end="")
    print(f"Host check artifacts: {output}")


if __name__ == "__main__":
    main()
