"""Exercise the firmware downlink control loop with deterministic Wi-Fi timing."""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.checks.verify_power_policy import function_text
from scripts.common.cody_native_checks import compile_command, resolve_compiler, run_stage


class VoiceDownlink(unittest.TestCase):
    # No parameters. Compile the same receive, drain and retransmit code used on Cody.
    # Raises AssertionError or RuntimeError on a source, compiler or playback mismatch.
    def test_reordered_pcm_loss_timeout_and_finish(self):
        output = ROOT / "artifacts/checks/voice-downlink"
        output.mkdir(parents=True, exist_ok=True)
        audio = ROOT / "cody-device/components/LUNASHELL_platform/src/audio"
        source = (audio / "LUNASHELL_voice_input.cpp").read_text(encoding="utf-8")
        state = source[source.index("struct ReplyControl {"):source.index("ReplyControl s_control;")]
        signatures = ("void put32(", "uint32_t get32(", "bool has_reply()", "esp_err_t set_reply_playing(",
                      "esp_err_t receive_control(", "esp_err_t deliver_window(", "esp_err_t tick_control(")
        (output / "downlink_state.inc").write_text(state, encoding="utf-8")
        (output / "downlink_control.inc").write_text("\n\n".join(
            function_text(source, sig, "LUNASHELL_voice_input.cpp") for sig in signatures), encoding="utf-8")
        executable = output / ("downlink.exe" if sys.platform == "win32" else "downlink")
        run_stage(compile_command(resolve_compiler(None),
                  [output, audio, "scripts/tests/cody_native", "cody-device/components/LUNASHELL_platform/include"],
                  ["scripts/tests/cody_native/voice_downlink_contract.cpp"], executable), output, "compile")
        result = run_stage([str(executable)], output, "downlink")
        print(result.stdout.strip())


if __name__ == "__main__":
    unittest.main()
