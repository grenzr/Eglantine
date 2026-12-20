# VR development notes

This is a dated research log, from the first camera prototype through later stereo work.
Earlier entries describe the state and limitations of their own build; they are not a
description of the current branch. See the [README](../README.md) for the present controls
and limits.

## Headset session 9 and preparation for session 10 (20 December 2026)

With the headset at 90 Hz, session 9 drove at 52–58 genuine pairs a second, with the runtime
presentation loop at 73–89 of 90 frames a second and no GPU waits. The complete diagnostic
compared asynchronous pool uploads at 55.7 against 55.9 pairs a second: no measured benefit.
The race intro alternated panels and stereo three times. The driver still saw whole-picture
left/right problems and textures becoming soft. An output-crop measurement in build 260 held
2560x1440 for 36,455 offline pairs; changing the reported GPU load (`vr_drs 3` and `0`) did
not alter that size. The later `vr_drs` measurements include the sampled scene viewport;
on its own the crop does not distinguish dynamic resolution from a fixed full-size output.
Those experiments were removed before build 261.

`vr_near` changes the eyes' near clipping plane. At 0.6 it removed the near intersection at
an expensively clipped start-line view but also lightened the horizon haze: mean absolute
difference 5.8 against 2.35 for the unchanged control, mainly rows 760–1060. No live headset
comparison was recorded; the second diagnostic session had no runtime. The switch was
removed; build 261 restores the original projection.

Build 261 replaces the two-frame entry with a 90-frame stability window and fixes the blank
camera timeout ([ADR 0024](./adr/0024-vr-race-camera.mdx)). It also adds scene viewport statistics to `vr_drs`, without
changing guest timing. The race intro now stays flat and enters stereo once; a race measured
56 pairs a second at 72 Hz under the null runtime. The null runtime had no completion
semaphore, so the first explicit copy-queue wait broke that test. The wait is required for
the live queue hand-over and gets an additional diagnostic on timeout.

For the next live session, one OpenXR `xrLocateViews` supplies both eye poses and lens
frustums under the sample lock. Previously each eye queried separately and could mix samples.
Camera latching now publishes the two poses and their frustums together. The frame-end
fallback uses that same query. The hand-over copy waits on the renderer's timeline semaphore
at the frame's completion value instead of relying only on the CPU poll, and superseded
hand-over slots are drained before reuse. The driver's session 9 report of whole-picture eye
problems was not yet tested against those changes. Rear-360 scenery, map pop-in and texture
reuse remain open.

Goal: a synthesized driver-eye, head-tracked stereoscopic view of MKW 1.0. No built-in
first-person mode is assumed. This branch remains an experiment, not a playable VR release.

## Quest 2 follow-up (19 December 2026, builds 187–189)

The driver reported a better head position and usable flat menus in build 186. Brief losses of
depth during character actions remained. In an offline Knockout Tour run, build 187 rejected
driving cameras with near planes of 0.4 through 0.9. The game changed depth by 0.1 per frame
while keeping the same lens shift. A rejected camera could give both eyes the same view while
the presenter still counted a stereo pair.

Build 188 accepted intermediate depths. The headset run recorded 7,158 pairs in 7,162 active
frames and three presents without a recognized main camera. These counters cannot establish
whether every action looked correct. Build 189 limits the extra depths to the driving lens
shift. Camera tests cover both depth ranges, the inverse sky transform and unchanged depth rows.
Use `stereo_trace` followed by `stereo_refs` for rejected perspective banks; `stereo_nvn`
includes `race_blank_presents`.

`vr_panel 2.6` places the flat menu 2.6 metres away by default (formerly 2.0). Its physical
size stays 3.2 by 1.8 metres. The in-race HUD keeps its original placement.

The long-drive slowdown recurred in build 188. Initially 33 right-eye images occupied 214 MiB.
During changes in render size the census peaked at 498 images and 973 MiB. At one sample,
device usage exceeded the reported budget by 455 MiB. In a slow 600-frame window, guest sync
waits totalled 68.8 seconds and the mean frame interval reached 167 ms. These timing scopes can
overlap. The earlier short-run memory results below do not cover that workload.

Build 189 adds a headset-only present (mirror off), which no longer acquires or composes a
desktop frame. Build 190 was measured offline over ten Knockout Tour rounds held with A: 26-33
pairs per second throughout, with every headset frame issued without a desktop frame, and the
census stable at 33 twins (214 MiB) with 1.0-7.7 GB of device headroom. The game kept one render
size for that run.

Build 190 also tried to release a superseded render target's right-eye twin after four presents
and to schedule the storage trim within four presents. On the headset the game changes its
render size repeatedly during a race; that rule released targets still in use every few frames.
`twins_released` climbed to 3,907 in two and a half minutes, frame times reached 2.4 s, and the
rate fell from 27 to 2-5 pairs per second with device usage still under budget. The change was
reverted. Build 188 reached 973 MiB of twins and exceeded the device budget by 455 MiB in the
same race: the game's dynamic resolution leaves new render-target shapes behind as it moves.

Build 191 keeps the build 188 twin rule (60 presents idle under pressure, 300 otherwise) and
updates the owner's last-used present with the twin's (HostEyePrepareTarget). Under device
pressure, once a stereo render target has been idle for 60 presents and its twin is gone, the
owner image is demoted like a superseded target if the shared storage cache is still over its
target. Active targets stay because every use refreshes both timestamps.

## Headset session 8: a queue of its own for the runtime (20 December 2026, builds 250-253)

**Cause found for the headset's slow frame loop.** The Oculus runtime is given a Vulkan queue
when the session is created and waits, in `xrEndFrame`, for everything submitted to that queue
to finish (`ovr_SetSynchronizationQueueVk` in the LibOVR headers describes the same rule). The
session had the replay's own queue, so each headset frame waited for the whole backlog of game
frames, and the replay could not submit meanwhile: both mutexes were held across the call. In
session 7 the presenter's loop ran at 24-29 frames a second instead of 72.

**Detached hand-over (`EDEN_VR_XR_QUEUE=1`, build 252).** The device is created with a second
queue of the graphics family and the session is bound to it. The replay writes each picture
into one of three slots (images of the presenter) and never calls the runtime. The presenter's
thread copies the newest slot the GPU has finished into the runtime's images on the second
queue, waits for that copy only, and ends the frame. `vr_xr` reports `handover_*` counters;
`vr_handover_dump` writes the next picture as the runtime's image holds it to the diagnostics directory (see the README).
`EDEN_VR_NULL_RUNTIME=1` runs the same path with no session (stand-in images, 72 hand-overs a
second) for offline timing.

Results:

- Offline, null runtime, Mario Bros. Circuit: 60.0 pairs per second submitted, 59.7 handed
  over, copy 0.45-0.50 ms, no present without a slot, both eyes' pictures intact.
- Headset session 8 (Quest 2 over Link, 72 Hz, one Grand Prix race, about 2,000 draws a pair):
  50-55 pairs per second against 26-35 in session 7's first three minutes. `xrEndFrame`
  0.4-0.5 ms. The presenter's loop held 67-71 frames a second in the good segments and fell to
  46-58 in others; a 12 s sample of its thread has 90% of the time inside `xrWaitFrame`, so
  those dips are the runtime's own pacing, not the hand-over. Copy 0.5-2.7 ms mean, 25-92 ms at
  worst. Driver: "definitely an improvement", with remaining occasional flicker between the
  eyes, texture quality issues and frame-rate drops in traffic.
- `vr_sparse 1 64` against `0 8` in alternating 20 s segments on the headset: 52.8 against 45.9
  pairs per second (three segments each). Blocking binds waited 54-578 ms per segment (longest
  41.7 ms); the default hands them to the GPU and waited for none, with no starved tiles.
- `stereo_fence 4 1` on the headset: one 12 s segment each before the race ended, 34.4 against
  44.1. Not a comparison yet; it stays off.
- In that race the replay thread was idle for 29% of a 12 s sample, and its core's other
  logical processor was 4% busy: the shared-core explanation of the slower replay does not
  hold on the headset, and the replay is no longer the limit there. GPU 74-92% busy, 11.0-11.1
  of 12 GB in use, the Link encoder 20-42% busy.
- One-off command buffers waited for at once (`ImmediateSubmit`): 26-90 per segment, 47-773 ms
  in total, longest 561 ms. In the sample all of them come from `EnsureBacking` ->
  `UploadWholePools` -> `UploadPoolRanges`.

