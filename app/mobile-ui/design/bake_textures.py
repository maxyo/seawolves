#!/usr/bin/env python3
"""Bakes the static shade of the screen textures (textures-src/bake.json) into textures/.

    python3 mobile-ui/design/bake_textures.py      # needs Pillow; run after changing a source or bake.json

C-Screen and C-Header drew a linear-gradient over their cover image on every frame: one more
full-screen blended pass for the GPU. The shade never changes, so it is part of the picture.
A spec with `grain` has no source: it is a tile made here, light and dark streaks (wood) or a mottle with fibres
(paper) over nothing, laid with `image(… repeat)` over a surface's own colours (C-Panel, C-Dialog, C-Card).
plates.png is drawn by plates.py: the buttons; front.jpg by seascape.py: the picture of the application's front page.
With `ground` (its colours from top to bottom) the grain lies on a ground of its own: a whole picture.
Writes textures/<name> and, for a theme (tokens.json `themes`) that changes a spec or one of its colours,
themes/<theme>/textures/<name>; beside them baked.json (the digests build.py checks without Pillow). A picture whose
digest stands is left as it is.
"""
import json
import random
import shutil
import sys
from array import array
from pathlib import Path

import build
import plates
import seascape

SOURCES = build.HERE / "textures-src"


def bake(name, spec, colours, target):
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
    image.save(target, quality=93)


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


def bake_grain(name, spec, colours, target):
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
    if "ground" not in spec:
        picture.save(target, optimize=True)
        return
    stops = [build.rgb(colours[token]) for token in spec["ground"]]
    ground = Image.new("RGB", size)
    ground.putdata([tuple(map(round, plates.ramp(stops, row / (size[1] - 1)))) for row in range(size[1]) for _ in range(size[0])])
    ground.paste(picture, (0, 0), picture)
    ground.save(target, quality=93)


def main():
    tokens = build.load_tokens()
    folders = build.baked_folders(tokens, build.load_themes(tokens))
    for stale in build.HERE.glob("themes/*/textures"):
        if stale.relative_to(build.HERE).as_posix() not in folders:
            shutil.rmtree(stale)
    for folder, (textures, its) in folders.items():
        target = build.HERE / folder
        target.mkdir(parents=True, exist_ok=True)
        record = target / "baked.json"
        recorded = json.loads(record.read_text(encoding="utf-8")) if record.exists() else {}
        for path in target.iterdir():
            if path.name not in textures and path != record:
                path.unlink()
        for name, (spec, digest) in textures.items():
            if recorded.get(name) == digest and (target / name).exists():
                continue
            if "plates" in spec:
                plates.bake(spec, its["color"], target / name)
            elif "seascape" in spec:
                seascape.bake(spec, target / name, noise)
            else:
                (bake_grain if "grain" in spec else bake)(name, spec, its["color"], target / name)
            print(f"baked {folder}/{name}")
        digests = {name: digest for name, (_, digest) in textures.items()}
        record.write_text(json.dumps(digests, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
