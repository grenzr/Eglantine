---
name: nx2-driver-reference
description: Look up Vulkan spec text and Mesa (ANV, RADV) driver source for vendor-specific questions on this fork. Use when judging whether a change is safe on Intel, AMD or NVIDIA, e.g. subgroup size control, requiredSubgroupSizeStages, mesh/task shaders, pipeline cache synchronization, VUIDs, or when a PR claims a driver bug. Sources: Mesa https://gitlab.freedesktop.org/mesa/mesa (docs https://docs.mesa3d.org/) and the Vulkan spec https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html. Local references are tracked in tools/references.json and found with tools/references.py.
version: 1.1.0
author: Eglantine contributors
license: MIT
---

# Driver and spec reference

Reference trees are not vendored. `tools/references.json` tracks each one and
`tools/references.py` finds, reads and cites it.

```sh
python3 -I tools/references.py status
python3 -I tools/references.py path <name>
python3 -I tools/references.py grep <name> <pattern> [subpath]
python3 -I tools/references.py cite <name> <path>[:line]
```

`status` shows where each reference is, its commit and age, and any problem.
Search locations, first hit wins per reference and a matching remote is
preferred:

1. `EGLANTINE_REFERENCE_DIRS` (path-separated list)
2. `EGLANTINE_DRIVER_REFERENCE_DIR` (old name, still works)
3. git config `eglantine.referenceDir` (multi-valued, local or global; set with
   `tools/references.py configure <dir>...`)
4. `../driver-reference` beside this repository
5. the parent directory of this checkout

Names are `mesa`, `vulkan-docs`, `scarletnx`, `xspe`, `ucas`, `amberlith` and
`nx2-cleanup` (notes). `grep` prefixes every hit with `name@commit:path:line:`.
`cite` prints the permanent upstream URL for the local commit.

If `status` shows a reference missing or its drive not mounted, tell the user.
Do not answer from memory as if it were verified. Never modify, fetch or pull
inside a reference tree except by running `update <name>` when asked.

Paths in the table below are relative to their reference's location. For
example `mesa/src/intel/vulkan/anv_physical_device.c` is in the `mesa`
checkout. Inside `mesa` the trees are `src/intel/vulkan` (ANV),
`src/amd/vulkan` (RADV) and `src/vulkan/runtime` (shared Vulkan runtime).

## Quick lookups

| Question | Where |
|---|---|
| Subgroup limits and required stages, ANV | `mesa/src/intel/vulkan/anv_physical_device.c` (search `requiredSubgroupSizeStages`) |
| Subgroup limits and required stages, RADV | `mesa/src/amd/vulkan/radv_physical_device.c` (search `requiredSubgroupSizeStages`, `taskmesh_stages`, `radv_taskmesh_enabled`) |
| How a required size is applied | `mesa/src/vulkan/runtime/vk_pipeline.c` (`vk_set_subgroup_size`), `mesa/src/amd/vulkan/radv_shader.c` (`radv_shader_choose_subgroup_size`, `radv_shader_stage_key_init`: only 32 or 64 accepted) |
| Spec rules for required subgroup size | `Vulkan-Docs/chapters/pipelines.adoc`, VUID-VkPipelineShaderStageCreateInfo-pNext-02755 to 02759 and VUID-VkPipelineShaderStageRequiredSubgroupSizeCreateInfo-requiredSubgroupSize-02760 to 02762 |
| Pipeline cache threading | `Vulkan-Docs/chapters/pipelines.adoc` (search `VkPipelineCacheCreateFlagBits`, `VkPipelineCacheCreateFlags`, `vkGetPipelineCacheData`) |
| Horizon SVC declarations and dispatch, ScarletNX | `ScarletNX/src/nx/hle/svc/hos.svc`, `ScarletNX/src/nx/hle/svc/svc.c` |
| NVN hook prototypes and handlers, ScarletNX | `ScarletNX/src/nx/gpu/nvn/nvn.hook`, `ScarletNX/src/nx/gpu/nvn/nvn_driver.c` |
| Driver bugs, quirks and extension bans | `ScarletNX/docs/layers/gpu/driver-quirks.md` |
| Runtime architecture and ownership, ScarletNX | `ScarletNX/docs/dev/architecture.md` |
| Horizon SVC declarations, xspe | `xspe/src/os/horizon/svcdef.lisp`, `xspe/src/os/horizon/svc.lisp`, `xspe/src/os/horizon/README.md` |
| Shared HLE hook rules, xspe | `xspe/src/core/hook.lisp` |
| NVN hook and machine model, xspe | `xspe/src/sys/nx/nvn/hooks.lisp`, `xspe/src/sys/nx/nvn/README.md` |
| Prove or simplify SPIR-V/GLSL with ucas | `ucas/README.md`, `ucas/.claude/skills/ucas/SKILL.md`, command via `ucas/.claude/skills/ucas/ucas.sh` |
| NX2 GPU core survey and switches | `nx2-cleanup/README.md`, `nx2-cleanup/01-architecture-map.md`, `nx2-cleanup/03-memory-sparse-buffers.md`, `nx2-cleanup/04-texture-vulkan-resources.md`, `nx2-cleanup/05-pipelines-async-compile.md`, `nx2-cleanup/07-game-specific-paths.md`, `nx2-cleanup/08-switches-and-diagnostics.md`, `nx2-cleanup/09-issues-and-bottlenecks.md` |
| PR #684 vendor impact | `PR684-intel-arc-fixes-vendor-impact.md`, in the directory above `nx2-cleanup/` |

