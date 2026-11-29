"""Builds the README logo and the social preview from the Tumon logo, in the style of the sister project Tapis.

    python tools/make_logo.py

Reads assets/logo/tumon-logo.png (emblem above the word "tumon", on white), removes the white background, trims the
margins and writes:
    assets/logo/tumon-logo-360.png        navy wordmark, for light pages
    assets/logo/tumon-logo-white-360.png  white wordmark, for dark pages
    assets/logo/social-preview.png        1280 x 640 card for GitHub Settings > Social preview
The two logos are 360 pixels wide, with transparency. The card's text uses the Segoe UI fonts of Windows.
Needs Pillow. Run it again only when the logo changes.
"""
from __future__ import annotations

from PIL import Image, ImageDraw, ImageFont

from make_icon import LOGO, TEXT_STARTS, cut_background

OUT = LOGO.parent / "tumon-logo-360.png"
OUT_WHITE = LOGO.parent / "tumon-logo-white-360.png"
WIDTH = 360
CARD = LOGO.parent / "social-preview.png"
CARD_SIZE = (1280, 640)
CARD_TOP, CARD_BOTTOM = (8, 30, 70), (4, 18, 46)  # the same navy as the Tapis card
HEADLINE = "A virtual camera TeamTalk can see"
DETAILS = "for Windows 11  ·  screen sharing  ·  presentation mode"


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


def trim(image: Image.Image) -> Image.Image:
    return image.crop(image.getchannel("A").point(lambda a: 255 if a > 16 else 0).getbbox())


def social_card(logo: Image.Image) -> Image.Image:
    """Emblem on the left; white wordmark and two lines of text on the right, the group centred."""
    width, height = logo.size
    split = int(height * TEXT_STARTS)
    emblem = trim(cut_background(logo.crop((0, 0, width, split))))
    word = trim(lift_wordmark(logo.crop((0, split, width, height)), to_white=True))
    emblem = emblem.resize((300, round(emblem.height * 300 / emblem.width)), Image.LANCZOS)
    word = word.resize((470, round(word.height * 470 / word.width)), Image.LANCZOS)

    card = Image.new("RGBA", CARD_SIZE)
    draw = ImageDraw.Draw(card)
    for y in range(CARD_SIZE[1]):
        t = y / (CARD_SIZE[1] - 1)
        colour = tuple(round(a * (1 - t) + b * t) for a, b in zip(CARD_TOP, CARD_BOTTOM))
        draw.line([(0, y), (CARD_SIZE[0], y)], fill=(*colour, 255))

    headline = ImageFont.truetype("seguisb.ttf", 40)
    details = ImageFont.truetype("segoeui.ttf", 30)
    gap = 60
    text_width = max(word.width, draw.textlength(HEADLINE, headline), draw.textlength(DETAILS, details))
    left = round((CARD_SIZE[0] - emblem.width - gap - text_width) / 2)
    card.alpha_composite(emblem, (left, (CARD_SIZE[1] - emblem.height) // 2))
    x = left + emblem.width + gap
    y = (CARD_SIZE[1] - (word.height + 40 + 54 + 42)) // 2
    card.alpha_composite(word, (x, y))
    draw.text((x, y + word.height + 40), HEADLINE, font=headline, fill=(232, 240, 250))
    draw.text((x, y + word.height + 94), DETAILS, font=details, fill=(140, 200, 230))
    return card.convert("RGB")


def main() -> None:
    logo = Image.open(LOGO).convert("RGB")
    for path, to_white in ((OUT, False), (OUT_WHITE, True)):
        build(logo, to_white).save(path, optimize=True)
        print(f"wrote {path}")
    social_card(logo).save(CARD, optimize=True)
    print(f"wrote {CARD}")


if __name__ == "__main__":
    main()