Not valid: the null runtime's numbers for the drive between courses (1.5-32 pairs per second,
copy 17 ms). The driver had put the headset on while the offline build was running, so Link
was sharing the card (GPU 99%, 11.4 of 12 GB).

**Exit crash fixed (build 253).** Closing the emulator after a headset session faulted in
`~VrState`: the headset-sized scratch images were destroyed after the allocator they came
from. They are released before it now.

**Refresh rate (`vr_refresh`, build 250).** The headset offered 72 Hz only. The game makes 60
frames a second, so at 72 Hz every sixth headset frame repeats a game frame. A higher rate has
to be chosen in the Link application before the runtime offers it; `vr_refresh <Hz>` or
`EDEN_VR_REFRESH_HZ` then asks for it. Not exercised.

The build needed four attempts: the compiler crashed once (C1001) and left a damaged
`vk_rasterizer.cpp.obj` that made every later link fail. `libcheck.py` found it by running
`lib.exe` over each object.

## After session 8: pool uploads, paths, leads (20 December 2026, builds 254-255)

**Pool content uploads are not waited for (build 254, `vr_upload`).** `UploadPoolRanges`
submitted its copy and waited for the fence, which is behind everything the replay has
submitted. These were all of session 8's one-off waits (longest 561 ms). The last submit of an
upload is now left to the GPU and its staging buffer is retired after the next submission
completes; `vr_upload 0` restores the wait, and more than 256 MiB of staging held that way
makes an upload wait again. Offline: 458 uploads not waited for in one race, 2 waits left,
60.0 pairs per second, picture intact, no difference between the two settings with the card
to itself. Not run on the headset; `hmd_diag.py` alternates it in the next session.

**Machine paths removed (build 255).** The Qt folder is `-DEGLANTINE_LOCAL_QT_DIR`,
diagnostics write under `EDEN_VR_DUMP_DIR` (default: `vr-dump` in the emulator's dump
directory), and `start-debug-run.ps1` reads one machine's values from an untracked
`start-debug-run.local.ps1`.

**The branch against upstream (build 255).** The branch was then based on `origin/nx2`
(14aa381b, 18 December) and `origin/nx2-experimental` (2468df81), with no upstream changes
omitted. Upstream has since changed; see the repository's branches for the current base.

Leads for what the driver still sees, none confirmed:

- *Flicker between the eyes.* `RecordHeadset` hands the picture over flat whenever the
  presented image has no current right-eye twin, which is the case after any write of that
  image alone. `stereo_nvn` counts these as `race_flat_presents`; `stereo_flatwatch <n>` logs
  the next n with a pass-by-pass trace of the frame after. In session 8's race the pair rate
  equalled the chase-camera present rate in every 30 s window, so such frames were at most one
  or two a window. Offline (build 256) a race's start has three, the three presents without a
  world. `stereo_flatwatch` also describes frames without a main camera while stereo is on
  (build 258: what they drew and which image they presented, next to the frame before). Offline
  these come in runs from the pause menu (4 both-eyes passes against 59, the three window
  images in turn, each handed over as a pair) and not from driving: none in 18 s of a race,
  and none handed over flat in a whole race. So neither explains flicker while driving; the
  counters stay for the headset, where karts are hit and do tricks. During such a run the
  pair goes out with the newest head pose although the world in it was drawn earlier, which
  is wrong for a paused picture but lasts at most 30 frames before the flat panel takes over.
- *Texture quality.* The profile recompresses ASTC textures to BC3 (BC1/BC4/BC5 where the
  channels allow). `startline.sh` captures the same view from the grid for each setting:
  `EDEN_NX2_NVN_BC_REFINE=1` and `EDEN_NX2_NVN_ASTC_STANDIN=bc7` show no visible difference
  from the default in full-resolution crops of the sign, the road and the ticket booth (mean
  absolute difference 0.1-2.4 of 255, most of it animated figures), BC7 holds about 350 MiB
  more in the storage cache, and all three run at 60.0 pairs per second. The stand-in format is
  not what looks wrong. What the crops do show is a road blurred a few metres ahead: the
  profile's anisotropic filtering is "Automatic", which at 1x resolution is the game's own,
  made for a camera above and behind the kart. `EDEN_VR_ANISOTROPY=<2|4|8|16>` (build 256)
  raises it for the session. At 16 the road 10-30 m ahead holds about 10% more detail (mean
  gradient 7.12 against 6.49 in the same crop), the road under the kart is unchanged, and the
  rate stays 60.0 pairs per second offline. A small gain; off unless asked for. (An earlier
  version of this note put the softness down to a 1920x1080 picture. That was wrong: docked,
  the game draws 2560x1440 for each eye, which over the lens's 97 by 64.5 degrees is 26 by 22
  pixels a degree against the panel's 20. The picture has more pixels than the headset shows.)
- *Frame rate in traffic.* On the headset the replay thread was idle 29% of the time and the
  GPU 74-92% busy with Link's compositor and encoder on it: the card is the limit there, not
  the replay. `EDEN_NX2_NVN_GPU_PROFILE=1` on an offline stereo race (build 256): 9.35 ms of
  GPU work a pair on average (56% of the card at 60 pairs a second; p99 10.8), of it passes
  4.6, compute 1.5, copies 1.4, unattributed 1.5; single frames in traffic reach 17-20 ms. The
  main passes draw 2560x1440 for each eye.
- *Handheld mode (`EDEN_VR_HANDHELD=1`, build 257).* Out of its dock the game draws 1920x1080
  for each eye. Same view from the grid, offline, GPU profile on: 9.71 ms of GPU work a pair
  against 11.97 docked (58% against 71% of the card; passes 5.0 against 6.6 ms), 60.0 against
  59.1 pairs per second, frame time p99 17.6 against 19.8 ms. The picture is visibly coarser in
  full-resolution crops of the headset image: stair-stepped edges on the sign's lettering and
  the booth's stripes, and about a quarter less detail on the road ahead (mean gradient 1.31
  against 1.83 across, 3.74 against 4.65 down). A trade of sharpness for about 19% of the
  card's work; off unless asked for, and not run on the headset.

## Headset session 7 and GPU waits (20 December 2026, builds 241-245)

Builds 230-240 are committed. Builds 241-245 were tested offline only; the default change of
build 245 has not been run on the headset.

Headset session 7 (build 240, mirror off, no clock-boost load, Knockout Tour): 26-35 pairs per
second for about three minutes, then 50-55. The driver reported judder, frame-rate drops and
map pop-in. What the log shows for the slow stretch:

- The replay waited for sparse residency binds 87 times for 20 ms or more (20-70 ms typical,
  1,020 ms worst), in bursts every 10-15 seconds. An offline Knockout Tour run logged one.
- The presenter's frame thread fell from 72 to 24-29 headset frames per second, close to the
  pair rate, and returned to 72 afterwards.
- Frame-time causes per 600-frame window: `tex_upload` up to 2,688 ms, `pool_backing` up to
  780 ms, `guest_syncwait` up to 8,119 ms, `replay_exec` 17-22 ms per frame; 10-12 submissions
  in flight on the GPU against 4-6 offline.
- Device budget 8.5-9.0 GB (the headset software holds about 1 GB), usage 7.8-8.5 GB, 8,502
  pressure evictions, no spills to host memory.

The memory limit alone does not reproduce it: `vr_vram_squeeze 1300` in an offline Knockout Tour
race kept 59.9 pairs per second with 973 pressure evictions.

