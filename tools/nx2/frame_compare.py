#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare two debug-server capture_frame directories, draw by draw, and rank input differences."""

import argparse
from collections import Counter, OrderedDict
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
CATALOG_DIR = HERE / "catalog"
STAGE_ORDER = ("vertex", "tess_control", "tess_eval", "geometry", "fragment", "compute",
               "task", "mesh", "vertex_a")
EM_STAGE_NAME = {0: "vertex", 1: "tess_control", 2: "tess_eval", 3: "geometry",
                 4: "fragment", 5: "compute", 6: "vertex_a", 7: "task", 8: "mesh"}
EM_KEY_STAGE = ("vertex_a", "vertex", "tess_control", "tess_eval", "geometry", "fragment")
NVN_STAGE_NAME = {0: "vertex", 1: "fragment", 2: "geometry", 3: "tess_control",
                  4: "tess_eval", 5: "compute", 6: "task", 7: "mesh"}
CONDITION_FIELDS = ("build", "gpu", "scene", "switches")
CONDITION_NESTED = ("conditions",)
RAW_CACHE_LIMIT = 96 << 20
DIFF_RUN = re.compile(rb"[^\x00]+")
STRENGTH_LABEL = {1: "present/missing/zero/NaN", 2: "structural",
                  3: "large difference", 4: "small numeric difference"}


def as_int(value, default=0):
    if value is None:
        return default
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, int):
        return value
    try:
        if isinstance(value, str):
            return int(value, 0)
        return int(value)
    except (TypeError, ValueError):
        return default


def canonical_format(value):
    return None if value is None else str(value)


class RawStore:
    def __init__(self, directory):
        self.directory = Path(directory)
        self.cache = OrderedDict()
        self.cache_bytes = 0
        self.missing = set()

    def read(self, name):
        if not name:
            return None
        if name in self.cache:
            self.cache.move_to_end(name)
            return self.cache[name]
        path = self.directory / name
        if not path.exists():
            self.missing.add(name)
            return None
        compressed = path.read_bytes()
        try:
            import zstandard
        except ImportError:
            if not shutil.which("zstd"):
                raise RuntimeError("zstd support is missing: install the Python zstandard module "
                                   "or the zstd command-line tool to read .zst files")
            result = subprocess.run(["zstd", "-q", "-d", "-c", str(path)],
                                    capture_output=True, check=False)
            if result.returncode != 0:
                raise RuntimeError(f"zstd failed on {path}: {result.stderr.decode(errors='replace').strip()}")
            data = result.stdout
        else:
            data = zstandard.ZstdDecompressor().decompress(compressed)
        self.cache[name] = data
        self.cache_bytes += len(data)
        while self.cache_bytes > RAW_CACHE_LIMIT and len(self.cache) > 1:
            _, dropped = self.cache.popitem(last=False)
            self.cache_bytes -= len(dropped)
        return data


def float_view(row):
    values = []
    for i in range(0, len(row) - 3, 4):
        values.append(struct.unpack_from("<f", row, i)[0])
    return values


def row_view(offset, row_a, row_b):
    return {"offset": offset, "a_hex": row_a.hex(), "b_hex": row_b.hex(),
            "a_float": float_view(row_a), "b_float": float_view(row_b),
            "zero_a": row_a.count(0) == len(row_a) and len(row_a) > 0,
            "zero_b": row_b.count(0) == len(row_b) and len(row_b) > 0}


def make_diff_region(a, b, n, start, end, rows_per_region=4):
    seg_a = a[start:end]
    seg_b = b[start:end]
    zero_a = seg_a.count(0) == len(seg_a)
    zero_b = seg_b.count(0) == len(seg_b)
    rows = []
    count_rows = (end - start + 15) // 16
    sample_rows = min(rows_per_region, count_rows)
    for index in range(sample_rows):
        off = start + index * 16
        if off < n:
            rows.append(row_view(off, a[off:min(off + 16, n)], b[off:min(off + 16, n)]))
    if sample_rows < count_rows:
        off = start + (count_rows - 1) * 16
        if off < n:
            rows.append(row_view(off, a[off:min(off + 16, n)], b[off:min(off + 16, n)]))
    return {"start": start, "end": end - 1, "bytes": end - start, "rows": count_rows,
            "zero_a": zero_a, "zero_b": zero_b,
            "nonzero_a": len(seg_a) - seg_a.count(0),
            "nonzero_b": len(seg_b) - seg_b.count(0), "samples": rows}


def cluster_regions(regions, max_gap=0x400):
    clusters = []
    current = None
    for region in sorted(regions, key=lambda r: r["start"]):
        if current is None or region["start"] - current["end"] - 1 > max_gap:
            if current is not None:
                clusters.append(current)
            current = {"start": region["start"], "end": region["end"],
                       "regions": 1, "bytes": region["bytes"]}
        else:
            current["end"] = max(current["end"], region["end"])
            current["regions"] += 1
            current["bytes"] += region["bytes"]
    if current is not None:
        clusters.append(current)
    clusters.sort(key=lambda c: (-c["regions"], -c["bytes"], c["start"]))
    return clusters


