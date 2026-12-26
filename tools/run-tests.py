#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Run the Catch2 test binary in parallel shards and fail if any shard fails."""
import argparse, concurrent.futures, os, shlex, shutil, signal, subprocess, sys, tempfile, time
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

try:
    import resource
except ImportError:
    resource = None

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BINARY = ROOT / "build" / "bin" / "tests"
RUNNING = []

def no_core():
    if resource is not None:
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

def kill_group(proc):
    for attempt in (lambda: os.killpg(os.getpgid(proc.pid), signal.SIGKILL), proc.kill):
        try:
            attempt()
            return
        except OSError:
            pass

def summarize(root):
    if root is None: return 0, 0, 0, [], []
    overall = root.find("OverallResultsCases")
    count = lambda key: int(overall.get(key, "0")) if overall is not None else 0
    cases = root.findall("TestCase")
    names = [c.get("name", "<unnamed>") for c in cases
             if (r := c.find("OverallResult")) is None or r.get("success") != "true"]
    return count("successes"), count("failures"), count("skips"), [c.get("name") for c in cases], names

def selected_tests(binary, specs):
    cmd = [str(binary), *specs, "--list-tests", "--reporter", "xml"]
    try:
        result = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=120)
        if result.returncode != 0: raise RuntimeError(f"exit {result.returncode}")
        return [c.findtext("Name") for c in ET.fromstring(result.stdout).findall("TestCase")]
    except (OSError, subprocess.TimeoutExpired, RuntimeError, ET.ParseError) as error:
        sys.stderr.write(f"error: cannot list tests: {error}\n")
        sys.exit(2)

