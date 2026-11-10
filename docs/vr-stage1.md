# VR stage 1: camera hook harness

Goal: a synthesized driver-eye, head-tracked stereoscopic view of MKW 1.0. No built-in
first-person mode is assumed. This branch remains an experiment, not a playable VR release.

## Current spike checkpoint (10 November 2026, build 68)

**Live stereo fusion has been confirmed by the user in the intro and Free Roam. Rendering
quality is not correct yet.** The dated sections below are historical findings, not the
current implementation status.

- Builds 64/65 produced successive private left/right geometry renders without frame dumps.
  The intro test submitted 617 unique pairs. A Free Roam driving test submitted 1238 unique
  pairs; the user confirmed that the moving scene fused. Colours, ghosts and other rendering
  artifacts remain substantial. This does not establish correct lighting, head tracking,
  calibrated driver-eye placement or acceptable frame pacing.
- Each headset eye uses its own runtime frustum over the full eye image. A standalone pair
  viewer established that a shared guessed frustum was responsible for the earlier failure
  to fuse. The separation baseline is 0.064 diagnostic game units, not a calibrated world scale.
- `stereo_live 1 [frames]` opts into continuous same-frame geometry replay. It waits for valid
  headset frustums, defaults to 600 rendered pairs and accepts limits from 1 to 3600. It is
  disabled by default; `stereo_live 0` disables it. `status` separates `live_frames` from unique
  successful `live_submitted` pairs. Unsupported/no-camera frames invalidate the live pair.
- `stereo_probe 1 <separation>` selects the older capture-only path. `stereo_replay`,
  `stereo_seed`, `stereo_clears` and `stereo_skip8` are diagnostic A/B controls, not fixes proven
  to remove the remaining ghosts. `stereo_fov 0 0 0 0` clears the offline fallback frustum;
  connected headset frustums take precedence.
- Build 68 adds default-off `stereo_post 1`, following replay-safe graphics passes that consume
  a private eye image. It supports one colour attachment with optional depth, bounded to 12
  targets and 128 MiB per frame. The selected output must match the scene's colour format and
  full resolution, excluding motion-vector targets. Offline captures show four replayed post
  draws and retained eye-view geometry. **Live headset quality with this path is unverified.**
- OpenXR session-loss handling now attempts session recreation with a refreshed system ID,
  retaining the Vulkan device. Disconnect/reconnect recovery has not been validated. A runtime
  unavailable at startup can still prevent headset output for that run.
- Linux ASan/UBSan camera tests, native Windows standalone CTest (1/1), and the Windows GUI
  build pass. These are not substitutes for render-quality validation. The complete Catch2
  suite has not been run. Fast GPU and 1x resolution were session-only test overrides.

Next stage: correct per-eye depth, deferred lighting, culling and temporal history; validate the
postprocessed eye path in the headset; then remove the diagnostic per-frame allocations and GPU
waits. Retain the established fusion baseline while investigating those rendering defects.

## Same-frame geometry milestone (9 November 2026, build 46)

The capture-only geometry probe now produces real left/right geometry from one guest frame.
It is **not yet the headset renderer** and does not establish finished immersive stereo.

- Accept screen-sized one-color-plus-depth targets, not just MRT targets. MKW's observed main
  target was 1920x1080, single-sampled B10G11R11_FLOAT plus depth. Color-only postprocess targets,
  depth-only atlases, small targets, non-16:9 targets and unexpected attachment counts stay excluded.
- Fast GPU / 1x run, capture `capture-1794243868-001`: both private eyes tagged guest frame 2034,
  1205 replayed draws, diagnostic separation 0.25 game units. Horizontal correspondence shifts
  (right relative to left) were -58/-41 px for nearby guardrails, -16 px for a middle-distance sign,
  -6 px for a farther sign, and -1 px for the distant building; these patches had zero vertical shift.
  This is depth-dependent parallax, not a global image offset or two different game frames.