A sparse bind for an image the current submission has already used was waited for with a fence.
That bind is ordered after everything the replay has submitted, so the wait drains the GPU.
Offline it costs 0.3-1 ms; with the headset compositor and encoder sharing the GPU it cost
20-70 ms. Offline, about half of all sparse binds took this path (119 of 247 in one boot and
race) and none was waited for because too many were pending. Build 245 hands these binds to the
GPU like first-use binds and allows 64 pending (`vr_sparse <0|1> [pending]`; upstream behaviour
is `vr_sparse 0 8`). Upstream keeps the wait deliberately ("preserve same-flight fence
fallback") without stating a reason. The order on the GPU is the same either way; released
pages are returned when the bind completes instead of at once. Two Grand Prix races between
courses with the switch on: 1,125 binds handed over, no starved tiles, no errors, picture
normal. Not compared on the headset.

Still open from this session:

- In a static scene the replay took 14.6 ms per frame on the headset against 7-10 ms offline
  at the same draw count. Moving the mount offline at 60 Hz did not change the rate, so head
  motion is not the cause. See the shared core below for one candidate.
- One-off submits that wait for their fence (`ImmediateSubmit`, 1.6-3.6 per second while new
  ground streams in) also drain the GPU. Their callers were not separated.
- The sections between courses are limited by the replay thread without a headset: about
  2,000-2,800 draws per frame, replay 14.5-17.7 ms, 47-58 pairs per second offline. With stereo
  off the same section ran at 53 frames per second with replay 12.6-13.5 ms, so the second eye
  adds about 2 ms and the rest is the single replay thread. The profile is flat
  (`DrawContext::PrepareDraw` 63% of busy time, `BuildDescriptors` 26%); `NvnEncode` is idle.
  Guest threads are not saturated (busiest 47% of a core).
- Frame timeline of that drive (`vr_timeline`, build 248; `tl.py`), medians per frame: the
  replay records the scene's list for 12.7 ms, then waits 3.0 ms for the next one. The game is
  ready to wait for its fence 12.4 ms after it submitted, is released when the replay has
  recorded the frame (the early fence), and needs another 2.3 ms to hand over the next list:
  1.6 ms of that is `QueueSubmitCommands` flattening about 190,000 command words
  (`ExpandLocked` 1.1 ms, the uniform snapshot 0.4 ms). So the period is the replay time plus
  the hand-over while the replay is the slower side, and the game's own 14.7 ms otherwise.
- `stereo_fence <window> 1` (build 249, off by default) releases a fence wait once the replay
  has recorded the submission of the wait before it, so the game hands over the next frame
  while the replay still records this one. Where the game is as slow as the replay (the drive
  between courses offline) it changes nothing: 18.5-18.6 ms a frame with, 18.2-19.3 without.
  With the replay slowed as on the headset (next item) it took 54.2 to 59.8 pairs per second
  while driving (four alternating 12 s segments each; twin releases, stale targets and eye
  passes per pair unchanged, picture normal). Cost: the game runs up to a frame further ahead
  of the picture (controller latency; the head pose is applied by the replay and is not
  affected), and the frame's timestamp reports are not previewed when the game is released.
  Not run on the headset.
- The replay thread is pinned to one core (logical processors 28-29). A busy loop on the other
  processor of that core (`burn.py 29`) slowed the replay from 12.7 to 15.9-16.4 ms and the
  rate from 60 to 51-53 pairs per second; the same loop on an unrelated processor did not
  (13.2-13.5 ms). The headset software (`OVRServer_x64`, 538 threads, normal priority, all
  processors) can land there, which would account for much of the 1.4 times above. Not shown
  on the headset: `hmd_diag.py` now records the load of every logical processor.
- One boot of build 248 stopped at the title screen with a null call inside the game
  (`Drive.nss`, 20 s after launch). The next boot of the same build was normal and no earlier
  log has it. Log kept as `boot248-guestcrash.log`.
- A Link session with nobody wearing the headset stays in session state 1 and submits no
  frames, so the hand-over cannot be measured without the driver.

Diagnostics added:

- `vr_vma_dump` (build 241): the next heartbeat writes the replay allocator's statistics, each
  allocation tagged with its kind, to `EDEN_VR_VMA_DUMP`. An offline race held 7.9 GB on the
  device: storage images 5,013 MiB, sparse pages 1,744, pool buffers 587, mirrors 232, other
  196, shadows 124. Render targets take 1,090 MiB, about 750 MiB of it unused for 1,800 presents
  but still held by game textures.
- `vr_pressure <reserve % 1..40> <idle presents 16..3600>` (build 242): the share of the device
  budget the storage trim keeps free and the idle time before it sheds an image. Defaults 15
  and 60, unchanged. Not tuned: the slow stretch was not caused by the trim.
- `vr_xr` (builds 243-244): time in `xrWaitFrame`, `xrBeginFrame`, `xrEndFrame`, swapchain
  acquire, wait and release, each with the time spent waiting for the presenter's and the
  queue's mutex; queue submits; and every place the replay waits for the GPU (sparse binds by
  reason, image waits, segment waits, one-off submits). Reading clears the maxima.

External development scripts (not included in this repository): `hmd_diag.py <out.log>` waits for a stereo race on the headset,
records `vr_xr`, samples `NvnReplay` and `VrFrames` once and compares `vr_sparse` and
`stereo_fence` settings in alternating segments; `gpuwaits.py`, `modeab.py` and `lagab.py` do
the same offline; `wiggle.py` moves the mount; `tl.py <seconds>` switches the frame timeline on
and reports the frame model above; `next_race.sh` drives a Grand Prix to its next race.

## Early fence and the frame model (20 December 2026, builds 230-240)

Committed on `vr/nvn-port`. Build 240 ran on the headset in session 7 (section above).

Frame model for a stereo race, from `EDEN_NX2_NVN_TIMELINE=1` timelines: the game waits
(`nvnSyncWait`) for the previous frame's fence before it submits the next frame, so the period
is `G + R + tail`.

- `G`: the game's submit work after the fence wake, about 2.5 ms (mostly `QueueSubmitCommands`).
- `R`: the replay thread recording the heavy submission, 12-14.5 ms stereo (10.4 ms mono).
- tail: the GPU finishing after the replay ends, about 3 ms (5-7 ms with `-MaxClock`).

The GPU keeps up with the replay and guest threads are not the limit (busiest 46% of a core).
Per frame MKW submits a short list, the heavy list (about 165k words), a 4-word fence
submission, the present, then two 7-word lists.

Early fence (builds 236-238, `stereo_fence <0..64>`, default 4, 0 turns it off): during a
stereo race only (`nvn_stereo.race`), a sync wait is satisfied once the replay has recorded the
fenced submission and at most `window` submissions are still incomplete on the GPU. With 4 the
previous frame's present is complete, so the game is never more than the frame being finished
ahead of the GPU. This removes the tail from the period.

- `CounterEngine::Preview` writes provisional timestamp reports before the final submit, so
  the game does not read stale reports after an early release; `Complete` overwrites them.
- Readbacks written at completion are one frame staler than before for a released wait.
- Measured in one session by toggling the switch (`abtest.py`, `driveab.py`): idling on the
  start line 52.7-53.5 pairs/s off, 59.7-59.9 on (build 236); build 237 driving with `A` held
  48.0-50.3 off, 57.9-59.9 on. Eye passes per frame, `twins_released`,
  `stale_targets_released` and device memory were unchanged, and same-position screenshots
  differ between settings no more than between two shots of one setting (`shotab.py`).

Other changes in this range:

- Build 233's image-binding section cache was slower (44.5-47.9 pairs/s) and is off unless
  `EDEN_NX2_TRY_IMAGE_CACHE` is set. Kept from it: per-stage `queries_ok` revalidation,
  the per-present `PollTick` cache and `Storage::pool_cache` with `pools_epoch`.
- `stereo_nvn` reports `es_*` early-submit counters (about 9.8 pieces and 5 suspends per frame,
  886 µs per frame) and `early_fence_hits`. `stereo_submit` stays 700/1500 µs.
- `guest_threads` debug-server tool; `vr_turbo <0|1>` pauses the `-MaxClock` GPU load. The
  build 236 handler was unreachable behind the `vr` prefix branch, so its "no difference"
  result was not a test; fixed in build 238.
- `ControlServer::Instance` and `CameraHook::Instance` are never destroyed, and `Stop` shuts
  down the connected client. Both were function-local statics destroyed before the system that
  shuts them down: a clean close ended in `std::terminate` (joinable thread), and behind that
  in a heap fault under `CameraHook::Shutdown` (build 239).
- `start-debug-run.ps1` drops a running WSL's clean file cache at launch and once a minute
  while the emulator runs (`-KeepWslCache` turns it off).

Device memory under a squeeze (build 240). `vr_vram_squeeze <MiB>` takes that much off the
device memory budget the replay sees, to reproduce offline what a headset compositor or other
programs leave it. The storage trim treats use above 85% of the budget as pressure; a race
sits about 240 MiB under that line offline, and saved headset logs show it at the line
(budget 10,066-10,086 MiB, used 8,900-9,190 MiB).

- Lapping Mario Bros. Circuit with squeezes of 500 to 2,000 MiB, the storage cache fell from
  3,749 to about 1,900 MiB and the pair rate stayed at 59.5-60.0 (frame p95 under 18 ms,
  one 47.8 ms p99 at 2,000 MiB). A shrinking budget alone therefore does not reproduce the
  stutter reported on the headset; this does not cover real VRAM overcommit or host paging.
- A hard cache cap is different: `EDEN_NX2_NVN_STORAGE_BUDGET_MIB=2560` gave 25.6-42.1
  pairs/s while driving, with texture uploads, pool rebacking and right-eye twin releases
  every window. Do not lower the cap to save memory.