## Verified facts

Checked on 2026-12-27 against Mesa `6bdce2d3e53f` and Vulkan-Docs `768c9c7`,
and recorded in `tools/references.json` (`mark-checked <name>` updates it).
These were previously checked against a Mesa of 2026-11-07; each claim below
was re-verified at the current checkout.

- ANV (`mesa/src/intel/vulkan/anv_physical_device.c`, `get_properties_1_3`):
  `minSubgroupSize` is 16 when `pdevice->info.ver >= 20`, else 8;
  `maxSubgroupSize` is 32; `requiredSubgroupSizeStages` is COMPUTE | TASK |
  MESH.
- RADV (`mesa/src/amd/vulkan/radv_physical_device.c`): GFX10 and newer report
  `minSubgroupSize` 32, older GFX 64, `maxSubgroupSize` 64;
  `requiredSubgroupSizeStages` is COMPUTE | FRAGMENT | `taskmesh_stages` on
  GFX10+, and 0 on older GFX. `taskmesh_stages` is MESH | TASK only when
  `radv_taskmesh_enabled(pdev)` is true, which requires NGG, no LLVM,
  GFX10.3+, a compute queue, no `has_taskmesh_indirect0_bug` and no
  `RADV_DEBUG=no_mesh_shader`.
- RADV accepts only required subgroup sizes 32 and 64:
  `mesa/src/amd/vulkan/radv_shader.c`, `radv_shader_stage_key_init` maps 32 and
  64 and reaches `UNREACHABLE("Unsupported required subgroup size.")` for
  anything else. This check previously lived in `radv_pipeline.c`; the table
  row now points at `radv_shader.c`.
- `Vulkan-Docs/chapters/pipelines.adoc`,
  VUID-VkPipelineShaderStageCreateInfo-pNext-02756: for compute, task and mesh
  stages the local workgroup size must be <= `requiredSubgroupSize *
  maxComputeWorkgroupSubgroups`. VUIDs 02760 to 02762 require
  `requiredSubgroupSize` to be a power of two within
  `[minSubgroupSize, maxSubgroupSize]`.
- `Vulkan-Docs/chapters/pipelines.adoc`, `VkPipelineCacheCreateFlagBits`:
  `VK_PIPELINE_CACHE_CREATE_EXTERNALLY_SYNCHRONIZED_BIT` makes all commands
  that modify the cache externally synchronized, and implementations may skip
  synchronization needed for concurrent modification.

## Method

1. Use `tools/references.py grep <name> <pattern>` or inspect `cite` output
   before asserting vendor or spec behaviour, and quote the file and commit.
2. State whether a claim came from this source, from memory, or is unverified.
3. Vendor gating in this repo lives in
   `src/video_core/vulkan_common/vulkan_device.cpp` (driver ID checks) and
   `src/video_core/vulkan_common/vulkan_device.h` (`IsGuestWarpSizeSupported`,
   `IsExtSubgroupSizeControlSupported`, `CanReadPipelineCacheDuringBuilds`).
   NVIDIA and Windows AMD drivers have no source here, so say so.