- Zero-separation control `capture-1794243868-002`, guest frame 3740, 1192 replayed draws:
  the PNG eyes were pixel-identical. Canonical output remained visually normal after the tests;
  camera guest-memory writes stayed zero. This is not a bit-exact canonical-render comparison.
- Windows standalone CTest 1/1 and Linux ASan/UBSan camera/alias-budget/target-guard tests passed.

The images are canonical-seeded, pre-postprocess diagnostics (`full_frame_stereo=false`), not fully
isolated frames. Writable storage groups/bytes were zero in both captures, so the GPU storage-scratch
path and guest query equivalence are **not** validated by this test. Per-eye image dependencies,
lighting, temporal history, calibrated driver-eye anchoring/culling and same-frame OpenXR submission
remain necessary. Do not expose this partial capture as a finished VR mode.

## Earlier verified status (8 November 2026)

- **Rendered camera rotation and translation work.** The private uniform-stream override
  changes the view after the game generates its matrices. A stationary Free Roam experiment
  alternated baseline, 20-degree yaw, reset, upward translation, reset, forward translation,
  final reset. World geometry changed as commanded and returned on reset; guest writes stayed zero.
- Approximate driver-eye positioning also follows the chase camera during acceleration.
  `render 1 0 10 0 0 -0.5 5.5` was usable for that specific character/bike/scene, **not** a
  calibrated kart/head anchor for every vehicle. The driver's model can obstruct nearer positions.
- Bank 4 holds view 3x4, VP, projection, optional inverse-view; bank 8 holds the corresponding
  4x4 matrices and dependent values. Deferred bank 3 includes current/history camera transforms.
  Each layout is validated before changing a private copy. Guest memory and cached GPU banks
  are never modified by `render`.
- Lighting tiles/shadows and out-of-view geometry remain incorrect. Updating the known screen
  camera reduced the scope of stale matrices but did not eliminate visible artifacts.
- Linux ASan/UBSan and native Windows standalone camera/stereo-math tests pass. The full
  Windows GUI builds. The repository-wide Catch2 suite has **not** been run for this change.
- An actual OpenXR probe reaches runtime **Oculus**, with `XR_KHR_vulkan_enable2` supported,
  but `xrGetSystem` returns `XR_ERROR_FORM_FACTOR_UNAVAILABLE`. No usable HMD was returned.
- Per-eye pose/FOV projection math is tested offline. A same-frame stereo probe exists but
  captures no eye pair on MKW yet (see the blocker section below). **Live head tracking, XR
  sessions/swapchains, and headset presentation are not implemented.**

