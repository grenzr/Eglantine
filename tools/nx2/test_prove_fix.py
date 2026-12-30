#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import json
import os
from pathlib import Path
import sys
import tempfile
import contextlib
import io
import shutil
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prove_fix

MACHINE = {"gpu": "A", "driver": "1", "os": "L", "cpu": "C"}


class ShaderCacheSeedTest(unittest.TestCase):
    def test_sides_start_with_independent_copies(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source"
            source.mkdir()
            (source / "cache.bin").write_bytes(b"warm")
            prove_fix.seed_shader_caches(root / "caches", source, shutil.copytree)
            broken = root / "caches/broken/eglantine/shader/cache.bin"
            fixed = root / "caches/fixed/eglantine/shader/cache.bin"
            self.assertEqual(broken.read_bytes(), b"warm")
            self.assertEqual(fixed.read_bytes(), b"warm")
            broken.write_bytes(b"changed")
            self.assertEqual(fixed.read_bytes(), b"warm")
            self.assertEqual((source / "cache.bin").read_bytes(), b"warm")


class ScarletNxProfileSeedTest(unittest.TestCase):
    def test_trials_have_independent_profiles(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "profile.txt"
            source.write_text("seed\n", encoding="utf-8")
            for side in ("broken", "fixed"):
                prove_fix.seed_scarletnx_profile(root / side, source, "0400486024DEC000")
            relative = "eglantine/scarletnx-sail/aot-profile-v2-0400486024dec000.txt"
            (root / "broken" / relative).write_text("changed\n", encoding="utf-8")
            self.assertEqual((root / "fixed" / relative).read_text(encoding="utf-8"), "seed\n")
            self.assertEqual(source.read_text(encoding="utf-8"), "seed\n")


def runs(broken, fixed, /, **changes):
    result = []
    for side, outcomes in (("broken", broken), ("fixed", fixed)):
        for outcome in outcomes:
            run = prove_fix.new_run(side, {"binary": side, "settings": None})
            run.update(valid=outcome is not None, bug=bool(outcome), fps=60.0, machine=MACHINE,
                       worst={"dark": 0.0, "stripes": 0.0, "flicker": 0.0})
            run.update(changes.get(side, {}))
            result.append(run)
    return result


def verdict(*args, **changes):
    return prove_fix.decide(runs(*args, **changes))[0]


class VerdictTest(unittest.TestCase):
    def test_three_against_none_is_proof(self):
        self.assertEqual(verdict([1, 1, 1], [0, 0, 0]), "proven")

    def test_a_bug_nobody_saw_proves_nothing(self):
        self.assertEqual(verdict([0, 0, 0], [0, 0, 0]), "not reproduced")

    def test_one_failure_with_the_fix_refutes_it(self):
        self.assertEqual(verdict([1, 1, 1], [0, 0, 1]), "refuted")

    def test_too_few_or_intermittent_runs_are_inconclusive(self):
        self.assertEqual(verdict([1, 1], [0, 0]), "inconclusive")
        state, reason = prove_fix.decide(runs([1, 0, 0], [0, 0, 0]))
        self.assertEqual(state, "inconclusive")
        self.assertRegex(reason, r"use about \d+ runs")

    def test_a_fixed_run_that_failed_is_not_a_clean_run(self):
        self.assertEqual(verdict([1, 1, 1, 1], [0, 0, 0, None]), "inconclusive")
        self.assertEqual(verdict([1, 1, 1], [None, None, None]), "inconclusive")

    def test_sides_must_differ_and_stay_the_same_throughout(self):
        same = {"identity": {"binary": "x", "settings": None}}
        self.assertEqual(verdict([1, 1, 1], [0, 0, 0], broken=same, fixed=same), "inconclusive")
        mixed = runs([1, 1, 1], [0, 0, 0])
        mixed[1]["identity"] = {"binary": "other", "settings": None}
        self.assertEqual(prove_fix.decide(mixed)[0], "inconclusive")

    def test_machines_are_not_mixed(self):
        self.assertEqual(verdict([1, 1, 1], [0, 0, 0], fixed={"machine": {"gpu": "B"}}), "inconclusive")

    def test_the_fix_must_not_trade_one_bug_for_another(self):
        detector = {"metric": "stripes", "above": 0.1}
        found = prove_fix.side_effects(detector, runs(
            [1, 1, 1], [0, 0, 0], fixed={"worst": {"dark": 0.9, "stripes": 0, "flicker": 0}, "fps": 40.0}))
        self.assertEqual(len(found), 2)
        self.assertEqual(prove_fix.side_effects(detector, runs([1, 1, 1], [0, 0, 0])), [])


class FutileTest(unittest.TestCase):
    def test_a_scene_that_is_never_reached_stops_at_once(self):
        self.assertIn("never reached", prove_fix.futile(runs([None], []), 12))

    def test_one_lost_run_does_not_stop_a_working_setup(self):
        self.assertIsNone(prove_fix.futile(runs([1, None], [0]), 3))

    def test_a_silent_broken_side_stops_halfway(self):
        self.assertIsNone(prove_fix.futile(runs([0, 0], [0, 0]), 12))
        self.assertIn("better trigger", prove_fix.futile(runs([0] * 6, [0] * 6), 12))

    def test_a_refuted_fix_stops(self):
        self.assertIn("already happened", prove_fix.futile(runs([1], [1]), 12))


class ConfigTest(unittest.TestCase):
    def test_a_proof_cannot_set_debug_knobs(self):
        import benchmark
        benchmark.validate_variant({"gpu": "emulated", "ini": {"Debugging": {"debug_knobs": 0}}})
        with self.assertRaises(ValueError):
            benchmark.validate_variant({"gpu": "emulated", "ini": {"Debugging": {"debug_knobs": 10}}})

    def test_left_over_debug_knobs_are_seen(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "qt-config.ini"
            path.write_text("[Debugging]\ndebug_knobs\\default=false\ndebug_knobs=10\n")
            self.assertEqual(prove_fix.knobs_in(path), 10)
        self.assertEqual(prove_fix.knobs_in(None), 0)


class JudgeTest(unittest.TestCase):
    def test_frames_sets_how_many_must_show_the_bug(self):
        frames = [{"stripes": value} for value in (0.4, 0.0, 0.3, 0.0)]
        self.assertTrue(prove_fix.judge({"metric": "stripes", "above": 0.1, "frames": 2}, frames, 60)[0])
        self.assertFalse(prove_fix.judge({"metric": "stripes", "above": 0.1, "frames": 3}, frames, 60)[0])

    def test_no_frames_is_an_error_not_a_pass(self):
        with self.assertRaises(ValueError):
            prove_fix.judge({"metric": "stripes", "above": 0.1}, [], 60)
        with self.assertRaises(ValueError):
            prove_fix.judge({"metric": "flicker", "above": 0.1}, [{"flicker": 0}] * 2, 60)

    def test_one_cut_is_not_a_repeated_jump(self):
        detector = {"metric": "jump", "above": 0.01, "frames": 4}
        self.assertFalse(prove_fix.judge(detector, [{"jump": 0.2}] + [{"jump": 0}] * 20, 60)[0])
        self.assertTrue(prove_fix.judge(detector, [{"jump": 0.02}] * 4 + [{"jump": 0}] * 20, 60)[0])

    def test_frame_rate(self):
        self.assertTrue(prove_fix.judge({"metric": "fps", "below": 50}, [], 30)[0])
        self.assertFalse(prove_fix.judge({"metric": "fps", "below": 50}, [], 59)[0])

    def test_boot_time_requires_a_reached_scene(self):
        detector = {"metric": "boot_seconds", "above": 300}
        self.assertTrue(prove_fix.judge(detector, [], None, 301)[0])
        self.assertFalse(prove_fix.judge(detector, [], None, 299)[0])
        with self.assertRaises(ValueError):
            prove_fix.judge(detector, [], None)


class RateTest(unittest.TestCase):
    def rate(self, readings, stall=False):
        class Client:
            @staticmethod
            def call(method, _params, _timeout):
                if method == "status":
                    return {"fps": readings.pop(0)}
                raise prove_fix.EmulatorError("frozen")

        def replay(_client, _steps, _timeout):
            if stall:
                raise prove_fix.EmulatorError("160 of 176 frames were presented")

        with contextlib.redirect_stdout(io.StringIO()):
            return prove_fix.watch_rate(replay, Client, [{"frames": 120}] * 4, 30, Path("unused"))

    def test_a_freeze_during_input_is_measured_not_lost(self):
        self.assertEqual(self.rate([60, 1, 0.5], stall=True), 1)

    def test_one_slow_sample_is_not_a_freeze(self):
        self.assertEqual(self.rate([60, 5, 60, 60]), 60)


class ProofFileTest(unittest.TestCase):
    def load(self, **changes):
        proof = {"bug": "stripes", "case": {}, "detector": {"metric": "stripes", "above": 0.1},
                 "sides": {"broken": {}, "fixed": {}}, **changes}
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "proof.json"
            path.write_text(json.dumps(proof))
            return prove_fix.load_proof(path)

    def test_valid(self):
        self.assertEqual(self.load()["bug"], "stripes")

    def test_rejected(self):
        for change in ({"bug": " "}, {"sides": {"fixed": {}}}, {"detector": {"metric": "log"}},
                       {"detector": {"metric": "stripes"}}, {"detector": {"metric": "stripes", "below": 1}},
                       {"detector": {"metric": "difference", "above": 0.1}}):
            with self.subTest(change), self.assertRaises(ValueError):
                self.load(**change)

    def test_shipped_proofs_load(self):
        import benchmark
        for path in (Path(__file__).resolve().parent / "proofs").glob("*.json"):
            proof = prove_fix.load_proof(path, need_reference=False)
            benchmark.validate_case(proof["case"])


class MachineTest(unittest.TestCase):
    def test_from_log(self):
        log = "x: Report: Driver: NVIDIA 620.85\nx: Report: Device: GeForce\nInit: Host CPU: AMD Ryzen  | AVX\n"
        machine = prove_fix.machine_of(log)
        self.assertEqual((machine["gpu"], machine["driver"], machine["cpu"]), ("GeForce", "NVIDIA 620.85", "AMD Ryzen"))



class ObserveLedgerTest(unittest.TestCase):
    def make_proof(self, folder):
        proof = {"bug": "stripes", "case": {"program_id": "0100000000000000"},
                 "detector": {"metric": "stripes", "above": 0.1},
                 "sides": {"broken": {}, "fixed": {}}}
        path = folder / "proof.json"
        path.write_text(json.dumps(proof), encoding="utf-8")
        return path

    def test_observe_refuses_while_live_changes_are_unrestored(self):
        from test_debug_mcp import FakeClock, FakeEmulator
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            ledger_dir = folder / "ledger"
            output = folder / "proof"
            proof = self.make_proof(folder)
            clock = FakeClock()
            fake = FakeEmulator(str(folder), clock)
            previous = os.environ.get(prove_fix.debug_mcp.LEDGER_ENV)
            os.environ[prove_fix.debug_mcp.LEDGER_ENV] = str(ledger_dir)
            adapter = prove_fix.debug_mcp.Adapter(
                prove_fix.Emulator(f"127.0.0.1:{fake.port}"), ledger_dir=ledger_dir,
                clock=clock.time, sleep=clock.sleep)
            try:
                reply = adapter.handle({"id": 1, "method": "tools/call",
                                        "params": {"name": "log_filter",
                                                   "arguments": {"filter": "*:Debug"}}})
                self.assertFalse(reply["result"]["isError"])
                adapter.emulator.close()
                args = argparse.Namespace(
                    proof=proof, side="broken", gpu="G", driver="D", label=None,
                    output=output, server=f"127.0.0.1:{fake.port}", frames=1,
                    frame_check=folder / "frame-check", allow_changes=None)
                with self.assertRaises(ValueError) as caught:
                    prove_fix.command_observe(args)
                self.assertIn("log_filter", str(caught.exception))
                self.assertIn("*:Debug", str(caught.exception))
                self.assertFalse(output.exists())

                frame_check = folder / "frame-check"
                frame_check.write_text(
                    "#!/usr/bin/env python3\n"
                    "import sys\n"
                    "sep = chr(9)\n"
                    "print(sep.join(['path', 'dark', 'stripes', 'seam', 'flicker', 'jump', "
                    "'difference']))\n"
                    "for image in sys.argv[1:]:\n"
                    "    print(sep.join([image, '0', '0', '0', '0', '0', '0']))\n",
                    encoding="utf-8")
                frame_check.chmod(0o755)
                args.frame_check = frame_check
                args.allow_changes = "bisecting with the live filter left on"
                code = prove_fix.command_observe(args)
                self.assertIn(code, (0, 1))
                results = json.loads((output / "results.json").read_text(encoding="utf-8"))
                self.assertEqual(results["allow_changes"], args.allow_changes)
                self.assertEqual(results["runs"][0]["allow_changes"], args.allow_changes)
            finally:
                fake.close()
                if previous is None:
                    os.environ.pop(prove_fix.debug_mcp.LEDGER_ENV, None)
                else:
                    os.environ[prove_fix.debug_mcp.LEDGER_ENV] = previous


if __name__ == "__main__":
    unittest.main()