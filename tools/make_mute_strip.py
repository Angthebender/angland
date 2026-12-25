#!/usr/bin/env python3
"""Draws resource/volume-icons/mute/volume-mute.png: the waves go, then a cross takes their place.

The speaker comes from the static icons, so muting never moves or resizes it. Needs Pillow.
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ICONS = Path(__file__).resolve().parent.parent / "resource/volume-icons"
CELL, FRAMES, FINE = 64, 30, 8
CENTER, ARM, STROKE = (41.8, 35.5), 5.8, 4.4
# Outer waves go first. SysInfoView starts at the frame where only the waves of the current level are left.
WAVE_START, WAVE_FRAMES = (6, 3, 0), 4
CROSS_START, CROSS_STEP, CROSS_FRAMES = 9, 4, 8


def alpha(level: int) -> Image.Image:
    return Image.open(ICONS / f"static/volume-{level}.png").convert("LA").getchannel("A")


def ease(t: float) -> float:
    return 1 - (1 - min(max(t, 0), 1)) ** 3


def cross(frame: int) -> Image.Image:
    big = Image.new("L", (CELL * FINE, CELL * FINE))
    draw = ImageDraw.Draw(big)
    for i, side in enumerate((1, -1)):
        length = ease((frame - CROSS_START - i * CROSS_STEP) / CROSS_FRAMES)
        if length <= 0:
            continue
        (cx, cy), r = CENTER, STROKE / 2
        start = (cx - side * ARM, cy - ARM)
        end = (start[0] + side * 2 * ARM * length, start[1] + 2 * ARM * length)
        draw.line([(x * FINE, y * FINE) for x, y in (start, end)], 255, round(STROKE * FINE))
        for x, y in (start, end):
            draw.ellipse([(x - r) * FINE, (y - r) * FINE, (x + r) * FINE, (y + r) * FINE], 255)
    return big.resize((CELL, CELL), Image.Resampling.LANCZOS)


levels = [alpha(n) for n in (25, 50, 75, 100)]
strip = Image.new("LA", (CELL * FRAMES, CELL), (255, 0))
for frame in range(FRAMES):
    cell = levels[0]
    for i, start in enumerate(WAVE_START):
        left = 1 - min(max((frame - start) / WAVE_FRAMES, 0), 1)
        wave = ImageChops.subtract(levels[i + 1], levels[i]).point(lambda a, left=left: round(a * left))
        cell = ImageChops.add(cell, wave)
    cell = ImageChops.lighter(cell, cross(frame))
    strip.paste(Image.merge("LA", (Image.new("L", cell.size, 255), cell)), (frame * CELL, 0))
strip.save(ICONS / "mute/volume-mute.png", optimize=True)
