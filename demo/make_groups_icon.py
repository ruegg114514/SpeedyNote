"""Generate the 'groups' nav icon for SpeedyNote.

Style contract (see resources/icons/): 256x256 PNG whose alpha channel
carries the glyph, black for the normal icon and white for the *_reversed
variant used on dark backgrounds.

The glyph is a 2x2 grid of rounded squares - the universal "grouping /
tiles" metaphor used by the Groups view.
"""
from PIL import Image, ImageDraw

SIZE = 256
# Glyph geometry: a 2x2 grid of rounded squares with a gutter between them.
MARGIN = 26
GUTTER = 22
CORNER = 22
CELL = (SIZE - 2 * MARGIN - GUTTER) // 2


def draw_glyph(color):
    img = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for row in range(2):
        for col in range(2):
            x0 = MARGIN + col * (CELL + GUTTER)
            y0 = MARGIN + row * (CELL + GUTTER)
            d.rounded_rectangle(
                [x0, y0, x0 + CELL, y0 + CELL],
                radius=CORNER,
                fill=color + (255,),
            )
    return img


if __name__ == "__main__":
    out_dir = "resources/icons"  # relative to the repository root
    draw_glyph((0, 0, 0)).save(f"{out_dir}/groups.png")
    draw_glyph((255, 255, 255)).save(f"{out_dir}/groups_reversed.png")
    print("wrote groups.png and groups_reversed.png")
