# Modernization Roadmap

This roadmap is the working plan for the `refactor/modern-cpp` series. It is not
authorization to make unrelated behavior changes. Each phase should land in
small, reviewable commits with tests and documentation updated in the same
change.

## Ordering principle

Clean up the codebase before removing backends or rewriting architecture. A
clear, modern, consistently named codebase makes the larger architectural cuts
smaller and less error-prone. Data-oriented design starts as a direction
immediately, but the bulk migration follows dead-backend removal so surviving
code is not migrated twice.

## Target architecture

- **Language:** C++26 with Clang as the only supported compiler family.
  - Linux, Android, FreeBSD and other Unix targets use `clang` / `clang++`.
  - Windows remains supported through `clang-cl` and the MSVC ABI, using Visual
    Studio headers, libraries and linker with Ninja.
  - macOS stays supported with AppleClang/Clang where it satisfies the baseline.
  - Keep compatibility with every platform currently supported, but remove GCC,
    MSVC `cl.exe` and MinGW/MSYS2/llvm-mingw compiler paths. Keep platform code
    needed by the remaining Clang targets.
- **Build:** CMake + CPM, modern target-based CMake, `CMAKE_CXX_EXTENSIONS OFF`,
  and C++26 module support where the toolchain matrix allows it.
- **Design:** move hot emulator, CPU, GPU and shader code from deep OOP toward
  data-oriented design: plain data structs, indices/handles, contiguous storage,
  struct-of-arrays where hot, explicit transform/update steps, compile-time or
  table dispatch, and no unnecessary virtual hierarchy or RTTI. Keep idiomatic
  Qt/QML and external ABI boundaries as they need to be.
- **CPU:** ScarletNX AOT is the target CPU backend. Dynarmic stays until
  ScarletNX is stable enough to replace it; only then remove Dynarmic, NCE
  fallback paths that ScarletNX supersedes, CPU backend selection, and
  Dynarmic-only dependencies/tests/docs.
- **GPU:** Vulkan only. Remove OpenGL, GLSL/GLASM emitters, GLAD and GL
  presentation paths. Make NVN/NVN-HLE the primary graphics path and emit SPIR-V
  directly. Keep the legacy emulated-GPU path until NVN is actually stable and
  Amberlith coverage proves removal is safe.
