---
name: maintain-verification-skill
description: "Keep Eglantine's verification skills, feature maps and fix proofs honest: compare each with the source, run every one, and correct what drifted. Use when asked to audit verify-eglantine, verify-eglantine-nvn or the proofs, or after changes to the features they cover."
version: 1.0.0
author: Eglantine contributors
license: MIT
---

# Maintain verification

Feature maps and proofs rot when the app changes. Covers `verify-eglantine`, `verify-eglantine-nvn`
and `tools/nx2/proofs/`. Formal models have their own skill, `maintain-formal-verification-skill`.

End with one outcome: **clean** (everything read and run, nothing to change), **changed**, or
**blocked** (say what stopped it).

## Pass

1. **Index.** Compare the feature map's index with the files in `features/`. Fix missing, extra and
   dead entries.
2. **Source.** For each feature, read the code it names and note what no longer matches, with file
   and line. Then check `git log` since the skill last changed for user-facing features the map
   lacks. Do this yourself; use subagents only if the user asks.
3. **Run.** Reading is not enough. Follow each skill's own commands and exercise every feature once.
   - `verify-eglantine`: isolated offscreen Qt tests.
   - `verify-eglantine-nvn`: count skipped tests. A skip is not a pass; name the missing requirement.
   - Proofs: at least one `prove_fix.py run` per title that is installed here. The broken side must
     still show the bug. If it no longer does, the proof has lost its value: find out why.
   Check that evidence files exist before cleaning up, and that nothing you started still runs.
4. **Sort each mismatch.**
   - The description is wrong: fix it.
   - The app works but the harness cannot drive it: fix the harness and run it again.
   - The app is broken: report it. Do not rewrite the map to match a regression.
5. **Report** features run, features not reachable and what they need, corrections, and app bugs.

## Rules

- Edit only the verification skills, their scripts and features, test support, and proofs.
- One emulator at a time, short bounded runs, never the user's instance or profile.
- Commit only when asked.

Adapted from https://github.com/cursor/plugins/tree/main/pstack/skills/maintain-verification-skill
(MIT, Copyright (c) 2026 Lauren Tan).
