"""Fixed display vocabulary shared by the native Codex hook and local session reader."""

import json
import re


# Default labels come exclusively from this vocabulary. The activity projection
# can also display complete public command forms admitted below.
COMMANDS = {
    "git": "status diff log show branch checkout switch add commit pull push fetch merge rebase clone worktree rev-parse ls-files",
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
    "get-location": "",
    "get-date": "",
    "get-item": "",
    "get-filehash": "",
    "select-object": "",
    "select-string": "",
    "test-path": "",
    "resolve-path": "",
    "start-sleep": "",
    "sleep": "",
    "bash": "",
    "sh": "",
    "zsh": "",
    "ls": "",
    "pwd": "",
    "cat": "",
    "make": "",
    "device.ps1": "build check generate simulator",
}
COMMAND_LABELS = frozenset(COMMANDS) | frozenset(
    f"{program} {verb}" for program, verbs in COMMANDS.items() for verb in verbs.split()
)
SHELL_TOOLS = frozenset({"exec_command", "functions.exec_command", "shell_command", "functions.shell_command", "Bash"})
# Quoted paths are consumed locally. Only the executable leaf is compared with
# the fixed vocabulary. Never tokenize the remainder across a shell operator.
WORD = r"""(?:"([^"\r\n]+)"|'([^'\r\n]+)'|([^\s;|&<>()`$'"]+))"""
PROGRAM = re.compile(r"^[ \t]*(?:&[ \t]+)?" + WORD + r"(?=[\s;|&<>]|$)")
GIT_DIRECTORY = re.compile(r"[ \t]+-C[ \t]+" + WORD + r"(?=[ \t])")
PROJECT_ARGUMENT = re.compile(r"[ \t]+" + WORD + r"(?=[ \t]|$)")
VERB = re.compile(r"[ \t]+([a-zA-Z0-9_-]+)(?=[\s;|&<>]|$)")
PS_ASSIGN = re.compile(r"^[ \t]*\$[a-zA-Z_][a-zA-Z0-9_]*[ \t]*=[ \t]*(?=[a-zA-Z]+-[a-zA-Z])")
# Codex may report the actual native shell launcher and its single script argument.
# Unwrap only literal invocations without expansion, escapes, or extra arguments.
POSIX_BODY = re.compile(r"""\s+-(?:c|lc)\s+(['"])([^'"\r\n`$]+)\1\s*""")
POWERSHELL_BODY = re.compile(r"""(?:\s+-(?:NoLogo|NoProfile|NonInteractive))*\s+-(?:Command|c)\s+(['"])([^'"\r\n`$]+)\1\s*""", re.I)
SHELL_BODY = dict.fromkeys(("sh", "bash", "zsh"), POSIX_BODY) | dict.fromkeys(("pwsh", "powershell"), POWERSHELL_BODY)
PUBLIC_FLAGS = {
    "git status": {"--short", "--branch", "--porcelain", "-s", "-b", "-sb"},
    "git diff": {"--check", "--stat", "--cached", "--name-only", "--name-status"},
    "git branch": {"--show-current", "--list", "-a", "-v", "-vv"},
    "git worktree": {"list", "--porcelain"},
    "git rev-parse": {"--short", "HEAD", "--show-toplevel"},
    "dotnet test": {"--no-restore", "--no-build", "--nologo", "--list-tests"},
    "rg": {"--files", "--version"},
}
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
# show_public_arguments: Include complete, approved public command forms.
# Returns the admitted executable and verb or a public line, never private arguments.
def shell_command_label(tool_name, raw_arguments, *, show_public_arguments=False):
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
    if not isinstance(source, str) or len(source) > 65536:
        return None
    source = PS_ASSIGN.sub("", source, count=1)
    outer_command = None
    for depth in range(2):
        matched = PROGRAM.match(source)
        if not matched:
            return outer_command
        first = next(part for part in matched.groups() if part is not None)
        command = first.replace("\\", "/").rsplit("/", 1)[-1].lower().removesuffix(".exe")
        if command not in COMMANDS:
            return outer_command
        if show_public_arguments and is_public_command_line(source):
            return source
        rest = source[matched.end():]
        wrapper = SHELL_BODY.get(command)
        if depth == 0 and wrapper:
            inner = wrapper.fullmatch(rest)
            if inner:
                source = inner.group(2)
                # A computed or unknown inner action must still identify its real shell.
                outer_command = command
                continue
        if command == "git":
            directory = GIT_DIRECTORY.match(rest)
            if directory:
                rest = rest[directory.end():]
                public = "git" + rest
                if show_public_arguments and is_public_command_line(public):
                    return public
        verb_match = VERB.match(rest)
        verb = verb_match.group(1).lower() if verb_match else ""
        if verb not in COMMANDS[command].split():
            return command
        label = command + " " + verb
        if show_public_arguments and label == "dotnet test":
            # Omit a literal project or solution operand, preserving fully public trailing switches.
            arguments = rest[verb_match.end():]
            target = PROJECT_ARGUMENT.match(arguments)
            if target:
                path = next(part for part in target.groups() if part is not None)
                if not path.startswith("-") and path.lower().endswith((".csproj", ".fsproj", ".vbproj", ".sln", ".slnx")):
                    public = label + arguments[target.end():]
                    if is_public_command_line(public):
                        return public
        return label


# command: Complete candidate as received by the hook or broker.
# Returns true for bounded public invocations without forwarding operands or paths.
def is_public_command_line(command):
    if not isinstance(command, str) or not 0 < len(command) <= STUDIO_ACTION_LIMIT:
        return False
    if is_public_cody_build_line(command):
        return True
    if not re.fullmatch(r"[A-Za-z0-9 -]+", command):
        return False
    fields = command.split()
    if not fields:
        return False
    if re.fullmatch(r"(?:start-sleep +-seconds|sleep) +(?:0|[1-9][0-9]{0,2})", command, re.I):
        return True
    label = " ".join(fields[:2]) if fields[0] in {"git", "dotnet"} else fields[0]
    flags = PUBLIC_FLAGS.get(label)
    return flags is not None and all(arg in flags for arg in fields[len(label.split()):])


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
# show_public_arguments: Retain complete, approved public command forms.
# Returns a safe command label or None for other scripts.
def tool_script_command_label(script, *, show_public_arguments=False):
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
    return shell_command_label("exec_command", {"cmd": command}, show_public_arguments=show_public_arguments)
