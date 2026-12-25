#!/usr/bin/env python3
"""Draws the filled device icons (AirPods, iPhone, ...) as SVG and PNG into resource/device-icons.

They are original drawings of what the products look like. Both earbuds of a pair are the same drawing, turned around.
Needs rsvg-convert. Run from the repository's root.
"""
import pathlib
import subprocess

OUT = pathlib.Path("resource/device-icons")
SIZE = 88  # four times the 22 px grid


def svg(body, holes=""):
    """White shapes, with `holes` cut out of them."""
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {SIZE} {SIZE}"><defs><mask id="m" maskUnits="userSpaceOnUse" '
        f'x="0" y="0" width="{SIZE}" height="{SIZE}"><rect width="{SIZE}" height="{SIZE}" fill="#fff"/>'
        f'<g fill="#000" stroke="#000" stroke-width="0">{holes}</g></mask></defs>'
        f'<g mask="url(#m)" fill="#fff" stroke="#fff" stroke-width="0" stroke-linecap="round" stroke-linejoin="round">{body}</g></svg>\n'
    )


def pair(bud, holes, dx, dy):
    """The bud at the top left and its mirror image, `dx` and `dy` further, at the bottom right."""
    turn = f'transform="translate({SIZE + dx} {dy}) scale(-1 1)"'
    return svg(f"{bud}<g {turn}>{bud}</g>", f"{holes}<g {turn}>{holes}</g>")


def pro(tip_rx, tip_ry, tip_x, tilt, stem_x, stem_y, sensors):
    tip = f'<ellipse cx="{tip_x}" cy="19" rx="{tip_rx}" ry="{tip_ry}"'
    turn = f'transform="rotate({tilt} {tip_x} 19)"'
    body = (
        '<path d="M25 13C29 6.500 35.500 4 42 4 51 4 57.500 11 57.500 19.600 57.500 27.500 50.500 34 42 34'
        ' 36 34 31 31 28 27Z"/>'
        f'<path d="M34 29 {stem_x} {stem_y}" stroke-width="10.500" fill="none"/>'
    )
    # The gap around the tip is cut out of the body first, then the tip is laid into it.
    return body, f'{tip} {turn} stroke-width="4.200"/>', f'{tip} {turn}/>', (
        f'<rect x="42.500" y="15.800" width="12" height="6" rx="3"/><g {turn}>{sensors}</g>'
    )


def pro_pair(dx, dy, *args):
    body, gap, tip, holes = pro(*args)
    turn = f'transform="translate({SIZE + dx} {dy}) scale(-1 1)"'
    whole = (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {SIZE} {SIZE}"><defs>'
        f'<mask id="b" maskUnits="userSpaceOnUse" x="0" y="0" width="{SIZE}" height="{SIZE}"><rect width="{SIZE}" height="{SIZE}" fill="#fff"/>'
        f'<g fill="#000" stroke="#000">{gap}{holes}</g></mask>'
        f'<mask id="t" maskUnits="userSpaceOnUse" x="0" y="0" width="{SIZE}" height="{SIZE}"><rect width="{SIZE}" height="{SIZE}" fill="#fff"/>'
        f'<g fill="#000">{holes}</g></mask>'
        f'<g id="p" fill="#fff" stroke="#fff" stroke-width="0" stroke-linecap="round"><g mask="url(#b)">{body}</g><g mask="url(#t)">{tip}</g></g></defs>'
        f'<use href="#p"/><use href="#p" {turn}/></svg>\n'
    )
    return whole