- **Graphics policy:** Use ScarletNX's driver-bug and extension-ban list as the
  reference for Vulkan feature gating, driver workarounds and retest cases.
  Check generated or changed SPIR-V shaders with
  [ucas](https://github.com/scarletnx/ucas).
- **UI/frontend:** QML/Qt Quick frontend, independent from the emulator core.
  Define a versioned IPC/service boundary for SwipC, `.svc` table mapping,
  Android compatibility and future xspe/Pi frontends. Do not couple core code
  directly to Qt or another frontend.
- **Validation:** Amberlith is the GPU/NVN verification gate. Existing Catch2
  tests, CI, comment lint, stack lint and prove-fix rules remain mandatory.

## Current baseline findings

- Root build is C++20 with GNU extensions (`gnu++20`) and retains GCC, MSVC and
  MinGW branches.
- `src/yuzu`, `src/yuzu_cmd`, `yuzu` targets and `YUZU_*` identifiers remain
  alongside `eglantine`, `eden-cli` and `eden-room` output names.
- Dynarmic is vendored in `src/dynarmic`; `src/core/arm/dynarmic` and fallback
  logic for ScarletNX still exist.
- OpenGL remains in `src/video_core/renderer_opengl`,
  `src/shader_recompiler/backend/{glsl,glasm}`, `ENABLE_OPENGL` and GLAD.
- QML is partially adopted; many settings dialogs and applets remain Qt Widgets
  `.ui` classes.
- Frontends link directly into `core`; the core/frontend IPC boundary is not yet
  established.
- CPM entries contain local/CI version drift and duplicate variants:
  OpenSSL, SDL3, sirit, Boost headers and FFmpeg CI packages.
- Legacy macro and polyfill helpers remain in `src/common`, including enum-flag
  macros, padding macros and standard-library fallbacks.
- Core layers contain deep object graphs, virtual interfaces and separate
  allocations in hot paths that will need staged data-oriented replacement.

## Phase 0 — Decisions, references and gates

1. Record ADRs for:
   - Clang-only baseline, including `clang-cl` on Windows;
   - C++26/module policy;
   - Windows/platform scope and removal of MSVC/MinGW toolchains;
   - deferred A32/32-bit guest support decision;
   - ScarletNX stability criteria and the gate for removing Dynarmic;
   - NVN/SPIR-V scope and the stability gate for removing legacy GPU paths;
   - frontend/core boundary, IPC and `.svc` table ownership;
   - data-oriented design migration rules, scope and measurements.
2. Keep/update references in `AGENTS.md`:
   - ScarletNX SVC, NVN and NN hook references;
   - ScarletNX driver-bug list;
   - NVIDIA Windows WDDM/escape ABI reference;
   - ucas SPIR-V validation requirement.
3. Establish CI gates before deletions:
   - Clang Linux build and tests;
   - Android Clang build;
   - Windows `clang-cl` build;
   - macOS/FreeBSD builds where currently supported;
   - Amberlith baseline for graphics/NVN;
   - PGO/performance check where relevant;
   - comment lint, stack lint and formal checks already in the repository.
4. Create a single machine-readable extension-ban/ScarletNX assumption source
   that runtime, tests and docs consume.
5. Define performance baselines for the subsystems selected for data-oriented
   conversion before touching them.

**Exit:** agreed target matrix, design rules and a green reference build.

## Phase 1 — Toolchain and build cleanup

- Move CMake to C++26, extensions off, Clang detection with correct `clang-cl`
  handling (`CMAKE_CXX_COMPILER_ID` plus simulated ABI/frontend variant, not
  treating `MSVC` as a second compiler mode).
- Remove GCC, MSVC and MinGW/MSYS2 branches, flags, macros, scripts and CI jobs:
  - delete MinGW compiler toolchain artifacts and MinGW PGO jobs; keep the
    compiler-rt builtins archive clang-cl links under `clang_rt_builtins`;
  - keep Windows through `clang-cl` only;
  - remove Windows-only workarounds that existed only for MSVC/MinGW.
- Rework/replace Windows PGO under `clang-cl` or explicitly defer it.
- Normalize `cpmfile.json`:
  - one canonical version per source dependency;
  - explicit CI/platform artifact overrides only where needed, named and
    documented beside the source entry (prebuilt OpenSSL, SDL3, sirit and
    FFmpeg tags follow their artifact repositories until rebuilt);
  - remove dead duplicates and hash/version drift from source entries, and
    align target versions when the corresponding prebuilt artifacts are rebuilt.
- Split root `CMakeLists.txt` into focused modules; remove obsolete compiler
  branches, warning suppressions and stale docs/options.
- Keep CMake + CPM; the copied CMake modules live in `CMakeModules`.

**Exit:** clean C++26 Clang build on every currently supported platform
(Linux x86_64/aarch64, Android, Windows `clang-cl`, macOS and FreeBSD where
currently supported); no GCC/MSVC/MinGW toolchain paths in the build.

## Phase 2 — Modern C++ cleanup and rebrand

Do this before deleting backends and moving architecture: it removes naming
noise, legacy macros and old idioms across the whole tree while behavior stays
stable.

### Rebrand

- Rename remaining `src/yuzu`, `src/yuzu_cmd`, `YUZU_*` options/macros and target
  names to Eglantine consistently (`eglantine`, `eglantine-cli`,
  `eglantine-room`, etc.).
- Keep temporary compatibility aliases/symlinks for user configs, env vars,
  scripts and packaged binaries where a rename would break users; remove them in
  a later phase.
- Preserve SPDX/license attribution; do not treat copyright headers as brand
  leftovers.

### Modern C++ cleanup

Rules:

- Clang + C++26 only; no new compatibility shims or backend-specific hacks.
- No new function-like macros unless required for diagnostics or ABI declaration
  generation. Prefer `constexpr`/`consteval`, inline functions, templates,
  concepts, `enum class` operator helpers and standard library types.
- No new C-style macros, raw ownership, C arrays, `std::bind`, custom polyfills
  or sentinel error channels when a modern standard facility expresses the same
  semantics.
- Preserve binary/ABI layouts and hot-path performance; add `static_assert`s and
  benchmarks where relevant.

Work:

- Audit and remove legacy macros in `src/common/common_funcs.h` and similar:
  `DECLARE_ENUM_FLAG_OPERATORS`, `YUZU_NON_COPYABLE`, `YUZU_NON_MOVEABLE`,
  `CONCAT2`/`DO_CONCAT2`, padding macros and standard-library fallbacks.
- Replace old idioms in touched code:
  - `std::span`/`std::string_view` for borrowable views;
  - `std::array` instead of C arrays;
  - `<bit>`, `std::bit_cast`, `<concepts>`, `<ranges>`, scoped enums,
    `constexpr`/`consteval` and `[[nodiscard]]`;
  - `std::optional`/`std::expected` for explicit fallible returns;
  - `std::jthread`/`std::stop_token` for stoppable workers;
  - fmt/std::format layering instead of manual string building/snprintf;
  - RAII/standard ownership instead of raw new/delete.
- Remove obsolete polyfills and platform compatibility code after their last
  users go away.
- Consolidate exception/RTTI policy per layer instead of scattered
  `-fno-exceptions`/`-fno-rtti` target flags.
- Work leaf-first: `common` utilities → `shader_recompiler` → `video_core` →
  `core` → frontends.
- Add a ratchet-style static check for new function-like macros/C-style
  patterns, plus scoped `clang-tidy` checks on leaf targets. Update
  `docs/policies/Coding.mdx` and hooks/CI accordingly.

**Exit:** one Eglantine brand with compatibility aliases, new C++ rules
enforced, legacy helpers deleted file-by-file, no regression in
tests/Amberlith/benchmarks.

## Phase 3 — Backend and dependency removals

With a clean codebase, remove code that will not survive the target
architecture.

### CPU: stabilise ScarletNX, then remove Dynarmic

**Gate: do not remove Dynarmic until ScarletNX is stable.** Until that gate is
recorded as passed, keep Dynarmic in the build as the existing fallback and do
not delete its options, tests, dependencies or `src/dynarmic` sources. Freeze
Dynarmic feature work to bug fixes needed for current users.

ScarletNX stability criteria (record results before the removal commit):

- boots and runs the supported workload matrix on every currently supported
  platform the CPU supports, on Clang builds, with no regressions in save
  states, CPU tests, NVN/Amberlith runs and representative game boot
  benchmarks;
- unsupported cases are either implemented or explicitly approved for
  retirement with a clear user-facing error; no silent fallback is allowed
  without an ADR update;
- A32/32-bit guest support decision is resolved (deferred for now; current
  expectation is keep Dynarmic until this is settled or explicitly retired);
- single-core/debugger/no-fastmem/reactive-flushing and unsupported host
  architectures have an explicit behavior decision;
- performance is equal or better on the agreed benchmark set, with cold-cache
  and warmed-cache measurements recorded.

After the gate passes:

- Make ScarletNX mandatory and the only CPU backend.
- Remove `src/dynarmic`, `src/core/arm/dynarmic`, superseded NCE paths,
  `DYNARMIC_*` options/tests/docs/CI, backend-selection settings and fallback
  logic.
- Remove Dynarmic-only dependencies after auditing any remaining users
  (`xbyak`, `oaknut`, `biscuit`, `lagoon`, related CPM entries).
- Define explicit failure behavior for any remaining unsupported cases.
- Migrate settings and save-state CPU fields safely; preserve compatibility
  where required.
- Update CPU settings UI, CLI, docs, skills and tests for a single backend.

### GPU: Vulkan only and NVN/SPIR-V direction

- Remove `ENABLE_OPENGL`, `renderer_opengl`, `shader_recompiler` GLSL/GLASM
  backends, GLAD, OpenGL-specific filters/config/tests/docs.
- Consolidate renderer and presentation on Vulkan; keep the null renderer only
  if headless CI still needs it.
- Make NVN/NVN-HLE the primary path and structure shader emission around direct
  SPIR-V. Keep legacy emulated-GPU lowering until NVN is actually stable; remove
  it only after a recorded stability/parity gate with Amberlith coverage passes.
  Do not remove legacy emulated-GPU code while NVN still depends on it as a
  fallback or before the gate is recorded.
- Add driver-bug handling driven by the ScarletNX driver-bug list:
  - feature/extension bans and preferences with driver/version ranges;
  - retest cases and override settings;
  - no unreferenced ad-hoc bans.
- Run changed/generated SPIR-V through ucas before marking it validated; report
  the exact statement and proof kind, and distinguish sampled evidence from
  proof.
- Use Amberlith graphics/NVN suites as the regression gate for GPU changes.
- Keep direct-GPU work as a separate later track behind a documented boundary.

**Exit:** no Dynarmic or OpenGL paths in the build; Vulkan-only NVN/SPIR-V path
green on Amberlith.


## Build-time workstream

Build speed is a continuous budget, not a cleanup phase. Measure cold, warmed
and incremental builds with Ninja stats, `-ftime-trace`, ClangBuildAnalyzer,
ccache/sccache stats and link timing on Linux Clang; set targets before and
after each optimization.

- **Use fast linkers by default where supported:** enable lld (and mold where
  applicable) for Clang, avoid LTO/ICF except release/PGO profiles, and keep
  linker choice in presets.
- **Get the largest compile reduction from deletions:** OpenGL and later Dynarmic
  are large compilation trees. Removing OpenGL is a normal Phase 3 win; Dynarmic
  removal and its build-time win wait for the ScarletNX stability gate.
- **Make caches effective:** one canonical Clang/CMake flag set, stable ccache/
  sccache keys across worktrees, prewarmed CI caches, optional remote cache,
  and no avoidable path/macro churn between configurations. Cache CPM downloads
  and prebuild stable third-party artifacts instead of rebuilding bundled
  deps per job where possible.
- **Cut header fan-out:** move heavy third-party headers (nlohmann, Boost,
  httplib, FFmpeg, Qt where avoidable) out of public headers, use forward
  declarations/opaque boundaries, split monolithic headers, and add
  `include-what-you-use`/clang-tidy include checks on leaf targets.
- **Precompile/import stable layers:** benchmark `target_precompile_headers`
  for stable third-party/Qt headers and C++26 modules/`import std` after the
  baseline exists; prefer modules over PCH where they reduce rebuild fan-out.
- **Reduce template and instantiation cost:** explicit instantiation for heavy
  templates, compile third-party shims once, keep heavy template code out of
  headers included by many TUs, and avoid recompiling identical translation
  units across targets.
- **CMake hygiene:** prefer presets and explicit source lists, avoid
  configuration-time downloads/globs in the normal path, isolate generated
  headers such as `scm_rev` to one dependency, use target-level flags instead of
  global flag changes, and keep tests/docs/frontends out of the default build
  graph unless requested.
- **Keep parallelism healthy:** avoid single giant translation units and
  oversubscribed link steps; use unity builds only for isolated third-party
  libraries when measured safe.
- **CI speed:** cancel stale runs, skip build jobs for docs-only changes, restore
  and save caches, and split independent platform/test jobs without duplicating
  full builds.

**Exit:** tracked build-time budgets improve on the agreed benchmark builds with
no correctness or cache-hit regressions.

## Phase 4 — Data-oriented design migration

Start with the ADR and design rules from Phase 0, then convert surviving code by
subsystem. Do not rewrite everything at once; keep public/guest-facing behavior
and prove each step with tests and measurements.

### Rules

- Model persistent and hot data as plain structs/arrays with explicit
  lifetimes, indices/handles and ownership tables.
- Prefer struct-of-arrays when a hot update touches one or two fields across
  many items; keep array-of-structs for cold/simple records.
- Prefer spans and contiguous ranges over pointer graphs, per-object heap
  allocations and linked lists.
- Replace deep inheritance and virtual call hierarchies in hot paths with
  closed enums/tags, function tables, compile-time dispatch or `std::variant`
  visitation at boundaries.
- Separate data from behavior: free functions and explicit systems/passes over
  data, with update phases and caches made visible.
- Keep OOP where it is at a real boundary: Qt/QML, OS/API adapters, plugins or
  external interfaces. Do not force DoD into UI code.
- Preserve ABI/save-state layouts where they are externally visible; isolate
  serialization from runtime layout where needed.

### Migration order

1. **Kernel/scheduler/memory:** handles/index tables, object pools, sparse tables
   and SoA state for thread/wait/scheduler hot loops.
2. **Shader compiler:** flat instruction/value arrays, opcode/tag dispatch,
   contiguous pass pipelines and deterministic arenas instead of polymorphic
   node graphs.
3. **GPU/NVN renderer:** command/state records, pipeline/descriptor caches,
   resource/registry tables and allocation arenas in contiguous storage; remove
   per-draw virtual dispatch and scattered ownership.
4. **Texture/buffer caches and guest memory tracking:** handle tables, slab/arena
   allocation, compact metadata arrays and explicit invalidation/update passes.
5. **HLE services, audio and input:** table/service dispatch and plain state
   structs; keep boundary interfaces thin and non-virtual in hot paths.
6. **Frontend/core boundary:** typed snapshot/command data across IPC, not object
   graphs shared between frontend and core.

### Enforcement and measurement

- Add architecture lint/clang-tidy rules to block new `virtual`/`dynamic_cast`/
  `typeid`/inheritance in designated core hot-path targets, with a ratchet for
  existing code.
- Add unit tests and microbenchmarks before/after each subsystem conversion;
  use PGO/profile tooling and Amberlith where graphics behavior is affected.
- Document each subsystem's data ownership and update phases in an ADR.

**Exit:** hot emulator paths are data-oriented, the rules are enforced, and
measured performance is equal or better.

## Phase 5 — QML, frontend boundary, SwipC/IPC and `.svc` table

- Finish QML migration: replace remaining Qt Widgets dialogs, settings and
  applets with QML/Qt Quick; remove QtWidgets dependency after parity.
- Split emulator core from frontends with a versioned interface. Qt/QML, CLI,
  Android and future Pi/xspe frontends should consume the same boundary.
- Define the IPC/service contract for SwipC and a generated `.svc` table map;
  bind the SVC/NVN/NN references from `AGENTS.md` into tests/contracts.
- Keep Android compatibility through the same boundary, not frontend hooks.
- Treat xspe and Pi support as future consumers of the boundary; do not guess
  their internal APIs before their contracts are pinned.

**Exit:** frontend can be built or replaced independently; no direct frontend
dependency on core internals; IPC/service table tests pass.

## Phase 6 — Compatibility removal and final cleanup

- Remove temporary binary/target/env/config aliases after the deprecation
  window.
- Delete dead options, docs, files, scripts and compatibility branches exposed by
  earlier phases.
- Regenerate profiles/baselines for the final Clang/C++26 build.
- Remove any remaining legacy macro, polyfill or OOP shim outside explicit
  boundary exceptions.

**Exit:** no obsolete toolchain/backend/brand compatibility code remains.

## Execution rules

- One concern per branch/commit; keep builds green at every step.
- Update docs in the same change as behavior/settings/commands/options.
- Follow phase order. Do not start deferred architecture work (frontend
  independence, legacy emulated-GPU removal, direct GPU) without a separate
  recorded decision.
- For every removal, prove the replacement path with build, tests and, for
  graphics/NVN, Amberlith. For shader changes, include ucas output. For game
  fixes, follow the project's `prove-fix` rules.
- Every data-oriented migration keeps a measurable performance and correctness
  check; revert or redesign if it regresses.