- `EDEN_NX2_NVN_STORAGE_CENSUS=1` in a race: cache 3,921 MiB (live textures 3,084, idle
  rebuildable 836), sparse pages bound 1,737 MiB, render targets 1,090 MiB of which 751 MiB
  were unused for over 1,800 presents but still held by game textures, right-eye twins 214 MiB.

Clock-boost load (`-MaxClock`, `vr_turbo`): with the early fence on it gives no pair-rate gain
(59.7 on, 60.0 off while lapping) and raises GPU utilisation from 38-47% to 84-95%.
`bench_run.sh` no longer passes it by default; leave it off on the headset.

Test driving: Smart Steering makes a held `A` lap the track (`smartsteer.sh`: pause, `X`
Settings/Controller, Right, back, resume). The setting is not written to the save, so it
is needed on every boot. Without it the kart wedges against a wall within seconds and no new
scenery loads. Lapping, the early fence measured 59.8-59.9 pairs/s on and 50.5-57.4 off.
Known cosmetic fault seen there: the values column of the in-race Settings/Controller menu
is not drawn in the mirrored picture (only "Off" of Auto-Use Item showed).

Measurement rules learned here:

- Run-to-run pair rates differ by about ±3 pairs/s; compare changes inside one session.
- WSL's page cache grows to 15-28 GB and takes it from the Windows host (3 GB free RAM during
  one run). That costs 10-20% of the pair rate and caused a `bad_alloc` and a
  `VK_ERROR_OUT_OF_DEVICE_MEMORY` at boot. Drop it before a run:
  `sudo -n sh -c 'sync; echo 3 > /proc/sys/vm/drop_caches; echo 1 > /proc/sys/vm/compact_memory'`.
- A race holds about 8.4 GB of the 9.8 GB device budget and commits about 27 GB. With the
  desktop's other programs (compositor 1.1 GB, a QML app 0.9 GB, a DAW 0.3 GB) the 12 GB card
  was at 11.6 GB, before any headset compositor. One session lost about 10% of its pair rate
  partway through with no change on the emulator's side while those programs were in use.
- Do not sample `*` with the built-in sampler: it suspends the debug server's own thread.

## Replay CPU optimisation and memory rules (20 December 2026, builds 190-229)

Branch `vr/nvn-port` (local only, tip `1370f477` plus uncommitted work).

Memory and long-session stability (builds 190-192):

- Build 190 tried releasing a superseded render target's right-eye twin after four presents
  and trimming storage within four presents. On the headset the game changes its render size
  repeatedly during a race; this released targets still in use every few frames
  (`twins_released` 3,907 in two and a half minutes, frame times reaching 2.4 s, 27 falling to
  2-5 pairs/s with device usage under budget). Reverted.
- Build 191 keeps the build 188 idle rule (60 presents under device pressure, 300 otherwise)
  and demotes an idle stereo target's owner image once its twin is gone and the storage cache
  is still over target. Build 192 updates the owner's last-used present with the twin's.
- `vr_mirror 0` presents only to the headset and skips desktop frame acquisition and
  composition whenever an OpenXR image is acquired. Offline verification: `vr_direct_frames`
  equals the stereo pairs with zero desktop presents. Ten Knockout Tour rounds held 26-33
  pairs/s with 33 twins (214 MiB) and 1.0-7.7 GB device headroom; the game kept one render
  size for that run.

Replay thread CPU cost (builds 193-225). The replay thread (`NvnReplay`) records each guest
submission into Vulkan commands and is the stereo bottleneck (GPU busy about 9.5 ms/frame
against replay about 13 ms/frame). Uncommitted local changes:

- Foreground and backend threads pinned to full physical cores on the primary CCD, guest cores
  on the support CCD (`common/cpu_layout.h`, `StartNx2CpuLayout`).
- `PhysicalCore::Idle`: the clock is read once per batch of 64 `CpuRelax` pauses; override with
  `EDEN_NX2_IDLE_SPIN_US`.
- Draw recording: raw `Storage*` in `TextureSlot`, two-way `ResolveBufferCached` range cache,
  `UseImage` hint, inlined `flight_ptr`, fast `SnapshotUniform`, inline `EnsureBacking` check
  in `ResolvePoolRange`, 8-page `PoolWrittenSince` summaries with super-block generations.
- Storage and command tracking: present-gated `EndSubmission` texture-slot cleanup,
  `storage_cache` for all sources, `UniformSnapshotShared` write-generation cache,
  `ApplyMirrors` fast path, lazy `TransformInverseCameraBlocks`, duplicate `DetectGuestChange`
  removal, `ArmRuns` batching, descriptor-layout prefetch in `BuildDescriptors`.

Measurements vary with the track section. Fixed 600-pair windows aligned to pair multiples
after frame-count menu navigation (`benchrace.py`, `measure_now.py`) are the comparison:
build 210 43.6-43.7 pairs/s; build 214 44.5-45.1 pairs/s with frame mean 21.77 ms and
replay_exec 15.1 ms/frame; build 219 53.1-54.3 pairs/s in one race section with frame mean
18.5 ms, replay_exec 12.25 ms/frame and guest_syncwait 0.49 ms/frame. A late-race section
measured 53.8 FPS mean (18.6 ms), replay_exec 13.25 ms/frame, guest_syncwait 2.7 ms/frame and
GPU busy about 9.5 ms/present.

Compiler flags: `/GL /arch:AVX2` compile with the VS 18 `/LTCG` link (VS 2022 compile toolset,
VS 18 link libraries and linker as the bundled Qt requires) gained about 1.5-2 pairs/s over the
normal `/O2 /Ob3` build on the same windows: build 227 45.1 and 46.7 pairs/s, build 228 46.6
and 48.7 pairs/s (pairs 4200-4800 and 4800-5400). Keep `/DEBUG` on the link so the PDB resolves
in the sampler.

PGO (`/LTCG:PGINSTRUMENT`) was tried and abandoned: the tiny test flow works, but the
instrumented eglantine runs under 1 FPS at the title screen (84 presents in about 4.5 minutes),
too slow to train the race path. The instrumented binary also needs `pgort140.dll` beside it.

Rejected experiments (reverted): linear vertex-stage range dedup, incremental texture-slot
list cleanup, `TextureSlotLive` in `EndSubmission`, single-entry MRU in `ResolveBufferCached`,
iterating `fresh` programs in `BeginSubmission`, `stereo_submit` 6000/6000 (hurt) and 2500/2500
(neutral), and disabling mirrors (no gain).

## Earlier local status (19 December 2026, builds 167-186): first headset runs

Branch `vr/nvn-port` (local only, tip `ee591481`).

Build 168 was the first run on a real Quest 2 through Link: the hand-over works, the image is
3D and coherent, head tracking works, 71.8 Hz with about 50 new pairs a second at first. The
faults seen there, and what was done about each:

| Seen on the headset | Cause | Change |
|---|---|---|
| The kart's shadow lies ahead of it; things float off the ground | Passes that keep their own copy of the game's camera: the lighting pass's view-to-shadow matrices, the fog volume, the blob shadows' instance table, the light volumes | `TransformShadowCascades`, `TransformVolumeCamera`, `TransformInstanceTable`, `TransformLightVolumeCamera`, the placement form in `TransformCameraForms`; banks of up to 32 KiB are looked at |
| The rate falls from 50 to 11-16 pairs/s after some minutes and textures degrade | Right-eye twins were never released: 2 GiB in ten minutes, device memory over its budget (about 9.4 GB with Link running) | The storage trim gives back the twin of an image nothing has used for 300 presents (60 under pressure) |
| Menus do not line up between the eyes | Grids cut out by scissors meant for the flat screen; preview models drawn with the driver-seat offset | Stereo only while the game draws with the camera behind the kart (`IsChaseProjection`: lens shift p6 = -0.18); every other frame is the game's picture on the flat panel. `stereo_raceonly 0` turns that off |
| The camera is not in the driver's head | Default mount ahead of the helmet at wheel height | `vr_tuning.mount` = 0, 8 degrees up, 0, 0, 0, 5.1 forward |
| (found offline) the right eye's sky is washed yellow | `PushEyePlan` pushed nothing for a compute layout with an update template, so the right eye's dispatch redid the left's and its twins stayed as made | It pushes through the template |

Also: the head's poses and the camera offset are read as one sample (`headset_sample_mutex`), the
2D interface goes onto the panel on this path (`ui_cameras` in `stereo_nvn`), and the storage
census counts the twins.

