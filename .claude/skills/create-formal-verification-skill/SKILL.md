---
name: create-formal-verification-skill
description: "Formally verify the Eglantine code where a bug costs most and tests reach least, and leave a verify skill for it. Use for requests to model-check a race, prove an invariant, or when concurrency, fences, retries, state machines, parsers or shader arithmetic need more than tests."
version: 1.0.0
author: Eglantine contributors
license: MIT
---

# Create a formal verification skill

A test checks the cases someone thought of. Formal verification checks every case in a stated scope.
Find one promise worth that effort, check it, and leave `.claude/skills/verify-<area>/` for the next
agent. `verify-frame-handoff` is the worked example.

## Choose the promise

Pick it from the code, reverts and issues; ask the user only what you cannot observe. Good targets
are promises whose break users see and whose failing order tests rarely hit: GPU and CPU thread
handoff, syncpoints and fences, cache eviction against use, async pipeline builds, save-state
ordering. Take the most costly one, not the easiest.

## Choose the tool

Stay in the project's languages. `tools/stack-lint.py` rejects others, including TLA+ and Java.

| Question | Tool |
| --- | --- |
| Can events happen in a bad order? | A C++ model with `src/tests/formal/explorer.h` |
| Is this arithmetic right for every input? | A C++ loop over all inputs, if 2^32 or fewer |
| Are two shader expressions equal? | UCAS (C), see `docs/Development.mdx` |
| Does real code survive hostile input? | Catch2 test with generated input, built with sanitizers |

## Write the model

- One indivisible step in the code is one step in the model. A lock-free read and a later use are
  two steps.
- Name steps so the counterexample reads as a story in the code's own words.
- Put design choices in a `Rules` struct, so the current code, a candidate fix and a broken variant
  are the same model with different rules.
- Keep the state small: few frames, few slots, no payloads. Seconds per run, not minutes.
- Files: `src/tests/formal/<area>.cpp`, tags `[formal][<area>]`, added to `src/tests/CMakeLists.txt`,
  and `<area>.coverage.json` naming every covered code region. `tools/formal-coverage.py check`
  fails without it, locally and in CI.

## Prove it can fail

1. Add a `[broken]` test: remove a check or swap two steps and require the failure.
2. Compare with history. A model of a known bug must fail the way the bug did and pass with its fix.
3. In a scratch copy, break the covered code. `formal-coverage.py check` must name it. Drop the copy.

## Rules

- When the current code breaks the promise, record it as a `[finding]` and report it. Do not weaken
  the promise, and do not change product code unless asked.
- State the bounds and what is left out. A pass covers the model, not the game.
- A model shows what can go wrong, not that it is what the user sees. Confirm with `prove-fix`.

## Leave the skill

Write `verify-<area>/SKILL.md`: when it applies, the promise and harm in one sentence each, the
commands, how to tell a bug from a wrong model, known findings, and what is not covered. Follow it
once as the next agent would. Then report what was checked, the bounds, and the findings in plain
words.

Adapted from https://github.com/cursor/plugins/tree/main/pstack/skills/create-formal-verification-skill
(MIT, Copyright (c) 2026 Lauren Tan).
