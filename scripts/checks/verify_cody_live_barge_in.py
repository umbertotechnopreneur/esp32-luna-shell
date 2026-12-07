"""Check Live interruption against simulated AFE speech and speaker activity."""
from pathlib import Path
import os
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.common.cody_host_compiler import prepare_host_compiler
from scripts.common.cody_native_checks import compile_command, run_stage


def main():
    output = ROOT / "artifacts" / "checks" / "cody-live-barge-in"
    output.mkdir(parents=True, exist_ok=True)
    executable = output / ("live-barge-in.exe" if os.name == "nt" else "live-barge-in")
    command = compile_command(prepare_host_compiler(),
        ["cody-device/components/CODY_companion/include"],
        ["scripts/tests/cody_native/live_barge_in_contract.cpp"], executable)
    run_stage(command, output, "compile")
    result = run_stage([str(executable)], output, "simulated-audio")
    print(result.stdout.strip())


if __name__ == "__main__":
    main()
