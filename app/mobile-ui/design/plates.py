"""The plates of the buttons: one atlas of nine-patch pictures, drawn here from a shape, a cast profile and the palette.

bake.json `plates.png` holds the setting (the shape, the plates and the colours of their metals); build.py takes from
here where each plate lies in the atlas (the sprite sheet of kit.rcss), bake_textures.py the picture. A plate: a cast rim
lit from above, a cut, the body with its grain, an engraved line along the outline, the thickness of its foot and its
shadow; `down` is the same plate pressed in.
"""
import math
import random
from array import array

import build

SCALE = 4  # px a dp
WIDTH = 1312  # px of the atlas
GAP = 4  # px between two pictures: filtering never reaches the next one
SHADOW = {"side": 1.0, "top": 0.6, "under": 2.4}  # dp of a picture around the plate
EDGE = 14  # dp of a large plate's picture that do not stretch: left, right and top; the foot is `EDGE + FOOT`
EDGE_SMALL = 9
FOOT, FOOT_SMALL = 4, 2


def layout(spec):
    """{name: (x, y, width, height, inner)} in px of the atlas, and its height; inner is the stretched middle."""
    x = y = row = 0
    places = {}
    for name, plate in spec["plates"].items():
        width, height = (round(side * SCALE) for side in plate["size"])
        if x + width > WIDTH:
            x, y, row = 0, y + row, 0
        inner = None
        if plate["kind"] != "rule":
            edge, foot = (EDGE_SMALL, FOOT_SMALL) if plate["kind"] == "small" else (EDGE, FOOT)
            inner = (x + edge * SCALE, y + edge * SCALE, width - 2 * edge * SCALE, height - (2 * edge + foot) * SCALE)
        places[name] = (x, y, width, height, inner)
        x += width + GAP
        row = max(row, height + GAP)
    return places, y + row


def sprite_sheet(spec):
    """The RCSS sprite sheet: `ninepatch(<name>, <name>-in)`; a rule is an `image(<name>)`."""
    lines = ["@spritesheet plates {", "    src: textures/plates.png;", f"    resolution: {SCALE}x;"]
    box = lambda name, x, y, width, height: f"    {name}: {x}px {y}px {width}px {height}px;"
    for name, (x, y, width, height, inner) in layout(spec)[0].items():
        lines.append(box(name, x, y, width, height))
        if inner:
            lines.append(box(f"{name}-in", *inner))
    return "\n".join(lines + ["}"])


def smooth(low, high, value):
    t = min(1.0, max(0.0, (value - low) / (high - low)))
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def ramp(colours, t):
    t = min(0.9999, max(0.0, t)) * (len(colours) - 1)
    return mix(colours[int(t)], colours[int(t) + 1], t - int(t))


def inside(x, y, half_w, half_h, corner):
    """dp from the plate's outline, positive inside; its corners are hollowed by a quarter circle."""
    ex, ey = half_w - abs(x), half_h - abs(y)
    return min(ex, ey, math.hypot(ex, ey) - corner)


def noise(rng, size, cell):
    """Smooth noise over `size` px, its knots `cell` px apart, -1..1."""
    from PIL import Image

    knots = tuple(math.ceil(size[i] / cell[i]) + 3 for i in (0, 1))
    picture = Image.new("F", knots)
    picture.putdata([rng.uniform(-1, 1) for _ in range(knots[0] * knots[1])])
    picture = picture.resize((knots[0] * cell[0], knots[1] * cell[1]), Image.BICUBIC)
    return array("f", picture.crop((cell[0], cell[1], cell[0] + size[0], cell[1] + size[1])).tobytes())


def over(top, cover, under, alpha):
    """`top` at `cover` over `under` at `alpha`: (colour, alpha), not premultiplied."""
    whole = cover + alpha * (1 - cover)
    return tuple((a * cover + b * alpha * (1 - cover)) / whole for a, b in zip(top, under)), whole


