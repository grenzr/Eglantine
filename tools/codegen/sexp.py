# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import re
from pathlib import Path


class Sym(str):
    pass


TOKEN = re.compile(
    r"""(?P<space>\s+|;[^\n]*)
      |(?P<block>\#\|)
      |(?P<open>\#?\()
      |(?P<close>\))
      |(?P<string>"(?:\\.|[^"\\])*")
      |(?P<char>\#\\(?:\w+|.))
      |(?P<quote>\#'|,@|['`,])
      |(?P<feature>\#[+-])
      |(?P<atom>(?:\|[^|]*\||[^\s()"';|])+)""",
    re.VERBOSE | re.DOTALL,
)


def _atom(text):
    if re.fullmatch(r"[+-]?\d+\.?", text):
        return int(text.rstrip("."))
    radix = re.fullmatch(r"#([xXbBoO])([+-]?[0-9A-Fa-f]+)", text)
    if radix:
        return int(radix.group(2), {"x": 16, "b": 2, "o": 8}[radix.group(1).lower()])
    return Sym(text.lower())


def _tokens(text):
    pos = 0
    while pos < len(text):
        match = TOKEN.match(text, pos)
        if not match:
            raise ValueError(f"unreadable Lisp at offset {pos}: {text[pos:pos + 40]!r}")
        pos = match.end()
        kind = match.lastgroup
        if kind == "block":
            depth = 1
            while depth:
                end = re.compile(r"\|\#|\#\|").search(text, pos)
                if not end:
                    raise ValueError("unterminated block comment")
                depth += 1 if end.group() == "#|" else -1
                pos = end.end()
        elif kind != "space":
            yield kind, match.group()


def _read(tokens, kind, text):
    if kind == "open":
        items = []
        for next_kind, next_text in tokens:
            if next_kind == "close":
                return items
            items.append(_read(tokens, next_kind, next_text))
        raise ValueError("unterminated list")
    if kind == "close":
        raise ValueError("unbalanced )")
    if kind == "string":
        return re.sub(r"\\(.)", r"\1", text[1:-1], flags=re.DOTALL)
    if kind == "quote":
        return [Sym("quote"), _read(tokens, *next(tokens))]
    if kind == "feature":
        _read(tokens, *next(tokens))
        return _read(tokens, *next(tokens))
    if kind == "char":
        return Sym(text)
    return _atom(text)


def read_file(path):
    tokens = _tokens(Path(path).read_text(encoding="utf-8"))
    return [_read(tokens, kind, text) for kind, text in tokens]


def plist(items):
    result = {}
    index = 0
    while index + 1 < len(items) and isinstance(items[index], Sym) and items[index].startswith(":"):
        result[items[index][1:]] = items[index + 1]
        index += 2
    return result, items[index:]
