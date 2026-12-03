#!/usr/bin/env python3
"""Draws the Scoundrel app icons: a gold diamond, glowing, on the dark felt of
the web UI. No libraries beyond Pillow: the icons are committed to web/icons/
and this script is how they were drawn. Sizes follow the manifest: 192 and 512
PNGs, a maskable 512 with the diamond shrunk into the safe zone, and the SVG
in web/icons/icon.svg drawn by hand beside it."""

from PIL import Image, ImageDraw, ImageFilter

BACKGROUND = (14, 16, 20, 255)  # --bg of styles.css
GOLD = (226, 165, 62, 255)  # --weapon of styles.css
CANVAS = 512


def diamond_points(scale: float) -> list[tuple[int, int]]:
    """The diamond of the deck, scaled toward the centre for the maskable safe zone."""
    points = [(256, 84), (436, 256), (256, 428), (76, 256)]
    return [(int(256 + (x - 256) * scale), int(256 + (y - 256) * scale)) for x, y in points]


def draw_icon(size: int, scale: float) -> Image.Image:
    sheet = size / CANVAS
    icon = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    felt = Image.new("RGBA", (size, size), BACKGROUND)
    draw = ImageDraw.Draw(felt)
    draw.rounded_rectangle([0, 0, size - 1, size - 1], radius=int(96 * sheet), fill=BACKGROUND)

    glow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    glow_draw = ImageDraw.Draw(glow)
    glow_draw.ellipse(
        [256 * sheet - 130 * scale * sheet, 256 * sheet - 130 * scale * sheet,
         256 * sheet + 130 * scale * sheet, 256 * sheet + 130 * scale * sheet],
        fill=GOLD[0:3] + (110,),
    )
    glow = glow.filter(ImageFilter.GaussianBlur(radius=max(1, int(44 * scale * sheet))))
    icon = Image.alpha_composite(felt, glow)

    ImageDraw.Draw(icon).polygon(diamond_points(scale * sheet), fill=GOLD)
    return icon


def main() -> None:
    draw_icon(192, 1.0).save("web/icons/icon-192.png")
    draw_icon(512, 1.0).save("web/icons/icon-512.png")
    draw_icon(512, 0.72).save("web/icons/icon-maskable-512.png")


if __name__ == "__main__":
    main()