def draw_plate(job):
    """One plate's RGBA bytes."""
    name, plate, shape, metal, body = job
    small, wooden, down = plate["kind"] == "small", plate["body"] == "lacquer", plate.get("down", False)
    dome, grain, cut, line = shape["dome"], shape["grain"], shape["cut"], None if small else shape["line"]
    corner = shape["cornerSmall" if small else "corner"]
    rim = shape["rimSmall" if small else "rimLacquer" if wooden else "rim"]
    foot = shape["foot"] * (0.7 if small else 1)
    level = plate.get("level", 0) - (0 if not down else 0.12 if wooden else shape["sink"])
    middle = 0.5 if wooden or plate["body"] != "brass" else shape["body"]
    black = (0, 0, 0)
    width, height = plate["size"]
    size = (round(width * SCALE), round(height * SCALE))
    rng = random.Random(name.split("-")[0])  # pressed and dull are the same piece
    streak, fine, blot = noise(rng, size, (90, 3)), noise(rng, size, (30, 2)), noise(rng, size, (56, 34))
    half_w = width / 2 - SHADOW["side"]
    half_h = (height - SHADOW["top"] - SHADOW["under"] - foot) / 2
    centre_x, centre_y = width / 2, SHADOW["top"] + half_h
    drop = foot - 0.5 if down else 0
    pixel, step = 0.5 / SCALE, 0.12
    out = bytearray()
    for at in range(size[0] * size[1]):
        row, column = divmod(at, size[0])
        x, y = (column + 0.5) / SCALE - centre_x, (row + 0.5) / SCALE - centre_y
        face = y - drop
        d = inside(x, face, half_w, half_h, corner)
        colour, alpha = black, 0.6 * smooth(-2.2, 1.4, inside(x, y - foot - 0.7, half_w, half_h, corner))
        if d < 1:  # the foot: the plate's side seen from above
            side = max(inside(x, face - (foot - drop) * part, half_w, half_h, corner) for part in (0.33, 0.66, 1))
            cover = smooth(-pixel, pixel, side)
            if cover > 0:
                tone = 0.26 + 0.10 * streak[at] - 0.22 * smooth(0, foot, face - half_h)
                colour, alpha = over(ramp(metal, tone), cover, colour, alpha)
        cover = smooth(-pixel, pixel, d)
        if cover > 0:
            slope_x = inside(x + step, face, half_w, half_h, corner) - d
            slope_y = inside(x, face + step, half_w, half_h, corner) - d
            # The light from above and a little from the left: 1 on an edge facing it.
            lit = (slope_y * 0.93 + slope_x * 0.36) / (math.hypot(slope_x, slope_y) or 1) * (0.5 if down else 1)
            v = face / half_h
            if d < rim:  # up the outer slope, over the crest, down the inner slope
                q = d / rim
                slope = 1 - smooth(0.2, 0.55, q) if q < 0.5 else -smooth(0.55, 1, q)
                tone = 0.60 + lit * (0.40 * slope + 0.10) + 0.05 * fine[at] + 0.05 * blot[at] + level
                drawn = ramp(metal, tone + (0.09 if 0.32 < q < 0.64 else 0))
            elif d < rim + cut:
                drawn = mix(ramp(metal, 0.1), black, 0.4)
            else:
                near = 1 - smooth(0, 4, d - rim - cut)
                if wooden:
                    tone = middle - 0.34 * v * dome + grain * (0.13 * streak[at] + 0.08 * fine[at] + 0.09 * blot[at])
                    tone += (level if down else 0) - grain * 0.16 * near * (1 + 0.8 * max(0, lit))
                else:
                    tone = middle - v * (0.03 + 0.16 * dome) + level
                    tone += shape["wear"] * (0.045 * streak[at] + 0.04 * fine[at] + 0.07 * blot[at])
                    tone -= near * (0.16 + 0.20 * lit if down else grain * (0.09 + 0.10 * lit))
                drawn = ramp(body, tone)
                if line and abs(d - line) < 1.1:  # engraved, its far edge catching the light
                    off = d - line
                    engraved = max(0, 1 - abs(off) / 0.5)
                    if wooden:
                        drawn = mix(drawn, ramp(metal, 0.55 + 0.2 * lit + plate.get("level", 0)), 0.7 * engraved)
                    else:
                        shine = max(0, 1 - abs(off + math.copysign(0.7, -lit)) / 0.45) * abs(lit)
                        drawn = mix(mix(drawn, metal[0], 0.7 * engraved), metal[4], 0.5 * shine)
            colour, alpha = over(drawn, cover, colour, alpha)
        out += bytes(min(255, max(0, round(part))) for part in colour) + bytes((round(255 * alpha),))
    return size, bytes(out)


def draw_rule(plate, colour):
    """A tapering line with a lozenge in its middle: what stands under the word of a button without a plate."""
    width, height = plate["size"]
    size = (round(width * SCALE), round(height * SCALE))
    out = bytearray()
    for at in range(size[0] * size[1]):
        row, column = divmod(at, size[0])
        x, y = abs((column + 0.5) / SCALE - width / 2), abs((row + 0.5) / SCALE - height / 2)
        along = min(1.0, x / (width / 2))
        line = smooth(-0.15, 0.15, 0.7 * (1 - along) ** 0.7 - y) * (x > 4.5) * (1 - smooth(0.7, 1, along))
        lozenge = smooth(-0.18, 0.18, (2.5 - x * 0.85 - y) * 0.75)
        out += bytes((*colour, round(255 * max(line, lozenge))))
    return size, bytes(out)


def bake(spec, colours, target):
    from multiprocessing import get_context
    from PIL import Image

    metals = {name: [build.rgb(colours[token]) for token in tokens] for name, tokens in spec["colours"].items()}
    plates = spec["plates"]
    jobs = [(name, plate, spec["shape"], metals[plate["metal"]], metals[plate["body"]])
            for name, plate in plates.items() if plate["kind"] != "rule"]
    with get_context("fork").Pool() as pool:
        drawn = dict(zip((job[0] for job in jobs), pool.map(draw_plate, jobs, 1)))
    drawn |= {name: draw_rule(plate, metals["rule"][plate["ink"]]) for name, plate in plates.items() if plate["kind"] == "rule"}
    places, height = layout(spec)
    atlas = Image.new("RGBA", (WIDTH, height))
    for name, (x, y, *_) in places.items():
        size, pixels = drawn[name]
        atlas.paste(Image.frombytes("RGBA", size, pixels), (x, y))
    atlas.save(target, optimize=True)
