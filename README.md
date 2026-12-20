<!--
# SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2018 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later
-->
<!-- lang: en-GB -->

<h1 align="center">
  <br>
  <a href="https://eglantine-emu.org"><img src="https://github.com/user-attachments/assets/35031845-4bfa-4916-8bf5-bc3bce67d5e2" alt="Eglantine" width="200"></a>
  <br>
  <b>Eglantine</b>
  <br>
</h1>

<h4 align="center"><b>Eglantine</b> is a free and opensource (FOSS) Switch 2 emulator, derived from Eden, Yuzu and Sudachi - started by developer Djihad Mahboubi.
It's written in C++ with portability in mind, with builds for Windows, Linux and macOS
</h4>

<p align="center">
    </a>
    <a href="https://discord.gg/XkS5NVPTUY">
        <img src="https://img.shields.io/discord/1367654015269339267?color=5865F2&label=Eglantine&logo=discord&logoColor=white"
            alt="Discord">
    </a>
  
</p>

<p align="center">
  <a href="#about-this-fork-vr">This fork (VR)</a> |
  <a href="#compatibility">Compatibility</a> |
  <a href="#development">Development</a> |
  <a href="#building">Building</a> |
  <a href="#download">Download</a> |
  <a href="#support">Support</a> |
  <a href="#license">License</a>
</p>

## About this fork: VR

This is a personal, experimental fork of [Eglantine](https://github.com/Djihads80/Eglantine)
that adds head-tracked stereoscopic output to a PC VR headset through OpenXR. It is developed
and tested with one game and one setup only: Mario Kart World 1.0 on a Quest 2 over Link, an
NVIDIA RTX 3080 Ti, Windows and the MSVC build. It is not a playable VR release, it is not
affiliated with or endorsed by the upstream project, and nothing here has been submitted
upstream. Everything below this section is the upstream README, unchanged.

The work first shipped on `vr/nvn-port`, based on upstream `nx2-experimental` (and `nx2`) of
18 December 2026. The release-upgrade branch `vr/v1.1.0` incorporates upstream v1.1.0 and keeps
its save-state and rendering work alongside VR. With the VR switches off, the emulator follows
upstream behaviour. **The v1.1.0 branch has not yet been live-tested on the headset**; the
measurements below refer to the earlier branch.

What the fork adds:

- **Same-frame stereo on the VTX-HLE (NVN) graphics path.** The game's own render is the left
  eye. Render targets that depend on the eye get a right-eye twin, draws inside a pass are
  recorded for both eyes, and both eyes of a pair come from the same game frame. Each eye uses
  the frustum the headset reports for its lens.
- **Head tracking and a driver's-seat camera.** The headset's pose is applied to the game's
  camera as each frame is replayed; the seat position is adjustable at run time.
- **Stereo only while driving.** The 3D view is used while the game draws with the camera that
  follows the kart. Menus, loading screens and results are shown as the game's flat picture on
  a panel in front of the viewer.
- **An OpenXR presenter** (`src/video_core/renderer_vulkan/vk_vr_presenter.cpp`) that submits
  frames at the headset's rate from its own thread. Optionally the headset runtime gets a
  graphics queue of its own, so that it and the renderer do not wait for each other.
- **Changes for sharing the graphics card with a headset compositor**: the game is released
  from its frame wait once the frame is recorded, sparse texture binds are handed to the GPU
  without waiting, and storage is trimmed by device memory pressure.
- **A local control port** (text commands on `127.0.0.1:9930`, loopback only) for tuning and
  diagnostics while the game runs, and tools under [`tools/vr`](./tools/vr).

Switches (environment variables, read at start):

| Variable | Effect |
|---|---|
| `EDEN_VR_STEREO=1` | Enable the OpenXR presenter. The headset runtime must be running. |
| `EDEN_NX2_NVN_HLE=1` | Select the VTX-HLE graphics path, which the stereo renderer needs. |
| `EDEN_VR_XR_QUEUE=1` | Give the headset runtime a second graphics queue (detached hand-over). |
| `EDEN_VR_REFRESH_HZ=<Hz>` | Ask the runtime for a display refresh rate it offers. |
| `EDEN_VR_ANISOTROPY=<2\|4\|8\|16>` | Raise anisotropic filtering for the session (Mario Kart World). |
| `EDEN_VR_HANDHELD=1` | Run the session in handheld mode: 1920x1080 an eye instead of 2560x1440 (Mario Kart World). |
| `EDEN_VR_FAKE_HEADSET=1`, `EDEN_VR_NULL_RUNTIME=1` | Run the stereo path without a headset, for timing and tests. |

Building and running (Windows, MSVC):

- Build as upstream describes, with two additions. Pass
  `-DEGLANTINE_OPENXR_INCLUDE_DIR=<OpenXR SDK>/include` to CMake: without the OpenXR headers
  the presenter is compiled out. Put the SDK's `openxr_loader.dll` beside `eglantine.exe`.
- `-DEGLANTINE_LOCAL_QT_DIR=<Qt prefix>` uses a Qt already on the machine instead of the
  bundled download (optional).
- Start the headset runtime (for a Quest: Link), then the emulator with `EDEN_VR_STEREO=1` and
  `EDEN_NX2_NVN_HLE=1` set. [`start-debug-run.ps1`](./start-debug-run.ps1) is the launcher used
  in development: `start-debug-run.ps1 -Nvn -Headset -Game <path>`; one machine's values go in
  an untracked `start-debug-run.local.ps1`.
- Diagnostics that write files (`vr_dump`, `vr_handover_dump`) use `EDEN_VR_DUMP_DIR`, or
  `vr-dump` in the emulator's dump directory.

Known limits: scenery behind the game's own view is not drawn when looking far to the side or
behind; the picture still stutters at times under load; Linux, macOS and other headsets, games
and GPUs are untested.

The working notes, measurements and build history are in
[`docs/vr-stage1.md`](./docs/vr-stage1.md).

This fork distributes no games, firmware or keys, and keeps upstream's licence (GPLv3 or
later).

