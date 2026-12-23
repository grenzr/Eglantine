---
name: prove-fix
description: "Prove that a fix removes a visual, performance or crash bug: show the bug without the fix, then its absence with it, repeatedly and measured. Use before claiming any Eglantine game bug is fixed, when a fix was only checked by a clean log or one good screenshot, or when a tester has to confirm a fix on another GPU, driver or OS."
version: 1.0.0
author: Eglantine contributors
license: MIT
---

# Prove a fix

A clean log, passing tests or one good screenshot do not show that a bug is gone. A fix is proven
when the bug appears without it, stays away with it, and luck does not explain the difference.

Full reference: `docs/nx2/fix-proofs.mdx`. Tool: `tools/nx2/prove_fix.py`.

## Words you may use

| Tool verdict | What you tell the user |
| --- | --- |
| `PROVEN` | "Fixed on this GPU, driver and OS", with the run counts |
| `REFUTED` | "Not fixed", even if it got rarer |
| `NOT REPRODUCED` | "I could not trigger the bug, so I don't know whether this fixes it" |
| `INCONCLUSIVE` | "Not proven", with the reason the tool printed |

Without a verdict, say "untested". Never turn `NOT REPRODUCED` into "works for me".

## Steps

1. **Trigger the bug first**, before writing a fix. If it cannot be triggered, finding the trigger
   is the task. Search the user's description, saves, captures and `tools/nx2/proofs/`.
2. **Write the proof file** in `tools/nx2/proofs/<title>-<symptom>.json`: the symptom in the user's
   words, how to reach the scene, and one detector. Copy an existing file.
3. **Calibrate the detector** on images that are known to be broken and good:
   `prove_fix.py calibrate <proof> --broken ... --good ...`. Every line must say `ok`. A detector
   nobody has seen fire proves nothing. For a bug that repeats, set `capture` to two periods or more.
   `flicker` sees single bad frames only; use `jump` when the picture changes for several frames. Look at the images yourself as well.
4. **Build both sides.** They may differ only by the fix. Prefer one binary with an `env` or `ini`
   difference. Otherwise copy `build/bin/eden-cli` before and after the fix. Do not revert files
   another session is editing; ask the user before switching branches while another session is editing.
5. **Run it:** `prove_fix.py run <proof> --broken-binary A --fixed-binary B --output <new dir>`.
   Three runs per side are the minimum. If the bug is intermittent, use the count the tool suggests
   and choose it before the run, not by repeating until the verdict is convenient.
6. **Open `worst.png` on both sides.** Check that the scene is right and the picture shows the
   symptom the user meant. A right number on the wrong scene is not evidence.
7. **Report** the verdict line, the machine, any `check:` side effect, and failed runs.

## Other machines

One proof covers one GPU, driver and OS. For the rest, the person there starts the game with the
debug server, goes to the scene and runs `prove_fix.py observe` for each side. Ask for the folder's
`results.json`, not for a log. `prove_fix.py report <dirs>` makes the table. Name the machines that
have no result.

## Rules

- Never set debug knobs in a test; the default is 0 and the tool refuses anything else.
- One emulator at a time. The tool stops if one is already running; never stop the user's.
- A run that fails to reach the scene is not a clean run. Fix the route and start again.
- Changing the detector or threshold after seeing results means starting again with a new folder.
- Check the user's settings for leftovers first: non-zero `debug_knobs` in `qt-config.ini` and
  `nx2_switches.txt`. A bug they cause is not a bug of the fix.
- When the bug survives, say so and go back to the cause. Do not tune the detector.
