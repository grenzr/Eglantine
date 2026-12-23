---
name: verify-frame-handoff
description: "Check the model of how a game hands frames to the GPU: submits, semaphore acquires, command-list snapshots, present waits and display release. Use when changing nvhost_gpu submit, DmaPusher, Puller acquire, the GPU scheduler or nx2_gsv present and release code, when adding a frames_ahead pin, or when formal-coverage reports frame_handoff."
version: 1.0.0
author: Eglantine contributors
license: MIT
---

# Verify the frame handoff

**Promise:** the GPU runs the words the game wrote for that frame, and a frame is released to the
game only after the GPU finished it. **Harm when broken:** stripes, missing geometry, runaway
macros, freezes. It depends on timing, so tests and single runs miss it.

The model is `src/tests/formal/frame_handoff.cpp`. It tries every order of game, GPU and display
steps for four frames with one or two sets of command memory.

## Run

```sh
ninja -C build tests && ./build/bin/tests "[frame_handoff]"
python3 -I tools/formal-coverage.py check
```

The first prints the shortest failing order in plain words. Add `-s` to see it for the expected
findings too. The second says whether the code still is what the model describes
(`src/tests/formal/frame_handoff.coverage.json` lists each covered region).

## Read the result

| Tag | Meaning |
| --- | --- |
| no tag | The current code keeps the promise under these rules |
| `[finding]` | The current code breaks the promise here. The test expects that |
| `[candidate]` | A possible fix keeps the promise. The code does not have it |
| `[limit]` | Something the pin does not protect |
| `[broken]` | A deliberately broken variant, to show the check can fail |

A new failure is either a bug or a wrong model. Follow the printed steps in the real code. If one
cannot happen there, fix the model. If all can, it is a bug: report it and leave the promise alone.
When a `[finding]` starts passing, the code improved or the model lost the ability to fail; find out
which before changing the test.

## Known findings

- By default (`frames_ahead` -1) a game that reuses its command memory right after present can have
  the GPU run a later frame's words. `frames_ahead 0` prevents it; that is what the title pins do.
- The display release is on a timer that never checks the frame's GPU fence. Holding it until the
  fence would help games that wait for the release. This is a candidate, not implemented or tested
  in a game.

## Not covered

The 4 s and 15 s timeouts in `WaitForFrame`, the front and back GPU threads, constant and vertex
data read after parsing, `AcquireEqual` (modelled as greater-or-equal), and work after the fence
given to present. A pass says nothing about these, and nothing about a specific game: use
`prove-fix` for that.

## Change it

Follow `maintain-formal-verification-skill`. Only sync after the model describes the new code and
its tests pass.