## Compatibility

The emulator is capable of running Mario Kart World at full speed on most specs, Splatoon Raiders and OOT also run fine.

A list of supported games will be available in future. Please be patient.

## Development

For development discussions, please join us on [Discord](https://discord.gg/XkS5NVPTUY)

If you would like to contribute, we are open to new developers and pull requests. Please ensure that your work is of a high standard and properly documented. You can also contact any of the developers on Discord to learn more about the current state of the emulator.

## Documentation

We have a user manual! See our [User Handbook](https://docs.eglantine-emu.org/user/).

## Building

See the [General Build Guide](https://docs.eglantine-emu.org/Build)

For information on provided development tooling, see the [Tools directory](./tools)

## Download

You can download the latest releases from [here](https://github.com/Djihads80/Eglantine/releases).

## Support

We currently take donations on [Open Collective](https://opencollective.com/eglantine-community).
If you don't have money you can still support us by joining the [Discord Server](https://discord.gg/XkS5NVPTUY)

Contributions are voluntary donations. They do not buy features, priority support, early access, bug fixes or any influence over the roadmap. Roadmap decisions stay with the maintainers.

We do not accept contributions that are tied to, or conditioned on, anything that would facilitate piracy or break the law. Eglantine does not distribute copyrighted games, firmware, encryption keys or any other proprietary Nintendo material, and we do not ask or encourage anyone to share them. Eglantine is an independent project and is not affiliated with, endorsed by or sponsored by Nintendo.

## Star History

<a href="https://www.star-history.com/?repos=eglantine-community%2Feglantine&type=date&legend=bottom-right">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=eglantine-community/eglantine&type=date&theme=dark&legend=bottom-right" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=eglantine-community/eglantine&type=date&legend=bottom-right" />
   <img alt="Star History Chart" src="https://api.star-history.com/chart?repos=eglantine-community/eglantine&type=date&legend=bottom-right" />
 </picture>
</a>

## License

Eglantine is licensed under the GPLv3 (or any later version). Refer to the [LICENSE.txt](https://github.com/Eglantine-Community/Eglantine/blob/nx2/LICENSE.txt) file.
