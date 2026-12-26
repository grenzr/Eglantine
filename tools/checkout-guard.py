#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Block creating a second checkout: use a branch in the existing one."""

from pathlib import Path
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
ALLOW_VARIABLE = "EGLANTINE_ALLOW_CHECKOUT"
MESSAGE = (
    "Do not create another checkout. Work on a branch in the existing checkout with "
    "`git switch -c <branch>`. To compare two builds, copy `build/bin/eden-cli` before "
    "switching. Only the user can allow an extra checkout by setting "
    "EGLANTINE_ALLOW_CHECKOUT=1; an agent must not set it, including inside a Bash command."
)
CONTROL_WORDS = {"if", "elif", "while", "until", "then", "do", "else", "!"}
SHELLS = {"sh", "bash", "zsh", "dash", "ksh"}
MAX_DEPTH = 5
PREFIXES = {"rtk", "sudo", "command", "env", "nice", "timeout", "nohup", "time",
            "exec", "setsid", "ionice", "systemd-run"}
PREFIX_POSITIONAL = {"timeout": 1}
PREFIX_ARG_OPTIONS = {
    "sudo": {"-u", "-g", "-h", "-p", "-C", "-T", "-r", "-t", "-U", "-D",
             "--user", "--group", "--host", "--prompt", "--close-from",
             "--command-timeout", "--chdir"},
    "env": {"-u", "--unset", "-C", "--chdir", "-S", "--split-string"},
    "nice": {"-n", "--adjustment"},
    "command": set(),
    "rtk": set(),
    "timeout": {"-s", "--signal", "-k", "--kill-after"},
    "nohup": set(),
    "time": {"-f", "--format", "-o", "--output"},
    "exec": {"-a"},
    "setsid": set(),
    "ionice": {"-c", "--class", "-n", "--classdata"},
    "systemd-run": {"-u", "--unit", "--description", "--slice", "-p", "--property",
                    "--working-directory", "--setenv", "-E", "--uid", "--gid",
                    "--nice", "--on-active", "--timer-property", "--service-type",
                    "--machine", "-M", "--host", "-H", "--path", "--socket-property",
                    "--on-boot", "--on-startup", "--on-unit-active",
                    "--on-unit-inactive", "--on-calendar", "--on-clock-change",
                    "--on-timezone-change", "--scope-prefix"},
}
GIT_ARG_OPTIONS = {"-C", "-c", "--git-dir", "--work-tree", "--namespace",
                   "--super-prefix", "--config-env", "--exec-path", "--attr-source"}
CLONE_ARG_OPTIONS = {"-b", "--branch", "--depth", "-o", "--origin", "--reference",
                     "--reference-if-able", "-u", "--upload-pack", "--template", "-c",
                     "--config", "--separate-git-dir", "--filter", "--shallow-since",
                     "--shallow-exclude", "--server-option", "-j", "--jobs",
                     "--bundle-uri", "--revision"}
GH_CLONE_ARG_OPTIONS = {"--upstream-remote-name", "-u"}
SEPARATORS = "\n;&|()`{}"
HEREDOC = re.compile(r"(?<!<)<<(-?)[ \t]*(['\"]?)([A-Za-z_][A-Za-z0-9_]*)\2")
ASSIGNMENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*=")
THREAD_TOOLS = {"mcp__t3-code__t3_thread_launch", "mcp__t3-code__create_threads"}
DATA_DIRECTORY = "eglantine-checkout-guard"
CHECKOUT_FILE = "checkout"
SCRIPT_COPY = "checkout-guard.py"
HOOK_TEMPLATE = """#!/bin/sh
guard={script}
if [ -f "$guard" ] && command -v python3 >/dev/null 2>&1; then
    exec python3 -I "$guard" post-clone "$@"
fi
exit 0
"""


def basename(token):
    return token.replace("\\", "/").rsplit("/", 1)[-1]


def without_heredocs(command):
    kept = []
    pending = []
    for line in command.split("\n"):
        if pending:
            strip_tabs, word = pending[0]
            if (line.lstrip("\t") if strip_tabs else line) == word:
                pending.pop(0)
            continue
        kept.append(line)
        pending = [(match[1] == "-", match[3]) for match in HEREDOC.finditer(line)]
    return "\n".join(kept)


def extract_substitution(text, start):
    depth = 1
    index = start
    quote = None
    while index < len(text):
        char = text[index]
        if quote == "'":
            if char == "'":
                quote = None
        elif quote == '"':
            if char == "\\" and index + 1 < len(text):
                index += 2
                continue
            if char == '"':
                quote = None
        else:
            if char in "'\"":
                quote = char
            elif char == "\\" and index + 1 < len(text):
                index += 2
                continue
            elif char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
                if depth == 0:
                    return index + 1, text[start:index]
        index += 1
    return len(text), text[start:]


