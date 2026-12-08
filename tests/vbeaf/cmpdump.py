#!/usr/bin/env python3
"""Compare two sets of alafcmp dumps (CMPxx.RAW) pixel by pixel.

Usage: cmpdump.py <dir A> <dir B> [--png <out dir>]

Prints, per depth, the number of differing pixels and their bounding box,
and the first few differences. With --png (needs ImageMagick's `convert`),
writes a difference mask per depth: white where the dumps differ.
Exit status 0 if all dumps present in both directories are identical.
"""

import os
import subprocess
import sys

W, H = 640, 480


def load(path, bpp):
    with open(path, "rb") as f:
        data = f.read()
    if len(data) != W * H * bpp:
        sys.exit(f"{path}: {len(data)} bytes, expected {W * H * bpp}")
    return data


def main():
    args = sys.argv[1:]
    png_dir = None
    if "--png" in args:
        i = args.index("--png")
        png_dir = args[i + 1]
        del args[i:i + 2]
    if len(args) != 2:
        sys.exit(__doc__)
    dir_a, dir_b = args
    identical = True
    compared = 0
    for depth in (8, 16, 32):
        bpp = (depth + 7) // 8
        name = f"CMP{depth:02d}.RAW"
        path_a, path_b = os.path.join(dir_a, name), os.path.join(dir_b, name)
        if not (os.path.exists(path_a) and os.path.exists(path_b)):
            print(f"{depth:2d} bpp: missing in one directory, skipped")
            continue
        compared += 1
        a, b = load(path_a, bpp), load(path_b, bpp)
        diffs = []
        mask = bytearray(W * H)
        for y in range(H):
            row = y * W * bpp
            if a[row:row + W * bpp] == b[row:row + W * bpp]:
                continue
            for x in range(W):
                o = row + x * bpp
                if a[o:o + bpp] != b[o:o + bpp]:
                    diffs.append((x, y, a[o:o + bpp], b[o:o + bpp]))
                    mask[y * W + x] = 255
        if not diffs:
            print(f"{depth:2d} bpp: identical")
        else:
            identical = False
            xs = [d[0] for d in diffs]
            ys = [d[1] for d in diffs]
            print(f"{depth:2d} bpp: {len(diffs)} pixels differ, "
                  f"x {min(xs)}..{max(xs)}, y {min(ys)}..{max(ys)}")
            for x, y, pa, pb in diffs[:10]:
                print(f"    ({x},{y}): {pa.hex()} vs {pb.hex()}")
        if png_dir and diffs:
            os.makedirs(png_dir, exist_ok=True)
            out = os.path.join(png_dir, f"diff{depth:02d}.png")
            subprocess.run(["convert", "-size", f"{W}x{H}", "-depth", "8",
                            "gray:-", out], input=bytes(mask), check=True)
            print(f"    mask: {out}")
    if compared == 0:
        sys.exit("no dumps compared")
    return 0 if identical else 1


if __name__ == "__main__":
    sys.exit(main())