Measured offline (stand-in headset, 1x, bench frustums) with build 186: 38-42 pairs/s at the
Mario Bros. Circuit start line, 33-46 while driving Knockout Tour (Golden Rally), 24-28 in dense
traffic; menus are flat at 60 presents/s. Fifteen minutes through two races and the menus
between: 56-228 MiB of twins, device usage 8.4-8.8 GB of 9.6-9.7 GB.

Layouts read from the shaders (dump with `EDEN_NX2_NVN_DUMP_SPIRV=<dir>` and an empty
`EDEN_NX2_NVN_CACHE_DIR`, decompile with `spirv-cross --version 450 --vulkan-semantics`):

- Fog volume, compute `b5ced5bfc9196e6b`, bank 3 of `0x2800`: camera-to-world rows at 0,
  position at `0x30`, lens `{2/fx, 2/fy, p2/p0, p6/p5}` at `0x40`.
- Lighting pass, fragment `1814fe19f38c228c`, bank 3 of `0x300`: cascade matrices (game view
  space to shadow map) at 0, `0x40`, `0x80`; camera at `0x1e0`; last cascade index at `0x21c`;
  light direction in view space at `0x230`; shadow-mask lens at `0x280`.
- Blob shadows, `vs=3f95967a4b2f56b1 fs=1c4ead4430da6d5d`, storage table of `0x14000`: `0xa0`
  bytes a record, model-view-projection at 0, its inverse at `0x40`.
- Light volumes, `vs=58792ff71efc595c fs=0ea55c2ccf26d1ca`: bank 3 of `0x100` with the camera's
  position at `0x80` and forward at `0xa0`; bank 4 of `0x4800`, `0x60` bytes a volume, world
  centre at 0, view-space placement rows at `0x30`.

Diagnostics added: `stereo_cascades`, `stereo_volume`, `stereo_blobs` (0|1), `stereo_refs`,
`stereo_dbg` bits 8192 (large graphics banks left alone), 16384 (large compute banks), 32768
(instance tables). Scripts: `play_hmd.sh` (headset session waiting at the title screen),
`ktrun.sh` and `memwatch.sh` (memory while driving), `refstep.sh`, `mountsweep.sh`, `ab3.py`.

**At the time of the build 186 handoff:** the changes since 168 awaited headset review. The rate is
below the 60 aimed at. `TransformCompactDepthCamera` wants a bank of exactly `0x90` bytes and
never matches on this path; four camera-reading dispatches that write buffers run once and are
shared by both eyes (`cs=099496f91647d109`, `253b05a63c1ef1da`, `7ec3af5f560f42b3`,
`d142308ec9273655`).

## Earlier local status (19 December 2026, builds 125-166): stereo on the NVN replay

Branch `vr/nvn-port` (local only). Stereo now runs on the VTX-HLE (NVN) replay instead of the
emulated GPU, merged onto `origin/nx2-experimental` (`2468df81`).

Design:

- The left eye is the game's own render, drawn with the left-eye camera. Every render target an
  eye-dependent draw reaches owns a host-only right-eye twin (`Storage::eye`).
- In-pass commands are tee'd into a secondary command buffer that is executed in a second render
  pass over the twin framebuffer at `EndPass`. Only descriptors differ per eye: private copies of
  the camera banks, and sampled textures read from their twin.
- Image-only compute dispatches run once more for the right eye; buffer-writing ones run once.
- The present hands the pair to the headset (`Recorder::RecordHeadset`): each eye is scaled into
  an eye-sized picture and copied into the runtime's image. A thread of the presenter submits the
  session's frames at the headset's rate with the pair last released and the poses and frustums
  it was rendered with, so the replay never waits for the compositor. A frame without a current
  right eye (menus, loading) goes out as the flat panel.

Measured at the Mario Bros. Circuit start line, 1x, bench frustums, `-NoHeadset`:

| Path | Rate |
|---|---|
| Emulated GPU, stereo (builds 119-124) | 12-16 pairs/s |
| NVN replay before the experimental merge, stereo | 18-20 pairs/s |
| NVN replay, flat (build 166) | 48-53 FPS |
| NVN replay, stereo (build 166) | 43-49 pairs/s, about 50 while driving |

Both eyes are complete (scene, clouds, bloom, HUD); left and right screenshot means are 152/152.
With the stand-in below, 5531 of 5535 frames delivered a pair.

Faults found after the merge, for the next one:

- Upstream's cached-view shortcut in `BuildDescriptors` bound the left view for both eyes; a
  target with an eye twin now goes through `FinishImages`.
- A render condition begun in the open pass was not begun in the right eye's secondary (a
  secondary inherits none), so the game's gated clear of the scene ran unconditionally and
  blacked the right eye.
- Masked clears run a pass of their own and only named the game's image.

Speed work on the replay thread: an eye's camera bank copies are found by the submission's
uniform snapshot instead of reading and comparing the 40 KiB lens bank per draw, and
`TransformCameraForms` rejects a block for all forms with one range search.

Diagnostics (all off by default): `stereo_trace`, `stereo_show <n>`, `stereo_stop <n>`,
`stereo_dbg <bits>`, `stereo_eye 0|1`, and `EDEN_VR_FAKE_HEADSET=1` with `stereo_dbg 4096`, which
gives the hand-over stand-in images the size of a Quest 2 eye so screenshots show what the
headset would be sent. At the time, external test scripts (`vrcheck.sh`, `drive2.sh`,
`run_vr.sh`, `run_flat.sh`, `profthread.sh`) lived outside the repository.

Builds pass the Windows GUI build, CTest 1/1 and the WSL ASan/UBSan camera tests.

**Not yet done:** the headset hand-over has not run against a real runtime (Quest Link answered
`xrGetSystem -35` throughout); the stand-in covers the Vulkan side only. Head-pose and camera
offset are published by the presenter's thread in two steps, so a frame can pair a new pose with
the previous offset. UI retarget by shader hash is still deferred on this path.

## Earlier local status (11 November 2026, builds 120-124)

Four session-only switches, all default **off**, each A/B-tested offline (`-NoHeadset`, bench
frustums, stationary Mario Bros. Circuit start line, mirror on; `vr-tests/ab120`-`ab124`):

- **`stereo_canonical 1`**: the guest's own draws and dispatches run inside a canonical left-eye
  `ProbeEyeScope` that still performs canonical detection (`detected_geometry`, camera
  references), so only the right eye is replayed. The restore configure stays under that scope.
  `FinishFrame` copies the guest's final image into the left output. Frames without a scene target
  are counted as `canonical_missing` and use the fallback quad. Measured **12.5-12.8 → 15.9-16.2
  pairs/s (~+25%)** at similar draw counts, zero missing pairs. Eye disparity grids are identical
  to the two-replay baseline (infinity shift 236 px, near ground 244-264 px), so the left output is
  a real left eye. The left eye is now the game's full render, including the cloud layer.
- **`stereo_history 1`**: verified source bug. Eye uploads previously moved previous-frame cameras
  (bank 4 0x150-0x200, bank 3 0x1c0/0x230) to the eye's own offset and lens. Eyes sample the
  canonical images as history, which were rendered with the game camera, or with last frame's
  left eye under `stereo_canonical`. History now describes that render
  (`TransformCameraBank(..., previous_frustum)`). Linux ASan/UBSan tests cover all three cases.
  The stationary bench cannot show a motion difference; head motion in the HMD is the real test.
- **`stereo_camcompute 1`**: replay image-only compute that read the main camera, including 3D
  outputs (new 3D descriptor remap). Per-key logs show the froxel volume program
  `01ad1b7420094292` (64x36x256 RGBA16F + R8) carries **no recognised camera form**, so it is not
  replayed. The switch currently changes nothing; froxel camera layout is still unidentified.
- **`stereo_bloom 1`**: admit small 16:9 HDR colour levels (RGBA16F/B10G11R11F, width >= 32) as
  dependency targets. Previously the 480x272...32x17 bloom pyramid was rejected, so eyes added
  the canonical camera's bloom over a different framing, producing the hazy sky. A first version
  also admitted the R32 depth pyramid and turned lit geometry into dark silhouettes; it was
  restricted to HDR colour. The eyes now show a clean blue sky with correct lighting.
- Remaining eye mismatch: **clouds**. They are drawn in the forward pass (draws ~1404-2176) of
  the canonical render but are absent from every replayed eye, in both baseline and canonical
  modes. With `stereo_canonical` only the left eye therefore has clouds. Rejecting the 32
  recorded forward-pass shaders did not remove them (the manifest list is capped), so the cloud
  program is still unidentified.

