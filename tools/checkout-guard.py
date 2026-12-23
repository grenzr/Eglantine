#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Block creating a second checkout: use a branch in the existing one."""

from pathlib import Path
import json
import os
import re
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
CONTROL_WORDS = {"then", "do", "else"}
PREFIXES = {"rtk", "sudo", "command", "env", "nice"}
PREFIX_ARG_OPTIONS = {
    "sudo": {"-u", "-g", "-h", "-p", "-C", "-T", "-r", "-t", "-U", "-D",
             "--user", "--group", "--host", "--prompt", "--close-from",
             "--command-timeout", "--chdir"},
    "env": {"-u", "--unset", "-C", "--chdir", "-S", "--split-string"},
    "nice": {"-n", "--adjustment"},
    "command": set(),
    "rtk": set(),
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


def split_segments(command):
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
            continue
        return name, tokens[index + 1:]
    return None, []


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


def is_repo_root(argument):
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
        if resolved in (ROOT, ROOT / ".git"):
            return True
    except OSError:
        pass
    return False


def is_eglantine_repo(argument):
    if is_repo_root(argument):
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


def command_creates_checkout(command):
    for tokens in split_segments(without_heredocs(command)):
        name, arguments = command_head(tokens)
        if name == "git" and git_creates_checkout(arguments):
            return True
        if name == "gh" and gh_clone_creates_eglantine(arguments):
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


def main():
    if len(sys.argv) < 2:
        return 0
    subcommand = sys.argv[1]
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
    return 0


if __name__ == "__main__":
    sys.exit(main())
