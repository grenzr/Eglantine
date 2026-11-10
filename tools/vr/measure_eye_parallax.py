#!/usr/bin/env python3
"""Rectify captured eye rotations, then report local image shifts (not an HMD fusion test)."""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def load(path):
    meta = {}
    for line in path.read_text().splitlines():
        parts = line.split()
        if parts[0] in ("pos", "quat", "fov"):
            meta[parts[0]] = np.array([float(x) for x in parts[1:]])
        elif parts[0] == "width":
            meta.update(width=int(parts[1]), height=int(parts[3]), format=int(parts[5]))
        elif parts[0] == "kind":
            meta.update(kind=parts[1], eye=int(parts[3]), serial=int(parts[5]))
    raw = np.fromfile(path.with_suffix(".rgba"), dtype=np.uint8)
    raw = raw.reshape(meta["height"], meta["width"], 4)
    rgb = raw[..., [2, 1, 0]] if meta["format"] in (44, 50) else raw[..., :3]
    return rgb, meta


def rotation(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1-2*(y*y+z*z), 2*(x*y-w*z), 2*(x*z+w*y)],
                     [2*(x*y+w*z), 1-2*(x*x+z*z), 2*(y*z-w*x)],
                     [2*(x*z-w*y), 2*(y*z+w*x), 1-2*(x*x+y*y)]])


def intrinsic(m):
    left, right, up, down = np.tan(m["fov"])
    fx = m["width"] / (right-left)
    fy = m["height"] / (up-down)
    return np.array([[fx, 0, -left*fx], [0, fy, up*fy], [0, 0, 1]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    frames = [load(p) for p in sorted(args.directory.glob("*.txt"))]
    pair = next(((a, ma, b, mb) for (a, ma), (b, mb) in zip(frames, frames[1:])
                 if {ma["eye"], mb["eye"]} == {0, 1}), None)
    if pair is None:
        raise RuntimeError("No stereo pair")
    a, ma, b, mb = pair
    if ma["eye"] == 1:
        a, ma, b, mb = b, mb, a, ma
    d = np.diag([1, -1, -1])  # OpenXR to image camera axes
    h = intrinsic(mb) @ d @ rotation(mb["quat"]).T @ rotation(ma["quat"]) @ d @ np.linalg.inv(intrinsic(ma))
    h /= h[2, 2]
    b = np.asarray(Image.fromarray(b).transform((ma["width"], ma["height"]),
        Image.Transform.PERSPECTIVE, tuple(h.flatten()[:8]), Image.Resampling.BICUBIC))
    Image.fromarray(np.concatenate((a, b), axis=1)).resize((1600, 450)).save(args.directory / "rotation-rectified.png")
    # Positive dx means the right image's corresponding patch lies to the right.
    for y in (360, 480, 580):
        for x in (160, 480, 800):
            w, ht = 96, 64
            aa = a[y:y+ht, x:x+w].astype(float).mean(2)
            aa -= aa.mean()
            if aa.std() < 5:
                continue
            scores = []
            for dy in range(-4, 5):
                for dx in range(-48, 49):
                    bb = b[y+dy:y+dy+ht, x+dx:x+dx+w].astype(float).mean(2)
                    bb -= bb.mean()
                    corr = (aa*bb).sum() / (np.linalg.norm(aa)*np.linalg.norm(bb)+1e-9)
                    scores.append((corr, dx, dy))
            corr, dx, dy = max(scores)
            print(f"patch {x},{y}: dx={dx} dy={dy} correlation={corr:.3f}")


if __name__ == "__main__":
    main()