Builds 120-124 passed the Windows GUI build, CTest 1/1 and the standalone ASan/UBSan suite. None
of these switches has been HMD-tested yet.

## Earlier local status (10 November 2026, build 119)

Build 119 adds session-only **`vr_mirror 0|1`** (default 1), without dropping guest rendering:

- With a running XR presenter, `vr_mirror 0` avoids the desktop frame queue and Windows swapchain
  presentation. An available continuous pair with valid per-eye frustums and one accelerated
  display layer goes directly to the existing headset copy/submission path; the desktop-scale
  composition is omitted as well. The desktop window stops updating; this is not a third eye.
- Display-source selection and frame-dump bookkeeping still run through `AccelerateDisplay`,
  otherwise the next pair's final output selection could silently change. Missing pairs and
  multilayer/nonaccelerated frames use a separately owned offscreen composition image, never a
  desktop present semaphore, so loading/menu fallback panels continue to work.
- Guest draws/dispatches, applet capture, requested screenshots, frame notifications and renderer
  resource ticks are retained. No eye resolution, runtime frustum or game-quality setting changes.
  Frame generation is not run on the headset-only offscreen path and is not counted as real FPS.
- `vr` exposes `mirror_frames`, `vr_direct_frames` and `vr_offscreen_frames` for route verification.
  A null canonical image is accepted only for submitting an already available private pair; a
  withdrawn pair falls back to event polling rather than an invalid image copy.
- Windows GUI/CTest 1/1, Linux ASan/UBSan and whitespace checks pass. Standalone tests exercise all
  **64** presentation-policy combinations, including absent XR, missing pairs, multiple layers
  and failed display acceleration. The desktop path remains the default outside this opt-in mode.
- HMD startup validation on owned PID 170656: 54 direct stereo submissions, 416 offscreen frames,
  374 successful fallback quad submissions and only one initial desktop frame. A prior idle run
  ended at its 1800s watchdog; a subsequent run that missed the headset at Vulkan startup was
  stopped rather than treated as a performance result. The successful run followed a fresh
  Quest 2 probe.
- Six no-input ON/OFF measurement windows confirm that all three OFF windows record **zero
  desktop mirror frames**, with direct-pair or offscreen fallback counters advancing instead.
  However, the user moved through menus/course loading during the measurement: paired rates
  span roughly 11–49/s across different workloads, so averaging them would be misleading. The
  first adjacent 3D windows measured **11.87/s ON and 12.10/s OFF**, with different draw counts.
  No reliable major speedup is established. `mirror119.json` retains the counters and draw counts;
  this is not a 30/60-FPS gameplay claim. The final setting was restored to **mirror OFF** for the
  user's continued headset test. The HMD boot helper now selects OFF; offline bench boot keeps ON.

The user's build-118 feedback remains: definite progress, but missing background models/textures
when looking around, remaining artifacts and very slow rendering. Mirror removal cannot restore
geometry absent from the game's original visibility/draw lists. The current per-eye draw replay
still consumes those lists, and image-dependent compute replay deliberately excludes global-memory
and written-storage side effects. Correct head-tracked/wider visibility generation, streaming/LOD
and scene-render synchronization remain separate work; skipping the desktop is not a culling fix.

Build 117 fixes a verified missed compute-camera upload:

- Native program `d50866f882ea78b5` (captured shader `23c09011263cf658`) writes a 120x68 R8
  depth-driven distance mask. Capture `capture-1794337820-003`, dispatch 95, carries a **144-byte
  bank 3**: camera-to-world at 0, inverse focal lengths and UV-space lens centre at 0x30, and a
  duplicate camera position at 0x40. The old compute upload gate required at least 0x260 bytes,
  so this entire camera/lens block stayed canonical in the eye dispatches.
- A private-upload transform requires the exact size and a matching recent main camera,
  projection-derived lens and duplicate position. It changes the camera, lens and eye position
  together; depth, distance/material constants and padding from 0x4c onward remain byte-identical.
  The scalar UV centre follows the observed shader arithmetic, not the shadow mask's different
  tangent-space convention. `stereo_depthray 0|1` provides A/B; status counts matching uploads.
- Build 117 passes Windows GUI/CTest 1/1, Linux ASan/UBSan and whitespace checks. Tests cover both
  asymmetric lenses, eye offsets, camera/lens/position agreement, untouched tail bytes, malformed
  and unrecognized blocks, and complete bypass rather than partial mutation when disabled.
- Stationary race OFF/ON/OFF captures `capture-1794339656-002/003/004`: ON changes **541 left /
  294 right** R8 cells relative to the first OFF; the second OFF differs by only **4 / 2** cells.
  This demonstrates a controlled change in the replayed GPU mask, not just a host-side matcher.
  Zero-separation/native-lens control `-005` (UI retargeting disabled) produces **pixel-identical
  1920x1080 eyes** and identical R8 masks. Normal separation, UI and the diagnostic frustum were
  restored afterward. This does **not** establish that the remaining headlight, sky, contact
  occlusion or temporal artifacts are resolved, nor is it a new headset-quality validation.
- Build 118 preserves the legacy flat-menu stall counter after its initial wait, rather than
  restarting that wait after each panel submission. Continuous live fallback already bypasses
  the wait. Its final Windows GUI build/CTest 1/1 and Linux ASan/UBSan pass. The actual fallback
  quad still needs a focused/worn-headset test. All owned emulator processes were stopped after
  the bounded offline tests; firmware, the test session's marker file, saved graphics settings and remotes were not
  changed. No new commits or pushes were made.

Discarded diagnostics/optimizations:

- Build 115's world-scissor expansion did not identify partial world scissors in captured title
  or race frames; the experiment and control were removed. Two restored shader ablations were
  inconclusive because the animated title changed scene; neither key is labelled as the headlight.
- Build 116's exact-bank transformation cache passed equivalence tests and reached 70–94% cache
  hits, but alternating eight-second offline windows showed no reliable end-to-end improvement:
  approximately 12 pairs/s at the start line and 20 pairs/s after driving away. It was removed,
  including its controls and counters. These measurements are **not HMD FPS** and do not meet the
  30/60 genuine-stereo-FPS goal.

Build 114 addresses two observed presentation failures without changing the fused runtime lenses:

- Missing continuous pairs no longer enter the legacy alternating-eye path. Mono/loading frames
  use an OpenXR quad visible to both eyes, with the same 3.2m x 1.8m size at 2m as the remapped
  interface. The runtime supplies each lens's correct projection instead of receiving identical
  full-view images. `vr` reports successfully submitted quad layers as `panels`.
- `stereo_live 1 0` runs until explicitly disabled or the process exits. The existing default
  600-frame and explicit 1..3600-frame diagnostic limits remain available; changing the limit
  resets its budget. This removes the observed 3600-pair expiry during race loading. Emulator
  runs are still bounded separately by the owned-process watchdog.
- Windows GUI build and CTest 1/1, Linux ASan/UBSan and whitespace checks pass. Regression tests
  compare the fallback quad's projected corners/centre against the per-eye UI mapping with
  asymmetric lenses, and exercise 10,000 session-budget steps plus exact bounded expiry.
- An offline run rendered more than 3,700 new pairs without expiry; the later build-116 run
  exceeded 15,000 total live pairs with session mode still enabled. No re-arming helper was used.
- The Quest 2 probe reports 2080x2096 per eye, but the new runtime session remains IDLE while
  the headset is not being worn. Quad submission and visual fusion are therefore **not yet
  headset-verified**. Offline title capture `capture-1794337411-001` retains one logo/prompt per
  eye and exposes remaining headlight rectangles and atmospheric differences.

Builds 111–113 performance work:

- Reverted the canonical-descriptor-restore experiment: immediate versus deferred restore did
  not provide a measured benefit.
- A first-float prefilter in the camera-form scan is equivalent to the full comparison, including
  its existing relative tolerance. A randomized equivalence regression catches a deliberately
  widened-tolerance mutation. Camera override sampling fell from 13.8% to 7.5% on GPUBack.
- The race start-line bottleneck includes front-thread waits for GPU-written command-list pages.
  Bursty work left the RTX 3080 Ti at approximately 390MHz/P8. Session-only
  `EDEN_VR_FORCE_MAX_CLOCK=1` (`start-debug-run.ps1 -MaxClock`) enables the existing renderer turbo
  mode without changing saved settings; clocks reached approximately 1935MHz/P0. Start-line flat
  presentation rose from 10.7 to 31–32/s, but stereo remained approximately 12 pairs/s. This is
  **not** the 30/60 genuine-stereo-FPS target. Build 113 submitted 3600 HMD pairs before the old
  limit expired, confirming that the limit itself was one source of the race-start stereo loss.

