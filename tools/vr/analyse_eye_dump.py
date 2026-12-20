#!/usr/bin/env python3
"""Convert vr_dump eye images to PNG and measure inter-eye alignment.

Usage: analyse_eye_dump.py <dump dir>

For each consecutive stereo pair (one eye 0 image, one eye 1 image) this writes a side-by-side
PNG and a red/cyan overlay, and reports the dominant vertical and horizontal shift between the
eyes. A correct stereo pair has ~0 vertical shift; the horizontal shift is the parallax.
"""

import pathlib
import sys

import numpy as np
from PIL import Image

VK_FORMAT_B8G8R8A8_UNORM = 44
VK_FORMAT_B8G8R8A8_SRGB = 50


def load(stem: pathlib.Path):
    meta = {}
    for line in stem.with_suffix(".txt").read_text().splitlines():
        parts = line.split()
        for i in range(0, len(parts) - 1, 2):
            meta[parts[i]] = parts[i + 1]
        if parts and parts[0] in ("pos", "quat", "ref_pos", "ref_quat"):
            meta[parts[0]] = [float(v) for v in parts[1:]]
    w, h = int(meta["width"]), int(meta["height"])
    raw = np.fromfile(stem.with_suffix(".rgba"), dtype=np.uint8)[: w * h * 4].reshape(h, w, 4)
    if int(meta["format"]) in (VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB):
        raw = raw[..., [2, 1, 0, 3]]
    return raw[..., :3].copy(), meta


def shift(a: np.ndarray, b: np.ndarray):
    """Phase correlation on luminance: (dy, dx) that moves b onto a."""
    ga = a.mean(axis=2)
    gb = b.mean(axis=2)
    ga = ga - ga.mean()
    gb = gb - gb.mean()
    win = np.outer(np.hanning(ga.shape[0]), np.hanning(ga.shape[1]))
    fa = np.fft.fft2(ga * win)
    fb = np.fft.fft2(gb * win)
    r = fa * np.conj(fb)
    r /= np.abs(r) + 1e-9
    c = np.fft.ifft2(r).real
    dy, dx = np.unravel_index(np.argmax(c), c.shape)
    if dy > c.shape[0] // 2:
        dy -= c.shape[0]
    if dx > c.shape[1] // 2:
        dx -= c.shape[1]
    return int(dy), int(dx), float(c.max())


def main() -> None:
    folder = pathlib.Path(sys.argv[1])
    stems = sorted({p.with_suffix("") for p in folder.glob("*.rgba")})
    images = []
    for stem in stems:
        img, meta = load(stem)
        Image.fromarray(img).save(stem.with_suffix(".png"))
        images.append((stem, img, meta))
        print(f"{stem.name}: kind={meta['kind']} eye={meta['eye']} serial={meta['serial']} "
              f"pos={meta['pos']} quat={meta['quat']}")
    for (sa, a, ma), (sb, b, mb) in zip(images, images[1:]):
        if {ma["eye"], mb["eye"]} != {"0", "1"}:
            continue
        left, right = (a, b) if ma["eye"] == "0" else (b, a)
        dy, dx, peak = shift(left, right)
        pa, pb = np.array(ma["pos"]), np.array(mb["pos"])
        print(f"pair {sa.name} + {sb.name}: right->left shift dy={dy} dx={dx} "
              f"(peak {peak:.3f}); eye pose distance {np.linalg.norm(pa - pb) * 1000:.1f} mm")
        side = np.concatenate([left, right], axis=1)
        Image.fromarray(side).save(folder / f"pair_{sa.name}_sbs.png")
        overlay = np.stack([left[..., 0], right[..., 1], right[..., 2]], axis=2)
        Image.fromarray(overlay).save(folder / f"pair_{sa.name}_anaglyph.png")


if __name__ == "__main__":
    main()
