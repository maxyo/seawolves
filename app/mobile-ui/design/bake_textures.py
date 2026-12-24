#!/usr/bin/env python3
"""Bakes the static shade of the screen textures (textures-src/bake.json) into textures/.

    python3 mobile-ui/design/bake_textures.py      # needs Pillow; run after changing a source or bake.json

C-Screen and C-Header drew a linear-gradient over their cover image on every frame: one more
full-screen blended pass for the GPU. The shade never changes, so it is part of the picture.
A spec with `grain` has no source: it is a tile made here, light and dark streaks (wood) or a mottle with fibres
(paper) over nothing, laid with `image(… repeat)` over a surface's own colours (C-Panel, C-Dialog, C-Card).
plates.png is drawn by plates.py: the buttons.
Writes textures/<name> and textures/baked.json (the digest build.py checks without Pillow).
"""
import json
import random
import sys
from array import array
from pathlib import Path

import build
import plates

SOURCES = build.HERE / "textures-src"
TARGET = build.HERE / "textures"


def bake(name, spec, colours):
    from PIL import Image

    image = Image.open(SOURCES / name).convert("RGB")
    width, height = image.size
    box_w, box_h = spec["box"]
    # `cover`: the picture scaled to cover the box, centred; element y -> picture row.
    scale = max(box_w / width, box_h / height)  # dp per picture pixel
    top = (box_h - height * scale) / 2  # dp of picture row 0 in the box
    (c0, a0), (c1, a1) = [(build.rgb(colours[token]), round(alpha * 255) / 255) for token, alpha in spec["shade"]]
    pixels = image.load()
    for row in range(height):
        t = ((row + 0.5) * scale + top) / box_h  # position in the gradient, past 0..1 outside the box
        alpha = min(1.0, max(0.0, a0 + (a1 - a0) * t))
        # RmlUi interpolates premultiplied stops and blends source-over.
        shade = [min(255.0, max(0.0, c0[i] * a0 + (c1[i] * a1 - c0[i] * a0) * t)) for i in range(3)]
        for column in range(width):
            r, g, b = pixels[column, row]
            pixels[column, row] = tuple(round(v * (1 - alpha) + s) for v, s in zip((r, g, b), shade))
    image.save(TARGET / name, quality=93)


def noise(rng, size, cells):
    """Smooth noise of cells[0] x cells[1] random knots over a tile of `size`, -1..1, its edges meeting."""
    from PIL import Image

    knots = Image.new("F", cells)
    knots.putdata([rng.uniform(-1, 1) for _ in range(cells[0] * cells[1])])
    around = Image.new("F", (cells[0] * 3, cells[1] * 3))
    for x in range(3):
        for y in range(3):
            around.paste(knots, (x * cells[0], y * cells[1]))
    around = around.resize((size[0] * 3, size[1] * 3), Image.BICUBIC)
    return array("f", around.crop((size[0], size[1], size[0] * 2, size[1] * 2)).tobytes())


def bake_grain(name, spec, colours):
    from PIL import Image

    size, rng = tuple(spec["size"]), random.Random(name)
    layers = [(noise(rng, size, (size[0] // cell_w, size[1] // cell_h)), weight) for cell_w, cell_h, weight in spec["grain"]]
    values = [sum(layer[at] * weight for layer, weight in layers) for at in range(size[0] * size[1])]
    mean = sum(values) / len(values)
    top = max(abs(value - mean) for value in values)
    (light, light_alpha), (dark, dark_alpha) = [(build.rgb(colours[token]), alpha) for token, alpha in spec["shade"]]
    picture = Image.new("RGBA", size)
    picture.putdata([(*light, round(255 * light_alpha * (value - mean) / top)) if value > mean else
                     (*dark, round(255 * dark_alpha * (mean - value) / top)) for value in values])
    picture.save(TARGET / name, optimize=True)


def main():
    tokens = build.load_tokens()
    specs = build.load_bake_specs()
    TARGET.mkdir(exist_ok=True)
    digests = {}
    for name, spec in specs.items():
        if "plates" in spec:
            plates.bake(spec, tokens["color"], TARGET / name)
        else:
            (bake_grain if "grain" in spec else bake)(name, spec, tokens["color"])
        digests[name] = build.bake_digest(name, spec, tokens)
        print(f"baked textures/{name}")
    (TARGET / "baked.json").write_text(json.dumps(digests, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