ICONS = {
    # Long straight stems, no tip in the ear.
    "airpods": svg(
        "".join(
            f'<g {t}><path d="M23.500 7C32 7 39 13.500 39 22v50.500a5.700 5.700 0 0 1-11.400 0V39.500C24.500 40.300 21 40.300 18 39.200'
            ' 11.500 37 7 30.800 7 24 7 14.500 14.500 7 23.500 7Z"/></g>'
            for t in ("", 'transform="translate(88 0) scale(-1 1)"')
        ),
        "".join(
            f'<g {t}><ellipse cx="17.500" cy="22" rx="3.300" ry="6.300" transform="rotate(12 17.500 22)"/>'
            '<path d="M27 70.500H40" stroke-width="2.600"/></g>'
            for t in ("", 'transform="translate(88 0) scale(-1 1)"')
        ),
    ),
    # A larger head than before, a short bent stem, no tip.
    "airpods-3": pair(
        '<path d="M31 3.500C44.500 3.500 54.500 9 54.500 18 54.500 25.800 47.800 30.800 40 31.200 33 31.600 26 32.500 21 29.700 15.500 26.700 13.500 22'
        ' 13.500 17.300 13.500 9 20.500 3.500 31 3.500Z"/><path d="M34.500 26 21.500 46.500" stroke-width="10.500" fill="none"/>',
        '<ellipse cx="21" cy="17" rx="2.700" ry="5.600" transform="rotate(8 21 17)"/>'
        '<path d="M36.500 10.500C41 10.500 44.700 11.600 47.500 14" stroke-width="4.200" stroke-linecap="round" fill="none"/>',
        0, 34.500,
    ),
    # A smaller, rounder head and a shorter stem.
    "airpods-4": pair(
        '<path d="M33 5C46 5 55.500 11 55.500 19.800 55.500 27.800 49 33 41 33 33.500 33 26 33 21 29.800 16.500 27 15 23.200 15 18.800'
        ' 15 10.700 22.500 5 33 5Z"/><path d="M36.500 27 27 42.500" stroke-width="11" fill="none"/>',
        '<ellipse cx="22.500" cy="18.500" rx="2.700" ry="5.500" transform="rotate(8 22.500 18.500)"/>'
        '<rect x="38" y="16" width="12.500" height="5.800" rx="2.900"/>',
        0, 33,
    ),
    "airpods-pro": pro_pair(0, 35, 10.2, 12, 24.2, -4, 20.5, 46.5, '<ellipse cx="18" cy="19" rx="2" ry="4.300"/>'),
    # The tip is larger and leans further into the ear; the pulse sensor sits beside the microphone.
    "airpods-pro-3": pro_pair(
        0, 36, 11.2, 13.2, 24, -14, 22.5, 45, '<ellipse cx="17.600" cy="16" rx="1.900" ry="3.600"/><circle cx="18" cy="24.500" r="1.900"/>'
    ),
    # Cups like tall cushions, thin steel arms, a flat band.
    "airpods-max": svg(
        '<path d="M20 42V34C20 19.500 30.500 9.500 44 9.500S68 19.500 68 34v8" stroke-width="5" fill="none"/>'
        '<path d="M20.500 31C23 17.500 32.500 9.500 44 9.500S65 17.500 67.500 31C62.500 21.500 54.500 16.500 44 16.500S25.500 21.500 20.500 31Z"/>'
        '<rect x="8" y="42" width="22" height="37" rx="10.500"/><rect x="58" y="42" width="22" height="37" rx="10.500"/>',
        '<path d="M24.200 50V71M63.800 50V71" stroke-width="2.600" stroke-linecap="round"/>',
    ),
    "iphone": svg(
        '<rect x="23" y="5" width="42" height="78" rx="12"/>',
        '<rect x="27" y="9" width="34" height="70" rx="8.200"/>',
    ).replace("</svg>", '<rect x="37" y="13" width="14" height="4.600" rx="2.300" fill="#fff"/>'
              '<rect x="36.500" y="73" width="15" height="2.400" rx="1.200" fill="#fff"/></svg>'),
    "ipad": svg(
        '<rect x="13" y="6" width="62" height="76" rx="10"/>',
        '<rect x="18.500" y="11.500" width="51" height="65" rx="4.800"/>',
    ).replace("</svg>", '<rect x="34" y="70.500" width="20" height="2.600" rx="1.300" fill="#fff"/></svg>'),
    "magic-mouse": svg('<path d="M44 6C58 6 65 15 65 27V61C65 73 58 82 44 82S23 73 23 61V27C23 15 30 6 44 6Z"/>',
                       '<rect x="42.300" y="14" width="3.400" height="13" rx="1.700"/>'),
    "magic-trackpad": svg('<rect x="8" y="17" width="72" height="54" rx="11"/>',
                          '<path d="M10 58.500H78" stroke-width="3"/>'),
}

for name, text in ICONS.items():
    source = OUT / "src" / f"{name}.svg"
    source.write_text(text)
    subprocess.run(["rsvg-convert", "-w", "88", "-h", "88", source, "-o", OUT / f"{name}.png"], check=True)
