# Live visual bisect on the emulated GPU (`reject_shaders`)

Counterpart of the VTX-HLE bisect (`nvn_draw_skip`, `nvn_switches`, `nvn_draw_dump`) for the emulated GPU path.

## Rules

- `reject_shaders` is emulated-GPU only. Under VTX-HLE it returns `applied: false`, `vtx_hle: true` and changes nothing; use `nvn_draw_skip` and `nvn_switches` instead.
- Hashes and keys are all 16 hex digits. A key (native program key, shader dump name) works as well as a shader hash.
- `{"hashes":[...]}` rejects, `{"hashes":[...],"reject":false}` restores. With no `hashes`, it lists what is currently rejected and changes nothing.
- Restore every rejected hash before finishing. Track what you rejected; do not assume a restart clears it.
- Prefer a live reject/restore over asking for a restart. `EDEN_NX2_REJECT_HASH` only sets the startup state.
- Changes are applied at the next frame end: cached pipelines and the graphics pipelines built from a changed program are dropped, and a restored program is translated again with the current environment (see `EDEN_NX2_REG_TAP` in `docs/nx2/debug-mcp.mdx#shader-probes`). The reply's `applied: false` means no frame has ended yet.

## Procedure

1. **Baseline.** `screenshot` the artifact (and keep a known-good screenshot from before the regression if you have one). Hidden or minimized windows work.
2. **Pick candidates.** Read `tools/nx2/catalog/<program id>.json` first (`catalog.py find <key-or-hash>`); otherwise take programs from `diag-state.json` (`programs[].key` / `hash`) or a `capture_frame` dump (`pipeline` entries carry `shaders` and `keys`). Do not start from a blind list of every program in the game.
3. **Reject half.** Send the first half of the candidate keys/hashes. Wait until the call returns with `applied: true`, then wait at least 1 s before sampling: `screenshot` spans several presented frames and pipeline rebuilds land at frame ends. Check that `presents` in `status` rose; if it stopped, restore the batch and leave out the hash that froze the game.
4. **Screenshot and compare.** Compare downscaled or blurred screenshots, or against the known-good reference, not raw pixels: dither and noise dominate a raw pixel diff and hide the real change. If the artifact is gone (or a new one appears), keep that half; otherwise reject the other half instead.
5. **Halve again.** Restore the rejected batch, reject half of the narrowed set, repeat until one program (a paired vertex/pixel pair may need both rejected together) explains the artifact.
6. **Restore all.** Restore by naming every key/hash you rejected with `"reject":false`, then confirm with a no-hash `reject_shaders` call that the rejected list is empty.
7. **Record the finding.** Add or update the catalogue entry with what vanished/appeared and the scene (`catalog.py add`), then follow the catalogue merge workflow (`catalog.py status` / `merge`) before committing.

## One-shot examples

```sh
# baseline / after each change
python3 -I tools/nx2/debug_mcp.py --call '{"method":"screenshot","params":{"height":1080}}' --out shot.png

# reject, then restore half the candidates
python3 -I tools/nx2/debug_mcp.py --call '{"method":"reject_shaders","params":{"hashes":["<key-or-hash-1>","<key-or-hash-2>"]}}'
python3 -I tools/nx2/debug_mcp.py --call '{"method":"reject_shaders","params":{"hashes":["<key-or-hash-1>","<key-or-hash-2>"],"reject":false}}'

# what is rejected now (empty list = clean)
python3 -I tools/nx2/debug_mcp.py --call '{"method":"reject_shaders"}'

# record the program that explained it
python3 -I tools/nx2/catalog.py add --title <program id> --key <key> --hash <hash> --object "..." --how "live reject: ..."
```

Restore every hash you rejected, even when the bisect is inconclusive or interrupted.