def extract_backtick(text, start):
    index = start
    while index < len(text):
        if text[index] == "\\" and index + 1 < len(text):
            index += 2
            continue
        if text[index] == "`":
            return index + 1, text[start:index]
        index += 1
    return len(text), text[start:]


def split_segments(command, embedded=None):
    segments = []
    segment = []
    chars = []
    in_token = False
    quote = None
    index = 0
    while index < len(command):
        char = command[index]
        if quote == "'":
            if char == "'":
                quote = None
            else:
                chars.append(char)
            index += 1
            continue
        if quote == '"':
            if char == '"':
                quote = None
            elif char == "\\" and index + 1 < len(command) and command[index + 1] in '"\\$`':
                chars.append(command[index + 1])
                index += 2
                continue
            elif char == "$" and index + 1 < len(command) and command[index + 1] == "(":
                end, inner = extract_substitution(command, index + 2)
                if embedded is not None and inner:
                    embedded.append(inner)
                chars.append(command[index:end])
                index = end
                continue
            elif char == "`":
                end, inner = extract_backtick(command, index + 1)
                if embedded is not None and inner:
                    embedded.append(inner)
                chars.append(command[index:end])
                index = end
                continue
            else:
                chars.append(char)
            index += 1
            continue
        if char in "'\"":
            quote = char
            in_token = True
            index += 1
            continue
        if char == "\\" and index + 1 < len(command):
            chars.append(command[index + 1])
            in_token = True
            index += 2
            continue
        if char == "#" and not in_token:
            while index < len(command) and command[index] != "\n":
                index += 1
            continue
        if char in " \t\r":
            if in_token:
                segment.append("".join(chars))
                chars = []
                in_token = False
            index += 1
            continue
        if char in SEPARATORS:
            if in_token:
                segment.append("".join(chars))
                chars = []
                in_token = False
            if segment:
                segments.append(segment)
                segment = []
            index += 1
            continue
        chars.append(char)
        in_token = True
        index += 1
    if in_token:
        segment.append("".join(chars))
    if segment:
        segments.append(segment)
    return segments


def skip_prefix_options(tokens, index, prefix):
    options = PREFIX_ARG_OPTIONS.get(prefix, set())
    while index < len(tokens):
        token = tokens[index]
        if token == "--":
            return index + 1
        if not token.startswith("-") or token == "-":
            break
        if "=" in token:
            index += 1
        elif token in options:
            index += 2
        else:
            index += 1
    return index


def command_head(tokens):
    index = 0
    while index < len(tokens):
        token = tokens[index]
        if token in CONTROL_WORDS or ASSIGNMENT.match(token):
            index += 1
            continue
        name = basename(token)
        if name == "rtk":
            index += 1
            if index < len(tokens) and tokens[index] == "proxy":
                index += 1
            continue
        if name in PREFIXES:
            index += 1
            index = skip_prefix_options(tokens, index, name)
            for _ in range(PREFIX_POSITIONAL.get(name, 0)):
                if index < len(tokens):
                    index += 1
            continue
        return name, tokens[index + 1:]
    return None, []


def shell_command_string(tokens):
    index = 0
    while index < len(tokens):
        token = tokens[index]
        if token == "--":
            return None
        if token.startswith("+") and len(token) > 1:
            if token[1] in "oO":
                index += 2
            else:
                index += 1
            continue
        if not token.startswith("-") or token == "-":
            return None
        if token.startswith("--"):
            if token in {"--rcfile", "--init-file"}:
                index += 2
            else:
                index += 1
            continue
        cluster = token[1:]
        position = 0
        while position < len(cluster):
            flag = cluster[position]
            if flag == "c":
                return tokens[index + 1] if index + 1 < len(tokens) else None
            if flag in "oO":
                if position == len(cluster) - 1:
                    index += 1
                break
            position += 1
        index += 1
    return None


def skip_options(tokens, start, options_with_arg):
    index = start
    while index < len(tokens):
        token = tokens[index]
        if token == "--":
            return index + 1, True
        if not token.startswith("-") or token == "-":
            break
        if "=" in token:
            index += 1
        elif token in options_with_arg:
            index += 2
        else:
            index += 1
    return index, False


def is_repo_root(argument, root=ROOT):
    if not argument or argument == ".":
        return argument == "."
    stripped = argument.rstrip("/")
    if not stripped:
        return False
    try:
        candidate = Path(stripped)
        if not candidate.is_absolute():
            candidate = Path.cwd() / candidate
        resolved = candidate.resolve()
        base = Path(root).resolve()
        if resolved in (base, base / ".git"):
            return True
    except OSError:
        pass
    return False