Local visual evidence: `C:\Work\vr-render-trial-1\`, `C:\Work\vr-render-trial-2\`, and
`C:\Work\render-head-before-drive.png` / `render-head-after-drive.png`.
These captures are local research data, not source assets to publish.

## Render-time control

TCP 9930 accepts the following in addition to the old scanner commands:

```text
enable 0
render 1 20 0 0 0 0 0
status
render 0
```

`render <0|1> [yaw pitch roll right up forward]` uses degrees and game-world units.
Translations are relative to the **unmodified** camera each bind, not a frozen world origin.
It is off by default, not serialized, and disabled on hook shutdown. `status` reports `render`,
`bank4`, `bank8` and `screen` match counters separately from guest `writes`.

Enter Free Roam from the main menu with Plus, then run:

```powershell
python -I tools/nx2/vr_camera_trial.py C:/Work/new-camera-trial
```

The output directory must be new. The script captures every intervention and reset, records
commands/status in `trial.json`, and disables the override in `finally`. Inspect the pictures:
different pixels alone do not establish camera control in an animated scene.

`EDEN_VR_TEST_MKW_PRESET=0` bypasses only the recommended-settings question for an owned test
launch, preserving saved configuration. Unset it for the normal interactive behavior.

## Oculus/OpenXR groundwork

`tools/vr/openxr_probe.cpp` creates an XR instance and queries runtime/HMD capabilities;
it does not create a session, locate head poses, or submit images. `tools/vr/camera_math_tests.cpp`
tests camera banks, deferred history, asymmetric FOV projections/inverses, invalid poses,
zero IPD equivalence and depth-dependent disparity. `src/video_core/vr_stereo.h` prepares two
immutable eye transforms with a common guest frame ID and predicted display time; it does not
replay rendering.

Build the standalone tools with CMake, setting `OPENXR_SDK_ROOT` to an extracted official
Windows x64 OpenXR.Loader package. The local dependency is outside the source tree at
`C:\Work\vr-deps\openxr-1.1.65`; its release archive SHA-256 is
`05638c526f07ba3a5f1084bbc3308d654d5167f844ffa1e35515325cb72e0c34`.
Source: KhronosGroup/OpenXR-SDK release `release-1.1.65`, asset `OpenXR.Loader.1.1.65.nupkg`.
Nothing is installed system-wide and the active-runtime registry setting is unchanged.

## Same-frame stereo probe (8 November 2026): blocker found

`stereo_probe 1 <separation> [mount...]` arms a bounded diagnostic used only while a frame dump
runs. It does not replace camera control and does not present anything to a headset:

- Private 1-sample attachment clones (`Framebuffer` replacement constructor) plus a
  per-attachment colour/depth format map.
- Per-eye descriptor uploads through `ProbeEyeScope`, so both eyes get their own camera bank
  copies from the **same** guest frame, with the same draw call repeated once per eye.
- `FrameDump::CaptureProbeImage` writes `stereo-left` / `stereo-right` entries tagged
  `"kind":"stereo_geometry"`, `"full_frame_stereo":false`.

Measured result on MKW 1.0 Free Roam:

- Camera detection through the real bound uniform path matches ~1M times per session, and
  `render 1 …` still visibly turns the camera. The camera pipeline is not the problem.
- The probe never produced a pair. Candidates were rejected because the scene targets are
  **resolution-scaled** (`rescaled=true`) and the largest target in the frame is a
  **12288x12288 shadow atlas**, not the colour pass. Guest draws also write storage buffers and
  run inside occlusion queries, so replaying them inside the guest pass is not side-effect free.

Conclusion: same-frame stereo here is a renderer project, not a camera problem. It needs
per-eye resource remapping inside the texture cache (so a replayed draw writes eye-specific
colour/depth/G-buffer/history images, including scaled ones), duplicated deferred-lighting
compute per eye, and query isolation. Duplicating only geometry draws, rendering an eye per
guest frame, or reusing one image for both eyes does not meet the requirement.

Next renderer work must execute guest-visible GPU side effects once while producing private
left/right color, depth, G-buffer, lighting and history resources from the **same** game frame.
Submitting guest command lists twice is unsafe: they include queries, fences, compute and copies.
Reusing one image for both eyes, a quad-layer virtual screen, or alternating eyes between game
frames does not satisfy the stereo goal. Attach an `XrCompositionLayerProjection` only after
that render path is verified. Runtime initialization must negotiate the Vulkan device/queue
before renderer construction, and session ownership must follow XR state events.

## What is in the tree

| File | Role |
|---|---|
| `src/core/vr/vr_types.h` | `Pose`, `CameraBinding`, `RotLayout` |
| `src/core/vr/pose_source.*` | OpenTrack UDP reader plus a manual pose |
| `src/core/vr/memory_scanner.*` | float scanner over the guest application space |
| `src/core/vr/camera_hook.*` | 100 Hz pose injector, config, `dump` helper |
| `src/core/vr/control_server.*` | line oriented TCP control on loopback |
| `src/core/vr/vr_net.*` | socket shim (Winsock / POSIX) |
| `src/video_core/vr_camera_override.h` | validated private camera-bank transforms |
| `src/video_core/vr_stereo.h` | offline-tested same-frame eye-matrix preparation |
| `tools/nx2/vr_camera_trial.py` | bounded visual A/B/reset experiment |
| `tools/vr/` | standalone OpenXR capability probe and matrix tests |

Installed from `Core::System::Initialize`, torn down in `~System`.

## Ports

- UDP 4242: OpenTrack-format pose input, `yaw pitch roll x y z` in degrees and centimetres.
  Space or comma separated, 3 or 6 values.
- TCP 9930 on loopback: control loop.

## Control loop

```
connect 127.0.0.1 9930
help
status
scan 0x10000000 0x20000000 -10000 10000
filter changed
filter decreased
list 40
dump 0x1234abc0 64
bind 0x1234abcd 0 0 yaw_rad
enable 1
pose 0 0
pose 30 0
sweep 15 0.3
save
```

Windows has no `nc`, so use PowerShell:

```powershell
$c = New-Object Net.Sockets.TcpClient('127.0.0.1', 9930)
$s = $c.GetStream()
$w = New-Object IO.StreamWriter $s; $w.AutoFlush = $true
$r = New-Object IO.StreamReader $s
$w.WriteLine('status'); $r.ReadLine()
$w.WriteLine('quit')
```

## Hunt procedure

The scanner keeps a flat list of 4-byte float addresses in a window. Each `filter` compares
against the value captured by the previous pass and keeps or drops addresses. Rotating the
camera between passes is what makes the camera floats stand out.

1. Boot the game and enter Free Roam. Do not assume MKW has an in-kart camera mode.
2. Hold perfectly still. `filter unchanged` twice. This deletes everything that is animating
   with the world, the timer, and the physics.
3. Rotate the camera with the stick for a second, then stop. `filter changed`.
4. Repeat 3 a few times, alternating small and large rotations.
5. `filter decreased` or `increased` while turning one way narrows yaw specifically.
6. `list 40` and read the values. A yaw float sits in `-3.15..3.15` (radians) or `0..360`
   (degrees). `dump` around the address to see whether position floats sit nearby, which is
   common: games usually keep position and orientation in one struct.
7. `bind <address> <pos_off> <rot_off> <layout>`. If the address you found is the yaw float,
   use `rot_off 0` and `yaw_rad`. For a position vector, `pos_off 0`.
8. `enable 1`, then `pose 0 0` and `pose 30 0`. The camera should snap. If it snaps in the
   wrong direction or by the wrong amount, change `yaw_scale` in `vr_camera.cfg` to `-1` or
   adjust, and `load`.
9. `sweep 15 0.3` swings yaw 15 degrees at 0.3 Hz with no tracker attached. That is the
   fastest confirmation that the binding is live and correctly scaled. `sweep 0` stops it.
10. If the camera snaps and then springs back within a frame or two, the game recomputes the
    pose every frame. That is the finding to report: the next stage has to hook one level
    higher, at the matrix, rather than at the struct.

## Notes and limits

- Scan windows are capped at 1 GiB and 20M candidates. A zero count can mean unmapped memory,
  mismatched filters or simply no candidates. Use the live memory map, not saved addresses.
  The observed heap was about 16 GiB virtual at `0x2105800000..0x2505800000`; a 1 GiB window
  from `0x2105a00000` ends at `0x2145a00000`, **not** `0x2505a00000`.
- `scan` queues work on CoreTiming and will hitch the game. Expect a second or
  two of stutter per pass on a large window.
- Guest writes go through `Memory::WriteBlock` on CoreTiming. This does not guarantee that
  they win against guest updates or cannot race readers. The legacy synchronous job queue's
  timeout/lifetime and shutdown behavior still need hardening; do not use it for live VR.
- The guest `origin` experiment freezes a world position and is not a kart-follow solution.
  Its relative-origin fields are not persisted by the old configuration serializer.
- Orientation is injected as radians for `yaw_rad`, `yawpitch_rad`, `quat_xyzw` and
  `euler_xyz_rad`; `yaw_deg` passes degrees.
- Position scale is unit conversion only. OpenTrack sends centimetres. If the guest stores
  metres, `pos_scale=0.01`; millimetres, `pos_scale=10`.
- No FOV control yet beyond writing a constant into `fov_off`, which is enough to test whether
  a wide-FOV render is even cheap enough before building the stereo path.

## Stereo history regression (2026-11-09)

The first headset build submitted images successfully but did not produce correct stereo.
Do not use successful `xrEndFrame` calls as proof that the eye images are aligned.

The buffer capture `capture-1794232435-001` showed multiple screen-camera compute passes
within the same presented image, with transparent geometry between them. Treating the first
graphics bank after each screen pass as a new frame switched eyes within one image. The
camera now advances only at `RendererVulkan::Composite`; duplicate presents without matching
camera work do not enqueue another rendered eye. Camera history advances at that same boundary.

Larger compact c4 banks contain another camera block: view `0x150`, VP `0x180`, projection
`0x1c0`, camera `0x200`. That block uses the preceding rendered frame's offset. Blocks beyond
`0x230` are not generically retargeted: an affine `inverse(VP) * block` is not sufficient to
identify a current/previous main-camera matrix. Other cameras occur in those buffers too.

Verification on the Windows GUI build `build-vr43.log`:

- Linux ASan/UBSan standalone math tests pass, including multiple lighting/geometry uploads
  in one frame, opposite-eye history, duplicate presents, restart and unrelated-tail preservation.
- Native Windows camera math build and CTest pass (1/1).
- `tools/vr/stereo_camera_trial.py` ran seven bounded A/B/reset cases in stationary Free Roam.
  Alternation at +/-0.034 game units stayed visually stable with the driver-eye mount and yaw,
  without the earlier colour blowout. Evidence: `C:/Work/vr-tests/boundary43/trial.json` and PNGs.
- Separate fixed left/right mounted views (`C:/Work/vr-tests/boundary43-pair/`) showed no vertical
  shift in the tested static road patches; horizontal disparity decreased with distance.
  These are desktop camera captures, **not** a new HMD fusion or head-tracking verification.
- Mounted views still contain culling/shadow artefacts. Same-frame stereo remains unimplemented.
- The later OpenXR probe returned -51 (`XR_ERROR_RUNTIME_UNAVAILABLE`); Meta reported
  `linkStreamingRequired`. A live HMD test of this fix remains pending.

## Variable FOV and Fast/1x test build (2026-11-09, build-vr44)

The user reported that boosts briefly restore the chase camera and that stereo/judder remain
unsatisfactory. A likely dropout was the camera matcher requiring the exact normal focal
lengths. The matcher now accepts variable focal lengths while validating finite 16:9 perspective
shape, the observed near planes, rigid view and consistency of projection * view with stored VP.
Square minimap/reflection projections and orthographic layouts are rejected. Each completed eye
carries its actual projection; the OpenXR layer uses that eye's measured FOV, not a global fixed
FOV. `vr_fov auto` enables this (default); explicit angle values remain a diagnostic override.
`vr_count` reports focal-length min/max for a bounded boost check.

Normal/wide/normal synthetic transitions pass Windows CTest (1/1) and Linux ASan/UBSan.
**The actual boost transition has not yet been runtime-verified.** A fixed driver-eye translation
also does not remove changes in the game's chase-camera distance/anchor during boosts.

The owned test launcher now sets `EDEN_VR_GPU_FAST=1` and `EDEN_VR_RESOLUTION_1X=1`. These apply
only session overrides after per-game settings, without changing other recommended settings.
The build44 startup log confirms `gpu_accuracy: Low`, `resolution_setup: Res1X`, and GPU split
startup. Do not infer smooth HMD frame pacing from these settings or from desktop FPS.

Meta runtime launch was blocked by an RDP-only login: OVRServiceLauncher explicitly reported
no active interactive user session. Signing into the physical console restored OpenXR. Build44
reached FOCUSED, but Link went idle during title loading, before the subsequent Free Roam check.
The later 45-second FOV monitor recorded no active camera work and therefore proves no boost fix.

## Config file

`vr_camera.cfg` in the process working directory, written by `save`.

```
enabled=0
address=0x1234abcd
pos_off=0
rot_off=0
rot_layout=yaw_rad
has_fov=0
fov_off=0
fov_value=0
pos_scale=1
yaw_scale=1
pitch_scale=1
roll_scale=1
apply_pos=1
apply_rot=1
udp_port=4242
```