Build 100 was also tested through OpenXR: 110 rendered and submitted pairs in 8.001 seconds,
**13.75 real pairs/s**, with zero missing pairs and zero new image allocations in the measured
window. The user found the first menu reasonably good and slightly faster, but character/course
selection wrong, a duplicated character, and substantial race artifacts. The 30/60 genuine-FPS
goal remains open; flat race throughput around 32 FPS also indicates a non-stereo bottleneck.

Builds 101–109 address the newly observed camera and selection-screen failures:

- Build 101 accepts the captured race projection's **0.2 near plane**, including its short-range
  variant. The previous matcher accepted only 0.1 and 1.0 and missed the race camera entirely.
  Build-101 race capture `capture-1794325206-001` records valid per-eye frustums and **1,985
  transformed camera draws per eye**, versus zero in the earlier failing race capture. Depth rows
  are preserved and the near-0.2 case has standalone and captured-bank regression coverage.
- Character and vehicle previews use a strictly matched 2.0992775/3.7320509, near-0.1 menu
  projection. Those models now map onto the same head-locked panel as the 2D UI without inheriting
  the driver/head world translation. This is intentionally limited to the exact preview camera;
  the race-camera rejection test protects the world path. The measured roughly 264-pixel course/UI
  shift is consistent with the nominal 2m panel plus the Quest lens asymmetry, not an IPD tune.
- Course selection has no 3D scene framebuffer, so earlier frames produced no eye targets at all.
  After the observed offscreen prerender sequence, a validated fullscreen UI family may bootstrap
  private colour images. Additional observed UI shader families are included by exact camera
  validation. UI-only frames no longer dereference missing scene/depth attachments.
- The initial course UI pass is a fullscreen background pass, not the foreground panel. Replaying
  it produced a second map behind the remapped interface. Build 108 instead clears that private
  target, omits only its initial background pass, and uses a linear scaled blit of the completed
  canonical background into the computed per-eye panel rectangle before the foreground pass.
  `capture-1794329053-001` shows one map, one set of thumbnails/text/icons and no fullscreen
  duplicate per eye. Character capture `capture-1794327337-001` retains its 3D background and one
  preview model per eye. Headset comfort for builds 101–109 remains **unverified**.
- The temporary per-draw UI instrumentation was removed after identifying the background pass;
  bounded pass-boundary UI progress captures remain available. Build 109 restores the normal
  capture size/overhead. No resolution reduction, frame generation or reprojection is counted as
  genuine FPS.

Builds 96–100 add:

- A private graphics-image pool, **256 MiB / 96 entries**, keyed by complete supported creation
  properties. Only resources returned after the existing pair-completion wait can be reused;
  the previous presented image stays checked out until its headset blit completes. Views and
  borrowed framebuffers are released before recycling their attachments. Idle entries may be
  evicted to maintain the cap. Canonical images, shaders and resolution are unchanged.
  `stereo_reuse 0|1` provides A/B, and status exposes allocations, reuses and retained bytes.
- Alternating eight-second no-headset windows in build 96 measured reuse OFF at 15.34/14.87
  pairs/s and ON at 18.00/17.75, with zero new image allocations in the measured ON windows.
  Retained image allocations were about 159–189 MiB. Build 98 mode-menu windows measured
  OFF 16.75/15.37 versus ON 23.44/19.12; the background remains animated, so scene variation
  still affects individual windows. **These are not headset FPS measurements.**
- Build-99 zero-separation/original-lens controls `capture-1794322899-003/004/005` produced
  pixel-identical left/right images with reuse OFF, ON and ON again. UI remapping was disabled
  for this control. This checks for eye asymmetry/stale reuse, not full canonical equivalence.
- UI passes can load an existing private colour image while switching framebuffer keys. A
  compatible single-colour attachment can now be borrowed for those passes; sampled feedback
  onto that same colour image remains rejected. Postprocess limits are now **20 targets and
  192 MiB**, allowing the display conversion and UI-depth attachment without dropping the tail.
- Final eye selection follows the actual displayed source, including the observed same-address,
  equal-extent UNORM/SRGB display alias. The visible 1920x1080 top-left crop is used instead of
  the 2560x1440 backing allocation. Unsupported offset crops keep the earlier fallback.
- Explicitly gated UI vertex families receive a validated pixel-space camera remap onto a
  head-locked 16:9 panel at nominal 2m binocular depth. This includes lens asymmetry and the
  runtime eye separation (64mm fallback offline), without applying driver-eye/world offsets.
  The separate glyph family uses a validated combined 2D model/VP; transforming only icons
  misaligned the earlier menu experiment. `stereo_ui 0|1` provides A/B.
- Build 100 `capture-1794323283-001` records 35 UI-camera draws per eye: main-menu text,
  icons, selection and footer are now together over the stereo scene. Title capture
  `capture-1794322386-001` shows the logo/prompt in both eyes. Headset comfort and menu
  coverage beyond these observed families remain **unverified**; not every interface shader
  or menu has been checked. Headlight rectangles, sun/moon effects and other artifacts persist.
- Build 100 passes the Windows GUI build, Windows standalone CTest 1/1, Linux ASan/UBSan and
  targeted whitespace checks. Tests verify the binocular UI mapping, glyph/icon agreement,
  preserved depth/material bytes and rejection of unrecognized cameras.

Builds 101–109 add menu-preview, race near-plane and UI-bootstrap regressions under the same
standalone test harness. No firmware update, test-session marker modification, new commit, remote creation
or push occurred.

### Rendering corrections through build 95

User-confirmed moving, fused stereo remains the baseline; these newer corrections are **offline
rendering evidence, not new headset validation**. Fast GPU / 1x are still session-only overrides.
The runtime's distinct per-eye frustums and the 0.064 diagnostic separation remain unchanged.

- Sky/atmosphere ray reconstruction now receives each eye's inverse projection and camera.
  Build-85 captures `capture-1794312927-001/002` changed sky correspondence from 0 pixels to
  about 236 pixels, matching the 235.7-pixel infinity shift of the diagnostic mirrored lenses.
- Effects can retain multiple main-camera depth ranges in one frame. Remembering only the most
  recent bank-4 camera missed their earlier VP. A bounded four-reference set raised matched
  effect/camera-form draws from 2 to 67 per eye in build 89. Matching includes ordinary/transposed
  camera forms and the measured UV/depth-to-world block; only private eye uploads change.
- The shadow-mask vertex shader also has its own scalar lens at bank 3, 0x280. Its decoded
  operations are `ray.x = -NDC.x / fx - centre.x` and the equivalent Y expression, so the
  replacement centre is `(p2/fx, p6/fy)`, **not** NDC or UV units. The compact camera at 0x1e0
  and all original lens terms must match a validated reference. `stereo_masklens 0|1` provides
  A/B; the correction defaults on. Earlier seven-mode diagnostic comparisons were moving-scene
  experiments, not proof of the coordinate convention.
- Texture tracing found another missing graph edge: quarter-resolution depth and occlusion
  remained canonical because the dependency filter excluded 480x270. Replay now includes that
  exact size, including the observed sparse colour-slot-plus-depth target. Limits are 20 targets
  and 128 MiB. A broad small-target experiment disturbed lighting and was narrowed again;
  arbitrary small targets/mip chains remain unsupported. Build 94 capture
  `capture-1794317238-001` showed cleaner eye renders and warped mask mean absolute G differences
  of 0.0023 for both eyes. Some contact-shadow/occlusion and sun/moon artifacts remain; no claim
  of complete deferred lighting or temporal correctness follows from this mask comparison.
- Profiling identifies image allocation/destruction and synchronization as substantial remaining
  host costs. Build 95 caches only derived camera forms for the two eye settings, invalidating
  on reference/pose/frustum changes, and cheaply rejects non-projection blocks before inversion.
  Eight-second backend samples measured inversion self samples at 2.6% before and 0.5% after,
  but the animated scenes differ: this is not a controlled end-to-end FPS speedup measurement.
  Build 94's no-headset timing run was around 20–22 pairs/s; headset throughput is unverified.
- One completion wait covers a finished pair and the preceding headset blit. `stereo_waits` and
  `stereo_wait_us` expose its cost. `stereo_bench 1` permits bounded live fallback-FOV pairs without
  a headset, mirroring the right frustum. It is diagnostic only, not proof of OpenXR submission.