def memory_wrapper(memory_gib):
    if sys.platform != "linux" or shutil.which("systemd-run") is None:
        return None
    def flags(limit):
        return ["systemd-run", "--user", "--scope", "--quiet", "--collect",
                "-p", f"MemoryMax={limit}G", "-p", "MemorySwapMax=0"]
    try:
        ok = not subprocess.run(flags(1) + ["true"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL, timeout=10).returncode
    except (OSError, subprocess.TimeoutExpired): ok = False
    return flags(f"{memory_gib:G}") if ok else None

def mem_available():
    try:
        lines = Path("/proc/meminfo").read_text(errors="replace").splitlines()
        return next(int(x.split()[1]) * 1024 for x in lines if x.startswith("MemAvailable:"))
    except (OSError, ValueError, IndexError, StopIteration): return None

def run_part(args, index, tmp, wrapper):
    xml_path, log_path = Path(tmp) / f"part-{index}.xml", Path(tmp) / f"part-{index}.log"
    cmd = [*(wrapper or []), str(args.binary), *args.specs, "--shard-count", str(args.parts),
           "--shard-index", str(index), "--order", "decl", "--allow-running-no-tests",
           "--reporter", "console", "--reporter", f"xml::out={xml_path}"]
    extra = {"start_new_session": True, "preexec_fn": no_core} if os.name == "posix" else {}
    start, rc, timed_out = time.monotonic(), None, False
    with open(log_path, "wb") as log:
        proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, **extra)
        RUNNING.append(proc)
        try:
            rc = proc.wait(timeout=args.timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            kill_group(proc)
            proc.wait()
        finally:
            RUNNING.remove(proc)
    root = None
    if xml_path.exists():
        try:
            root = ET.parse(xml_path).getroot()
        except (ET.ParseError, OSError):
            pass
    passed, failed, skipped, cases, names = summarize(root)
    return dict(index=index, ok=rc == 0 and not timed_out and root is not None, rc=rc,
                timed_out=timed_out, passed=passed, failed=failed, skipped=skipped, cases=cases,
                xml_ok=root is not None, seconds=time.monotonic() - start,
                log=str(log_path), failed_names=names)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", default=str(DEFAULT_BINARY))
    parser.add_argument("--parts", type=int, default=4)
    parser.add_argument("--part", type=int, default=None)
    parser.add_argument("--memory-gib", type=float, default=3)
    parser.add_argument("--timeout", type=float, default=300)
    parser.add_argument("specs", nargs="*")
    args = parser.parse_args()
    args.binary = Path(args.binary).resolve()
    if args.parts < 1: parser.error("--parts must be at least 1")
    if args.part is not None and not 0 <= args.part < args.parts: parser.error(f"--part must be in 0..{args.parts - 1}")
    if not args.binary.is_file() or not os.access(args.binary, os.X_OK): parser.error(f"missing test binary: {args.binary}")
    selected = selected_tests(args.binary, args.specs)
    if not selected:
        print(f"error: 0 tests selected by {' '.join(args.specs) or 'all tests'}")
        return 1
    indexes = [args.part] if args.part is not None else list(range(args.parts))
    wrapper = memory_wrapper(args.memory_gib)
    if wrapper is None: print(f"memory cap off: systemd-run user scope unavailable or unsupported on {sys.platform}")
    workers = len(indexes)
    available, per_part = mem_available(), int(args.memory_gib * 1024 ** 3)
    if available is not None and per_part > 0 and (allowed := max(1, available // per_part)) < workers:
        print(f"lowering concurrency to {allowed}: {available // 1024 ** 2} MiB available, "
              f"{args.memory_gib:g} GiB per part")
        workers = allowed
    tmp = tempfile.mkdtemp(prefix="eglantine-tests-")
    start, results = time.monotonic(), {}
    try:
        with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
            futures = [pool.submit(run_part, args, i, tmp, wrapper) for i in indexes]
            try:
                for future in concurrent.futures.as_completed(futures):
                    result = future.result()
                    results[result["index"]] = result
                    print(f"part {result['index']}: {'ok' if result['ok'] else 'FAILED'} "
                          f"passed={result['passed']} failed={result['failed']} skipped={result['skipped']} "
                          f"{result['seconds']:.1f}s", flush=True)
            except KeyboardInterrupt:
                pool.shutdown(wait=False, cancel_futures=True)
                for proc in list(RUNNING):
                    kill_group(proc)
                raise
    except KeyboardInterrupt:
        print(f"\ninterrupted; killed running parts; logs kept in {tmp}")
        return 1
    ordered = [results[i] for i in sorted(results)]
    passed, failed, skipped = (sum(r[k] for r in ordered) for k in ("passed", "failed", "skipped"))
    listed, ran = Counter(selected), Counter(name for r in ordered for name in r["cases"])
    missed, extra = list((listed - ran).elements()), list((ran - listed).elements())
    mismatched = args.part is None and bool(missed or extra)
    if mismatched:
        print(f"coverage mismatch: selected {len(selected)} tests, {len(missed)} did not run, "
              f"{len(extra)} ran more than once or were not listed")
        for label, names in (("did not run", missed), ("extra", extra)):
            for name in names[:10]: print(f"  {label}: {name}")
    failed_parts = [r for r in ordered if not r["ok"]]
    print(f"total: passed={passed} failed={failed} skipped={skipped} "
          f"parts={len(ordered)} wall={time.monotonic() - start:.1f}s")
    if not failed_parts and not mismatched:
        shutil.rmtree(tmp, ignore_errors=True)
        return 0
    print(f"logs kept in {tmp}")
    for r in failed_parts:
        why = f"timed out after {args.timeout:g}s" if r["timed_out"] else f"exit code {r['rc']}"
        out = [f"\npart {r['index']} failed:", "  " + why]
        if r["failed_names"]: out.append("  failed tests: " + ", ".join(r["failed_names"]))
        if not r["xml_ok"]: out.append("  xml report missing or unparsable")
        try: lines = Path(r["log"]).read_text(errors="replace").splitlines()
        except OSError: lines = []
        out.append(f"  last 40 lines of log ({r['log']}):")
        out.extend("    " + line for line in lines[-40:])
        rerun = shlex.join([sys.executable, "-I", str(Path(__file__).resolve()),
                            "--binary", str(args.binary), "--parts", str(args.parts),
                            "--part", str(r["index"]), "--memory-gib", f"{args.memory_gib:g}",
                            "--timeout", f"{args.timeout:g}", *args.specs])
        out += [f"  log: {r['log']}", f"  rerun: {rerun}"]
        print("\n".join(out))
    return 1

if __name__ == "__main__":
    sys.exit(main())
