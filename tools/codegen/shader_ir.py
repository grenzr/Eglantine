#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import nvsass
from output import write_if_changed
from sexp import TOKEN


class Sym(str):
    pass


FLOAT_RE = re.compile(r"^(?:[+-]?(?:\d+\.\d*|\.\d+)(?:[eE][+-]?\d+)?[fF]?|0[xX][0-9A-Fa-f]+(?:\.[0-9A-Fa-f]*)?[pP][+-]?\d+[fF]?)$")
INT_RE = re.compile(r"^[+-]?\d+\.?$")
RADIX_RE = re.compile(r"^#([xXbBoO])([+-]?[0-9A-Fa-f]+)$")
TYPED_INT_RE = re.compile(r"^([+-]?(?:0[xX][0-9A-Fa-f]+|#[xX][0-9A-Fa-f]+|\d+))(u|U|ul|UL|ull|ULL|l|L|ll|LL)$")


def read_lisp_file(path):
    text = Path(path).read_text(encoding="utf-8")
    tokens = _lex(text)
    forms = []
    for kind, tok in tokens:
        forms.append(_parse(tokens, kind, tok))
    return forms


def _lex(text):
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


def _parse_atom(text):
    if INT_RE.fullmatch(text):
        return int(text.rstrip("."))
    radix = RADIX_RE.fullmatch(text)
    if radix:
        return int(radix.group(2), {"x": 16, "b": 2, "o": 8}[radix.group(1).lower()])
    return Sym(text)


def _parse(tokens, kind, text):
    if kind == "open":
        items = []
        for next_kind, next_text in tokens:
            if next_kind == "close":
                return items
            items.append(_parse(tokens, next_kind, next_text))
        raise ValueError("unterminated list")
    if kind == "close":
        raise ValueError("unbalanced )")
    if kind == "string":
        return re.sub(r"\\(.)", r"\1", text[1:-1], flags=re.DOTALL)
    if kind == "quote":
        return [Sym("quote"), _parse(tokens, *next(tokens))]
    if kind == "feature":
        _parse(tokens, *next(tokens))
        return _parse(tokens, *next(tokens))
    if kind == "char":
        return Sym(text)
    return _parse_atom(text)


def parse_plist(items):
    opts = {}
    idx = 0
    while idx + 1 < len(items) and isinstance(items[idx], Sym) and items[idx].startswith(":"):
        opts[items[idx][1:].lower()] = items[idx + 1]
        idx += 2
    return opts, items[idx:]


def norm_ir_key(name):
    return name.lower().replace("-", "").replace("_", "")


def parse_ir_emitter_methods(ir_emitter_h):
    text = Path(ir_emitter_h).read_text(encoding="utf-8")
    methods = {}
    for m in re.finditer(r"\b([A-Z][A-Za-z0-9_]*)\s*\(", text):
        name = m.group(1)
        if name in ("IREmitter", "Flags", "Inst", "PrependNewInst"):
            continue
        methods[norm_ir_key(name)] = name
    return methods


def load_sm53_encodings(nvsass_dir):
    by_xspe = {}
    by_cpp = {}
    for e in nvsass.parse_sm53(nvsass_dir / "gen/sm53-enc.lisp")[0]:
        by_xspe[e["xspe_name"].lower()] = e
        by_cpp[e["name"].lower()] = e
    return by_xspe, by_cpp


def load_sm86_encodings(nvsass_dir):
    by_xspe = {}
    for e in nvsass.parse_sm86(nvsass_dir)[0]:
        by_xspe[e["xspe_name"].lower()] = e
    return by_xspe


TYPE_MAP = {
    "void": "void",
    "bool": "bool",
    "int": "int",
    "size_t": "size_t",
    "size": "size_t",
    "u8": "u8",
    "u16": "u16",
    "u32": "u32",
    "u64": "u64",
    "s8": "s8",
    "s16": "s16",
    "s32": "s32",
    "s64": "s64",
    "f32": "f32",
    "f64": "f64",
    "ir-u1": "IR::U1",
    "ir-u8": "IR::U8",
    "ir-u16": "IR::U16",
    "ir-u32": "IR::U32",
    "ir-u64": "IR::U64",
    "ir-f16": "IR::F16",
    "ir-f32": "IR::F32",
    "ir-f64": "IR::F64",
    "ir-f16f32f64": "IR::F16F32F64",
    "ir-f32f64": "IR::F32F64",
    "ir-u32u64": "IR::U32U64",
    "ir-u16u32u64": "IR::U16U32U64",
    "ir-u8u16u32u64": "IR::U8U16U32U64",
    "ir-val": "IR::Value",
    "ir-value": "IR::Value",
    "ir-reg": "IR::Reg",
    "ir-pred": "IR::Pred",
    "ir-attr": "IR::Attribute",
    "ir-attribute": "IR::Attribute",
    "ir-patch": "IR::Patch",
    "ir-flow-test": "IR::FlowTest",
    "ir-fp-control": "IR::FpControl",
    "ir-fp-rounding": "IR::FpRounding",
    "ir-fmz-mode": "IR::FmzMode",
    "ir-tex-info": "IR::TextureInstInfo",
    "ir-emitter": "IR::IREmitter&",
    "visitor": "TranslatorVisitor&",
    "auto": "auto",
}


def render_type(spec, arch):
    if isinstance(spec, list) and spec:
        head = str(spec[0]).lower()
        if head == "const-ref":
            return f"const {render_type(spec[1], arch)}&"
        if head == "ref":
            return f"{render_type(spec[1], arch)}&"
        if head == "opt":
            return f"std::optional<{render_type(spec[1], arch)}>"
        if head == "arr":
            return f"std::array<{render_type(spec[1], arch)}, {spec[2]}>"
        if head == "vec":
            return f"std::vector<{render_type(spec[1], arch)}>"
        if head == "pair":
            return f"std::pair<{render_type(spec[1], arch)}, {render_type(spec[2], arch)}>"
        if head == "span":
            return f"std::span<{render_type(spec[1], arch)}>"
        raise ValueError(f"Unknown compound type: {spec}")
    raw = str(spec)
    low = raw.lower()
    if low == "insn":
        return "u64" if arch == "sm53" else "const Instruction&"
    if low in TYPE_MAP:
        return TYPE_MAP[low]
    return raw


def cpp_ident(name):
    raw = str(name)
    if "::" in raw:
        return raw
    return raw.replace("-", "_").replace("?", "_p").replace("!", "_mut")


def cpp_string(value):
    escaped = (
        value.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\t", "\\t")
    )
    return f'"{escaped}"'


SM53_FORM_EXPR_TYPES = {
    "reg8": "const IR::U32&",
    "reg20": "const IR::U32&",
    "reg39": "const IR::U32&",
    "cbuf": "const IR::U32&",
    "imm20": "const IR::U32&",
    "imm32": "const IR::U32&",
    "ir-imm32": "const IR::U32&",
    "read-x": "const IR::U32&",
    "read-f": "const IR::F32&",
    "read-d": "const IR::F64&",
    "read-l": "const IR::U64&",
    "freg8": "const IR::F32&",
    "freg20": "const IR::F32&",
    "freg39": "const IR::F32&",
    "fcbuf": "const IR::F32&",
    "fimm20": "const IR::F32&",
    "fimm32": "const IR::F32&",
    "dreg20": "const IR::F64&",
    "dreg39": "const IR::F64&",
    "dcbuf": "const IR::F64&",
    "dimm20": "const IR::F64&",
    "pcbuf": "const IR::U64&",
    "pimm20": "const IR::U64&",
}


def infer_form_param_type(exprs, explicit_types, arch):
    if explicit_types is not None:
        return render_type(explicit_types, arch)
    types = set()
    for expr in exprs:
        if isinstance(expr, bool):
            types.add("bool")
        elif isinstance(expr, int):
            types.add("u64" if arch == "sm53" else "u32")
        elif isinstance(expr, Sym) and expr.lower() in ("true", "false"):
            types.add("bool")
        elif isinstance(expr, list) and expr and isinstance(expr[0], Sym):
            head = expr[0].lower()
            if head in SM53_FORM_EXPR_TYPES:
                types.add(SM53_FORM_EXPR_TYPES[head])
            elif head in ("nz?", "zero?", "not", "and", "or", "=", "/=", "<", "<=", ">", ">="):
                types.add("bool")
            elif head == "as-u32":
                types.add("const IR::U32&")
            elif head == "as-f32":
                types.add("const IR::F32&")
            elif head == "as-f64":
                types.add("const IR::F64&")
            elif head == "as-u64":
                types.add("const IR::U64&")
            elif head == "as-u1":
                types.add("const IR::U1&")
            else:
                types.add("u64" if arch == "sm53" else "u32")
        else:
            types.add("u64" if arch == "sm53" else "u32")
    if len(types) == 1:
        return next(iter(types))
    if types == {"u64", "bool"} or types == {"u32", "bool"}:
        return "u64" if arch == "sm53" else "u32"
    raise ValueError(f"Ambiguous :forms parameter types {types} for {exprs}")


