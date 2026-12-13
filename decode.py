#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Decode the last limited-range BT.601 YUYV frame from capture.sh."""
import argparse
from pathlib import Path
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("file", type=Path)
args = parser.parse_args()
path = args.file
w, h = map(int, path.name.split("-")[1].split("x"))
if (w, h) not in [(2112, 1568), (4224, 3136)]:
    parser.error("Use an unmodified capture.sh filename")
n = w * h * 2
if path.stat().st_size != 2 * n:
    parser.error("Expected two complete YUYV frames")
with path.open("rb") as stream:
    stream.seek(n)
    data = stream.read(n)

def chroma(offset):
    plane = Image.frombytes("L", (w // 2, h), data[offset::4])
    return plane.resize((w, h), Image.Resampling.NEAREST).point(
        lambda c: 128 + (c - 128) * 255 / 224)

y = Image.frombytes("L", (w, h), data[::2]).point(lambda c: (c - 16) * 255 / 219)
rgb = Image.merge("YCbCr", (y, chroma(1), chroma(3))).convert("RGB")
out = path.with_suffix(".jpg")
with out.open("xb") as target:
    rgb.save(target, "JPEG", quality=95)
print(out)
