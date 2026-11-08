# VR stage 1: camera hook harness

Goal: make the game's own first-person camera follow a tracker. No renderer changes, no
stereo yet. This exists to answer one question cheaply: where does the title keep the camera
pose in guest memory, and does it write it back over us every frame?

If this works, the next stage has something solid to build on. If the camera is rebuilt from
spline data each frame, we learn that now instead of after writing a renderer.

## What is in the tree

| File | Role |
|---|---|
| `src/core/vr/vr_types.h` | `Pose`, `CameraBinding`, `RotLayout` |
| `src/core/vr/pose_source.*` | OpenTrack UDP reader plus a manual pose |
| `src/core/vr/memory_scanner.*` | float scanner over the guest application space |
| `src/core/vr/camera_hook.*` | 100 Hz pose injector, config, `dump` helper |
| `src/core/vr/control_server.*` | line oriented TCP control on loopback |
| `src/core/vr/vr_net.*` | socket shim (Winsock / POSIX) |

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

1. Boot the game, enter a race, switch to the in-kart camera.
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

- Scan windows are capped at 1 GiB and 20M candidates. Start at 256 MiB and widen only if the
  candidate count is zero, which means the window was unmapped.
- `scan` walks the window on the control thread and will hitch the game. Expect a second or
  two of stutter per pass on a large window.
- Writes go through `Memory::WriteBlock` from the CoreTiming thread, which is the CPU thread,
  so the emulator's own timing protects us from tearing. The render thread reads the pose only
  after the game has consumed it, so a write never races a draw.
- Orientation is injected as radians for `yaw_rad`, `yawpitch_rad`, `quat_xyzw` and
  `euler_xyz_rad`; `yaw_deg` passes degrees.
- Position scale is unit conversion only. OpenTrack sends centimetres. If the guest stores
  metres, `pos_scale=0.01`; millimetres, `pos_scale=10`.
- No FOV control yet beyond writing a constant into `fov_off`, which is enough to test whether
  a wide-FOV render is even cheap enough before building the stereo path.

## Config file

`vr_camera.cfg` in the process working directory, written by `save`.

```
enabled=1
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
