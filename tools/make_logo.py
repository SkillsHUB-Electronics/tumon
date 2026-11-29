"""Builds the README logo from the Tumon logo, in the style of the sister project Tapis.

    python tools/make_logo.py

Reads assets/logo/tumon-logo.png (emblem above the word "tumon", on white), removes the white background, trims the
margins and writes two 360-pixel-wide pictures with transparency:
    assets/logo/tumon-logo-360.png        navy wordmark, for light pages
    assets/logo/tumon-logo-white-360.png  white wordmark, for dark pages
Needs Pillow. Run it again only when the logo changes.
"""
from __future__ import annotations

from PIL import Image

from make_icon import LOGO, TEXT_STARTS, cut_background

OUT = LOGO.parent / "tumon-logo-360.png"
OUT_WHITE = LOGO.parent / "tumon-logo-white-360.png"
WIDTH = 360


def lift_wordmark(white_backed: Image.Image, to_white: bool) -> Image.Image:
    """The word on white becomes transparent. Its inks (navy and cyan) have no red, so red tells the coverage."""
    rgb = white_backed.convert("RGB")
    out = Image.new("RGBA", rgb.size)
    source, target = rgb.load(), out.load()
    for y in range(rgb.height):
        for x in range(rgb.width):
            r, g, b = source[x, y]
            alpha = 255 - r
            if alpha < 12:  # paper, including compression speckle
                continue
            a = alpha / 255
            green, blue = (max(0, min(255, round((c - (1 - a) * 255) / a))) for c in (g, b))
            colour = (0, green, blue)
            if to_white and green < 130:  # navy ink; the cyan play mark keeps its colour
                colour = (255, 255, 255)
            target[x, y] = (*colour, 255 if alpha > 243 else alpha)
    return out


def build(logo: Image.Image, to_white: bool) -> Image.Image:
    width, height = logo.size
    split = int(height * TEXT_STARTS)
    canvas = Image.new("RGBA", logo.size)
    canvas.paste(cut_background(logo.crop((0, 0, width, split))), (0, 0))
    canvas.paste(lift_wordmark(logo.crop((0, split, width, height)), to_white), (0, split))
    box = canvas.getchannel("A").point(lambda a: 255 if a > 16 else 0).getbbox()
    if not box:
        raise SystemExit("No logo found in the image.")
    canvas = canvas.crop(box)
    return canvas.resize((WIDTH, round(canvas.height * WIDTH / canvas.width)), Image.LANCZOS)


def main() -> None:
    logo = Image.open(LOGO).convert("RGB")
    for path, to_white in ((OUT, False), (OUT_WHITE, True)):
        build(logo, to_white).save(path, optimize=True)
        print(f"wrote {path}")


if __name__ == "__main__":
    main()