def macro_expand(form, macros):
    if not isinstance(form, list) or not form:
        return form
    head = form[0]
    if isinstance(head, Sym) and head.lower() in macros:
        params, rest_param, body = macros[head.lower()]
        args = form[1:]
        if rest_param is None and len(args) != len(params):
            raise ValueError(f"Macro {head} expects {len(params)} args, got {len(args)}")
        if rest_param is not None and len(args) < len(params):
            raise ValueError(f"Macro {head} expects at least {len(params)} args, got {len(args)}")
        mapping = {p.lower(): args[i] for i, p in enumerate(params)}
        rest_vals = args[len(params):] if rest_param is not None else None
        expanded = _subst_macro(body, mapping, rest_param, rest_vals)
        return macro_expand(expanded, macros)
    return [macro_expand(x, macros) for x in form]


def _subst_macro(node, mapping, rest_param, rest_vals):
    if isinstance(node, Sym):
        k = node.lower()
        if k in mapping:
            return mapping[k]
        return node
    if isinstance(node, list):
        out = []
        for item in node:
            if (
                rest_param is not None
                and isinstance(item, list)
                and len(item) == 2
                and isinstance(item[0], Sym)
                and item[0].lower() == "splice"
                and isinstance(item[1], Sym)
                and item[1].lower() == rest_param
            ):
                out.extend(rest_vals)
            else:
                out.append(_subst_macro(item, mapping, rest_param, rest_vals))
        return out
    return node


def collect_free_syms(node, bound):
    out = set()
    if isinstance(node, Sym):
        k = node.lower()
        if (
            k not in bound
            and not k.startswith(":")
            and "::" not in node
            and not FLOAT_RE.fullmatch(node)
            and not TYPED_INT_RE.fullmatch(node)
            and k not in ("true", "false", "nullptr", "t", "insn", "ir", "v", "env")
        ):
            out.add(k)
        return out
    if not isinstance(node, list) or not node:
        return out
    head = node[0]
    hk = head.lower() if isinstance(head, Sym) else ""
    if hk == "quote":
        return out
    if hk in ("let", "let*"):
        cur = set(bound)
        for b in node[1]:
            lhs, rhs = b[0], b[1]
            vname = lhs[0].lower() if isinstance(lhs, list) else lhs.lower()
            out |= collect_free_syms(rhs, cur if hk == "let*" else bound)
            cur.add(vname)
        for stmt in node[2:]:
            out |= collect_free_syms(stmt, cur)
        return out
    if hk == "var":
        cur = set(bound)
        for b in node[1]:
            vname = b[0].lower()
            if len(b) >= 3:
                out |= collect_free_syms(b[2], cur)
            cur.add(vname)
        for stmt in node[2:]:
            out |= collect_free_syms(stmt, cur)
        return out
    if hk == "unpack":
        out |= collect_free_syms(node[2], bound)
        cur = set(bound) | {v.lower() for v in node[1]}
        for stmt in node[3:]:
            out |= collect_free_syms(stmt, cur)
        return out
    if hk == "for-range":
        spec = node[1]
        for e in spec[1:]:
            out |= collect_free_syms(e, bound)
        cur = set(bound) | {spec[0].lower()}
        for stmt in node[2:]:
            out |= collect_free_syms(stmt, cur)
        return out
    if hk in ("for-each", "for-each-ref"):
        spec = node[1]
        out |= collect_free_syms(spec[1], bound)
        cur = set(bound) | {spec[0].lower()}
        for stmt in node[2:]:
            out |= collect_free_syms(stmt, cur)
        return out
    if hk == "lambda":
        params = node[1]
        opts, body = parse_plist(node[2:])
        pnames = {p[0].lower() if isinstance(p, list) else p.lower() for p in params}
        cur = set(bound) | pnames
        for stmt in body:
            out |= collect_free_syms(stmt, cur)
        return out
    if hk in ("cast", "bit-cast", "ir-bitcast", "arr-init", "call"):
        for a in node[2:]:
            out |= collect_free_syms(a, bound)
        return out
    if hk == "struct":
        opts, _ = parse_plist(node[2:])
        for v in opts.values():
            out |= collect_free_syms(v, bound)
        return out
    if hk == "fp-control":
        opts, _ = parse_plist(node[1:])
        for v in opts.values():
            out |= collect_free_syms(v, bound)
        return out
    if hk in ("field", "mcall"):
        out |= collect_free_syms(node[1], bound)
        for a in node[3:]:
            out |= collect_free_syms(a, bound)
        return out
    if hk == "case":
        out |= collect_free_syms(node[1], bound)
        for clause in node[2:]:
            for s in clause[1:]:
                out |= collect_free_syms(s, bound)
        return out
    if hk == "cond":
        for clause in node[1:]:
            if not (isinstance(clause[0], Sym) and clause[0].lower() in ("t", "else")):
                out |= collect_free_syms(clause[0], bound)
            for s in clause[1:]:
                out |= collect_free_syms(s, bound)
        return out
    for a in node[1:]:
        out |= collect_free_syms(a, bound)
    return out


