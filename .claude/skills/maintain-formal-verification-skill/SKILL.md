---
name: maintain-formal-verification-skill
description: "Bring Eglantine's formal models back in line after the code they describe changed, and say whether a failure is a stale model or a bug. Use when formal-coverage or its CI check fails, after merges or refactors that touched verified code, or when asked whether a model is still true."
version: 1.0.0
author: Eglantine contributors
license: MIT
---

# Maintain formal verification

A model that no longer matches the code can keep passing. That pass looks like a proof and is not
one. `tools/formal-coverage.py check` finds the mismatch; this skill resolves it.

Give each model one outcome: **in sync**, **updated**, **bug**, or **blocked** (say why). It can be
both updated and a bug.

## Pass

1. `python3 -I tools/formal-coverage.py check` lists changed regions per model.
2. Run `./build/bin/tests "[formal]"` before changing anything, and keep the result. It only says
   whether the old description holds.
3. Read the change with the `git diff` command the check printed. Also look for moved code and for
   new code that touches the same fields. Decide for each change:
   - **No effect** on anything the model describes. Check against the model, not the commit message.
   - **The model is out of date:** a step split, a check moved, a new path. Change the model.
   - **The promise changed on purpose.** Change it only with evidence you can cite.
   - **The promise may be broken.** Treat a failure as a possible bug.
4. Update the model from the code before rerunning. Do not shape it by what passes.
5. Update the `from` and `to` markers in the coverage file, and add regions for new covered code.
6. Rerun and judge:
   - **Pass:** break the new behavior in a `[broken]` test and see it fail, so the pass means
     something.
   - **Fail:** follow the steps in the real code. Impossible step: fix the model. All possible: it is
     a bug. Name the commit that introduced it.
7. `python3 -I tools/formal-coverage.py sync <model>`, only when the model describes the code. Sync
   records hashes; it does not check your reading. Do not sync a blocked model.
8. Update the `verify-<area>` skill if findings, bounds or commands changed.

## Rules

- Edit only the model, its coverage file and its skill. Leave product code alone unless asked.
- Never sync only to make the hook or CI pass.
- Keep model updates in a separate commit from product fixes, unless the same change caused both.

Report for each model: outcome, commits read, what changed and why, the break that shows it can
still fail, and bugs in plain words. If it passed before the update and fails after, say that the
old pass was on a stale description.

Adapted from https://github.com/cursor/plugins/tree/main/pstack/skills/maintain-formal-verification-skill
(MIT, Copyright (c) 2026 Lauren Tan).
