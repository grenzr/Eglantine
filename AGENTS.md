# AGENTS

Read and follow the AI policy found in `docs/policies/AI.mdx`, and the coding policies found in `docs/policies/Coding.mdx`.

When the user asks, you may create local commits, open pull requests, or file issues on their behalf. Follow the [AI policy](docs/policies/AI.mdx) and use the [default PR template](.github/PULL_REQUEST_TEMPLATE.md) for pull requests. Push commits only when the user explicitly authorizes it.

## Version control

Use Git for version-control operations in this checkout.

## Fix what the checks find

- Before you say you are done with a code change, its errors and warnings must be fixed. In Claude Code the [agent guard](docs/developer/agent-guard.mdx) hands them to you, and in OpenCode the [hook bridge](docs/developer/opencode-hooks.mdx) does; every other agent runs `python3 -I tools/agent-guard.py check` itself.
- Fix findings in your own change at the cause, without asking the user. Do not silence them with pragmas, casts, baselines or allowlists, and never use `--no-verify`.
- Only tell the user about a finding when it is not yours, or when you could not fix it.

## Issue ownership

- Before working on a tracked issue, read the description of its GitHub Project for project-specific instructions. Those instructions apply alongside this file.
- When the user authorizes you to work on a GitHub issue, claim it before editing, creating a branch, or opening a PR: check assignees, Project Status, claim comments, linked PRs and remote branches matching the issue.
- Never start work if the issue already has any assignee, an active claim, or an open linked PR. Report the owner instead of duplicating work.
- To claim an unassigned ready issue: assign the human user as the sole assignee, set Project Status to `In progress`, and post a timestamped comment naming your agent/run, planned branch and scope. Re-read the issue to confirm the claim succeeded; if someone else claimed it, back off.
- Keep one issue to one branch/PR. Open the PR early and link it from the issue. Only tick acceptance/verification boxes with evidence, and disclose AI use per `docs/policies/AI.mdx`.
- If blocked or abandoning work, comment with branch/commit status and remaining work, unassign the owner, and set Status to `Blocked`, `Backlog` or `Ready`. Never leave a stale claim.
- Do not reassign, close, overwrite or comment over another owner's active claim/branch/PR. Do not post duplicate claims, reviews or automated comments.
- Items in a Project that are drafts, `watchlist` leads or `child_of_bundle` rows are not claimable until promoted to a real `Ready` issue.

## Merging a PR

- Fetch the exact commit before testing (`git fetch origin pull/<n>/head`). It stays available when the PR is closed or its fork is deleted.
- Re-read the PR's state and head right before merging. If it was closed or its head moved, stop and ask the user.
- If the user says to merge a closed PR anyway, merge that commit with `--no-ff` so its author is kept, and comment the merge commit on the PR.

## Comments and decision records

