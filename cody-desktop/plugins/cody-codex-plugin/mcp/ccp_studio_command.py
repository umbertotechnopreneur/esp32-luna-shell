"""Fixed display vocabulary shared by the native Codex hook and local session reader."""

import json
import re


# Default labels come exclusively from this vocabulary. The activity projection
# can also display the bounded Cody build invocation admitted below.
COMMANDS = {
    "git": "status diff log show branch checkout switch add commit pull push fetch merge rebase clone worktree",
    "dotnet": "build test restore run publish format clean",
    "npm": "install ci test run build",
    "cargo": "build test check run fmt clippy",
    "cmake": "",
    "ninja": "",
    "rg": "",
    "python": "",
    "python3": "",
    "pytest": "",
    "pwsh": "",
    "powershell": "",
    "get-childitem": "",
    "get-content": "",
    "get-process": "",
    "device.ps1": "build check generate simulator",
}
COMMAND_LABELS = frozenset(COMMANDS) | frozenset(
    f"{program} {verb}" for program, verbs in COMMANDS.items() for verb in verbs.split()
)
SHELL_TOOLS = frozenset({"exec_command", "functions.exec_command", "shell_command", "functions.shell_command", "Bash"})
TOKEN = re.compile(r"""^\s*(?:&\s+)?(?:"([^"\r\n]+)"|'([^'\r\n]+)'|([^\s;|&<>()`$]+))(?:\s+([A-Za-z0-9_-]+)(?=\s|$))?""")
SCRIPT_START = re.compile(
    r"(?:[ \t]*// @exec:[^\r\n]*\r?\n)?\s*"
    r"(?:(?:const|let)\s+(?P<result>[A-Za-z_$][A-Za-z0-9_$]*)\s*=\s*|(?P<inline>text\s*\(\s*))?"
    r"await\s+tools\.exec_command\s*\(\s*\{"
)
SCRIPT_KEY = re.compile(r'\s*(?:"([a-z_][a-z0-9_]*)"|([a-z_][a-z0-9_]*))\s*:\s*')
SCRIPT_DELIMITER = re.compile(r"\s*(,?\s*\}|,)")
SCRIPT_END = re.compile(r"\s*\)\s*;?\s*")
SCRIPT_INLINE_END = re.compile(r"\s*\)\s*\)\s*;?\s*")
SCRIPT_OUTPUT = re.compile(r"text\s*\(\s*([A-Za-z_$][A-Za-z0-9_$]*)(?:\.output)?\s*\)\s*;?\s*")
SCRIPT_OPTIONS = {"cmd": str, "workdir": str, "shell": str, "login": bool, "tty": bool,
                  "yield_time_ms": int, "max_output_tokens": int, "sandbox_permissions": str,
                  "justification": str, "prefix_rule": list}
CODY_BUILD_VALUES = {
    "-board": {"waveshare-esp32s3-touch-amoled-1.75", "waveshare-esp32s3-touch-amoled-1.75c"},
    "-profile": {"full", "connected", "ui-minimal", "display-touch", "headless", "leg-edition", "cody-companion"},
    "-feature": {"none", "distance", "wake-word", "tts-sd", "tts-flash"},
    "-buildmode": {"debug", "release"},
    "-jobs": {"0", "1", "2", "3", "4", "5", "6", "7", "8"},
}
CODY_BUILD_SWITCHES = {"-audioaudition"}
STUDIO_ACTION_LIMIT = 192


# tool_name: Actual shell invocation name from Codex's native call record.
# raw_arguments: Invocation arguments supplied by Codex as an object or JSON text.
# show_cody_build_line: Retain the exact invocation only for the public build argument schema.
# Returns a fixed label, an admitted Cody build invocation, or None.
def shell_command_label(tool_name, raw_arguments, *, show_cody_build_line=False):
    if not isinstance(tool_name, str) or tool_name not in SHELL_TOOLS:
        return None
    if isinstance(raw_arguments, str):
        if len(raw_arguments) > 65536:
            return None
        try:
            raw_arguments = json.loads(raw_arguments)
        except (ValueError, RecursionError):
            return None
    if not isinstance(raw_arguments, dict):
        return None
    source = raw_arguments.get("cmd") or raw_arguments.get("command")
    if not isinstance(source, str):
        return None
    if show_cody_build_line and is_public_cody_build_line(source):
        return source
    matched = TOKEN.match(source[:1024])
    if not matched:
        return None
    first = next(part for part in matched.groups()[:3] if part is not None)
    command = re.split(r"[/\\]", first)[-1].lower().removesuffix(".exe")
    if command not in COMMANDS:
        return None
    verb = (matched.group(4) or "").lower()
    return command + " " + verb if verb in COMMANDS[command].split() else command


# command: Complete literal command string admitted by the tool-script parser.
# Returns true only for the public Cody build form with bounded public arguments.
def is_public_cody_build_line(command):
    if len(command) > STUDIO_ACTION_LIMIT or not re.fullmatch(r"[A-Za-z0-9.\\/ -]+", command):
        return False
    fields = command.lower().split()
    if fields[:2] not in ([r".\scripts\device.ps1", "build"], ["./scripts/device.ps1", "build"]):
        return False
    flags = iter(fields[2:])
    seen = set()
    for flag in flags:
        if flag in seen:
            return False
        seen.add(flag)
        if flag in CODY_BUILD_SWITCHES:
            continue
        choices = CODY_BUILD_VALUES.get(flag)
        if choices is None or next(flags, None) not in choices:
            return False
    return True


# script: Input of a pending Codex Desktop functions.exec journal record.
# show_cody_build_line: The current-action view may keep an admitted build line.
# Returns a safe command label, the exact admitted build line, or None for other scripts.
def tool_script_command_label(script, *, show_cody_build_line=False):
    if not isinstance(script, str) or len(script) > 16384:
        return None
    start = SCRIPT_START.match(script)
    if not start:
        return None
    offset = start.end()
    # Approval options belong to the outer tool. Check their shape and retain
    # only the admitted command text for the device projection.
    seen = set()
    command = ""
    decoder = json.JSONDecoder()
    while True:
        field = SCRIPT_KEY.match(script, offset)
        if not field:
            return None
        name = field.group(1) or field.group(2)
        expected_type = SCRIPT_OPTIONS.get(name)
        if expected_type is None or name in seen:
            return None
        try:
            value, offset = decoder.raw_decode(script, field.end())
        except (ValueError, RecursionError):
            return None
        if type(value) is not expected_type:
            return None
        if name == "prefix_rule" and any(not isinstance(part, str) for part in value):
            return None
        seen.add(name)
        if name == "cmd":
            command = value
        delimiter = SCRIPT_DELIMITER.match(script, offset)
        if not delimiter:
            return None
        offset = delimiter.end()
        if delimiter.group(1).endswith("}"):
            break
    if start.group("inline"):
        if not SCRIPT_INLINE_END.fullmatch(script, offset):
            return None
    else:
        end = SCRIPT_END.match(script, offset)
        if not end:
            return None
        if end.end() != len(script):
            output = SCRIPT_OUTPUT.fullmatch(script, end.end())
            if not output or output.group(1) != start.group("result"):
                return None
    if any(character in command.lstrip().removeprefix("&") for character in "\r\n;|&<>()`$"):
        return None
    return shell_command_label("exec_command", {"cmd": command}, show_cody_build_line=show_cody_build_line)