def is_eglantine_repo(argument, root=ROOT):
    if is_repo_root(argument, root):
        return True
    parts = [part for part in re.split(r"[/\\:]", argument.rstrip("/")) if part]
    if not parts:
        return False
    name = parts[-1]
    if name == ".git" and len(parts) > 1:
        name = parts[-2]
    if name.lower().endswith(".git"):
        name = name[:-4]
    return name.lower() == "eglantine"


def clone_creates_eglantine(arguments):
    index, _ = skip_options(arguments, 0, CLONE_ARG_OPTIONS)
    if index >= len(arguments):
        return False
    return is_eglantine_repo(arguments[index])


def gh_clone_creates_eglantine(arguments):
    if len(arguments) < 2 or arguments[0] != "repo" or arguments[1] != "clone":
        return False
    index, _ = skip_options(arguments[2:], 0, GH_CLONE_ARG_OPTIONS)
    rest = arguments[2:]
    if index >= len(rest):
        return False
    return is_eglantine_repo(rest[index])


def git_creates_checkout(arguments):
    index, _ = skip_options(arguments, 0, GIT_ARG_OPTIONS)
    if index >= len(arguments):
        return False
    subcommand = arguments[index]
    rest = arguments[index + 1:]
    if subcommand == "worktree":
        return bool(rest) and rest[0] == "add"
    if subcommand == "clone":
        return clone_creates_eglantine(rest)
    return False


def command_creates_checkout(command, depth=0):
    if depth > MAX_DEPTH:
        return False
    embedded = []
    for tokens in split_segments(without_heredocs(command), embedded):
        name, arguments = command_head(tokens)
        if name == "git" and git_creates_checkout(arguments):
            return True
        if name == "gh" and gh_clone_creates_eglantine(arguments):
            return True
        if name in SHELLS:
            nested = shell_command_string(arguments)
            if nested and command_creates_checkout(nested, depth + 1):
                return True
        if name == "eval":
            nested = " ".join(arguments)
            if nested and command_creates_checkout(nested, depth + 1):
                return True
    for text in embedded:
        if command_creates_checkout(text, depth + 1):
            return True
    return False


def contains_worktree(value):
    if isinstance(value, str):
        return "worktree" in value.lower()
    if isinstance(value, dict):
        return any(contains_worktree(item) for item in value.values())
    if isinstance(value, list):
        return any(contains_worktree(item) for item in value)
    return False


def asks_for_worktree(value):
    if isinstance(value, dict):
        for key, item in value.items():
            if key == "workspaceStrategy" and contains_worktree(item):
                return True
            if asks_for_worktree(item):
                return True
    elif isinstance(value, list):
        return any(asks_for_worktree(item) for item in value)
    return False


def event_reason(event):
    tool_name = event.get("tool_name")
    tool_input = event.get("tool_input")
    if not isinstance(tool_name, str) or not isinstance(tool_input, dict):
        return None
    if tool_input.get("isolation") == "worktree":
        return MESSAGE
    if tool_name == "Bash":
        command = tool_input.get("command")
        if isinstance(command, str) and command_creates_checkout(command):
            return MESSAGE
        return None
    if tool_name == "EnterWorktree":
        if "path" not in tool_input:
            return MESSAGE
        path = tool_input["path"]
        if not isinstance(path, str):
            return None
        return None if path.strip() else MESSAGE
    if tool_name in THREAD_TOOLS and asks_for_worktree(tool_input):
        return MESSAGE
    return None


def read_event():
    try:
        event = json.load(sys.stdin)
    except (ValueError, OSError, UnicodeDecodeError):
        return None
    return event if isinstance(event, dict) else None


def git_output(arguments):
    try:
        result = subprocess.run(["git", *arguments], capture_output=True, text=True)
    except OSError:
        return None
    if result.returncode != 0:
        return None
    return result.stdout.strip()


def is_zero_sha(value):
    return bool(value) and set(value) == {"0"}


def post_checkout(arguments):
    old = arguments[0] if arguments else ""
    if not is_zero_sha(old):
        return 0
    git_dir = git_output(["rev-parse", "--git-dir"])
    common_dir = git_output(["rev-parse", "--git-common-dir"])
    if not git_dir or not common_dir:
        return 0
    if Path(git_dir).resolve() == Path(common_dir).resolve():
        return 0
    top = git_output(["rev-parse", "--show-toplevel"]) or os.getcwd()
    print(MESSAGE, file=sys.stderr)
    print(f"Remove the new worktree with: git worktree remove --force {top}", file=sys.stderr)
    return 1


def guard_paths():
    xdg = os.environ.get("XDG_DATA_HOME")
    base = Path(xdg) if xdg else Path.home() / ".local" / "share"
    directory = base / DATA_DIRECTORY
    template = directory / "template"
    hook = template / "hooks" / "post-checkout"
    script_copy = directory / SCRIPT_COPY
    recorded = directory / CHECKOUT_FILE
    return directory, template, hook, script_copy, recorded