- Code comments are banned by `docs/adr/0001-code-comments-are-banned.mdx` and the [coding policy](docs/policies/Coding.mdx#comments). Only SPDX/license headers, formatter/linter directives and attributions of code taken from other projects (`Adapted from <url>`, with that project's SPDX lines in the file header) are allowed.
- Put important rationale or tradeoffs in `docs/adr/` and add new records to `docs/adr/README.mdx`. Put shortcuts and missing implementations in issues, not comments.
- Before committing, run `python3 -I tools/comment-lint.py --check`. After deleting comments, run `python3 -I tools/comment-lint.py --update` to tighten `tools/comment-lint-baseline.json`. Never increase a baseline count; new files must contain no comments.
- Enable the tracked hooks once per clone: `git config core.hooksPath hooks`. CI also runs the check on every pull request and push via `.github/workflows/comment-lint.yml`.
- Use `.claude/skills/delete-comment/SKILL.md` when auditing or deleting existing comments.
- HLE behaviour taken from Switchbrew or libnx is indexed in `docs/developer/switchbrew.mdx`. Look there before searching the web, and add an entry when new code relies on Switchbrew.

## ScarletNX references

Use these as the primary Switch 2/NX2 HLE references before adding or changing hooks. Check the linked family page for the hook's status and `xspe` source location; the pages are generated from a pinned `xspe` commit, so verify current upstream status when it matters.

- SVCs (`svc #imm`): [horizon SVC hooks](https://scarletnx.github.io/manual/xspe-hooks/horizon-svc/svc.html).
- NVN functions by family: [horizon NVN hooks](https://scarletnx.github.io/manual/xspe-hooks/horizon-nvn/).
- NN/SDK/C-library functions by family: [horizon NN hooks](https://scarletnx.github.io/manual/xspe-hooks/horizon-nn/).

## GPU and shader references

- [ScarletNX driver bugs](https://scarletnx.github.io/manual/driver-bugs/) is the working driver-bug and extension-ban list, combining manual Eden findings with ScarletNX/Claudio findings. Check it before enabling a Vulkan extension or feature, changing device feature selection, or adding a driver workaround. Preserve the listed driver/version range, retest case, and override setting when acting on an entry.
- [NVIDIA Windows WDDM and private escape ABI](https://github.com/nvdriver/nvdriver-windows/blob/177706e14b54c97f4031c9c4fc9e92f5b670ed4f/src/common/abi/src/wddm.rs#L157) contains reverse-engineered `NvAdminDevice`/escape wire constants and layouts for NVIDIA Windows drivers. Use it for Windows NVIDIA direct-GPU or driver-ABI work; treat versioned layouts as specific to the recorded driver until verified on the target driver.
- Every generated SPIR-V shader you create or change must be run through [ucas](https://github.com/scarletnx/ucas) before the change is called validated. Use its `simplify`/`spirv_simplify` workflow on the generated SPIR-V assembly (see its README and skill) and report the result. Quote the statement that ran and the proof kind; a sampled result is evidence, not proof.

## Reference checkouts

Mesa, the Vulkan spec, ScarletNX, xspe, ucas and Amberlith are read from local checkouts tracked in `tools/references.json`. Run `python3 -I tools/references.py status` to see where they are and whether they moved past the commit our facts were checked at, `grep <name> <pattern>` to search and `cite <name> <path>:<line>` for a permanent link. If one is missing or its drive is not mounted, tell the user; do not answer from memory as if it were verified. See `docs/developer/references.mdx`.

## Desktop UI source map

- Before changing a desktop UI control or page, consult [the UI source map](docs/developer/ui-map.mdx) and [file index](docs/developer/ui-file-index.mdx). Search by visible text or keyword with `python3 -I tools/ui_map.py find "<text>"`; follow the related files and page owners to the implementation and tests.
- After changing an indexed UI file, review the map and run `python3 -I tools/ui_map.py update`, then `python3 -I tools/ui_map.py check`. For partially staged changes, use `update --staged` and stage both `tools/ui-map.json` and `docs/developer/ui-file-index.mdx` after review. The pre-commit hook checks the staged inventory; CI and the knowledge check check the working tree.
- The index extracts static text and relationships; dynamically assembled labels and indirect behavior may require following the source beyond the search results.

## Where to start, by symptom

| Symptom | Map section or skill | References |
| --- | --- | --- |
| Wrong or black on the emulated GPU but right on NVN | `.claude/skills/verify-eglantine-nvn/features/emulated-gpu.md` section for the symptom; compare both paths FIRST, NVN is the reference unless shown otherwise. With a capture of each, run `python3 -I tools/nx2/frame_compare.py <emulated dir> <nvn dir>` | `docs/nx2/frame-compare.mdx`, `docs/nx2/debug-mcp.mdx` |
| Wrong on NVN only | `emulated-gpu.md` NVN column, `.claude/skills/verify-eglantine-nvn/features/README.md` | `.claude/skills/verify-eglantine-nvn/SKILL.md` |
| Device lost or hang, including AMD only | `emulated-gpu.md` device-loss and sync sections, `nx2-vram-triage`, `nx2-pipeline-triage` | `docs/DriverBugs.mdx`, `docs/user/GpuTroubleshooting.mdx` |
| NVN function behaves wrong | `emulated-gpu.md` NVN column, `.claude/skills/verify-eglantine-nvn/features/hle-ipc.md` | [ScarletNX horizon-nvn](https://scarletnx.github.io/manual/xspe-hooks/horizon-nvn/), `docs/developer/switchbrew.mdx` |
| Rejected shader or failed pipeline | `nx2-shader-triage`, `nx2-pipeline-triage`, `emulated-gpu.md` pipeline and lowering section | `docs/nx2/debug-mcp.mdx` |
| Out of VRAM | `nx2-vram-triage`, `emulated-gpu.md` buffer and rescale sections | `docs/user/GpuTroubleshooting.mdx` |
| Stutter or low frame rate | `emulated-gpu.md` sync and present sections, `docs/nx2/perf-optimization-plan.md` | `docs/user/Performance.mdx`, `docs/nx2/debug-mcp.mdx` |
| Vulkan validity or vendor behaviour | `nx2-driver-reference` | [Mesa](https://gitlab.freedesktop.org/mesa/mesa) ([docs](https://docs.mesa3d.org/)), [Vulkan spec](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html) |

## To-do list

- "The to-do list" is `todo.txt`: one in the home folder of each of the ten modules in `tools/modules.json`, mirrored in the project root, which also holds work that belongs to no single module. `python3 -I tools/todo.py overview` lists them. It does not mean GitHub issues; file an issue only when the user asks for one.
- Put follow-up work there as soon as you defer it: `python3 -I tools/todo.py add --module <module or path> --priority <A|B|C> "..."`. Passing the file or folder concerned records it as `at:<path>`, which is how the task reaches whoever touches that code next. One task, one entry. Finish one with `done <id>`. Do not edit the mirror by hand; run `sync` if someone did.
- Before changing code, read its open items: `python3 -I tools/todo.py for <path>`. The files are private to the checkout and git-ignored. See `docs/developer/todo-files.mdx`.
- At the end of a turn the [to-do guard](docs/developer/todo-guard.mdx) asks about gaps you named without an entry and about open items on files you changed. Do not add entries only to satisfy it.

## Fixed means proven

- Do not call a game bug fixed because the log is clean, the tests pass or one screenshot looks right. Follow `.claude/skills/prove-fix/SKILL.md` and give the verdict of `tools/nx2/prove_fix.py` with its GPU, driver and OS. Without one, say "untested" or "could not reproduce".
- Trigger the bug before you fix it.

## Corrections become rules

- When the user corrects you, make the correction permanent in the same session with `.claude/skills/correct/SKILL.md`, and add it to `docs/policies/Corrections.mdx`. Prefer a check that fails over a written rule.
- Work on a branch in the existing checkout. Do not run `git worktree add` or make a second clone. This also applies to subagents and is checked by `tools/checkout-guard.py`.
- Stay in the project's languages: C and C++, Python for tools. `python3 -I tools/stack-lint.py` checks this.

## Documentation

Documentation is part of the change, not a follow-up. Whenever a change alters
user-visible or developer-facing behavior, settings, defaults, commands, paths,
environment variables, or workflows, update the matching page under `docs/` in
the same commit. If no page exists, add one, add its doc id to
`docs/_sidebars.json` under the right category, and link it from `docs/index.mdx`
and the relevant user or developer index. Verify claims against the current
source and run `python3 -I tools/knowledge.py check`, which finds paths, links,
sidebar gaps, test tags and switches that no longer exist. All documentation
content lives under `docs/`. The site rebuild runs through
`.github/workflows/docs-dispatch.yml` when documentation changes reach
`nx2` or `nx2-experimental`.

## Switch 2 (NX2) work

- Build: `ninja -C build -j$(nproc) yuzu eden-cli tests` (`bin/eglantine` is the Qt app, `bin/eden-cli` the SDL one used for unattended runs). All unit tests: `python3 -I tools/run-tests.py` (four parallel parts). Lowering tests: `./build/bin/tests "[ampere]"`.
- Skills under `.claude/skills/`: `nx2-shader-triage` (rejected native shaders, lowering, visual bugs) and `nx2-lab-automation` (booting a game hidden, scripted keys, frame capture with `tools/nx2/lab_ctl.py`).
- Bound every unattended emulator run (`lab_ctl.py launch --max-seconds`, then `lab_ctl.py stop`): a forgotten hidden instance holds the user's GPU.
- Live debug server (Qt setting **Start Debug Session Automatically** / `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545`, adapter `tools/nx2/debug_mcp.py`): status, screenshots, log tail, frame captures, shader rejects, guest memory reads and input on a running game, without a relaunch. The Qt setting starts the server at game boot; check the port/log before saying it is unavailable. See `docs/nx2/debug-mcp.mdx`. Prefer a live experiment or live switch over asking the user for a restart or new build; do not propose a relaunch when a live switch can test the hypothesis. Restore every hash, skip and switch you change, and never start or stop an emulator the user launched.

## Shader catalogue

`tools/nx2/catalog/<program id>.json` lists, per game, the native programs people have identified (what they draw, how it was found), so the next investigation starts from them. Entries are keyed by native program key (the shader dump and shader lab key, the same in every build); `hash` is the frame dump / `reject_shaders` hash, which changes when that program's lowering changes. `tools/nx2/catalog/README.md` has the format.

- The shader lab (`tools/nx2/shader_lab.py`) saves what you name to your local copy (`EDEN_NX2_CATALOG_DIR`, default `%APPDATA%\eglantine\nx2-catalog` or `~/.local/share/eglantine/nx2-catalog`), which carries over between builds and checkouts. Programs identified another way (debug server rejects, frame dumps): `python3 -I tools/nx2/catalog.py add --title <program id> --key <key> [--hash <hash>] --object "..." --how "..."`.
- **Every commit uploads the catalogue when yours has more.** Before each commit run `python3 -I tools/nx2/catalog.py status`. If it exits 1 (your local copy has entries the repo copy lacks, or newer ones), run `python3 -I tools/nx2/catalog.py merge` and commit the changed `tools/nx2/catalog/*.json` as its own commit (`tools/nx2: catalogue: <game>: <n> programs`) next to your work, so it goes up with the same push. If the repo copy already has everything, change nothing. `merge` only adds and updates; never delete entries from the repo copy.
- Names, stages and short notes only: no shader code, textures, dumps or other game data.

## VTX-HLE

The VTX-HLE graphics path (`src/core/hle/nvn/`, `src/video_core/nvn/`, `src/video_core/renderer_vulkan/nvn/`, `src/common/vtx_hle_settings.*`, the `nvn_*` host shaders and `src/tests/nvn/`) comes from FUKKO by Vortex727. Any commit or release that copies or adapts it keeps `vtx-hle/NOTICE`, the SPDX headers of those files and the credit line "VTX-HLE by Vortex727 (https://github.com/Vortex727/FUKKO)". See `vtx-hle/README.md`.