- Windows GUI build 95, standalone Windows CTest 1/1, and Linux ASan/UBSan tests pass. Regression
  coverage includes inverse-sky reprojection, both camera depth ranges, UV/depth ray reconstruction,
  shadow-mask tangent centres, unchanged surrounding bytes, and camera-cache invalidation.

The stereo presenter already blits/submits runtime-frustum pairs over the **full eye image**;
its startup 16:9 content-rectangle message describes the flat fallback, not this stereo path.
Wider look-around still needs game-culling and camera integration, not an arbitrary change to the
fusion baseline. Driver-eye calibration, per-eye history, remaining lighting/compute dependencies,
resource reuse and playable frame pacing remain open. No firmware, remote creation or push.

## Earlier spike checkpoint (10 November 2026, build 68)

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
  headset frustums, defaults to 600 rendered pairs and accepts limits from 1 to 3600, or 0 to
  continue until explicitly disabled/process exit. It is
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

### Depth and screen dependencies (10 November 2026, builds 69–73)

- The probe readback helper previously rejected depth images. It now records the host depth
  aspect (D16, D24 or D32), without stencil. Progress captures happen when entering the named
  scene target, **not necessarily after the preceding scene colour pass**.
- Build 69 capture `capture-1794300037-003` showed shifted eye-depth silhouettes without the
  extra silhouettes visible in colour. Eye and canonical depth differed in 92.3% of pixels.
- Build 70 adds diagnostic `stereo_seed 2`: clear colour while retaining the canonical
  depth/stencil seed. Captures `capture-1794300498-001/002` retained substantial ghosts in both
  seed modes. Their left-depth means were 0.858767 and 0.858769. This did not fix ghosting.
- Build 72 bounded sampled readbacks to screen-sized, uncompressed graphics inputs while a
  postprocess stereo capture runs. An unrestricted sampled capture had spent its budget on
  large world textures before reaching the relevant resources. The normal sampled-capture
  option still requests the unrestricted path.
- The trace exposed an actual graph break: a depth-only downsample pass consumed private
  full-resolution depth, but could not produce private half-resolution depth. Later normal
  and lighting inputs consequently remained canonical. Dependency replay now supports one
  depth-only attachment as well as the existing one-colour/optional-depth case. Later targets
  reuse registered private depth instead of copying canonical depth again. Matching includes
  the complete source image set and render-pass key; incompatible extents/formats are rejected.
  MRT, non-base subresources and existing resource/size limits remain excluded.
- Build 73 capture `capture-1794301901-002` replayed 71 dependent graphics draws and recorded
  per-eye depth/normal/lighting outputs. Capture `-003` showed private half-depth differing from
  canonical in 92.37% of pixels and left versus right in 73.29%. Inspecting the silhouettes
  confirmed that the downsample/normal chain now follows the eye view. **The final colour image
  still has substantial ghosts.** This establishes graph coverage, not complete lighting,
  correct normals, temporal history, headset image quality or a performance improvement.
- Disabling shaders `31c81b90c02f1495` and `aa3759a6b406c9a4` separately in build 71 did not
  remove the ghosts; both rejects were restored. Skipping a producer can retain old resource
  contents, so these tests do not exclude either resource as a contributor.
- A further unmodified candidate is the compact bank-4 scalar lens block at 0x10c–0x11c.
  Six captured main-camera blocks matched focal X, reciprocal X/Y, symmetric vertical FOV
  and focal Y exactly. The override changes projection matrices but not these scalars. Verify
  shader reads and their coordinate conventions before changing them; they are not yet a
  proven cause of the remaining artifacts.
- Final build 74 includes attachment-shape/size regression tests and a guard preventing stale
  sampled-image metadata when `stereo_post` is off. Windows GUI build, standalone CTest 1/1,
  Linux ASan/UBSan and whitespace checks pass. The runtime dependency evidence above is from
  build 73; build 74 has not been relaunched in-game or tested in the headset.

These tests used a shared **offline diagnostic** frustum and are not new headset-fusion evidence.
The confirmed per-eye runtime frustums and separation baseline were not changed. The last owned
emulator was stopped after restoring `stereo_post 0`, `stereo_fov 0 0 0 0` and `stereo_probe 0`.
New depth/dependency work remains local and uncommitted; no push or remote creation occurred.

### Verified misplaced-shadow correction (10 November 2026, builds 75–79)

**Offline eye captures now correct the large displaced kart-shadow silhouette when
`stereo_post 1` and `stereo_mask 1` are enabled. This is not full render-quality validation.**

- Native shader operand decoding established that pixel programs `fea72a742e7c11a1` and
  `51013760b9f28945` reconstruct positions with bank-4 reciprocals at 0x110/0x114 and bank-9
  projection-centre terms at 0x3e00/0x3e04. Captured bank-9 values were half the original
  projection's X/Y offsets. Updating matrices alone left those calculations using the old lens.
- Private eye uploads now update the validated bank-4 scalar lens block and those two bank-9
  centre floats. Bank 9 requires a validated compact camera in the same eye draw, a recognized
  block, a valid eye frustum and an unmodified native graphics uniform buffer of at most 64 KiB.
  No guest or canonical cached buffer is changed. `stereo_lens 0` disables both changes for A/B.
  Build-75 captures `capture-1794304874-001/002` recorded 0 versus 368 screen-lens draws, but this
  correction alone did **not** remove the displaced silhouette.
- Capture `capture-1794304874-003`, zero separation with the original game lens, closely matched
  the canonical frame outside the HUD. This is a useful replay control, not stereo evidence.
- The subsequent trace identified why mask shader `31c81b90c02f1495` (native key
  `2885a1f6aa46aca6`) was skipped: its two colour outputs are **layers 0 and 1 of one 1920x1080
  image**, not two ordinary single-layer targets. The earlier base-layer guards correctly
  rejected the unsupported layout; accepting two output slots alone was insufficient.
- Each private eye now owns a two-layer mask image, preserving the original attachment views
  and sampled array views. Replacement capacities explicitly bound framebuffer/descriptor
  ranges to one or two allocated layers. Default callers still allow only one layer. The
  layer-range checks reject zero counts, overflowing ranges and out-of-allocation views.
  Both private mask layers can now be captured. Resource accounting counts shared/borrowed
  images only once while retaining the 12-target/128-MiB dependency-allocation limits.
- Build-79 captures `capture-1794306586-001/002` and a second A/B `-003/004` showed the large
  upright, displaced shadow silhouette with `stereo_mask 0`, and a ground shadow beside the
  eye-view kart with `stereo_mask 1`. The second pair followed a short braking input. These are
  successive guest frames, not a pixel-identical frozen-frame comparison; nearby objects and
  animation can move. Both eye mask layers were actually recorded, and the tone-mapped eye
  output remained selected. Other geometric/colour/history artifacts remain unresolved.
- Final build 80 passes the Windows GUI build, standalone CTest 1/1, fresh Linux ASan/UBSan
  tests and whitespace checks. Tests cover scalar reconstruction against the eye projection,
  A/B bypass, unrecognized/truncated blocks, same-draw camera gating and private layer bounds.
  Build 80 tightens the two-output exception to the observed shared-image layer-0/1 layout;
  unrelated MRT layouts remain excluded. Runtime evidence above is from build 79, before this
  narrowing and an invalid-frustum early-out for bank 9; no new build-80 in-game run was made.
- The final runtime-only connectivity probe failed at `xrCreateInstance` with `-51`. Headset
  retesting is therefore blocked by unavailable OpenXR/Link connectivity, not treated as passed.

The main rendering experiment is still default-off (`stereo_post 0`); scalar-lens and mask
corrections default on when their relevant eye paths are used. No headset fusion, head-tracked
shadow accuracy, frame pacing or reconnect recovery was established by these offline tests.
The test launcher now accepts `-NoHeadset` to suppress runtime connection attempts in that child
process only. The test session's existing marker file remained untouched. The last owned run was
stopped after clearing the fallback FOV and releasing the held pair. No firmware, remote or push
operation occurred. These additions remain uncommitted.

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

The initial trial used before/after character-head renders to compare the camera view.
Those local captures were research evidence, not source assets in this repository.
They were not retained as benchmark fixtures.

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
python -I tools/nx2/vr_camera_trial.py <new-trial-output-directory>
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
Windows x64 OpenXR.Loader package. It is a build dependency outside the source tree; the
release archive SHA-256 is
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
  without the earlier colour blowout. The trial recorded its commands and capture evidence
  outside the repository.
- Separate fixed left/right mounted views showed no vertical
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
