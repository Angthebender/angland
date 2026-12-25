#!/usr/bin/env python3
"""Draws glyph-icons/NAME.png from glyph-icons/src/NAME.svg for the names given. Needs rsvg-convert and Pillow."""
import io
import subprocess
import sys
from pathlib import Path

from PIL import Image

FOLDER = Path(__file__).resolve().parent.parent / "resource" / "glyph-icons"

for name in sys.argv[1:]:
    png = subprocess.run(["rsvg-convert", "-w", "64", "-h", "64", FOLDER / "src" / f"{name}.svg"], capture_output=True, check=True).stdout
    alpha = Image.open(io.BytesIO(png)).convert("RGBA").getchannel("A")
    Image.merge("LA", (Image.new("L", alpha.size, 255), alpha)).save(FOLDER / f"{name}.png", optimize=True)