def diff_raw(a_bytes, b_bytes, max_regions=32, rows_per_region=4):
    n = min(len(a_bytes), len(b_bytes))
    result = {"len_a": len(a_bytes), "len_b": len(b_bytes), "common_len": n,
              "differing_bytes": 0, "total_regions": 0, "regions": [],
              "zero_vs_filled": False, "zero_side": None, "zero_clusters": [],
              "zero_regions_a": 0, "zero_regions_b": 0,
              "zero_bytes_a": 0, "zero_bytes_b": 0, "equal": True}
    if n == 0:
        return result
    a = a_bytes[:n]
    b = b_bytes[:n]
    if a == b:
        return result
    xor = int.from_bytes(a, "little") ^ int.from_bytes(b, "little")
    diff = xor.to_bytes(n, "little")
    result["equal"] = False
    result["differing_bytes"] = n - diff.count(0)
    row_runs = []
    for match in DIFF_RUN.finditer(diff):
        start, end = match.start(), match.end()
        row_start = start - (start % 16)
        row_end = min(n, ((end - 1) // 16 + 1) * 16)
        if row_runs and row_start <= row_runs[-1][1]:
            row_runs[-1][1] = max(row_runs[-1][1], row_end)
        else:
            row_runs.append([row_start, row_end])
    result["total_regions"] = len(row_runs)
    zero_a_list, zero_b_list, other = [], [], []
    for start, end in row_runs:
        seg_a_zero = a[start:end].count(0) == end - start
        seg_b_zero = b[start:end].count(0) == end - start
        if seg_a_zero != seg_b_zero:
            if len(zero_a_list) + len(zero_b_list) < 64:
                region = make_diff_region(a, b, n, start, end, rows_per_region)
            else:
                region = {"start": start, "end": end - 1, "bytes": end - start,
                          "rows": (end - start + 15) // 16, "zero_a": seg_a_zero,
                          "zero_b": seg_b_zero, "nonzero_a": 0, "nonzero_b": 0, "samples": []}
            if seg_a_zero:
                result["zero_regions_a"] += 1
                result["zero_bytes_a"] += end - start
                zero_a_list.append(region)
            else:
                result["zero_regions_b"] += 1
                result["zero_bytes_b"] += end - start
                zero_b_list.append(region)
        elif len(other) < max_regions:
            other.append(make_diff_region(a, b, n, start, end, rows_per_region))
    if zero_a_list or zero_b_list:
        result["zero_vs_filled"] = True
        side = "a" if (result["zero_bytes_a"], result["zero_regions_a"]) >= (
            result["zero_bytes_b"], result["zero_regions_b"]) else "b"
        result["zero_side"] = side
        chosen = zero_a_list if side == "a" else zero_b_list
        clusters = cluster_regions(chosen)
        result["zero_clusters"] = clusters
        order = {id(region): idx for idx, region in enumerate(chosen)}
        cluster_rank = {}
        for rank, cluster in enumerate(clusters):
            for region in chosen:
                if cluster["start"] <= region["start"] <= cluster["end"]:
                    cluster_rank[id(region)] = rank
        chosen_sorted = sorted(chosen, key=lambda r: (cluster_rank.get(id(r), 999), r["start"]))
        other_side = zero_b_list if side == "a" else zero_a_list
        result["regions"] = (chosen_sorted + sorted(other_side, key=lambda r: r["start"]) +
                             other[:4])[:max_regions]
    else:
        result["regions"] = other[:max_regions]
    return result


class Capture:
    def __init__(self, directory):
        self.directory = Path(directory)
        self.manifest_path = self.directory / "manifest.jsonl"
        if not self.manifest_path.exists():
            raise FileNotFoundError(f"no manifest.jsonl in {self.directory}")
        self.frame = {}
        self.summary = None
        self.warnings = []
        self.pass_entries = {}
        self.draws = {}
        self.pipeline_entries = {}
        self.buffer_raw = []
        self.launches = {}
        self.launch_order = []
        self.sampled_by_pass = {}
        self.sampled_by_dispatch = {}
        self.dispatch_outputs = {}
        self.present_entries = []
        self.storage_order = {}
        self.storage_map = {}
        self.buffer_events = {}
        self.draw_states = {}
        self.dispatch_states = {}
        self.buffers_recorded = False
        self.unknown_kinds = Counter()
        self._load()

    def _load(self):
        with self.manifest_path.open(encoding="utf-8", errors="replace") as handle:
            for line_number, line in enumerate(handle, 1):
                if not line.strip():
                    continue
                try:
                    entry = json.loads(line)
                except json.JSONDecodeError as exc:
                    self.warnings.append(f"manifest line {line_number} malformed: {exc.msg}")
                    continue
                if not isinstance(entry, dict):
                    self.warnings.append(f"manifest line {line_number} malformed: not an object")
                    continue
                self._accept(entry)
        self._finalize()

    def _accept(self, entry):
        kind = entry.get("kind")
        if kind == "frame":
            if not self.frame:
                self.frame = entry
        elif kind == "summary":
            self.summary = entry
        elif kind == "pass":
            self.pass_entries.setdefault(entry.get("pass"), []).append(entry)
        elif kind == "draw_args":
            draw = entry.get("draw")
            if draw is not None:
                self.draws[int(draw)] = {"id": int(draw), "pass": entry.get("pass"),
                                         "entry": entry, "from": "draw_args"}
        elif kind == "pipeline":
            draw = entry.get("draw")
            if draw is not None:
                self.pipeline_entries[int(draw)] = entry
                if int(draw) not in self.draws:
                    self.draws[int(draw)] = {"id": int(draw), "pass": entry.get("pass"),
                                             "entry": entry, "from": "pipeline"}
        elif kind == "buffer":
            self.buffer_raw.append(entry)
            self.buffers_recorded = True
        elif kind == "launch":
            dispatch = entry.get("dispatch")
            if dispatch is not None:
                self.launches[int(dispatch)] = entry
                if int(dispatch) not in self.launch_order:
                    self.launch_order.append(int(dispatch))
        elif kind == "sampled":
            if "dispatch" in entry:
                self.sampled_by_dispatch.setdefault(int(entry["dispatch"]), []).append(entry)
            elif "pass" in entry:
                self.sampled_by_pass.setdefault(entry["pass"], []).append(entry)
        elif kind == "dispatch":
            if entry.get("dispatch") is not None:
                self.dispatch_outputs.setdefault(int(entry["dispatch"]), []).append(entry)
        elif kind == "present":
            self.present_entries.append(entry)
        elif kind == "host_descriptor":
            pass
        else:
            self.unknown_kinds[str(kind)] += 1

    @property
    def vtx_hle(self):
        return bool(self.frame.get("vtx_hle") or (self.summary or {}).get("vtx_hle"))

    @property
    def truncated(self):
        return bool((self.summary or {}).get("truncated"))

    @property
    def aborted(self):
        return bool((self.summary or {}).get("aborted"))

    @property
    def complete(self):
        return self.summary is not None

    def stage_name(self, entry, is_nvn):
        if not is_nvn:
            stage = entry.get("stage")
            return EM_STAGE_NAME.get(as_int(stage, -1), str(stage) if stage is not None else "")
        if entry.get("stage_name"):
            name = str(entry["stage_name"])
        else:
            stage = entry.get("stage")
            name = NVN_STAGE_NAME.get(as_int(stage, -1), str(stage) if stage is not None else "")
        if name == "task":
            return "vertex"
        if name == "mesh":
            return "tess_eval"
        return name

    def _draw_keys(self, entry, is_nvn):
        keys = entry.get("keys") or []
        stage_map = {}
        if is_nvn:
            def mapped(stage):
                stage = str(stage)
                if stage == "task":
                    return "vertex"
                if stage == "mesh":
                    return "tess_eval"
                return stage
            stages = entry.get("stages")
            if stages and len(stages) >= len(keys):
                for stage, key in zip(stages, keys):
                    if key:
                        stage_map[mapped(stage)] = str(key)
            else:
                for stage, key in zip(("vertex", "fragment", "geometry", "tess_control",
                                       "tess_eval", "compute", "task", "mesh"), keys):
                    if key:
                        stage_map[mapped(stage)] = str(key)
        else:
            for index, key in enumerate(keys):
                if key and index < len(EM_KEY_STAGE):
                    stage_map[EM_KEY_STAGE[index]] = str(key)
        ordered = tuple(stage_map[stage] for stage in STAGE_ORDER if stage in stage_map)
        return ordered, stage_map

    @staticmethod
    def _stream_map(entry):
        streams = {}
        for pair in entry.get("streams") or []:
            if not isinstance(pair, (list, tuple)) or len(pair) < 2:
                continue
            slot = as_int(pair[0], -1)
            word = as_int(pair[1], 0)
            stride = word & 0xfff
            streams[slot] = stride
        if not streams:
            for info in entry.get("stream_info") or []:
                slot = as_int(info.get("slot"), -1)
                streams[slot] = as_int(info.get("stride"), 0)
        return streams

    @staticmethod
    def _args_view(entry):
        streams = Capture._stream_map(entry)
        used_streams = {slot: stride for slot, stride in streams.items() if stride != 0}
        if not used_streams and entry.get("stream_info") is not None and "stages" in entry:
            used_streams = dict(streams)
        indexed = bool(entry.get("indexed"))
        indirect = bool(entry.get("indirect"))
        if indirect:
            counts = {key: None for key in ("vertex_first", "vertex_count", "index_first",
                                            "index_count", "base_vertex", "base_instance",
                                            "instance_count", "include_count", "max_draws",
                                            "stride", "quads_converted")}
        else:
            counts = {
                "vertex_first": None if indexed else as_int(entry.get("vertex_first")),
                "vertex_count": None if indexed else as_int(entry.get("vertex_count")),
                "index_first": as_int(entry.get("index_first")) if indexed else None,
                "index_count": as_int(entry.get("index_count")) if indexed else None,
                "base_vertex": as_int(entry.get("base_vertex")),
                "base_instance": as_int(entry.get("base_instance")),
                "instance_count": as_int(entry.get("instance_count")),
                "include_count": entry.get("include_count"),
                "max_draws": entry.get("max_draws"),
                "stride": entry.get("stride"),
                "quads_converted": entry.get("quads_converted"),
            }
        args = {
            "topology": entry.get("topology"),
            "indexed": indexed,
            "mesh": entry.get("mesh"),
            "mesh_dims": entry.get("mesh_dims"),
            "mesh_groups": entry.get("mesh_groups"),
            "mesh_first": entry.get("mesh_first"),
            "indirect": indirect,
            "used_streams": used_streams,
        }
        args.update(counts)
        return args

    def _finalize(self):
        is_nvn = self.vtx_hle
        for draw in self.draws.values():
            entry = draw["entry"]
            draw["keys"], draw["stage_keys"] = self._draw_keys(entry, is_nvn)
            draw["args"] = self._args_view(entry)
            draw["entry"] = entry
            if entry.get("topology") is None and draw.get("from") == "pipeline":
                draw["args"]["topology"] = None
        for dispatch in self.launches.values():
            keys = dispatch.get("keys") or []
            dispatch["key_tuple"] = tuple(str(key) for key in keys if key)
            dispatch["grid"] = tuple(as_int(x) for x in (dispatch.get("grid") or []))
            dispatch["block"] = tuple(as_int(x) for x in (dispatch.get("block") or []))
            dispatch["args"] = {
                "block": dispatch["block"],
                "shared_memory": dispatch.get("shared_memory"),
                "local_memory": dispatch.get("local_memory"),
                "registers": dispatch.get("registers"),
                "push_constant_words": dispatch.get("push_constant_words"),
                "push_constants": dispatch.get("push_constants"),
                "indirect": bool(dispatch.get("indirect")),
                "indirect_grid_guest": dispatch.get("indirect_grid_guest"),
            }
        if is_nvn:
            seen = {}
            for entry in self.buffer_raw:
                if entry.get("type") != "storage":
                    continue
                stage = self.stage_name(entry, True)
                key = entry.get("key") or entry.get("shader") or ""
                group = (stage, key)
                indices = seen.setdefault(group, [])
                index = as_int(entry.get("index"), 0)
                if index not in indices:
                    indices.append(index)
            self.storage_map = {group: {index: rank for rank, index in enumerate(indices)}
                                for group, indices in seen.items()}
        for entry in self.buffer_raw:
            owner, state = self._canonical_buffer(entry, is_nvn)
            if owner is not None and state is not None:
                self.buffer_events.setdefault(owner, []).append(state)
        self._build_effective_states()
        for sampled in self.sampled_by_pass.values():
            for entry in sampled:
                entry["canonical_stage"] = self.stage_name(entry, is_nvn)
        for sampled in self.sampled_by_dispatch.values():
            for entry in sampled:
                entry["canonical_stage"] = self.stage_name(entry, is_nvn)

    def _canonical_buffer(self, entry, is_nvn):
        raw_type = entry.get("type")
        if raw_type not in ("uniform", "storage", "driver_bank", "program_constants", "handle_table",
                            "vertex", "index", "indirect", "indirect_count"):
            return None, None
        owner = (("dispatch", int(entry["dispatch"])) if "dispatch" in entry
                 else ("draw", entry.get("pass"), entry.get("draw")))
        if owner[0] == "draw" and (owner[1] is None or owner[2] is None):
            return None, None
        if owner[0] == "draw":
            owner = ("draw", owner[1], int(owner[2]))
        stage = ""
        if raw_type in ("uniform", "storage", "driver_bank", "program_constants", "handle_table"):
            stage = self.stage_name(entry, is_nvn)
            if not is_nvn:
                ctype = raw_type
                slot = as_int(entry.get("index"), 0)
            elif raw_type == "driver_bank":
                ctype, slot = "uniform", 0
            elif raw_type == "program_constants":
                ctype, slot = "uniform", 1
            elif raw_type == "handle_table":
                ctype, slot = "uniform", 2
            elif raw_type == "uniform":
                ctype, slot = "uniform", as_int(entry.get("index"), 0) + 3
            else:
                ctype = "storage"
                group = (stage, entry.get("key") or entry.get("shader") or "")
                img_index = as_int(entry.get("index"), 0)
                slot = self.storage_map.get(group, {}).get(img_index, img_index)
        else:
            ctype = raw_type
            default_slot = 0 if raw_type == "vertex" else -1 if raw_type == "index" else -2
            slot = as_int(entry.get("slot"), default_slot)
        state = {
            "type": ctype,
            "stage": stage,
            "slot": slot,
            "hash": entry.get("hash"),
            "size": as_int(entry.get("size"), 0),
            "bound_size": as_int(entry.get("bound_size"), 0),
            "skipped": entry.get("skipped"),
            "raw": entry.get("raw"),
            "key": entry.get("key") or "",
            "written": bool(entry.get("written")),
            "source": entry.get("source"),
            "entry": entry,
        }
        return owner, state

    def _build_effective_states(self):
        draw_ids = sorted(self.draws)
        state = {}
        owners = {owner: entries for owner, entries in self.buffer_events.items() if owner[0] == "draw"}
        for draw_id in draw_ids:
            draw = self.draws[draw_id]
            owner = ("draw", draw.get("pass"), draw_id)
            for item in owners.get(owner, ()):
                state[(item["type"], item["stage"], item["slot"])] = item
            draw["buffers"] = dict(state)
        dispatch_ids = sorted(set(self.launch_order) | {key[1] for key in self.buffer_events
                                                        if key[0] == "dispatch"})
        state = {}
        for dispatch_id in dispatch_ids:
            owner = ("dispatch", dispatch_id)
            for item in self.buffer_events.get(owner, ()):
                state[(item["type"], item["stage"], item["slot"])] = item
            self.dispatch_states[dispatch_id] = dict(state)

    def present_paths(self):
        paths = []
        if self.frame.get("image"):
            paths.append(str(self.frame["image"]))
        for entry in self.present_entries:
            for key in ("presentation_png", "png", "raw"):
                value = entry.get(key)
                if value and value not in paths:
                    paths.append(str(value))
        return paths

    def conditions(self):
        values = {}
        for record in (self.frame, self.summary or {}):
            for field in CONDITION_FIELDS:
                if field in record and record[field] is not None:
                    values[field] = record[field]
            for nested in CONDITION_NESTED:
                block = record.get(nested)
                if isinstance(block, dict):
                    for key, value in block.items():
                        if value is not None:
                            values.setdefault(str(key), value)
        return values


def format_key(key, catalog):
    if not key:
        return "-"
    name = catalog.get(str(key).lower())
    return f"{key} ({name})" if name else str(key)


def load_catalog():
    names = {}
    if not CATALOG_DIR.is_dir():
        return names
    for path in sorted(CATALOG_DIR.glob("*.json")):
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        game = str(data.get("game") or "")
        for program in data.get("programs") or []:
            key = str(program.get("key") or "").lower()
            if not key:
                continue
            obj = str(program.get("object") or program.get("group") or "").strip()
            if obj and game:
                obj = f"{game}: {obj}"
            if obj and key not in names:
                names[key] = obj
    return names


def build_pass_groups(cap):
    ids = set(cap.pass_entries)
    for draw in cap.draws.values():
        if draw.get("pass") is not None:
            ids.add(draw["pass"])
    records = []
    for pass_id in sorted(ids):
        targets = cap.pass_entries.get(pass_id) or []
        sig = None
        if targets:
            sig = tuple(sorted((as_int(t.get("slot"), 0), canonical_format(t.get("format")),
                                as_int(t.get("width"), 0), as_int(t.get("height"), 0),
                                as_int(t.get("depth"), 1)) for t in targets))
        draws = sorted((d for d in cap.draws.values() if d.get("pass") == pass_id),
                       key=lambda d: d["id"])
        records.append({"pass_ids": [pass_id], "targets": {pass_id: targets}, "sig": sig,
                        "draws": draws})
    groups = []
    for record in records:
        if groups and record["sig"] is not None and groups[-1]["sig"] == record["sig"]:
            groups[-1]["pass_ids"].append(record["pass_ids"][0])
            groups[-1]["targets"].update(record["targets"])
            groups[-1]["draws"].extend(record["draws"])
        else:
            groups.append(record)
    for group in groups:
        group["draws"].sort(key=lambda d: d["id"])
    return groups


def target_similarity(sig_a, sig_b):
    if sig_a is None or sig_b is None:
        return 0.0
    if sig_a == sig_b:
        return 1.0
    set_a, set_b = set(sig_a), set(sig_b)
    if not set_a or not set_b:
        return 0.0
    common = len(set_a & set_b)
    return 2.0 * common / (len(set_a) + len(set_b))


def key_sequence_similarity(draws_a, draws_b):
    keys_a = [d["keys"] for d in draws_a]
    keys_b = [d["keys"] for d in draws_b]
    if not keys_a and not keys_b:
        return 0.0
    if not keys_a or not keys_b:
        return 0.0
    total = 0
    used = set()
    for key in keys_a:
        for index, other in enumerate(keys_b):
            if index not in used and other == key:
                used.add(index)
                total += 1
                break
    return 2.0 * total / (len(keys_a) + len(keys_b))


def align_pass_groups(groups_a, groups_b):
    n, m = len(groups_a), len(groups_b)
    scores = [[0.0] * (m + 1) for _ in range(n + 1)]
    choice = [[0] * (m + 1) for _ in range(n + 1)]
    pair_score = {}
    for i in range(1, n + 1):
        ga = groups_a[i - 1]
        for j in range(1, m + 1):
            gb = groups_b[j - 1]
            if ga["sig"] is not None and gb["sig"] is not None:
                tscore = target_similarity(ga["sig"], gb["sig"]) * 4.0
            elif ga["sig"] is None and gb["sig"] is None:
                tscore = 0.0
            else:
                tscore = 0.0
            kscore = key_sequence_similarity(ga["draws"], gb["draws"]) * 6.0
            score = tscore + kscore
            if ga["sig"] == gb["sig"] and ga["sig"] is not None and not ga["draws"] and not gb["draws"]:
                score = 4.0
            pair_score[(i, j)] = score
            best, how = scores[i - 1][j], 1
            if scores[i][j - 1] > best:
                best, how = scores[i][j - 1], 2
            if score > 0 and scores[i - 1][j - 1] + score > best:
                best, how = scores[i - 1][j - 1] + score, 3
            scores[i][j] = best
            choice[i][j] = how
    pairs, only_a, only_b = [], [], []
    i, j = n, m
    while i > 0 or j > 0:
        if i > 0 and j > 0 and choice[i][j] == 3:
            pairs.append((groups_a[i - 1], groups_b[j - 1], pair_score[(i, j)]))
            i -= 1
            j -= 1
        elif j > 0 and (i == 0 or choice[i][j] == 2):
            only_b.append(groups_b[j - 1])
            j -= 1
        else:
            only_a.append(groups_a[i - 1])
            i -= 1
    pairs.reverse()
    only_a.reverse()
    only_b.reverse()
    return pairs, only_a, only_b


def args_equal(args_a, args_b):
    mandatory = ("topology", "indexed", "index_format", "indirect")
    if not all(args_a.get(field) == args_b.get(field) for field in mandatory):
        return False
    fields = ("vertex_first", "vertex_count", "index_first", "index_count", "base_vertex",
              "base_instance", "instance_count", "mesh", "mesh_dims", "mesh_groups", "mesh_first",
              "include_count", "max_draws", "stride", "quads_converted", "used_streams")
    for field in fields:
        va, vb = args_a.get(field), args_b.get(field)
        if va is not None and vb is not None and va != vb:
            return False
    return True


def structural_args_equal(args_a, args_b):
    if not (args_a.get("topology") == args_b.get("topology") and
            args_a.get("indexed") == args_b.get("indexed") and
            args_a.get("index_format") == args_b.get("index_format") and
            args_a.get("indirect") == args_b.get("indirect")):
        return False
    for field in ("mesh", "mesh_dims", "mesh_groups"):
        va, vb = args_a.get(field), args_b.get(field)
        if va is not None and vb is not None and va != vb:
            return False
    return True


def buffer_signature_for_scoring(draw):
    buffers = draw.get("buffers") or {}
    used = set((draw["args"].get("used_streams") or {}))
    out = []
    for (ctype, stage, slot), state in buffers.items():
        if ctype == "vertex":
            if used and slot not in used:
                continue
            out.append((ctype, slot, state.get("hash"), state.get("size")))
        elif ctype in ("index", "indirect"):
            out.append((ctype, slot, state.get("hash"), state.get("size")))
    out.sort()
    return out


def hash_agreement(draw_a, draw_b):
    used_a = set((draw_a["args"].get("used_streams") or {}))
    used_b = set((draw_b["args"].get("used_streams") or {}))
    sig_a = {}
    sig_b = {}
    for ctype, slot, h, size in buffer_signature_for_scoring(draw_a):
        if ctype == "vertex" and used_a and used_b and slot not in used_b:
            continue
        sig_a[(ctype, slot)] = (h, size)
    for ctype, slot, h, size in buffer_signature_for_scoring(draw_b):
        if ctype == "vertex" and used_a and used_b and slot not in used_a:
            continue
        sig_b[(ctype, slot)] = (h, size)
    common = set(sig_a) & set(sig_b)
    matches = 0
    conflicts = 0
    for key in common:
        ha, sa = sig_a[key]
        hb, sb = sig_b[key]
        if ha and hb and ha == hb and (sa == 0 or sb == 0 or sa == sb):
            matches += 1
        elif ha and hb:
            conflicts += 1
    return matches, conflicts, len(common)


def draw_pair_score(draw_a, draw_b):
    if draw_a["keys"] != draw_b["keys"] or not draw_a["keys"]:
        return None
    aa, ab = draw_a["args"], draw_b["args"]
    structural = 2 if structural_args_equal(aa, ab) else -4
    exact = 2 if args_equal(aa, ab) else 0
    matches, conflicts, _ = hash_agreement(draw_a, draw_b)
    hash_score = min(matches, 4) - min(conflicts, 2)
    return max(1, 8 + structural + exact + hash_score)


def align_draws(draws_a, draws_b):
    n, m = len(draws_a), len(draws_b)
    if n == 0 or m == 0:
        return [], list(draws_a), list(draws_b)
    dp = [[0] * (m + 1) for _ in range(n + 1)]
    choice = [[0] * (m + 1) for _ in range(n + 1)]
    scores = {}
    for i in range(1, n + 1):
        da = draws_a[i - 1]
        for j in range(1, m + 1):
            db = draws_b[j - 1]
            score = draw_pair_score(da, db)
            scores[(i, j)] = score
            best, how = dp[i - 1][j], 1
            if dp[i][j - 1] > best:
                best, how = dp[i][j - 1], 2
            if score is not None and score > 0 and dp[i - 1][j - 1] + score > best:
                best, how = dp[i - 1][j - 1] + score, 3
            dp[i][j] = best
            choice[i][j] = how
    pairs, only_a, only_b = [], [], []
    i, j = n, m
    while i > 0 or j > 0:
        if i > 0 and j > 0 and choice[i][j] == 3 and scores.get((i, j), 0) and scores[(i, j)] > 0:
            pairs.append((draws_a[i - 1], draws_b[j - 1]))
            i -= 1
            j -= 1
        elif j > 0 and (i == 0 or choice[i][j] == 2):
            only_b.append(draws_b[j - 1])
            j -= 1
        else:
            only_a.append(draws_a[i - 1])
            i -= 1
    pairs.reverse()
    only_a.reverse()
    only_b.reverse()
    return pairs, only_a, only_b


def dispatch_signature(dispatch):
    return dispatch.get("key_tuple"), dispatch.get("grid")


def dispatch_pair_score(dispatch_a, dispatch_b):
    if dispatch_signature(dispatch_a) != dispatch_signature(dispatch_b):
        return None
    if not dispatch_a.get("key_tuple"):
        return None
    args_a, args_b = dispatch_a["args"], dispatch_b["args"]
    score = 2
    if args_a.get("block") == args_b.get("block"):
        score += 2
    else:
        score -= 1
    for field in ("shared_memory", "local_memory", "registers", "push_constant_words",
                  "push_constants"):
        if args_a.get(field) == args_b.get(field):
            score += 1
        elif args_a.get(field) is not None and args_b.get(field) is not None:
            score -= 1
    return score


def align_dispatches(launches_a, launches_b):
    n, m = len(launches_a), len(launches_b)
    if n == 0 or m == 0:
        return [], list(launches_a), list(launches_b)
    dp = [[0] * (m + 1) for _ in range(n + 1)]
    choice = [[0] * (m + 1) for _ in range(n + 1)]
    scores = {}
    for i in range(1, n + 1):
        da = launches_a[i - 1]
        for j in range(1, m + 1):
            db = launches_b[j - 1]
            score = dispatch_pair_score(da, db)
            scores[(i, j)] = score
            best, how = dp[i - 1][j], 1
            if dp[i][j - 1] > best:
                best, how = dp[i][j - 1], 2
            if score is not None and score > 0 and dp[i - 1][j - 1] + score > best:
                best, how = dp[i - 1][j - 1] + score, 3
            dp[i][j] = best
            choice[i][j] = how
    pairs, only_a, only_b = [], [], []
    i, j = n, m
    while i > 0 or j > 0:
        if i > 0 and j > 0 and choice[i][j] == 3 and scores.get((i, j), 0) and scores[(i, j)] > 0:
            pairs.append((launches_a[i - 1], launches_b[j - 1]))
            i -= 1
            j -= 1
        elif j > 0 and (i == 0 or choice[i][j] == 2):
            only_b.append(launches_b[j - 1])
            j -= 1
        else:
            only_a.append(launches_a[i - 1])
            i -= 1
    pairs.reverse()
    only_a.reverse()
    only_b.reverse()
    return pairs, only_a, only_b


def stats_from(entry):
    return (entry.get("min"), entry.get("max"), entry.get("mean"), entry.get("nan"),
            entry.get("inf"))


def flatten_numbers(value):
    if isinstance(value, list):
        out = []
        for item in value:
            out.extend(flatten_numbers(item))
        return out
    if value is None:
        return []
    try:
        return [float(value)]
    except (TypeError, ValueError):
        return []


def stats_findings(entry_a, entry_b, show_all):
    stats_a, stats_b = stats_from(entry_a), stats_from(entry_b)
    if all(value is None for value in stats_a) or all(value is None for value in stats_b):
        return []
    out = []
    nan_a = flatten_numbers(entry_a.get("nan"))
    nan_b = flatten_numbers(entry_b.get("nan"))
    inf_a = flatten_numbers(entry_a.get("inf"))
    inf_b = flatten_numbers(entry_b.get("inf"))
    bad_a = any(x > 0 for x in nan_a + inf_a)
    bad_b = any(x > 0 for x in nan_b + inf_b)
    if bad_a != bad_b:
        side = "A" if bad_a else "B"
        out.append((1, "nan-inf", f"NaN/Inf present on {side} only",
                    f"nan A={entry_a.get('nan')} B={entry_b.get('nan')}; "
                    f"inf A={entry_a.get('inf')} B={entry_b.get('inf')}", side.lower()))
    elif bad_a and (entry_a.get("nan") != entry_b.get("nan") or entry_a.get("inf") != entry_b.get("inf")):
        out.append((3, "nan-inf-counts", "NaN/Inf counts differ",
                    f"nan A={entry_a.get('nan')} B={entry_b.get('nan')}; "
                    f"inf A={entry_a.get('inf')} B={entry_b.get('inf')}", None))
    mins_a, mins_b = flatten_numbers(entry_a.get("min")), flatten_numbers(entry_b.get("min"))
    maxs_a, maxs_b = flatten_numbers(entry_a.get("max")), flatten_numbers(entry_b.get("max"))
    means_a, means_b = flatten_numbers(entry_a.get("mean")), flatten_numbers(entry_b.get("mean"))
    black_a = bool(maxs_a) and all(v <= 1e-6 for v in maxs_a)
    black_b = bool(maxs_b) and all(v <= 1e-6 for v in maxs_b)
    if black_a != black_b:
        side = "A" if black_a else "B"
        other = "B" if black_a else "A"
        out.append((1, "black", f"black on {side}, non-black on {other}",
                    f"max A={entry_a.get('max')} B={entry_b.get('max')}; "
                    f"mean A={entry_a.get('mean')} B={entry_b.get('mean')}", side.lower()))
    elif black_a and black_b and entry_a.get("max") != entry_b.get("max"):
        out.append((3, "black-values", "both black but bounds differ",
                    f"min A={entry_a.get('min')} B={entry_b.get('min')}; "
                    f"max A={entry_a.get('max')} B={entry_b.get('max')}", None))
    flat_a = bool(mins_a and maxs_a) and len(mins_a) == len(maxs_a) and all(
        a == b for a, b in zip(mins_a, maxs_a))
    flat_b = bool(mins_b and maxs_b) and len(mins_b) == len(maxs_b) and all(
        a == b for a, b in zip(mins_b, maxs_b))
    if flat_a != flat_b and not (black_a or black_b):
        side = "A" if flat_a else "B"
        out.append((1, "constant", f"constant on {side}, varying on other",
                    f"min/max A={entry_a.get('min')}/{entry_a.get('max')} "
                    f"B={entry_b.get('min')}/{entry_b.get('max')}", side.lower()))
    diffs = []
    for label, va, vb in (("min", mins_a, mins_b), ("max", maxs_a, maxs_b),
                          ("mean", means_a, means_b)):
        for index, (x, y) in enumerate(zip(va, vb)):
            if math.isnan(x) or math.isnan(y) or math.isinf(x) or math.isinf(y):
                continue
            diff = abs(x - y)
            scale = max(abs(x), abs(y), 1.0)
            diffs.append((diff, scale, label, index, x, y))
    if diffs:
        large = any(diff > max(0.05, 0.1 * scale) for diff, scale, *_ in diffs)
        if large:
            worst = max(diffs, key=lambda item: item[0] / max(item[1], 1e-9))
            out.append((3, "stats-large", "large statistics difference",
                        f"{worst[2]}[{worst[3]}] A={worst[4]:.6g} B={worst[5]:.6g} "
                        f"(max abs diff {worst[0]:.6g}); "
                        f"mean A={entry_a.get('mean')} B={entry_b.get('mean')}", None))
        elif show_all:
            worst = max(diffs, key=lambda item: item[0])
            out.append((4, "stats-small", "small numeric difference",
                        f"{worst[2]}[{worst[3]}] A={worst[4]:.6g} B={worst[5]:.6g} "
                        f"(max abs diff {worst[0]:.6g})", None))
    return out


def normalize_sampler(sampler):
    if not isinstance(sampler, dict):
        return None
    return {key: sampler.get(key) for key in sorted(sampler)}


def compare_image_fields(entry_a, entry_b, show_all, kind, context, collector, subject_prefix):
    confidence = context.get("confidence", "strong")
    fields = (("format", 2), ("width", 2), ("height", 2), ("depth", 2), ("level", 2),
              ("layer", 2))
    for field, strength in fields:
        va, vb = entry_a.get(field), entry_b.get(field)
        if va is not None and vb is not None and va != vb:
            collector.add(strength, kind, subject_prefix, f"{kind} {field} {va}->{vb}",
                          f"{field} A={va} B={vb}", context,
                          make_sample(context, entry_a, entry_b), confidence=confidence,
                          class_name="structural", subject_name=f"{subject_prefix} {field}")
    view_mip_a, view_mip_b = entry_a.get("view_mip_count"), entry_b.get("view_mip_count")
    if view_mip_a is not None and view_mip_b is not None and view_mip_a != view_mip_b:
        collector.add(2, kind, subject_prefix, f"mip {view_mip_a}->{view_mip_b}",
                      f"mip count A={view_mip_a} B={view_mip_b}", context,
                      make_sample(context, entry_a, entry_b), confidence=confidence,
                      class_name="structural", subject_name=f"{subject_prefix} mip count")
    for field in ("rescaled", "depth_encoding"):
        va, vb = entry_a.get(field), entry_b.get(field)
        if va is not None and vb is not None and va != vb:
            collector.add(2, kind, subject_prefix, f"{field} {va}->{vb}",
                          f"{field} A={va} B={vb}", context,
                          make_sample(context, entry_a, entry_b), confidence=confidence,
                          class_name="structural", subject_name=f"{subject_prefix} {field}")
    sampler_a = normalize_sampler(entry_a.get("sampler"))
    sampler_b = normalize_sampler(entry_b.get("sampler"))
    if sampler_a is not None and sampler_b is not None and sampler_a != sampler_b:
        differing = {key: (sampler_a.get(key), sampler_b.get(key))
                     for key in set(sampler_a) | set(sampler_b)
                     if sampler_a.get(key) != sampler_b.get(key)}
        collector.add(2, kind, subject_prefix, f"sampler {differing}",
                      f"sampler differs: {differing}", context,
                      make_sample(context, entry_a, entry_b), confidence=confidence,
                      class_name="structural", subject_name=f"{subject_prefix} sampler")


def make_sample(context, entry_a, entry_b):
    return {
        "a_draw": context.get("a_draw"), "b_draw": context.get("b_draw"),
        "a_pass": context.get("a_pass"), "b_pass": context.get("b_pass"),
        "a_dispatch": context.get("a_dispatch"), "b_dispatch": context.get("b_dispatch"),
        "a_key": context.get("a_key"), "b_key": context.get("b_key"),
        "keys": list(context.get("keys") or ()),
        "a": {key: entry_a.get(key) for key in ("format", "width", "height", "depth", "level",
                                                "layer", "min", "max", "mean", "nan", "inf",
                                                "skipped", "tic", "hash", "size", "bound_size")},
        "b": {key: entry_b.get(key) for key in ("format", "width", "height", "depth", "level",
                                                "layer", "min", "max", "mean", "nan", "inf",
                                                "skipped", "tic", "hash", "size", "bound_size")},
        "a_file": entry_a.get("raw") or entry_a.get("png"),
        "b_file": entry_b.get("raw") or entry_b.get("png"),
    }


class Findings:
    def __init__(self):
        self.groups = OrderedDict()

    def add(self, strength, kind, subject, detail_key, detail, context, sample,
            confidence=None, class_name=None, subject_name=None, broken_side=None):
        key = (int(strength), str(kind), str(subject_name or subject), str(detail_key))
        group = self.groups.get(key)
        if group is None:
            group = {"strength": int(strength), "kind": kind, "subject": subject_name or subject,
                     "detail_key": detail_key, "detail": detail, "class": class_name or detail_key,
                     "broken_side": broken_side,
                     "count": 0, "confidence": Counter(), "keys": [], "samples": []}
            self.groups[key] = group
        group["count"] += 1
        confidence = confidence or "strong"
        group["confidence"][confidence] += 1
        key_name = (context.get("a_key") or context.get("b_key") or "")
        if key_name and key_name not in group["keys"]:
            group["keys"].append(key_name)
        if len(group["samples"]) < 24:
            sample = dict(sample)
            sample["confidence"] = confidence
            group["samples"].append(sample)

    def sorted(self, suspect_side=None):
        def sort_key(group):
            strength = group["strength"]
            count = group["count"]
            subject = group["subject"]
            other_side = suspect_side is not None and group["broken_side"] not in (None, suspect_side)
            return (strength, other_side, -count, subject)
        return sorted(self.groups.values(), key=sort_key)


class NotCaptured:
    def __init__(self):
        self.groups = OrderedDict()

    def add(self, side, kind, reason, subject, sample):
        key = (side, kind, reason, subject)
        group = self.groups.get(key)
        if group is None:
            group = {"side": side, "kind": kind, "reason": reason, "subject": subject,
                     "count": 0, "samples": []}
            self.groups[key] = group
        group["count"] += 1
        if len(group["samples"]) < 4:
            group["samples"].append(sample)

    def to_list(self):
        return sorted(self.groups.values(),
                      key=lambda g: (g["side"], g["kind"], g["subject"], g["reason"]))


class Comparator:
    def __init__(self, cap_a, cap_b, label_a, label_b, show_all=False, pass_filter=None,
                 key_filter=None, draw_filter=None, catalog=None):
        self.cap_a = cap_a
        self.cap_b = cap_b
        self.label_a = label_a
        self.label_b = label_b
        self.show_all = show_all
        self.pass_filter = pass_filter
        self.key_filter = key_filter.lower() if key_filter else None
        self.draw_filter = draw_filter
        self.catalog = catalog or {}
        self.findings = Findings()
        self.not_captured = NotCaptured()
        self.raw_a = RawStore(cap_a.directory)
        self.raw_b = RawStore(cap_b.directory)
        self.rawdiff_cache = {}
        self.warnings = list(cap_a.warnings) + list(cap_b.warnings)
        self.matches_draws = []

    def key_matches(self, keys):
        if not self.key_filter:
            return True
        return any(self.key_filter in str(key).lower() for key in keys)

    def filter_passes(self, pass_a, pass_b, keys):
        if self.draw_filter is not None:
            return False
        if self.key_filter and not self.key_matches(keys):
            return False
        if self.pass_filter is not None:
            if self.pass_filter not in (pass_a, pass_b):
                return False
        return True

    def draw_allowed(self, draw_a, draw_b):
        if self.draw_filter is not None:
            if draw_a["id"] != self.draw_filter and draw_b["id"] != self.draw_filter:
                return False
        if self.pass_filter is not None:
            if self.pass_filter not in (draw_a.get("pass"), draw_b.get("pass")):
                return False
        if self.key_filter:
            keys = set(draw_a["keys"]) | set(draw_b["keys"]) | set(draw_a["stage_keys"].values()) \
                | set(draw_b["stage_keys"].values())
            if not self.key_matches(keys):
                return False
        return True

    def dispatch_allowed(self, launch_a, launch_b):
        if self.pass_filter is not None or self.draw_filter is not None:
            return False
        if self.key_filter:
            keys = set(launch_a.get("key_tuple", ())) | set(launch_b.get("key_tuple", ()))
            if not self.key_matches(keys):
                return False
        return True

    def not_captured_image(self, kind, reason, subject, context, entry_a, entry_b):
        side = self.label_a if not entry_a or entry_a.get("skipped") else self.label_b
        sample = make_sample(context, entry_a or {}, entry_b or {})
        self.not_captured.add(side, kind, reason, subject, sample)

    def compare_characteristics(self, kind, subject_prefix, entry_a, entry_b, context):
        self.compare_image(kind, subject_prefix, entry_a, entry_b, context)

    def compare_image(self, kind, subject_prefix, entry_a, entry_b, context):
        if entry_a is None or entry_b is None:
            missing_side = self.label_a if entry_b is not None else self.label_b
            reason = "missing entry"
            if missing_side == self.label_a and self.cap_a.truncated:
                reason = "truncated capture (entry missing)"
            elif missing_side == self.label_b and self.cap_b.truncated:
                reason = "truncated capture (entry missing)"
            elif missing_side == self.label_a and not self.cap_a.complete:
                reason = "no summary (capture did not finish)"
            elif missing_side == self.label_b and not self.cap_b.complete:
                reason = "no summary (capture did not finish)"
            self.not_captured.add(missing_side, kind, reason, subject_prefix,
                                  make_sample(context, entry_a or {}, entry_b or {}))
            return
        if entry_a.get("skipped") or entry_b.get("skipped"):
            reasons = []
            if entry_a.get("skipped"):
                reasons.append(f"A skipped: {entry_a['skipped']}")
            if entry_b.get("skipped"):
                reasons.append(f"B skipped: {entry_b['skipped']}")
            if entry_a.get("skipped") and entry_b.get("skipped"):
                side = "both"
            else:
                side = self.label_a if entry_a.get("skipped") else self.label_b
            self.not_captured.add(side, kind, "; ".join(reasons), subject_prefix,
                                  make_sample(context, entry_a, entry_b))
            return
        compare_image_fields(entry_a, entry_b, self.show_all, kind, context, self.findings,
                             subject_prefix)
        confidence = context.get("confidence", "strong")
        for strength, cls, detail, values, broken_side in stats_findings(entry_a, entry_b, self.show_all):
            sample = make_sample(context, entry_a, entry_b)
            sample["values"] = values
            sample["class_detail"] = detail
            self.findings.add(strength, kind, subject_prefix, f"{kind} {cls}", detail, context,
                              sample, confidence=confidence, class_name=cls,
                              subject_name=f"{subject_prefix} {cls}",
                              broken_side=broken_side)

    def get_raw_diff(self, state_a, state_b):
        name_a, name_b = state_a.get("raw"), state_b.get("raw")
        if not name_a or not name_b:
            return None
        n = min(state_a.get("size") or 0, state_b.get("size") or 0)
        cache_key = (name_a, name_b, n)
        if cache_key in self.rawdiff_cache:
            return self.rawdiff_cache[cache_key]
        data_a = self.raw_a.read(name_a)
        data_b = self.raw_b.read(name_b)
        if data_a is None or data_b is None:
            return None
        summary = diff_raw(data_a, data_b)
        self.rawdiff_cache[cache_key] = summary
        return summary

    def compare_buffer_states(self, state_a, state_b, context, subject_prefix):
        ctype = state_a["type"]
        stage = state_a["stage"]
        slot = state_a["slot"]
        subject = f"{stage + ' ' if stage else ''}{ctype} slot {slot}".strip()
        if state_a.get("skipped") or state_b.get("skipped"):
            reasons = []
            if state_a.get("skipped"):
                reasons.append(f"A skipped: {state_a['skipped']}")
            if state_b.get("skipped"):
                reasons.append(f"B skipped: {state_b['skipped']}")
            side = "both"
            if bool(state_a.get("skipped")) != bool(state_b.get("skipped")):
                side = self.label_a if state_a.get("skipped") else self.label_b
            sample = self.buffer_sample(context, state_a, state_b)
            self.not_captured.add(side, f"{ctype} buffer", "; ".join(reasons), subject, sample)
            return
        hash_a, hash_b = state_a.get("hash"), state_b.get("hash")
        size_a, size_b = state_a.get("size") or 0, state_b.get("size") or 0
        if ctype in ("vertex", "index", "indirect", "indirect_count") and size_a != size_b:
            sample = self.buffer_sample(context, state_a, state_b)
            self.findings.add(2, "buffer", subject, f"size {size_a}->{size_b}",
                              f"size A={size_a} B={size_b}", context, sample,
                              confidence=context.get("confidence", "strong"),
                              class_name="buffer-size", subject_name=subject)
        if hash_a and hash_b and hash_a == hash_b:
            return
        if not hash_a or not hash_b:
            if not state_a.get("raw") and not state_b.get("raw"):
                return
        if state_a.get("raw") and state_b.get("raw"):
            diff = self.get_raw_diff(state_a, state_b)
        else:
            diff = None
        if diff is not None and diff.get("equal") and size_a == size_b:
            return
        if diff is not None and diff.get("equal") and size_a != size_b:
            if self.show_all:
                sample = self.buffer_sample(context, state_a, state_b)
                self.findings.add(4, "buffer", subject, "capture extent differs",
                                  f"common prefix equal; captured size A={size_a} B={size_b}",
                                  context, sample, confidence=context.get("confidence", "strong"),
                                  class_name="capture-extent", subject_name=subject)
            return
        sample = self.buffer_sample(context, state_a, state_b)
        if diff is not None:
            sample["regions"] = diff["regions"]
            sample["common_len"] = diff["common_len"]
            sample["len_a"] = diff["len_a"]
            sample["len_b"] = diff["len_b"]
            sample["differing_bytes"] = diff["differing_bytes"]
            if diff.get("zero_vs_filled"):
                zero_side = diff.get("zero_side")
                zero_label = self.label_a if zero_side == "a" else self.label_b
                other_label = self.label_b if zero_side == "a" else self.label_a
                clusters = diff.get("zero_clusters") or []
                cluster = clusters[0] if clusters else None
                first = diff["regions"][0] if diff["regions"] else None
                if cluster:
                    cluster_text = (f"; largest cluster 0x{cluster['start']:x}-0x{cluster['end']:x} "
                                    f"({cluster['regions']} regions, {cluster['bytes']} bytes)")
                else:
                    cluster_text = ""
                region_text = ""
                if first:
                    region_text = f" at 0x{first['start']:x}-0x{first['end']:x}"
                detail = (f"zero on {zero_label}, filled on {other_label}{region_text}; "
                          f"{diff['zero_regions_a'] + diff['zero_regions_b']} zero-vs-filled "
                          f"regions{cluster_text}; {diff['differing_bytes']} differing bytes; "
                          f"A hash {hash_a} B hash {hash_b}")
                detail_key = ("zero-vs-filled", zero_side,
                              cluster["start"] if cluster else 0,
                              cluster["end"] if cluster else 0,
                              cluster["regions"] if cluster else 0)
                self.findings.add(1, "buffer", subject, detail_key, detail, context, sample,
                                  confidence=context.get("confidence", "strong"),
                                  class_name="zero-vs-filled", subject_name=subject,
                                  broken_side=zero_side)
                return
            first = diff["regions"][0] if diff["regions"] else None
            region_text = (f"first diff 0x{first['start']:x}-0x{first['end']:x}"
                           if first else "no sampled region")
            detail = (f"content differs in common prefix ({diff['differing_bytes']} bytes, "
                      f"{diff['total_regions']} region(s), {region_text}); "
                      f"size A={size_a} B={size_b}; A hash {hash_a} B hash {hash_b}")
            self.findings.add(3, "buffer", subject, "content-differs", detail, context, sample,
                              confidence=context.get("confidence", "strong"),
                              class_name="content-differs", subject_name=subject)
            return
        if diff is None and hash_a and hash_b:
            detail = (f"hash differs but raw bytes not compared (raw A={state_a.get('raw')} "
                      f"B={state_b.get('raw')}); size A={size_a} B={size_b}; "
                      f"A hash {hash_a} B hash {hash_b}")
            self.findings.add(3, "buffer", subject, "hash-differs", detail, context, sample,
                              confidence=context.get("confidence", "strong"),
                              class_name="hash-differs", subject_name=subject)

    def buffer_sample(self, context, state_a, state_b):
        sample = make_sample(context, state_a.get("entry", {}), state_b.get("entry", {}))
        sample["a"]["hash"] = state_a.get("hash")
        sample["b"]["hash"] = state_b.get("hash")
        sample["a"]["size"] = state_a.get("size")
        sample["b"]["size"] = state_b.get("size")
        sample["a"]["bound_size"] = state_a.get("bound_size")
        sample["b"]["bound_size"] = state_b.get("bound_size")
        sample["a"]["skipped"] = state_a.get("skipped")
        sample["b"]["skipped"] = state_b.get("skipped")
        sample["a_file"] = state_a.get("raw")
        sample["b_file"] = state_b.get("raw")
        sample["keys"] = list(context.get("keys", ()))
        return sample

    def compare_draw_buffers(self, draw_a, draw_b, context):
        if not self.cap_a.buffers_recorded and not self.cap_b.buffers_recorded:
            return
        states_a = draw_a.get("buffers") or {}
        states_b = draw_b.get("buffers") or {}
        active_stages = set(draw_a.get("stage_keys", {})) | set(draw_b.get("stage_keys", {}))
        used_vertex_a = set((draw_a["args"].get("used_streams") or {}))
        used_vertex_b = set((draw_b["args"].get("used_streams") or {}))
        keys = set(states_a) | set(states_b)
        for key in sorted(keys, key=lambda item: (item[0], item[1], item[2])):
            ctype, stage, slot = key
            if ctype in ("uniform", "storage") and active_stages and stage not in active_stages:
                continue
            if ctype == "vertex":
                if (used_vertex_a or used_vertex_b) and slot not in (used_vertex_a | used_vertex_b):
                    continue
            state_a = states_a.get(key)
            state_b = states_b.get(key)
            if state_a is None or state_b is None:
                missing_side = self.cap_b if state_a is not None else self.cap_a
                subject = f"{stage + ' ' if stage else ''}{ctype} slot {slot}".strip()
                if ctype == "vertex" and slot not in (used_vertex_a if state_a is not None else used_vertex_b):
                    continue
                reason = "missing entry"
                if missing_side.truncated:
                    reason = "truncated capture (buffer missing)"
                elif not missing_side.complete:
                    reason = "no summary (capture did not finish)"
                elif not missing_side.buffers_recorded:
                    reason = "buffers not captured"
                side = self.label_b if state_a is not None else self.label_a
                sample = self.buffer_sample(context, state_a or {}, state_b or {})
                self.not_captured.add(side, f"{ctype} buffer", reason, subject, sample)
                continue
            self.compare_buffer_states(state_a, state_b, context, "")

    def compare_draw_args(self, draw_a, draw_b, context):
        aa, ab = draw_a["args"], draw_b["args"]
        confidence = context.get("confidence", "strong")
        structural_fields = ("topology", "indexed", "index_format", "mesh", "mesh_dims",
                             "mesh_groups")
        numeric_fields = ("vertex_first", "vertex_count", "index_first", "index_count",
                          "base_vertex", "base_instance", "instance_count", "mesh_first",
                          "include_count", "max_draws", "stride", "quads_converted")
        for field in structural_fields:
            va, vb = aa.get(field), ab.get(field)
            if va is not None and vb is not None and va != vb:
                sample = make_sample(context, {}, {})
                sample["values"] = f"{field} A={va} B={vb}"
                self.findings.add(2, "draw_args", f"draw {field}", f"{field} {va}->{vb}",
                                  f"{field} A={va} B={vb}", context, sample,
                                  confidence=confidence, class_name="draw-args-structural",
                                  subject_name=f"draw argument {field}")
        for field in numeric_fields:
            va, vb = aa.get(field), ab.get(field)
            if va is not None and vb is not None and va != vb:
                sample = make_sample(context, {}, {})
                sample["values"] = f"{field} A={va} B={vb}"
                self.findings.add(3, "draw_args", f"draw {field}", f"{field} {va}->{vb}",
                                  f"{field} A={va} B={vb}", context, sample,
                                  confidence=confidence, class_name="draw-args-numeric",
                                  subject_name=f"draw argument {field}")
        if aa.get("indirect") != ab.get("indirect"):
            sample = make_sample(context, {}, {})
            self.findings.add(2, "draw_args", "draw indirect", "indirect presence",
                              f"indirect A={aa.get('indirect')} B={ab.get('indirect')}",
                              context, sample, confidence=confidence,
                              class_name="draw-args-structural",
                              subject_name="draw argument indirect")
        sa, sb = aa.get("used_streams") or {}, ab.get("used_streams") or {}
        if sa != sb:
            sample = make_sample(context, {}, {})
            sample["values"] = f"vertex stream strides A={sa} B={sb}"
            self.findings.add(2, "draw_args", "vertex stream strides", f"{sa}->{sb}",
                              f"vertex stream strides A={sa} B={sb}", context, sample,
                              confidence=confidence, class_name="draw-args-structural",
                              subject_name="vertex stream strides")

    def compare_draw(self, draw_a, draw_b):
        target_a = self.cap_a.draws[draw_a["id"]]
        target_b = self.cap_b.draws[draw_b["id"]]
        pairs = {
            "pass_a": target_a.get("pass"), "pass_b": target_b.get("pass"),
            "a_draw": target_a["id"], "b_draw": target_b["id"],
            "a_pass": target_a.get("pass"), "b_pass": target_b.get("pass"),
            "a_key": next((k for k in target_a["keys"]), ""),
            "b_key": next((k for k in target_b["keys"]), ""),
            "keys": list(dict.fromkeys(list(target_a["keys"]) + list(target_b["keys"]))),
        }
        aa, ab = target_a["args"], target_b["args"]
        matches, conflicts, compared = hash_agreement(target_a, target_b)
        geom_a = buffer_signature_for_scoring(target_a)
        geom_b = buffer_signature_for_scoring(target_b)
        if not args_equal(aa, ab):
            confidence = "weak"
        elif conflicts > 0 or (compared == 0 and geom_a and geom_b):
            confidence = "medium"
        else:
            confidence = "strong"
        pairs["confidence"] = confidence
        self.matches_draws.append({
            "a": target_a["id"], "b": target_b["id"],
            "a_pass": target_a.get("pass"), "b_pass": target_b.get("pass"),
            "key": pairs["a_key"] or pairs["b_key"], "confidence": confidence,
            "hash_matches": matches, "hash_conflicts": conflicts,
        })
        if not self.draw_allowed(target_a, target_b):
            return
        self.compare_draw_args(target_a, target_b, pairs)
        self.compare_draw_buffers(target_a, target_b, pairs)
        self.compare_sampled_for_draw(target_a, target_b, pairs)

    def compare_sampled_for_draw(self, draw_a, draw_b, context):
        self.compare_sampled_lists(
            self.cap_a.sampled_by_pass.get(draw_a.get("pass"), []),
            self.cap_b.sampled_by_pass.get(draw_b.get("pass"), []),
            context, draw_a["id"], draw_b["id"])

    def compare_sampled_lists(self, list_a, list_b, context, draw_a_id, draw_b_id):
        if draw_a_id is not None:
            list_a = [e for e in list_a if e.get("draw") == draw_a_id]
            list_b = [e for e in list_b if e.get("draw") == draw_b_id]
        map_a = {}
        for entry in list_a:
            key = (entry.get("canonical_stage"), entry.get("index"))
            map_a.setdefault(key, []).append(entry)
        map_b = {}
        for entry in list_b:
            key = (entry.get("canonical_stage"), entry.get("index"))
            map_b.setdefault(key, []).append(entry)
        keys = sorted(set(map_a) | set(map_b), key=lambda item: (str(item[0]), as_int(item[1], -1)))
        for key in keys:
            entries_a = map_a.get(key, [])
            entries_b = map_b.get(key, [])
            for index in range(max(len(entries_a), len(entries_b))):
                entry_a = entries_a[index] if index < len(entries_a) else None
                entry_b = entries_b[index] if index < len(entries_b) else None
                stage, slot = key
                subject = f"sampled texture {stage} index {slot}".strip()
                sub_context = dict(context)
                sub_context["confidence"] = context.get("confidence", "strong")
                sub_context["a_pass"] = (entry_a or {}).get("pass", context.get("a_pass"))
                sub_context["b_pass"] = (entry_b or {}).get("pass", context.get("b_pass"))
                if entry_a is None or entry_b is None:
                    missing_label = self.label_b if entry_a is not None else self.label_a
                    reason = "missing entry"
                    if missing_label == self.label_b and self.cap_b.truncated:
                        reason = "truncated capture (sampled entry missing)"
                    elif missing_label == self.label_a and self.cap_a.truncated:
                        reason = "truncated capture (sampled entry missing)"
                    self.not_captured.add(missing_label, "sampled", reason, subject,
                                          make_sample(sub_context, entry_a or {}, entry_b or {}))
                    continue
                self.compare_image("sampled", subject, entry_a, entry_b, sub_context)

    def compare_pass_images(self, group_a, group_b, draw_pairs):
        pairs = {}
        for draw_a, draw_b in draw_pairs:
            pairs[draw_a.get("pass")] = draw_b.get("pass")
        compared = set()
        for pass_a, pass_b in pairs.items():
            if pass_a is None or pass_b is None or (pass_a, pass_b) in compared:
                continue
            compared.add((pass_a, pass_b))
            if not self.filter_passes(pass_a, pass_b, []):
                continue
            targets_a = {as_int(t.get("slot"), 0): t for t in self.cap_a.pass_entries.get(pass_a, [])}
            targets_b = {as_int(t.get("slot"), 0): t for t in self.cap_b.pass_entries.get(pass_b, [])}
            if not targets_a and not targets_b:
                continue
            context = {"a_pass": pass_a, "b_pass": pass_b, "a_key": "", "b_key": "",
                       "confidence": "strong"}
            slots = sorted(set(targets_a) | set(targets_b))
            for slot in slots:
                entry_a = targets_a.get(slot)
                entry_b = targets_b.get(slot)
                subject = f"pass {pass_a}/{pass_b} render target slot {slot}"
                if entry_a is None or entry_b is None:
                    missing_side = self.label_b if entry_a is not None else self.label_a
                    missing_cap = self.cap_b if entry_a is not None else self.cap_a
                    reason = "missing entry"
                    if missing_cap.truncated:
                        reason = "truncated capture (pass target missing)"
                    self.not_captured.add(missing_side, "pass", reason, subject,
                                          make_sample(context, entry_a or {}, entry_b or {}))
                    continue
                self.compare_image("pass", subject, entry_a, entry_b, context)

    def compare_dispatch(self, launch_a, launch_b):
        da, db = launch_a["dispatch"], launch_b["dispatch"]
        context = {"a_dispatch": da, "b_dispatch": db, "a_key": next(iter(launch_a["key_tuple"]), ""),
                   "b_key": next(iter(launch_b["key_tuple"]), ""),
                   "keys": list(dict.fromkeys(list(launch_a["key_tuple"]) + list(launch_b["key_tuple"])))}
        if args_equal(launch_a["args"], launch_b["args"]):
            confidence = "strong"
        else:
            confidence = "medium"
        context["confidence"] = confidence
        if not self.dispatch_allowed(launch_a, launch_b):
            return
        args_a, args_b = launch_a["args"], launch_b["args"]
        for field in ("block", "shared_memory", "local_memory", "registers", "push_constant_words"):
            va, vb = args_a.get(field), args_b.get(field)
            if va is not None and vb is not None and va != vb:
                sample = make_sample(context, {}, {})
                sample["values"] = f"{field} A={va} B={vb}"
                self.findings.add(2, "dispatch_args", f"dispatch {field}", f"{field} {va}->{vb}",
                                  f"{field} A={va} B={vb}", context, sample, confidence=confidence,
                                  class_name="dispatch-args",
                                  subject_name=f"dispatch argument {field}")
        if args_a.get("push_constants") != args_b.get("push_constants"):
            sample = make_sample(context, {}, {})
            sample["values"] = f"push_constants A={args_a.get('push_constants')} B={args_b.get('push_constants')}"
            self.findings.add(3, "dispatch_args", "dispatch push constants", "push constants",
                              f"push_constants A={args_a.get('push_constants')} "
                              f"B={args_b.get('push_constants')}", context, sample,
                              confidence=confidence, class_name="dispatch-args",
                              subject_name="dispatch push constants")
        self.compare_dispatch_buffers(launch_a, launch_b, context)
        self.compare_dispatch_outputs(launch_a, launch_b, context)
        self.compare_sampled_lists(self.cap_a.sampled_by_dispatch.get(da, []),
                                   self.cap_b.sampled_by_dispatch.get(db, []),
                                   context, None, None)

    def compare_dispatch_buffers(self, launch_a, launch_b, context):
        states_a = self.cap_a.dispatch_states.get(launch_a["dispatch"], {})
        states_b = self.cap_b.dispatch_states.get(launch_b["dispatch"], {})
        for key in sorted(set(states_a) | set(states_b), key=lambda item: (item[0], item[1], item[2])):
            ctype, stage, slot = key
            if ctype in ("uniform", "storage") and stage != "compute":
                continue
            state_a, state_b = states_a.get(key), states_b.get(key)
            subject = f"{stage + ' ' if stage else ''}{ctype} slot {slot}".strip()
            if state_a is None or state_b is None:
                missing_side = self.label_b if state_a is not None else self.label_a
                missing_cap = self.cap_b if state_a is not None else self.cap_a
                reason = "missing entry"
                if missing_cap.truncated:
                    reason = "truncated capture (buffer missing)"
                elif not missing_cap.buffers_recorded:
                    reason = "buffers not captured"
                self.not_captured.add(missing_side, f"{ctype} buffer", reason, subject,
                                      self.buffer_sample(context, state_a or {}, state_b or {}))
                continue
            self.compare_buffer_states(state_a, state_b, context, "")

    def compare_dispatch_outputs(self, launch_a, launch_b, context):
        list_a = self.cap_a.dispatch_outputs.get(launch_a["dispatch"], [])
        list_b = self.cap_b.dispatch_outputs.get(launch_b["dispatch"], [])
        map_a = {as_int(e.get("slot"), 0): e for e in list_a}
        map_b = {as_int(e.get("slot"), 0): e for e in list_b}
        for slot in sorted(set(map_a) | set(map_b)):
            entry_a, entry_b = map_a.get(slot), map_b.get(slot)
            subject = f"dispatch {launch_a['dispatch']}/{launch_b['dispatch']} output slot {slot}"
            if entry_a is None or entry_b is None:
                missing_side = self.label_b if entry_a is not None else self.label_a
                missing_cap = self.cap_b if entry_a is not None else self.cap_a
                reason = "missing entry"
                if missing_cap.truncated:
                    reason = "truncated capture (dispatch output missing)"
                self.not_captured.add(missing_side, "dispatch_output", reason, subject,
                                      make_sample(context, entry_a or {}, entry_b or {}))
                continue
            self.compare_image("dispatch_output", subject, entry_a, entry_b, context)

    def compare_present(self):
        if self.pass_filter is not None or self.draw_filter is not None or self.key_filter:
            return
        list_a, list_b = self.cap_a.present_entries, self.cap_b.present_entries
        if not list_a and not list_b:
            return
        for index in range(max(len(list_a), len(list_b))):
            entry_a = list_a[index] if index < len(list_a) else None
            entry_b = list_b[index] if index < len(list_b) else None
            context = {"a_pass": None, "b_pass": None, "a_key": "", "b_key": "",
                       "confidence": "strong"}
            if entry_a is None or entry_b is None:
                missing_side = self.label_b if entry_a is not None else self.label_a
                missing_cap = self.cap_b if entry_a is not None else self.cap_a
                reason = "missing entry"
                if missing_cap.truncated:
                    reason = "truncated capture (present missing)"
                self.not_captured.add(missing_side, "present", reason, "present image",
                                      make_sample(context, entry_a or {}, entry_b or {}))
                continue
            self.compare_image("present", "present image", entry_a, entry_b, context)

    @property
    def suspect_side(self):
        if self.label_a == "emulated":
            return "a"
        return "b" if self.label_b == "emulated" else None

    def run(self):
        groups_a = build_pass_groups(self.cap_a)
        groups_b = build_pass_groups(self.cap_b)
        pass_pairs, pass_only_a, pass_only_b = align_pass_groups(groups_a, groups_b)
        coverage = {
            "passes": {"a": len(groups_a), "b": len(groups_b), "matched": len(pass_pairs),
                       "unmatched_a": len(pass_only_a), "unmatched_b": len(pass_only_b)},
            "draws": {"a": len(self.cap_a.draws), "b": len(self.cap_b.draws), "matched": 0,
                      "unmatched_a": 0, "unmatched_b": 0},
            "dispatches": {"a": len(self.cap_a.launches), "b": len(self.cap_b.launches),
                           "matched": 0, "unmatched_a": 0, "unmatched_b": 0},
        }
        for group_a, group_b, _ in pass_pairs:
            pairs, only_a, only_b = align_draws(group_a["draws"], group_b["draws"])
            coverage["draws"]["matched"] += len(pairs)
            coverage["draws"]["unmatched_a"] += len(only_a)
            coverage["draws"]["unmatched_b"] += len(only_b)
            for draw_a, draw_b in pairs:
                self.compare_draw(draw_a, draw_b)
            self.compare_pass_images(group_a, group_b, pairs)
        for group in pass_only_a:
            coverage["draws"]["unmatched_a"] += len(group["draws"])
        for group in pass_only_b:
            coverage["draws"]["unmatched_b"] += len(group["draws"])
        launches_a = [self.cap_a.launches[i] for i in sorted(self.cap_a.launches)]
        launches_b = [self.cap_b.launches[i] for i in sorted(self.cap_b.launches)]
        dispatch_pairs, dispatch_only_a, dispatch_only_b = align_dispatches(launches_a, launches_b)
        coverage["dispatches"]["matched"] = len(dispatch_pairs)
        coverage["dispatches"]["unmatched_a"] = len(dispatch_only_a)
        coverage["dispatches"]["unmatched_b"] = len(dispatch_only_b)
        for launch_a, launch_b in dispatch_pairs:
            self.compare_dispatch(launch_a, launch_b)
        self.compare_present()
        return {
            "coverage": coverage,
            "matches": {"draws": self.matches_draws,
                        "dispatches": [{"a": a["dispatch"], "b": b["dispatch"],
                                        "key": next(iter(a["key_tuple"]), ""),
                                        "grid": list(a["grid"])}
                                       for a, b in dispatch_pairs]},
            "findings": self.findings.sorted(self.suspect_side),
            "not_captured": self.not_captured.to_list(),
            "warnings": self.warnings,
        }


def detect_role(cap):
    return "NVN" if cap.vtx_hle else "emulated"


def compare_paths(path_a, path_b, show_all=False, pass_filter=None, key_filter=None,
                  draw_filter=None):
    cap_a = Capture(path_a)
    cap_b = Capture(path_b)
    role_a, role_b = detect_role(cap_a), detect_role(cap_b)
    if role_a != role_b:
        label_a, label_b = role_a, role_b
        if role_a == "NVN" and role_b == "emulated":
            argument_order = "swapped"
        else:
            argument_order = "expected"
    else:
        label_a, label_b = "A", "B"
        argument_order = "same-path" if Path(path_a).resolve() == Path(path_b).resolve() else "same-kind"
    catalog = load_catalog()
    comparator = Comparator(cap_a, cap_b, label_a, label_b, show_all=show_all,
                            pass_filter=pass_filter, key_filter=key_filter,
                            draw_filter=draw_filter, catalog=catalog)
    compared = comparator.run()
    conditions_a = cap_a.conditions()
    conditions_b = cap_b.conditions()
    recorded = bool(conditions_a or conditions_b)
    differences = []
    if recorded:
        for field in sorted(set(conditions_a) | set(conditions_b)):
            if conditions_a.get(field) != conditions_b.get(field):
                differences.append({"field": field, "a": conditions_a.get(field),
                                    "b": conditions_b.get(field)})
    report = {
        "argument_order": argument_order,
        "sides": [
            {"label": label_a, "role": role_a, "path": str(Path(path_a).resolve()),
             "vtx_hle": cap_a.vtx_hle, "truncated": cap_a.truncated,
             "aborted": cap_a.aborted, "complete": cap_a.complete,
             "frame": cap_a.frame.get("frame"), "seconds": cap_a.frame.get("seconds"),
             "draws": len(cap_a.draws), "dispatches": len(cap_a.launches),
             "images": (cap_a.summary or {}).get("images"),
             "bytes": (cap_a.summary or {}).get("bytes"),
             "present_paths": cap_a.present_paths(), "conditions": conditions_a},
            {"label": label_b, "role": role_b, "path": str(Path(path_b).resolve()),
             "vtx_hle": cap_b.vtx_hle, "truncated": cap_b.truncated,
             "aborted": cap_b.aborted, "complete": cap_b.complete,
             "frame": cap_b.frame.get("frame"), "seconds": cap_b.frame.get("seconds"),
             "draws": len(cap_b.draws), "dispatches": len(cap_b.launches),
             "images": (cap_b.summary or {}).get("images"),
             "bytes": (cap_b.summary or {}).get("bytes"),
             "present_paths": cap_b.present_paths(), "conditions": conditions_b},
        ],
        "conditions": {"recorded": recorded, "a": conditions_a, "b": conditions_b,
                       "differences": differences},
        "coverage": compared["coverage"],
        "matches": compared["matches"],
        "findings": compared["findings"],
        "not_captured": compared["not_captured"],
        "warnings": compared["warnings"],
    }
    report["_catalog"] = catalog
    return report


def fmt_float_list(values):
    if not values:
        return "-"
    out = []
    for value in values:
        if value is None:
            out.append("-")
            continue
        try:
            out.append(f"{float(value):.4g}")
        except (TypeError, ValueError):
            out.append(str(value))
    return "[" + ", ".join(out) + "]"


def fmt_values(mapping):
    bits = []
    for key in ("format", "width", "height", "depth", "level", "layer", "hash", "size",
                "bound_size", "tic", "skipped"):
        value = mapping.get(key)
        if value is not None:
            bits.append(f"{key}={value}")
    for key in ("min", "max", "mean", "nan", "inf"):
        value = mapping.get(key)
        if value is not None:
            bits.append(f"{key}={fmt_float_list(value) if key != 'nan' and key != 'inf' else value}")
    return " ".join(bits) if bits else "-"


def format_sample_lines(sample, label_a, label_b, catalog, indent="    "):
    lines = []
    keys = sample.get("keys")
    key_text = ""
    if keys:
        key_text = " keys " + " ".join(format_key(k, catalog) for k in keys)
    a_ident = "A"
    b_ident = "B"
    if sample.get("a_draw") is not None or sample.get("b_draw") is not None:
        a_ident = f"A draw {sample.get('a_draw')}"
        b_ident = f"B draw {sample.get('b_draw')}"
        if sample.get("a_dispatch") is not None or sample.get("b_dispatch") is not None:
            pass
    elif sample.get("a_dispatch") is not None or sample.get("b_dispatch") is not None:
        a_ident = f"A dispatch {sample.get('a_dispatch')}"
        b_ident = f"B dispatch {sample.get('b_dispatch')}"
    elif sample.get("a_pass") is not None or sample.get("b_pass") is not None:
        a_ident = f"A pass {sample.get('a_pass')}"
        b_ident = f"B pass {sample.get('b_pass')}"
    pass_bits = []
    if sample.get("a_pass") is not None or sample.get("b_pass") is not None:
        pass_bits.append(f"passes A={sample.get('a_pass')} B={sample.get('b_pass')}")
    if sample.get("a_dispatch") is not None or sample.get("b_dispatch") is not None:
        pass_bits.append(f"dispatches A={sample.get('a_dispatch')} B={sample.get('b_dispatch')}")
    confidence = sample.get("confidence")
    line = f"{indent}{label_a} {a_ident} / {label_b} {b_ident}"
    if pass_bits:
        line += " " + " ".join(pass_bits)
    if key_text:
        line += key_text
    if confidence:
        line += f" [{confidence}]"
    lines.append(line)
    lines.append(f"{indent}  {label_a}: {fmt_values(sample.get('a') or {})} file={sample.get('a_file') or '-'}")
    lines.append(f"{indent}  {label_b}: {fmt_values(sample.get('b') or {})} file={sample.get('b_file') or '-'}")
    if sample.get("values"):
        lines.append(f"{indent}  values: {sample.get('values')}")
    for region in (sample.get("regions") or [])[:2]:

        z = []
        if region.get("zero_a"):
            z.append(f"zero on {label_a}")
        if region.get("zero_b"):
            z.append(f"zero on {label_b}")
        lines.append(
            f"{indent}  region 0x{region['start']:x}-0x{region['end']:x} "
            f"({region['bytes']} bytes, {region['rows']} rows, "
            f"nonzero A={region['nonzero_a']} B={region['nonzero_b']}"
            + (", " + ", ".join(z) if z else "") + ")")
        for row in (region.get("samples") or [])[:2]:
            a_f = ", ".join(f"{v:.6g}" for v in row.get("a_float", []))
            b_f = ", ".join(f"{v:.6g}" for v in row.get("b_float", []))
            lines.append(f"{indent}    0x{row['offset']:x} {label_a}: {row['a_hex']} [{a_f}]")
            lines.append(f"{indent}    0x{row['offset']:x} {label_b}: {row['b_hex']} [{b_f}]")
    return lines


def format_report(report, limit=10, json_output=False):
    catalog = report.get("_catalog") or {}
    sides = report["sides"]
    side_a, side_b = sides[0], sides[1]
    label_a, label_b = side_a["label"], side_b["label"]
    lines = []
    for side in sides:
        state = []
        if side["truncated"]:
            state.append("TRUNCATED")
        if side["aborted"]:
            state.append("ABORTED")
        if not side.get("complete"):
            state.append("NO SUMMARY (capture did not finish)")
        role = side["role"]
        lines.append(
            f"side {side['label']} ({role}{', vtx_hle' if side['vtx_hle'] else ''}): {side['path']} "
            f"frame={side.get('frame')} seconds={side.get('seconds')} "
            f"draws={side.get('draws')} dispatches={side.get('dispatches')} "
            f"images={side.get('images')} bytes={side.get('bytes')}"
            + (f" [{' '.join(state)}]" if state else ""))
    if report.get("argument_order") == "swapped":
        lines.append(f"argument order: swapped (expected emulated then NVN; detected "
                     f"A={label_a}, B={label_b})")
    elif report.get("argument_order") == "expected":
        lines.append(f"side detection: A={label_a}, B={label_b} (expected emulated then NVN)")
    else:
        lines.append(f"side detection: both are {side_a['role']}; labelled A (first) and B (second)")
    lines.append("conditions: " + (
        f"A={report['conditions']['a']} B={report['conditions']['b']}"
        if report["conditions"]["recorded"] and not report["conditions"]["differences"]
        else "differences present" if report["conditions"]["recorded"]
        else "not recorded in either manifest (scene and time of day must be checked by eye)"))
    for diff in report["conditions"]["differences"]:
        lines.append(f"  condition {diff['field']}: A={diff['a']!r} B={diff['b']!r}")
    for side in sides:
        paths = side.get("present_paths") or []
        if paths:
            lines.append(f"present images {side['label']}: " + ", ".join(
                str(Path(side["path"]) / path) if not os.path.isabs(str(path)) else str(path)
                for path in paths))
    for warning in report.get("warnings") or []:
        lines.append(f"warning: {warning}")
    coverage = report["coverage"]
    lines.append(
        "coverage: draws A={a} B={b} matched={matched} unmatched A={unmatched_a} B={unmatched_b}; "
        "dispatches A={da} B={db} matched={dm} unmatched A={duma} B={dumb}; "
        "passes A={pa} B={pb} matched={pm} unmatched A={puma} B={pumb}".format(
            a=coverage["draws"]["a"], b=coverage["draws"]["b"],
            matched=coverage["draws"]["matched"],
            unmatched_a=coverage["draws"]["unmatched_a"],
            unmatched_b=coverage["draws"]["unmatched_b"],
            da=coverage["dispatches"]["a"], db=coverage["dispatches"]["b"],
            dm=coverage["dispatches"]["matched"],
            duma=coverage["dispatches"]["unmatched_a"],
            dumb=coverage["dispatches"]["unmatched_b"],
            pa=coverage["passes"]["a"], pb=coverage["passes"]["b"],
            pm=coverage["passes"]["matched"],
            puma=coverage["passes"]["unmatched_a"], pumb=coverage["passes"]["unmatched_b"]))
    matches = report["matches"]["draws"]
    if matches:
        conf = Counter(m["confidence"] for m in matches)
        lines.append(f"draw matches confidence: strong={conf['strong']} medium={conf['medium']} "
                     f"weak={conf['weak']}")
    nc = report.get("not_captured") or []
    if nc:
        total = sum(entry["count"] for entry in nc)
        lines.append(f"not captured (missing data, not differences): {total} entries")
        for entry in nc[:10]:
            samples = entry.get("samples") or []
            first = samples[0] if samples else {}
            ident = ""
            if first.get("a_draw") is not None or first.get("b_draw") is not None:
                ident = f" (A draw {first.get('a_draw')} / B draw {first.get('b_draw')})"
            lines.append(f"  {entry['side']} {entry['kind']} x{entry['count']}: "
                         f"{entry['subject']} — {entry['reason']}{ident}")
        if len(nc) > 10:
            lines.append(f"  ... {len(nc) - 10} more not-captured groups (see --json)")
    findings = report.get("findings") or []
    if report.get("show_all"):
        shown = findings
    else:
        shown = [f for f in findings if f["strength"] <= 3]
    lines.append(f"findings: {len(shown)} shown of {len(findings)} (use --all to include "
                 "small numeric differences)")
    if len({side["label"] for side in report["sides"]} & {"emulated", "NVN"}) == 2:
        lines.append("order: within each strength, missing or broken on emulated first; "
                     "missing on NVN only comes after")
    for index, finding in enumerate(shown[:limit], 1):
        conf = Counter(finding.get("confidence") or {})
        conf_text = ", ".join(f"{k} {conf[k]}" for k in ("strong", "medium", "weak") if conf[k])
        key_text = ""
        if finding.get("keys"):
            key_text = " keys " + " ".join(format_key(k, catalog) for k in finding["keys"][:4])
            if len(finding["keys"]) > 4:
                key_text += f" (+{len(finding['keys']) - 4} more)"
        lines.append(f"{index}. [{finding.get('class') or finding['detail_key']}] "
                     f"x{finding['count']} {finding['subject']} — {finding['detail']}"
                     f" [{conf_text}]" + key_text)
        samples = finding.get("samples") or []
        for sample in samples[:1]:
            lines.extend(format_sample_lines(sample, label_a, label_b, catalog))
        more = finding["count"] - min(len(samples), 1)
        if more > 0:
            pairs = [f"A {s.get('a_draw')}/B {s.get('b_draw')}" for s in samples[1:5]
                     if s.get("a_draw") is not None or s.get("b_draw") is not None]
            suffix = f" (e.g. {', '.join(pairs)})" if pairs else ""
            lines.append(f"    ... {more} more matches in this group{suffix}")
    if len(shown) > limit:
        lines.append(f"... {len(shown) - limit} more findings (raise --limit or use --json)")
    if not json_output:
        return "\n".join(lines)
    return "\n".join(lines)


def jsonable(report):
    data = dict(report)
    data.pop("_catalog", None)
    data["show_all"] = bool(report.get("show_all"))
    return data


def build_arg_parser():
    parser = argparse.ArgumentParser(
        description="Compare an emulated-GPU frame capture with an NVN (VTX-HLE) capture, "
                    "draw by draw, and rank input differences.")
    parser.add_argument("emulated", help="capture directory (or first capture)")
    parser.add_argument("nvn", help="capture directory (or second capture)")
    parser.add_argument("--pass", dest="pass_filter", type=int, default=None,
                        help="only compare this pass")
    parser.add_argument("--key", dest="key_filter", default=None,
                        help="only compare draws/dispatches with this native program key")
    parser.add_argument("--draw", dest="draw_filter", type=int, default=None,
                        help="only compare this draw (either side's draw number)")
    parser.add_argument("--all", dest="show_all", action="store_true",
                        help="include small numeric differences")
    parser.add_argument("--json", dest="json_path", default=None,
                        help="write the full report as JSON")
    parser.add_argument("--limit", type=int, default=10,
                        help="maximum number of top findings to print (default 10)")
    return parser


def main(argv=None):
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    try:
        report = compare_paths(args.emulated, args.nvn, show_all=args.show_all,
                               pass_filter=args.pass_filter, key_filter=args.key_filter,
                               draw_filter=args.draw_filter)
    except (OSError, RuntimeError, ValueError) as exc:
        print(f"frame_compare: {exc}", file=sys.stderr)
        return 1
    report["show_all"] = bool(args.show_all)
    if args.json_path:
        try:
            Path(args.json_path).write_text(json.dumps(jsonable(report), indent=2) + "\n",
                                            encoding="utf-8")
        except OSError as exc:
            print(f"frame_compare: cannot write {args.json_path}: {exc}", file=sys.stderr)
            return 1
    print(format_report(report, limit=args.limit))
    return 0


if __name__ == "__main__":
    sys.exit(main())