def same_path(first, second):
    try:
        return Path(first).expanduser().resolve() == Path(second).expanduser().resolve()
    except OSError:
        return str(first) == str(second)


def global_config_value(key):
    try:
        result = subprocess.run(["git", "config", "--global", "--get", key],
                                capture_output=True, text=True)
    except OSError:
        return None
    if result.returncode != 0:
        return None
    value = result.stdout.strip()
    return value or None


def install():
    directory, template, hook, script_copy, recorded = guard_paths()
    existing = global_config_value("init.templateDir")
    if existing is not None and not same_path(existing, template):
        print(f"Refusing to change init.templateDir: it already points to {existing}.",
              file=sys.stderr)
        return 1
    directory.mkdir(parents=True, exist_ok=True)
    hook.parent.mkdir(parents=True, exist_ok=True)
    source = Path(__file__).resolve()
    script_copy.write_text(source.read_text())
    script_copy.chmod(0o755)
    recorded.write_text(f"{ROOT}\n")
    hook.write_text(HOOK_TEMPLATE.format(script=shlex.quote(str(script_copy))))
    hook.chmod(0o755)
    if existing is None:
        try:
            result = subprocess.run(
                ["git", "config", "--global", "init.templateDir", str(template)],
                capture_output=True, text=True)
        except OSError as error:
            print(str(error), file=sys.stderr)
            return 1
        if result.returncode != 0:
            print(result.stderr.strip() or "git config failed", file=sys.stderr)
            return 1
    print(f"Created template directory {template}.")
    print(f"Stored existing checkout {ROOT} in {recorded}.")
    if existing is None:
        print(f"Set git config --global init.templateDir to {template}.")
    else:
        print(f"git config --global init.templateDir already points to {template}.")
    print("Undo with: python3 -I tools/checkout-guard.py uninstall")
    print("Or run: git config --global --unset init.templateDir")
    print(f"        rm -rf {shlex.quote(str(directory))}")
    return 0


def uninstall():
    directory, template, hook, script_copy, recorded = guard_paths()
    existing = global_config_value("init.templateDir")
    if existing is not None and same_path(existing, template):
        try:
            subprocess.run(["git", "config", "--global", "--unset", "init.templateDir"],
                           capture_output=True, text=True)
        except OSError as error:
            print(str(error), file=sys.stderr)
            return 1
        print("Unset git config --global init.templateDir.")
    if directory.is_dir() and not directory.is_symlink():
        shutil.rmtree(directory)
        print(f"Removed {directory}.")
    return 0


def recorded_root():
    candidate = Path(__file__).resolve().parent / CHECKOUT_FILE
    try:
        text = candidate.read_text().strip()
    except OSError:
        return ROOT
    return Path(text) if text else ROOT


def is_git_repository(path):
    if not path.is_dir():
        return False
    try:
        result = subprocess.run(["git", "-C", str(path), "rev-parse", "--git-dir"],
                                capture_output=True, text=True)
    except OSError:
        return False
    return result.returncode == 0


def post_clone(arguments):
    old = arguments[0] if arguments else ""
    if not is_zero_sha(old):
        return 0
    git_dir = git_output(["rev-parse", "--git-dir"])
    common_dir = git_output(["rev-parse", "--git-common-dir"])
    if not git_dir or not common_dir:
        return 0
    if Path(git_dir).resolve() != Path(common_dir).resolve():
        return 0
    recorded = recorded_root()
    origin = git_output(["config", "--get", "remote.origin.url"])
    if not origin or not is_eglantine_repo(origin, recorded):
        return 0
    if not is_git_repository(recorded):
        return 0
    top = git_output(["rev-parse", "--show-toplevel"]) or os.getcwd()
    if same_path(top, recorded):
        return 0
    print(MESSAGE, file=sys.stderr)
    print(f"Existing checkout: {recorded}", file=sys.stderr)
    print(f"New folder: {top}", file=sys.stderr)
    return 1


def main():
    if len(sys.argv) < 2:
        return 0
    subcommand = sys.argv[1]
    if subcommand == "install":
        return install()
    if subcommand == "uninstall":
        return uninstall()
    if os.environ.get(ALLOW_VARIABLE) == "1":
        return 0
    if subcommand == "hook":
        event = read_event()
        reason = event_reason(event) if event is not None else None
        if reason:
            print(reason, file=sys.stderr)
            return 2
        return 0
    if subcommand == "post-checkout":
        return post_checkout(sys.argv[2:])
    if subcommand == "post-clone":
        return post_clone(sys.argv[2:])
    return 0


if __name__ == "__main__":
    sys.exit(main())