class Emitter:
    def __init__(self, arch, ir_methods, helpers, tables, enums):
        self.arch = arch
        self.ir_methods = ir_methods
        self.helpers = helpers
        self.tables = tables
        self.enums = enums
        self.field_exprs = {}
        self.v_prefix = ""
        self.ir_expr = "ir"
        self.bound = set()

    def clone_ctx(self, field_exprs=None, v_prefix="", ir_expr="ir", bound=None):
        e = Emitter(self.arch, self.ir_methods, self.helpers, self.tables, self.enums)
        e.field_exprs = dict(field_exprs or {})
        e.v_prefix = v_prefix
        e.ir_expr = ir_expr
        e.bound = set(bound or ())
        return e

    def emit_expr(self, node):
        if isinstance(node, bool):
            return "true" if node else "false"
        if isinstance(node, int):
            return str(node)
        if type(node) is str:
            return cpp_string(node)
        if isinstance(node, Sym):
            low = node.lower()
            if low in ("true", "false", "nullptr"):
                return low
            if low == "nullopt":
                return "std::nullopt"
            if low == "ir":
                return self.ir_expr
            if low == "v":
                return "v" if self.v_prefix == "v." else "*this"
            if low == "env":
                return f"{self.v_prefix}env"
            if low == "insn":
                return "insn"
            if FLOAT_RE.fullmatch(node):
                return str(node)
            if TYPED_INT_RE.fullmatch(node):
                return re.sub(r"^#[xX]", "0x", str(node))
            if "::" in node:
                return str(node)
            if low in self.bound:
                return cpp_ident(low)
            if low in self.field_exprs:
                return self.field_exprs[low]
            if low in self.tables:
                return self.tables[low]
            if low in self.enums:
                return self.enums[low]
            raise ValueError(f"Unbound symbol in {self.arch} IR rule: {node!r}")

        if not isinstance(node, list) or not node:
            raise ValueError(f"Invalid empty expression: {node!r}")
        head = node[0]
        if not isinstance(head, Sym):
            raise ValueError(f"Expression head must be symbol, got {head!r}")
        hk = head.lower()
        args = node[1:]

        if hk == "u32":
            return f"static_cast<u32>({self.emit_expr(args[0])})" if not isinstance(args[0], int) else f"u32{{{args[0]}}}"
        if hk == "u64":
            return f"static_cast<u64>({self.emit_expr(args[0])})" if not isinstance(args[0], int) else f"u64{{{args[0]}}}"
        if hk == "s32":
            return f"static_cast<s32>({self.emit_expr(args[0])})"
        if hk == "s64":
            return f"static_cast<s64>({self.emit_expr(args[0])})"
        if hk == "size":
            return f"static_cast<size_t>({self.emit_expr(args[0])})"
        if hk == "u8":
            return f"static_cast<u8>({self.emit_expr(args[0])})"
        if hk == "u16":
            return f"static_cast<u16>({self.emit_expr(args[0])})"
        if hk == "int":
            return f"static_cast<int>({self.emit_expr(args[0])})"
        if hk == "f32":
            return f"static_cast<f32>({self.emit_expr(args[0])})"
        if hk == "f64":
            return f"static_cast<f64>({self.emit_expr(args[0])})"
        if hk == "bool":
            return f"static_cast<bool>({self.emit_expr(args[0])})"
        if hk == "cast":
            return f"static_cast<{render_type(args[0], self.arch)}>({self.emit_expr(args[1])})"
        if hk == "bit-cast":
            return f"std::bit_cast<{render_type(args[0], self.arch)}>({self.emit_expr(args[1])})"
        if hk == "as-u1":
            return f"IR::U1{{{self.emit_expr(args[0])}}}"
        if hk == "as-u8":
            return f"IR::U8{{{self.emit_expr(args[0])}}}"
        if hk == "as-u16":
            return f"IR::U16{{{self.emit_expr(args[0])}}}"
        if hk == "as-u32":
            return f"IR::U32{{{self.emit_expr(args[0])}}}"
        if hk == "as-u64":
            return f"IR::U64{{{self.emit_expr(args[0])}}}"
        if hk == "as-u32u64":
            return f"IR::U32U64{{{self.emit_expr(args[0])}}}"
        if hk == "as-u16u32u64":
            return f"IR::U16U32U64{{{self.emit_expr(args[0])}}}"
        if hk == "as-f16":
            return f"IR::F16{{{self.emit_expr(args[0])}}}"
        if hk == "as-f32":
            return f"IR::F32{{{self.emit_expr(args[0])}}}"
        if hk == "as-f64":
            return f"IR::F64{{{self.emit_expr(args[0])}}}"
        if hk == "as-f16f32f64":
            return f"IR::F16F32F64{{{self.emit_expr(args[0])}}}"
        if hk == "post-inc!":
            return f"({self.emit_expr(args[0])}++)"
        if hk == "as-val":
            return f"IR::Value{{{self.emit_expr(args[0])}}}"
        if hk == "as-reg":
            return f"static_cast<IR::Reg>({self.emit_expr(args[0])})"
        if hk == "as-pred":
            return f"static_cast<IR::Pred>({self.emit_expr(args[0])})"
        if hk == "as-attr":
            return f"static_cast<IR::Attribute>({self.emit_expr(args[0])})"
        if hk == "as-patch":
            return f"static_cast<IR::Patch>({self.emit_expr(args[0])})"
        if hk == "as-flow-test":
            return f"static_cast<IR::FlowTest>({self.emit_expr(args[0])})"

        if hk == "nz?":
            return f"(({self.emit_expr(args[0])}) != 0)"
        if hk == "zero?":
            return f"(({self.emit_expr(args[0])}) == 0)"
        if hk == "not":
            return f"(!({self.emit_expr(args[0])}))"
        if hk == "neg":
            return f"(-({self.emit_expr(args[0])}))"
        if hk == "bnot":
            return f"(~({self.emit_expr(args[0])}))"
        if hk == "popcount":
            return f"static_cast<u32>(std::popcount({self.emit_expr(args[0])}))"
        if hk == "ctz":
            return f"static_cast<u32>(std::countr_zero({self.emit_expr(args[0])}))"
        if hk == "sext":
            w = int(args[1])
            shift = 64 - w
            return f"(static_cast<s64>(({self.emit_expr(args[0])}) << {shift}ULL) >> {shift})"
        if hk == "deref":
            return f"(*({self.emit_expr(args[0])}))"
        if hk == "has-value?":
            return f"({self.emit_expr(args[0])}.has_value())"
        if hk == "value-or":
            return f"(({self.emit_expr(args[0])}).value_or({self.emit_expr(args[1])}))"

        bin_ops = {
            "+": "+",
            "-": "-",
            "*": "*",
            "/": "/",
            "%": "%",
            "band": "&",
            "bor": "|",
            "bxor": "^",
            "shl": "<<",
            "shr": ">>",
            "=": "==",
            "/=": "!=",
            "<": "<",
            "<=": "<=",
            ">": ">",
            ">=": ">=",
            "and": "&&",
            "or": "||",
        }
        if hk in bin_ops:
            op = bin_ops[hk]
            parts = [f"({self.emit_expr(a)})" for a in args]
            if len(parts) == 1 and hk == "-":
                return f"(-{parts[0]})"
            return "(" + f" {op} ".join(parts) + ")"

        if hk == "bits":
            lo = args[0]
            w = args[1]
            if self.arch == "sm53":
                mask = (1 << w) - 1
                return f"((insn >> {lo}ULL) & {hex(mask)}ULL)"
            return f"insn.Bits({lo}U, {w}U)"
        if hk == "word":
            return f"insn.words[{args[0]}]"
        if hk == "bits-of":
            src = self.emit_expr(args[0])
            lo = args[1]
            w = args[2]
            mask = (1 << w) - 1
            return f"(({src} >> {lo}) & {hex(mask)}U)"

        if hk == "fp-control":
            opts, _ = parse_plist(args)
            nc = self.emit_expr(opts.get("no-contraction", Sym("false")))
            rnd = self.emit_expr(opts.get("rounding", Sym("IR::FpRounding::DontCare")))
            fmz = self.emit_expr(opts.get("fmz", Sym("IR::FmzMode::None")))
            return f"IR::FpControl{{.no_contraction = {nc}, .rounding = {rnd}, .fmz_mode = {fmz}}}"

        if hk == "struct":
            tname = render_type(args[0], self.arch)
            opts, _ = parse_plist(args[1:])
            inits = ", ".join(f".{cpp_ident(k)} = {self.emit_expr(v)}" for k, v in opts.items())
            return f"{tname}{{{inits}}}"

        if hk == "arr-init":
            tname = render_type(args[0], self.arch)
            vals = ", ".join(self.emit_expr(v) for v in args[1:])
            return f"std::array<{tname}, {len(args) - 1}>{{{vals}}}"

        if hk == "init":
            vals = ", ".join(self.emit_expr(v) for v in args)
            return f"{{{vals}}}"

        if hk == "field":
            return f"({self.emit_expr(args[0])}).{cpp_ident(args[1])}"

        if hk == "nth":
            return f"({self.emit_expr(args[0])})[{self.emit_expr(args[1])}]"

        if hk == "mcall":
            obj = self.emit_expr(args[0])
            meth = str(args[1])
            cargs = ", ".join(self.emit_expr(a) for a in args[2:])
            return f"({obj}).{meth}({cargs})"

        if hk == "call":
            fn = str(args[0])
            if "::" not in fn and fn.lower() in self.helpers:
                fn = self.helpers[fn.lower()]
            cargs = ", ".join(self.emit_expr(a) for a in args[1:])
            return f"{fn}({cargs})"

        if hk == "if":
            if len(args) != 3:
                raise ValueError(f"Expression (if ...) requires 3 arguments: {node}")
            return f"(({self.emit_expr(args[0])}) ? ({self.emit_expr(args[1])}) : ({self.emit_expr(args[2])}))"

        if hk == "cond":
            return self._emit_cond_expr(args)

        if hk == "case":
            return self._emit_case_expr(args)

        if hk == "lambda":
            params = args[0]
            opts, body = parse_plist(args[1:])
            p_strs = []
            sub_bound = set(self.bound)
            for p in params:
                pname = cpp_ident(p[0])
                ptype = render_type(p[1], self.arch)
                p_strs.append(f"{ptype} {pname}")
                sub_bound.add(p[0].lower())
            ret = f" -> {render_type(opts['ret'], self.arch)}" if "ret" in opts else ""
            sub = self.clone_ctx(self.field_exprs, self.v_prefix, self.ir_expr, sub_bound)
            lines = sub.emit_body(body, indent=2, is_value="ret" in opts)
            body_str = "\n".join(lines)
            return f"[&]({', '.join(p_strs)}){ret} {{\n{body_str}\n}}"

        if hk == "ir-bitcast":
            return f"{self.ir_expr}.BitCast<{render_type(args[0], self.arch)}>({self.emit_expr(args[1])})"

        if hk.startswith("ir-"):
            method_key = norm_ir_key(hk[3:])
            if method_key not in self.ir_methods:
                raise ValueError(f"Unknown IR::IREmitter method {head!r} (key={method_key!r})")
            exact = self.ir_methods[method_key]
            cargs = ", ".join(self.emit_expr(a) for a in args)
            return f"{self.ir_expr}.{exact}({cargs})"

        if self.arch == "sm53":
            sm53_expr = self._emit_sm53_expr(hk, args)
            if sm53_expr is not None:
                return sm53_expr
        else:
            sm86_expr = self._emit_sm86_expr(hk, args)
            if sm86_expr is not None:
                return sm86_expr

        if hk in self.helpers:
            cargs = ", ".join(self.emit_expr(a) for a in args)
            return f"{self.helpers[hk]}({cargs})"
        if hk in self.bound:
            cargs = ", ".join(self.emit_expr(a) for a in args)
            return f"{cpp_ident(hk)}({cargs})"

        raise ValueError(f"Unknown expression form {head!r} in {self.arch}")

    def _emit_cond_expr(self, clauses):
        if not clauses:
            raise ValueError("Empty cond expression")
        res = None
        for clause in reversed(clauses):
            test, val = clause[0], clause[1]
            if isinstance(test, Sym) and test.lower() in ("t", "else"):
                res = self.emit_expr(val)
            else:
                t_str = self.emit_expr(test)
                v_str = self.emit_expr(val)
                if res is None:
                    raise ValueError("Expression (cond ...) requires a final (t ...) clause")
                res = f"(({t_str}) ? ({v_str}) : ({res}))"
        return res

    def _emit_case_expr(self, args, ret_type=None):
        scrutinee = self.emit_expr(args[0])
        clauses = args[1:]
        ret = f" -> {ret_type}" if ret_type else ""
        lines = [f"[&](){ret} {{", f"    switch ({scrutinee}) {{"]
        for clause in clauses:
            keys, body = clause[0], clause[1:]
            if isinstance(keys, Sym) and keys.lower() in ("t", "else", "default"):
                lines.append("    default: {")
            elif isinstance(keys, list):
                for k in keys[:-1]:
                    lines.append(f"    case {self.emit_expr(k)}:")
                lines.append(f"    case {self.emit_expr(keys[-1])}: {{")
            else:
                lines.append(f"    case {self.emit_expr(keys)}: {{")
            lines.extend(self.emit_body(body, indent=8, is_value=True))
            lines.append("    }")
        lines.append("    }")
        lines.append("}()")
        return "\n".join(lines)

    def _emit_sm53_expr(self, hk, args):
        vp = self.v_prefix
        simple_noarg = {
            "reg8": "GetReg8(insn)",
            "reg20": "GetReg20(insn)",
            "reg39": "GetReg39(insn)",
            "freg8": "GetFloatReg8(insn)",
            "freg20": "GetFloatReg20(insn)",
            "freg39": "GetFloatReg39(insn)",
            "dreg20": "GetDoubleReg20(insn)",
            "dreg39": "GetDoubleReg39(insn)",
            "cbuf": "GetCbuf(insn)",
            "fcbuf": "GetFloatCbuf(insn)",
            "dcbuf": "GetDoubleCbuf(insn)",
            "pcbuf": "GetPackedCbuf(insn)",
            "imm20": "GetImm20(insn)",
            "fimm20": "GetFloatImm20(insn)",
            "dimm20": "GetDoubleImm20(insn)",
            "pimm20": "GetPackedImm20(insn)",
            "imm32": "GetImm32(insn)",
            "fimm32": "GetFloatImm32(insn)",
        }
        if hk in simple_noarg:
            return f"{vp}{simple_noarg[hk]}"
        reg_reads = {"read-x": "X", "read-l": "L", "read-f": "F", "read-d": "D"}
        if hk in reg_reads:
            return f"{vp}{reg_reads[hk]}(static_cast<IR::Reg>({self.emit_expr(args[0])}))"
        if hk == "read-x-reg":
            return f"{vp}X({self.emit_expr(args[0])})"
        if hk == "read-l-reg":
            return f"{vp}L({self.emit_expr(args[0])})"
        if hk == "read-f-reg":
            return f"{vp}F({self.emit_expr(args[0])})"
        if hk == "read-d-reg":
            return f"{vp}D({self.emit_expr(args[0])})"
        return None

    def _emit_sm86_expr(self, hk, args):
        vp = self.v_prefix
        if hk == "read-r":
            return f"{vp}R({self.emit_expr(args[0])})"
        if hk == "read-ur":
            return f"{vp}UR({self.emit_expr(args[0])})"
        if hk == "read-reg":
            return f"{vp}Reg({self.emit_expr(args[0])}, {self.emit_expr(args[1])})"
        if hk == "read-f":
            return f"{vp}F({self.emit_expr(args[0])})"
        if hk == "read-d":
            return f"{vp}D({self.emit_expr(args[0])})"
        if hk == "read-p":
            return f"{vp}P({self.emit_expr(args[0])})"
        if hk == "read-up":
            return f"{vp}UP({self.emit_expr(args[0])})"
        if hk == "read-pred":
            return f"{vp}Pred({self.emit_expr(args[0])}, {self.emit_expr(args[1])})"
        if hk == "alu-u32":
            return f"{vp}AluSourceU32(insn, {self.emit_expr(args[0])})"
        if hk == "alu-f32":
            return f"{vp}AluSourceF32(insn, {self.emit_expr(args[0])})"
        if hk == "alu-f64":
            return f"{vp}AluSourceF64(insn, {self.emit_expr(args[0])})"
        if hk == "read-cbuf32":
            return f"{vp}ReadCbuf32(insn)"
        if hk == "read-cbuf-f32":
            return f"{vp}ReadCbufF32(insn)"
        if hk == "cbuf-bank":
            return f"{vp}CbufBank(insn)"
        if hk == "cbuf-offset":
            return "ConstantOffset(insn)"
        if hk == "indexed-cbuf-offset":
            return "IndexedConstantOffset(insn)"
        if hk == "mesh-driver-offset":
            return f"{vp}MeshDriverOffset({self.emit_expr(args[0])}, {self.emit_expr(args[1])})"
        if hk == "pack-u64-gpr":
            return f"{vp}PackU64Gpr({self.emit_expr(args[0])})"
        if hk == "pack-u64-ur":
            return f"{vp}PackU64Ur({self.emit_expr(args[0])})"
        if hk == "global-address":
            cargs = ", ".join(self.emit_expr(a) for a in args)
            return f"{vp}GlobalAddress(insn, {cargs})"
        if hk == "tex-desc-handle":
            return f"{vp}TextureDescriptorHandle({self.emit_expr(args[0])}, {self.emit_expr(args[1])})"
        if hk == "surface-handle":
            return f"{vp}SurfaceHandle(insn)"
        if hk == "half-source":
            return f"{vp}HalfSource(insn, {self.emit_expr(args[0])})"
        if hk == "eval-half-compare":
            return f"{vp}EvalHalfCompare(insn, {self.emit_expr(args[0])})"
        if hk == "is-uniform":
            return "Sm86::InfoOf(insn).is_uniform"
        if hk == "alu-form":
            return "Sm86::InfoOf(insn).form"
        if hk == "opcode":
            return "Sm86::OpcodeOf(insn)"
        if hk == "opcode-bits":
            return "Sm86::OpcodeBits(insn)"
        if hk == "has-imm":
            return "Sm86::InfoOf(insn).has_imm"
        if hk == "has-cbuf":
            return "Sm86::InfoOf(insn).has_cbuf"
        if hk == "is-wide-b":
            return "Sm86::IsWideBForm(Sm86::InfoOf(insn).form)"
        if hk == "is-wide-c":
            return "Sm86::IsWideCForm(Sm86::InfoOf(insn).form)"
        if hk == "is-bindless":
            return "Sm86::InfoOf(insn).is_bindless"
        if hk == "is-uniform-handle":
            return "Sm86::InfoOf(insn).is_uniform_handle"
        if hk == "imm32":
            return "Sm86::Imm32(insn)"
        if hk == "guard-pred":
            return "Sm86::GuardPred(insn)"
        if hk == "pred-s-4":
            return "Sm86::PredS(insn)"
        if hk == "sm86-rd":
            return "Sm86::Rd(insn)"
        if hk == "sm86-ra":
            return "Sm86::Ra(insn)"
        if hk == "sm86-rb":
            return "Sm86::Rb(insn)"
        if hk == "sm86-rc":
            return "Sm86::Rc(insn)"
        if hk == "sm86-pred-d":
            return "Sm86::PredD(insn)"
        if hk == "sm86-pred-dn":
            return "Sm86::PredDN(insn)"
        if hk == "sm86-x-bit":
            return "Sm86::XBit(insn)"
        if hk == "sm86-a-neg":
            return "Sm86::ANeg(insn)"
        if hk == "sm86-a-abs":
            return "Sm86::AAbs(insn)"
        if hk == "sm86-carry0":
            return "Sm86::Carry0(insn)"
        if hk == "sm86-carry1":
            return "Sm86::Carry1(insn)"
        if hk == "sm86-cbuf-cx":
            return "Sm86::CbufCx(insn)"
        if hk == "sm86-cbuf-bank-raw":
            return "Sm86::CbufBankRaw(insn)"
        if hk == "sm86-special-reg":
            return "Sm86::SpecialReg(insn)"
        if hk == "sm86-tex-mask":
            return "Sm86::TexMask(insn)"
        if hk == "sm86-tex-dim":
            return "Sm86::TexDim(insn)"
        if hk == "sm86-tex-rd2":
            return "Sm86::TexRd2(insn)"
        if hk == "sm86-tex-uhandle":
            return "Sm86::TexUHandle(insn)"
        if hk == "slot1-abs":
            return "Sm86::Slot1Abs(insn)"
        if hk == "slot1-neg":
            return "Sm86::Slot1Neg(insn)"
        if hk == "slot2-abs":
            return "Sm86::Slot2Abs(insn)"
        if hk == "slot2-neg":
            return "Sm86::Slot2Neg(insn)"
        if hk == "fp-control-amp":
            return f"{vp}MakeFpControl({self.emit_expr(args[0])}, {self.emit_expr(args[1])})"
        return None

    def emit_body(self, stmts, indent=4, is_value=False):
        lines = []
        for idx, stmt in enumerate(stmts):
            last = is_value and idx == len(stmts) - 1
            lines.extend(self.emit_stmt(stmt, indent=indent, is_value=last))
        return lines

    def emit_cond_test(self, node):
        s = self.emit_expr(node)
        if s.startswith("(") and s.endswith(")"):
            depth = 0
            balanced = True
            for i, ch in enumerate(s):
                if ch == "(":
                    depth += 1
                elif ch == ")":
                    depth -= 1
                    if depth == 0 and i != len(s) - 1:
                        balanced = False
                        break
            if balanced and depth == 0:
                return s[1:-1]
        return s

    def emit_stmt(self, node, indent=4, is_value=False):
        pad = " " * indent
        if not isinstance(node, list) or not node:
            if is_value:
                return [f"{pad}return {self.emit_expr(node)};"]
            return [f"{pad}{self.emit_expr(node)};"]
        head = node[0]
        if not isinstance(head, Sym):
            raise ValueError(f"Statement head must be symbol, got {head!r}")
        hk = head.lower()
        args = node[1:]

        if hk == "progn":
            return self.emit_body(args, indent=indent, is_value=is_value)

        if hk in ("let", "let*"):
            bindings, body = args[0], args[1:]
            lines = []
            sub = self.clone_ctx(self.field_exprs, self.v_prefix, self.ir_expr, self.bound)
            for b in bindings:
                lhs, rhs = b[0], b[1]
                if isinstance(lhs, list):
                    vname = lhs[0].lower()
                    vtype = render_type(lhs[1], self.arch)
                else:
                    vname = lhs.lower()
                    vtype = "auto"
                eval_ctx = sub if hk == "let*" else self
                if (
                    vtype != "auto"
                    and isinstance(rhs, list)
                    and rhs
                    and isinstance(rhs[0], Sym)
                    and rhs[0].lower() == "case"
                ):
                    rhs_code = eval_ctx._emit_case_expr(rhs[1:], ret_type=vtype)
                else:
                    rhs_code = eval_ctx.emit_expr(rhs)
                if vtype == "auto":
                    lines.append(f"{pad}const auto {cpp_ident(vname)} = {rhs_code};")
                elif vtype.startswith("const "):
                    lines.append(f"{pad}{vtype} {cpp_ident(vname)}{{{rhs_code}}};")
                else:
                    lines.append(f"{pad}const {vtype} {cpp_ident(vname)}{{{rhs_code}}};")
                sub.bound.add(vname)
            lines.extend(sub.emit_body(body, indent=indent, is_value=is_value))
            return lines

        if hk == "var":
            bindings, body = args[0], args[1:]
            lines = []
            sub = self.clone_ctx(self.field_exprs, self.v_prefix, self.ir_expr, self.bound)
            for b in bindings:
                vname = b[0].lower()
                vtype = render_type(b[1], self.arch)
                if len(b) >= 3:
                    if (
                        isinstance(b[2], list)
                        and b[2]
                        and isinstance(b[2][0], Sym)
                        and b[2][0].lower() == "case"
                    ):
                        rhs_code = sub._emit_case_expr(b[2][1:], ret_type=vtype)
                    else:
                        rhs_code = sub.emit_expr(b[2])
                    lines.append(f"{pad}{vtype} {cpp_ident(vname)}{{{rhs_code}}};")
                else:
                    lines.append(f"{pad}{vtype} {cpp_ident(vname)}{{}};")
                sub.bound.add(vname)
            lines.extend(sub.emit_body(body, indent=indent, is_value=is_value))
            return lines

        if hk == "unpack":
            names, rhs, body = args[0], args[1], args[2:]
            cnames = ", ".join(cpp_ident(n.lower()) for n in names)
            sub = self.clone_ctx(self.field_exprs, self.v_prefix, self.ir_expr, self.bound)
            for n in names:
                sub.bound.add(n.lower())
            lines = [f"{pad}auto [{cnames}] = {self.emit_expr(rhs)};"]
            lines.extend(sub.emit_body(body, indent=indent, is_value=is_value))
            return lines

        if hk == "set!":
            return [f"{pad}{self.emit_expr(args[0])} = {self.emit_expr(args[1])};"]
        if hk == "inc!":
            return [f"{pad}++({self.emit_expr(args[0])});"]
        if hk == "add!":
            return [f"{pad}{self.emit_expr(args[0])} += {self.emit_expr(args[1])};"]
        if hk == "bor!":
            return [f"{pad}{self.emit_expr(args[0])} |= {self.emit_expr(args[1])};"]
        if hk == "swap!":
            return [f"{pad}std::swap({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]

        if hk == "when":
            lines = [f"{pad}if ({self.emit_cond_test(args[0])}) {{"]
            lines.extend(self.emit_body(args[1:], indent=indent + 4, is_value=False))
            lines.append(f"{pad}}}")
            return lines

        if hk == "unless":
            lines = [f"{pad}if (!({self.emit_expr(args[0])})) {{"]
            lines.extend(self.emit_body(args[1:], indent=indent + 4, is_value=False))
            lines.append(f"{pad}}}")
            return lines

        if hk == "if":
            lines = [f"{pad}if ({self.emit_cond_test(args[0])}) {{"]
            lines.extend(self.emit_stmt(args[1], indent=indent + 4, is_value=is_value))
            if len(args) >= 3:
                lines.append(f"{pad}}} else {{")
                lines.extend(self.emit_stmt(args[2], indent=indent + 4, is_value=is_value))
            lines.append(f"{pad}}}")
            return lines

        if hk == "cond":
            lines = []
            for idx, clause in enumerate(args):
                test, body = clause[0], clause[1:]
                if isinstance(test, Sym) and test.lower() in ("t", "else"):
                    prefix = f"{pad}}} else {{" if idx > 0 else f"{pad}{{"
                elif idx == 0:
                    prefix = f"{pad}if ({self.emit_cond_test(test)}) {{"
                else:
                    prefix = f"{pad}}} else if ({self.emit_cond_test(test)}) {{"
                lines.append(prefix)
                lines.extend(self.emit_body(body, indent=indent + 4, is_value=is_value))
            lines.append(f"{pad}}}")
            return lines

        if hk == "case":
            lines = [f"{pad}switch ({self.emit_expr(args[0])}) {{"]
            for clause in args[1:]:
                keys, body = clause[0], clause[1:]
                if isinstance(keys, Sym) and keys.lower() in ("t", "else", "default"):
                    lines.append(f"{pad}default:")
                elif isinstance(keys, list):
                    for k in keys:
                        lines.append(f"{pad}case {self.emit_expr(k)}:")
                else:
                    lines.append(f"{pad}case {self.emit_expr(keys)}:")
                lines.append(f"{pad}    {{")
                lines.extend(self.emit_body(body, indent=indent + 8, is_value=is_value))
                if not is_value:
                    last_op = body[-1][0].lower() if (body and isinstance(body[-1], list) and isinstance(body[-1][0], Sym)) else ""
                    if last_op not in ("return", "throw-unimpl", "throw-invalid", "break"):
                        lines.append(f"{pad}        break;")
                lines.append(f"{pad}    }}")
            lines.append(f"{pad}}}")
            return lines

        if hk == "for-range":
            spec = args[0]
            var_name = spec[0].lower()
            start = self.emit_expr(spec[1])
            end = self.emit_expr(spec[2])
            step = self.emit_expr(spec[3]) if len(spec) >= 4 else "1U"
            sub = self.clone_ctx(self.field_exprs, self.v_prefix, self.ir_expr, self.bound | {var_name})
            lines = [
                f"{pad}for (u32 {cpp_ident(var_name)} = {start}; {cpp_ident(var_name)} < {end}; {cpp_ident(var_name)} += {step}) {{"
            ]
            lines.extend(sub.emit_body(args[1:], indent=indent + 4, is_value=False))
            lines.append(f"{pad}}}")
            return lines

        if hk in ("for-each", "for-each-ref"):
            spec = args[0]
            var_name = spec[0].lower()
            seq = self.emit_expr(spec[1])
            sub = self.clone_ctx(self.field_exprs, self.v_prefix, self.ir_expr, self.bound | {var_name})
            qual = "auto&" if hk == "for-each-ref" else "const auto&"
            lines = [f"{pad}for ({qual} {cpp_ident(var_name)} : {seq}) {{"]
            lines.extend(sub.emit_body(args[1:], indent=indent + 4, is_value=False))
            lines.append(f"{pad}}}")
            return lines

        if hk == "return":
            if not args:
                return [f"{pad}return;"]
            return [f"{pad}return {self.emit_expr(args[0])};"]
        if hk == "break":
            return [f"{pad}break;"]
        if hk == "continue":
            return [f"{pad}continue;"]

        if hk == "require":
            cond = self.emit_expr(args[0])
            msg_args = ", ".join(self.emit_expr(a) for a in args[1:])
            return [f"{pad}if (!({cond})) {{", f"{pad}    throw NotImplementedException({msg_args});", f"{pad}}}"]
        if hk == "require-zero":
            expr = self.emit_expr(args[0])
            msg_args = ", ".join(self.emit_expr(a) for a in args[1:])
            return [f"{pad}if (({expr}) != 0) {{", f"{pad}    throw NotImplementedException({msg_args});", f"{pad}}}"]
        if hk == "throw-unimpl":
            msg_args = ", ".join(self.emit_expr(a) for a in args)
            return [f"{pad}throw NotImplementedException({msg_args});"]
        if hk == "throw-invalid":
            msg_args = ", ".join(self.emit_expr(a) for a in args)
            return [f"{pad}throw InvalidArgument({msg_args});"]
        if hk == "throw-logic":
            msg_args = ", ".join(self.emit_expr(a) for a in args)
            return [f"{pad}throw LogicError({msg_args});"]
        if hk == "log-debug":
            msg_args = ", ".join(self.emit_expr(a) for a in args)
            return [f"{pad}LOG_DEBUG(Shader, {msg_args});"]
        if hk == "log-warn":
            msg_args = ", ".join(self.emit_expr(a) for a in args)
            return [f"{pad}LOG_WARNING(Shader, {msg_args});"]
        if hk == "log-critical":
            msg_args = ", ".join(self.emit_expr(a) for a in args)
            return [f"{pad}LOG_CRITICAL(Shader, {msg_args});"]
        if hk == "unreachable":
            return [f"{pad}UNREACHABLE();"]
        if hk == "discard":
            return [f"{pad}(void)({self.emit_expr(args[0])});"]

        if self.arch == "sm53":
            vp = self.v_prefix
            reg_writes = {"write-x": "X", "write-l": "L", "write-f": "F", "write-d": "D"}
            if hk in reg_writes:
                return [f"{pad}{vp}{reg_writes[hk]}(static_cast<IR::Reg>({self.emit_expr(args[0])}), {self.emit_expr(args[1])});"]
            if hk == "write-x-reg":
                return [f"{pad}{vp}X({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-l-reg":
                return [f"{pad}{vp}L({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-f-reg":
                return [f"{pad}{vp}F({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-d-reg":
                return [f"{pad}{vp}D({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            flag_writes = {
                "set-z-flag": "SetZFlag",
                "set-s-flag": "SetSFlag",
                "set-c-flag": "SetCFlag",
                "set-o-flag": "SetOFlag",
            }
            if hk in flag_writes:
                return [f"{pad}{vp}{flag_writes[hk]}({self.emit_expr(args[0])});"]
            flag_resets = {
                "reset-z-flag": "ResetZero",
                "reset-s-flag": "ResetSFlag",
                "reset-c-flag": "ResetCFlag",
                "reset-o-flag": "ResetOFlag",
            }
            if hk in flag_resets:
                return [f"{pad}{vp}{flag_resets[hk]}();"]
        else:
            vp = self.v_prefix
            if hk == "write-r":
                return [f"{pad}{vp}R({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-ur":
                return [f"{pad}{vp}UR({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-reg":
                return [f"{pad}{vp}SetReg({self.emit_expr(args[0])}, {self.emit_expr(args[1])}, {self.emit_expr(args[2])});"]
            if hk == "write-f":
                return [f"{pad}{vp}F({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-d":
                return [f"{pad}{vp}D({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-p":
                return [f"{pad}{vp}SetP({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-up":
                return [f"{pad}{vp}SetUP({self.emit_expr(args[0])}, {self.emit_expr(args[1])});"]
            if hk == "write-pred":
                return [f"{pad}{vp}SetPred({self.emit_expr(args[0])}, {self.emit_expr(args[1])}, {self.emit_expr(args[2])});"]

        expr_code = self.emit_expr(node)
        if is_value:
            return [f"{pad}return {expr_code};"]
        return [f"{pad}{expr_code};"]


def sm53_field_extract(lo, width):
    mask = (1 << width) - 1
    return f"((insn >> {lo}ULL) & {hex(mask)}ULL)"


def sm86_field_extract(lo, width):
    return f"insn.Bits({lo}U, {width}U)"


def resolve_sm53_encoding(sym, by_xspe, by_cpp):
    k = str(sym).lower()
    if k in by_xspe:
        return by_xspe[k]
    if k in by_cpp:
        return by_cpp[k]
    raise ValueError(f"Unknown xspe SM53 encoding: {sym}")


def compile_file(arch, lisp_path, sm53_encs, sm86_encs, ir_methods, source_rel):
    forms = read_lisp_file(lisp_path)
    includes = []
    macros = {}
    enums = {}
    tables = {}
    helpers = {}
    anon_lines = []
    method_lines = []
    defined_ops = []

    if arch == "sm53":
        includes.extend([
            "common/common_types.h",
            "shader_recompiler/exception.h",
            "shader_recompiler/frontend/maxwell/opcodes.h",
            "shader_recompiler/frontend/maxwell/translate/impl/impl.h",
        ])
    else:
        includes.extend([
            "common/common_types.h",
            "shader_recompiler/exception.h",
            "shader_recompiler/frontend/ampere/translate/impl/impl.h",
        ])

    for form in forms:
        if not isinstance(form, list) or not form or not isinstance(form[0], Sym):
            continue
        head = form[0].lower()
        if head == "in-package":
            continue
        if head == "ir-include":
            for inc in form[1:]:
                if inc not in includes:
                    includes.append(inc)
        elif head == "defir-macro":
            mname = form[1].lower()
            raw_params = form[2]
            params = []
            rest_param = None
            idx = 0
            while idx < len(raw_params):
                p = raw_params[idx].lower()
                if p == "&rest":
                    rest_param = raw_params[idx + 1].lower()
                    break
                params.append(p)
                idx += 1
            macros[mname] = (params, rest_param, form[3])
        elif head == "defir-enum":
            ename = str(form[1])
            enums[ename.lower()] = ename
        elif head == "defir-table":
            tname = str(form[1])
            tables[tname.lower()] = tname
        elif head == "defir-helper":
            hname = str(form[1])
            helpers[hname.lower()] = cpp_ident(hname)

    base_emitter = Emitter(arch, ir_methods, helpers, tables, enums)
    has_stubs = False

    for raw_form in forms:
        if not isinstance(raw_form, list) or not raw_form or not isinstance(raw_form[0], Sym):
            continue
        head = raw_form[0].lower()
        if head in ("in-package", "ir-include", "defir-macro"):
            continue
        form = macro_expand(raw_form, macros)
        head = form[0].lower()

        if head == "defir-enum":
            ename = str(form[1])
            etype = render_type(form[2], arch)
            anon_lines.append(f"enum class {ename} : {etype} {{")
            for item in form[3:]:
                if isinstance(item, list):
                    anon_lines.append(f"    {item[0]} = {base_emitter.emit_expr(item[1])},")
                else:
                    anon_lines.append(f"    {item},")
            anon_lines.append("};")
            anon_lines.append("")

        elif head == "defir-table":
            tname = str(form[1])
            ttype = render_type(form[2], arch)
            vals = form[3]
            rendered = ", ".join(base_emitter.emit_expr(v) for v in vals)
            anon_lines.append(
                f"constexpr std::array<{ttype}, {len(vals)}> {tname}{{{rendered}}};"
            )
            anon_lines.append("")

        elif head == "defir-helper":
            hname = cpp_ident(form[1])
            params = form[2]
            opts, body = parse_plist(form[3:])
            ret_type = render_type(opts.get("ret", Sym("void")), arch)
            p_strs = []
            bound = set()
            ir_expr = "ir"
            v_prefix = ""
            for p in params:
                pname = p[0].lower()
                ptype = render_type(p[1], arch)
                p_strs.append(f"{ptype} {cpp_ident(pname)}")
                bound.add(pname)
                if ptype == "TranslatorVisitor&":
                    v_prefix = f"{cpp_ident(pname)}."
                    ir_expr = f"{cpp_ident(pname)}.ir"
            em = base_emitter.clone_ctx({}, v_prefix=v_prefix, ir_expr=ir_expr, bound=bound)
            nodiscard = "[[nodiscard]] " if ret_type != "void" else ""
            anon_lines.append(f"{nodiscard}{ret_type} {hname}({', '.join(p_strs)}) {{")
            anon_lines.extend(em.emit_body(body, indent=4, is_value=(ret_type != "void")))
            anon_lines.append("}")
            anon_lines.append("")

        elif head == "defir-sm53-stub":
            assert arch == "sm53"
            if not has_stubs:
                anon_lines.extend([
                    "[[noreturn]] void ThrowNotImplemented(Opcode opcode) {",
                    '    throw NotImplementedException("Instruction {} is not implemented", opcode);',
                    "}",
                    "",
                ])
                has_stubs = True
            for op_sym in form[1:]:
                enc = resolve_sm53_encoding(op_sym, *sm53_encs)
                cpp_op = enc["name"]
                defined_ops.append(cpp_op)
                method_lines.extend([
                    f"void TranslatorVisitor::{cpp_op}(u64) {{",
                    f"    ThrowNotImplemented(Opcode::{cpp_op});",
                    "}",
                    "",
                ])

        elif head == "defir-sm53-nop":
            assert arch == "sm53"
            for op_sym in form[1:]:
                enc = resolve_sm53_encoding(op_sym, *sm53_encs)
                cpp_op = enc["name"]
                defined_ops.append(cpp_op)
                method_lines.extend([
                    f"void TranslatorVisitor::{cpp_op}(u64) {{",
                    "}",
                    "",
                ])

        elif head == "defir-sm53":
            assert arch == "sm53"
            _compile_sm53_rule(form, sm53_encs, base_emitter, anon_lines, method_lines, defined_ops)

        elif head == "defir-sm86-nop":
            assert arch == "sm86"
            mname = str(form[1])
            opts, _ = parse_plist(form[2:])
            has_insn = opts.get("insn", Sym("false")).lower() != "false"
            sig = "(const Instruction&)" if has_insn else "()"
            defined_ops.append(mname)
            method_lines.extend([
                f"void TranslatorVisitor::{mname}{sig} {{",
                "}",
                "",
            ])

        elif head == "defir-sm86":
            assert arch == "sm86"
            _compile_sm86_rule(form, sm86_encs, base_emitter, method_lines, defined_ops)

        else:
            raise ValueError(f"Unknown top-level form {head!r} in {lisp_path}")

    ns = "Shader::Maxwell" if arch == "sm53" else "Shader::Ampere"
    lines = [
        "// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project",
        "// SPDX-License-Identifier: GPL-3.0-or-later",
        f"// Generated by tools/codegen/shader_ir.py from {source_rel}. Do not edit.",
        "",
    ]
    std_incs = sorted(i for i in includes if i.startswith("<"))
    proj_incs = [i for i in includes if not i.startswith("<")]
    for inc in std_incs:
        lines.append(f"#include {inc}")
    if std_incs:
        lines.append("")
    for inc in proj_incs:
        lines.append(f'#include "{inc}"')
    lines.extend(["", f"namespace {ns} {{"])
    if anon_lines:
        lines.append("namespace {")
        lines.append("")
        lines.extend(anon_lines)
        lines.append("}")
        lines.append("")
    lines.extend(method_lines)
    lines.append("}")
    return "\n".join(lines) + "\n", defined_ops


def _compile_sm53_rule(form, sm53_encs, base_emitter, anon_lines, method_lines, defined_ops):
    group_name = str(form[1])
    enc_syms = form[2]
    opts, body = parse_plist(form[3:])
    encs = [resolve_sm53_encoding(s, *sm53_encs) for s in enc_syms]
    extra_fields = {}
    for fspec in opts.get("fields", []):
        extra_fields[fspec[0].lower()] = (int(fspec[1]), int(fspec[2]))
    explicit_types = {}
    for tspec in opts.get("types", []):
        explicit_types[tspec[0].lower()] = tspec[1]

    forms_map = {}
    for fentry in opts.get("forms", []):
        f_enc = resolve_sm53_encoding(fentry[0], *sm53_encs)["name"]
        f_opts, _ = parse_plist(fentry[1:])
        forms_map[f_enc] = f_opts

    all_known_globals = set(base_emitter.tables) | set(base_emitter.enums) | set(base_emitter.helpers)
    free_syms = set()
    for stmt in body:
        free_syms |= collect_free_syms(stmt, all_known_globals)

    if len(encs) == 1 and not forms_map:
        enc = encs[0]
        cpp_op = enc["name"]
        defined_ops.append(cpp_op)
        field_exprs = {}
        for s in sorted(free_syms):
            if s in extra_fields:
                lo, w = extra_fields[s]
            elif s in enc["fields"]:
                lo, w = enc["fields"][s]
            else:
                raise ValueError(f"SM53 {cpp_op} ({enc['xspe_name']}): unknown field {s!r}")
            field_exprs[s] = sm53_field_extract(lo, w)
        em = base_emitter.clone_ctx(field_exprs, v_prefix="", ir_expr="ir", bound=set())
        method_lines.append(f"void TranslatorVisitor::{cpp_op}(u64 insn) {{")
        method_lines.extend(em.emit_body(body, indent=4, is_value=False))
        method_lines.append("}")
        method_lines.append("")
        return

    shared_fields = {}
    param_names = []
    param_exprs_per_enc = {e["name"]: {} for e in encs}

    forms_order = []
    for fentry in opts.get("forms", []):
        f_opts, _ = parse_plist(fentry[1:])
        for k in f_opts:
            if k not in forms_order:
                forms_order.append(k)
    ordered_free = [s for s in forms_order if s in free_syms] + sorted(free_syms - set(forms_order))

    for s in ordered_free:
        in_forms = any(s in forms_map.get(e["name"], {}) for e in encs)
        locs = []
        all_have = True
        for e in encs:
            if s in forms_map.get(e["name"], {}):
                all_have = False
            elif s in extra_fields:
                locs.append(extra_fields[s])
            elif s in e["fields"]:
                locs.append(e["fields"][s])
            else:
                all_have = False
        if not in_forms and all_have and len(set(locs)) == 1:
            lo, w = locs[0]
            shared_fields[s] = sm53_field_extract(lo, w)
        else:
            param_names.append(s)
            for e in encs:
                fopts = forms_map.get(e["name"], {})
                if s in fopts:
                    param_exprs_per_enc[e["name"]][s] = fopts[s]
                elif s in extra_fields:
                    lo, w = extra_fields[s]
                    param_exprs_per_enc[e["name"]][s] = Sym(f"__field_{lo}_{w}")
                elif s in e["fields"]:
                    lo, w = e["fields"][s]
                    param_exprs_per_enc[e["name"]][s] = Sym(f"__field_{lo}_{w}")
                else:
                    raise ValueError(
                        f"SM53 {group_name} ({e['xspe_name']}): field {s!r} absent and not bound in :forms"
                    )

    helper_name = f"Emit_{cpp_ident(group_name)}"
    param_decls = ["TranslatorVisitor& v", "u64 insn"]
    helper_bound = set()
    for p in param_names:
        sample_exprs = [param_exprs_per_enc[e["name"]][p] for e in encs]
        ptype = infer_form_param_type(sample_exprs, explicit_types.get(p), "sm53")
        param_decls.append(f"{ptype} {cpp_ident(p)}")
        helper_bound.add(p)

    em_helper = base_emitter.clone_ctx(shared_fields, v_prefix="v.", ir_expr="v.ir", bound=helper_bound)
    anon_lines.append(f"void {helper_name}({', '.join(param_decls)}) {{")
    if not shared_fields and "insn" not in free_syms:
        anon_lines.append("    (void)insn;")
    anon_lines.extend(em_helper.emit_body(body, indent=4, is_value=False))
    anon_lines.append("}")
    anon_lines.append("")

    for e in encs:
        cpp_op = e["name"]
        defined_ops.append(cpp_op)
        enc_field_exprs = {fn: sm53_field_extract(lo, w) for fn, (lo, w) in e["fields"].items()}
        for fn, (lo, w) in extra_fields.items():
            enc_field_exprs[fn] = sm53_field_extract(lo, w)
        em_wrap = base_emitter.clone_ctx(enc_field_exprs, v_prefix="", ir_expr="ir", bound=set())
        call_args = ["*this", "insn"]
        for p in param_names:
            expr = param_exprs_per_enc[e["name"]][p]
            if isinstance(expr, Sym) and expr.startswith("__field_"):
                lo_s, w_s = expr.removeprefix("__field_").split("_")
                call_args.append(sm53_field_extract(int(lo_s), int(w_s)))
            else:
                call_args.append(em_wrap.emit_expr(expr))
        method_lines.extend([
            f"void TranslatorVisitor::{cpp_op}(u64 insn) {{",
            f"    {helper_name}({', '.join(call_args)});",
            "}",
            "",
        ])


def _compile_sm86_rule(form, sm86_encs, base_emitter, method_lines, defined_ops):
    method_name = str(form[1])
    enc_syms = form[2]
    opts, body = parse_plist(form[3:])
    encs = []
    for s in enc_syms:
        k = str(s).lower()
        if k not in sm86_encs:
            raise ValueError(f"Unknown xspe SM86 encoding {s!r} in {method_name}")
        encs.append(sm86_encs[k])
    extra_params = opts.get("params", [])
    extra_fields = {}
    for fspec in opts.get("fields", []):
        extra_fields[fspec[0].lower()] = (int(fspec[1]), int(fspec[2]))
    field_defaults = {}
    for dspec in opts.get("defaults", []):
        field_defaults[dspec[0].lower()] = dspec[1]

    no_insn = str(opts.get("no-insn", Sym("false"))).lower() == "true"
    param_decls = [] if no_insn else ["const Instruction& insn"]
    bound = set()
    for p in extra_params:
        pname = p[0].lower()
        ptype = render_type(p[1], "sm86")
        param_decls.append(f"{ptype} {cpp_ident(pname)}")
        bound.add(pname)

    all_known_globals = (
        set(base_emitter.tables)
        | set(base_emitter.enums)
        | set(base_emitter.helpers)
        | bound
        | {"strict_fp_contraction", "strict-fp-contraction", "code", "options",
           "uses_async_copy", "uses-async-copy",
           "required_texture_buffer", "required-texture-buffer",
           "branch_targets", "branch-targets"}
    )
    free_syms = set()
    for stmt in body:
        free_syms |= collect_free_syms(stmt, all_known_globals)

    field_exprs = {}
    for s in sorted(free_syms):
        if s in extra_fields:
            lo, w = extra_fields[s]
            field_exprs[s] = sm86_field_extract(lo, w)
            continue
        if s == "rd" and all(("rd" in e["fields"] or "urd" in e["fields"]) for e in encs):
            field_exprs[s] = "Sm86::Rd(insn)"
            continue
        locs = []
        missing = False
        for e in encs:
            if s in e["fields"]:
                locs.append((e["enum_name"], e["fields"][s]))
            else:
                missing = True
                locs.append((e["enum_name"], None))
        present_locs = {loc for _, loc in locs if loc is not None}
        if not present_locs:
            raise ValueError(f"SM86 {method_name}: unknown field {s!r} across {enc_syms}")
        if not missing and len(present_locs) == 1:
            lo, w = next(iter(present_locs))
            field_exprs[s] = sm86_field_extract(lo, w)
        else:
            if missing and s not in field_defaults:
                missing_names = [en for en, loc in locs if loc is None]
                raise ValueError(
                    f"SM86 {method_name}: field {s!r} missing on {missing_names} and no :defaults"
                )
            default_code = (
                base_emitter.emit_expr(field_defaults[s]) if s in field_defaults else "0U"
            )
            cases = []
            for en, loc in locs:
                if loc is not None:
                    cases.append(f"case Sm86::Opcode::{en}: return {sm86_field_extract(*loc)};")
            field_exprs[s] = (
                "[&]() -> u32 { switch (Sm86::OpcodeOf(insn)) { "
                + " ".join(cases)
                + f" default: return {default_code}; }} }}()"
            )

    bound |= {"strict_fp_contraction", "strict-fp-contraction", "code", "options",
              "uses_async_copy", "uses-async-copy",
              "required_texture_buffer", "required-texture-buffer",
              "branch_targets", "branch-targets"}
    em = base_emitter.clone_ctx(field_exprs, v_prefix="", ir_expr="ir", bound=bound)
    defined_ops.append(method_name)
    method_lines.append(f"void TranslatorVisitor::{method_name}({', '.join(param_decls)}) {{")
    method_lines.extend(em.emit_body(body, indent=4, is_value=False))
    method_lines.append("}")
    method_lines.append("")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--arch", choices=("sm53", "sm86"), required=True)
    parser.add_argument("--xspe", type=Path, required=True)
    parser.add_argument("--ir-emitter", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--visitor-header", type=Path)
    parser.add_argument("--check-complete", action="store_true")
    parser.add_argument("sources", nargs="+", type=Path)
    args = parser.parse_args()

    nvsass_dir = args.xspe / "src/isa/nvsass"
    sm53_encs = load_sm53_encodings(nvsass_dir)
    sm86_encs = load_sm86_encodings(nvsass_dir)
    ir_methods = parse_ir_emitter_methods(args.ir_emitter)

    all_defined = []
    seen = set()
    for src in args.sources:
        rel = src.resolve().relative_to(args.root.resolve()).as_posix()
        cpp_text, ops = compile_file(args.arch, src, sm53_encs, sm86_encs, ir_methods, rel)
        for op in ops:
            if op in seen:
                raise ValueError(f"Duplicate declarative {args.arch} IR definition for {op}")
            seen.add(op)
            all_defined.append(op)
        target = args.output / f"{src.stem}.cpp"
        write_if_changed(target, cpp_text)

    if args.check_complete and args.arch == "sm53":
        expected = {e["name"] for e in sm53_encs[0].values()}
        missing = sorted(expected - seen)
        if missing:
            raise ValueError(f"Missing declarative SM53 IR definitions ({len(missing)}): {missing[:15]}")
    if args.check_complete and args.arch == "sm86":
        if not args.visitor_header:
            raise ValueError("--check-complete for sm86 requires --visitor-header")
        hdr = args.visitor_header.read_text(encoding="utf-8")
        expected = {
            m.group(1)
            for m in re.finditer(r"^\s*void\s+([A-Z][A-Z0-9_]+)\s*\(", hdr, re.MULTILINE)
            if m.group(1) != "UR"
        }
        missing = sorted(expected - seen)
        if missing:
            raise ValueError(f"Missing declarative SM86 IR definitions ({len(missing)}): {missing[:15]}")


if __name__ == "__main__":
    main()
