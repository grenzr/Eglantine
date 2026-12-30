# ScarletNX CPU backend

Eglantine optionally builds the [ScarletNX](https://github.com/scarletnx/ScarletNX) CPU
recompiler library. It does not use ScarletNX's kernel, services or graphics runtime.
The dependency is GPL-3.0-or-later and pinned in `CMakeModules/ScarletNX.cmake`.

Enable it at configure time with `-DENABLE_SCARLETNX=ON`. Native build targets
are Linux and Windows (MinGW UCRT) on x86-64 and ARM64, Windows (MSVC) and FreeBSD on x86-64
and macOS on ARM64. Use Clang and GNU `patch` (`gpatch` on BSD or macOS).
Android ARM64 is cross-compiled with the NDK toolchain, and needs a C23 compiler
(`clang` or `cc`) for the build machine, which builds the recompiler's code
generators (`SNX_HOST_CC`). Every other target is a native, single-architecture
build. Look for
`Using ScarletNX for process ? (native Sail)` in the log.

The library selects its native code generator through `SNX_RECOMPILER_FLAG_NATIVE`.
The guest stays AArch64 across hosts. The embedding adapts OS fault contexts
to read, write and execute access kinds. It never retries an unknown access.
Linux ARM64 needs a 4 KiB page configuration for normal fastmem. The optional
in-process ELF loader is restricted to Linux x86-64. Windows uses COFF on
both architectures. The additional recovery of repeated, protected x86 MOV
stores applies only to Windows x86-64.

Then select **ScarletNX (Experimental)** in the CPU settings and disable
**Enable Reactive Flushing** in the graphics settings for that profile, or add
this to the CLI configuration:

```ini
[Cpu]
cpu_backend=2
cpu_backend\default=false

[Renderer]
use_reactive_flushing=false
use_reactive_flushing\default=false
```

Enabling the build option preserves the platform's default CPU backend. Only AArch64
applications with multicore CPU emulation and fastmem enabled can use it.
A32, single-core, debugger, no-fastmem, and reactive-flushing sessions fall back
to Dynarmic without changing any settings. With reactive flushing disabled,
Eglantine uses targeted read traps for GPU writes. Leave `EDEN_NX2_NO_REACTIVE`
and `EDEN_NX2_READ_TRAPS` unset.

`sail-fastmem.patch` confines generated memory accesses to Eglantine's reserved guest
address space and lets Eglantine provide the guest timer frequency. It also
matches Dynarmic's identity semantics for PAuth hints, register PAC/AUT/XPAC,
and authenticated returns, as well as its deterministic masked XOR for `PACGA`.
`sail-fastmem-regs.patch` keeps the fastmem mask, limit and zero in `CPU` state so generated
switches read them as x86-64 memory operands, and stores the dispatch table span to shorten
indirect branch lookups. Both change `SNX_ABI`.
The register and return forms still require PAuth support in the guest profile.
Instructions Sail cannot lower raise an undefined-instruction exception.

On ARM64, `sail-arm64.patch` applies the same address confinement to ordinary
and atomic accesses. Store-exclusive checks compare the original guest address
with the exclusive monitor before writing through the confined offset.

On Windows x86-64, `sail-msvc.patch` lets MSVC read the C++ embedding interface.
Clang still builds the recompiler archive with the matching runtime and ABI.

On Windows, `sail-win64.patch` uses ScarletNX's Win64 COFF loader. Modules
share the runtime helpers in a process-local code arena and keep their own
symbols private. The cache stores packed objects (`.coff.objs`). No per-module
DLL is needed. The loader and RX backing switches below apply only to Linux x86-64.

On Unix hosts, the `dlopen` loader maps each incremental JIT module from a
uniquely named file in a private temporary directory and unlinks the file after
loading, so retaining compiled code doesn't retain a file descriptor. This adds
temporary filesystem work on JIT misses. `TMPDIR` (default `/tmp`) must allow
executable mappings. Linux x86-64 uses the in-process loader below instead when
the host personality allows it.

## Boot profiling

Set `EDEN_SCARLETNX_PROFILE=1` for a ScarletNX run. `Core.ARM` emits cumulative
`ScarletNX profile` summaries every 4,096 completed resolves and at normal CPU
teardown. No addresses, code, or other guest data are included in these summaries.
Use consecutive summaries with log timestamps or visible boot milestones to
measure throughput over an interval. A forced kill can lose the final interval.

For a cold-cache A/B comparison on the same binary, leave
`EDEN_SCARLETNX_JIT_BUDGET` unset for the 2,048-instruction baseline and set it to
`8192` for the treatment. The accepted decimal range is 2048–8192; invalid
values warn and use the baseline. The threshold controls whether discovery
starts the next queued function within the existing code snapshot. The last
function can take the module beyond the threshold. The profile logs the
effective budget.

For the separate loader A/B, leave the budget unset in both runs. On Linux
x86-64 the in-process loader is used by default when the host personality is
safe; set `EDEN_SCARLETNX_INPROCESS_LOADER=0` to force `dlopen` and `=1` to
require the in-process path. Newly linked incremental modules can then bypass
`dlopen`. The loader accepts only internal linker metadata, and it uses
anonymous mappings finalized as R, RX and RW without an executable/writable
alias. It does not load cached files, and without disk-backed RX fresh modules it
links are not written to the persistent module cache. Incremental loads require a verified host
personality without `READ_IMPLIES_EXEC`, even on a cache hit. With that policy
verified, cache hits still use `dlopen`. A fresh rejection fails compilation
without retrying the image or writing it to the cache. Both loader paths accept
the descriptor before saving a linked module.
Anonymous executable pages are not registered with the dynamic loader and
may change RSS and swap behavior; measure both alongside boot time.
On Linux x86-64, fresh incremental native modules link only the runtime
helpers and data they reference, including dependencies between helpers, with either loader.
Set `EDEN_SCARLETNX_PRUNE_HELPERS=0` to compare against full helper copies.
The in-memory native object cache is disabled: published modules already hold
executable copies, and the `dlopen` loader or disk-backed RX can still look
linked modules up on disk. Set `EDEN_SCARLETNX_UNIT_CACHE=1` to restore
ScarletNX's upstream object cache for comparison. `EDEN_SCARLETNX_PROFILE=1`
reports its retained bytes and hits.

Each core can remember 256 positive module lookups in its local cache.
This cache starts enabled on Linux and Windows. The existing
`EDEN_SCARLETNX_DISPATCH_CACHE` override controls that initial state.

Every 64-bit process gets a process-wide dispatch table over its code image
when that image is at most 128 MiB. The slots are zeroed lazily. Code outside
the covered range continues through the library's module tables. If the code
image is too large or the table cannot be allocated, NVN HLE games can still
use a table over the entry point through the NVN thunk code once NVN HLE starts.
Invalidation clears the affected lookup windows before retiring modules.
Per-core hits reload the module slot and check the generation to detect
concurrent invalidation.

For the RX backing A/B, enable in-process loading and
leave the budget unset in both runs. Set `EDEN_SCARLETNX_FILE_RX=1` only for
treatment. Fresh incremental text then maps from unnamed private inodes in
`scarletnx-sail` under Eglantine's cache directory. Place that directory
on a trusted, actually disk-backed ext4, XFS, Btrfs or F2FS mount that allows
executable mappings. The loader refuses tmpfs and other unsupported filesystems,
symlinked cache directories, and directories writable by another group or user.
Read-only executable mappings retain no file descriptor and can be attributed
by inode in `/proc/<pid>/maps`. Constants and writable data stay anonymous.
Cache hits still use the existing loader. A fresh RX backing failure fails the
compile rather than retrying or caching the image.

- Stage fields are `calls/successes/wall_ms/bytes`. A dispatch miss here is a
  generated-code lookup that reached the host resolver callback after its
  interrupt check. It may hit a published module, find a failed entry, or
  request a resolve. A resolve may finish without compiling, for example when
  another core published the entry while it waited.
- Resolve timings are nonoverlapping stages within a call. `snapshot` includes
  allocation plus the guest-memory copy; its bytes are requested. `publish`
  includes acquiring the module-table lock. `library` covers the full library
  call. `resolve_other` accounts for the rest, including cleanup. The totals
  sum host wall time across calls and cores, **not** elapsed boot time. In
  particular, `compile_lock_wait` (waiting for a code-window compile lock or a free
  recompiler instance) on one core can overlap `library` on another.
- A `cache_lookup` success means a linked module was accepted, not just that
  its file existed. Lookup includes hashing, `cache_read`, and any
  `cache_image_load`. Both `cache_image_load` and `image_load` (new modules)
  include `image_write` and `dlopen` on the file loader path. `native_units`
  times the whole work queue; `native_metadata` covers descriptor generation.
  Reads report bytes returned; writes report requested bytes, with their
  successes counted separately. Writes are not a measure of physical disk I/O.
  `inprocess_load` counts attempts and successes; the difference counts
  rejected fresh images. A policy rejection before cache lookup does not
  start a load attempt. `inprocess_load` is included in `image_load`. Its `inprocess_map` child
  covers validation, copy, relocations and protections; its byte field is
  mapped size. `inprocess_descriptor` covers checking the private
  descriptor and building dispatch.
  For disk RX, `rx_file_write` includes making the unnamed file, writing and
  waiting for data writeback, and closing the writer. `rx_file_map` covers the
  read-only mapping and closing the reader. Both are counted inside
  `inprocess_map`; their bytes are requested text bytes and rounded RX bytes,
  respectively.
- The exclusive line subtracts immediate children from inclusive library
  stages, `library_other` is the time inside the library outside the listed
  top-level stages, and `image_load_both` combines the two loader paths before
  subtracting their writes, `dlopen` and `inprocess_load`. Do not sum parents
  with their children.
  Dispatch counters can include work that has not finished resolving yet.
