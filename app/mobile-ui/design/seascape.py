"""The picture of the application's front page: the ship of the app's icon under sail at dusk, drawn here.

bake.json `front.jpg` holds the setting (the size, where the ship and the sun stand) and the pigments. The ship is the
outline of the icon's master (app/android/game/icon/ic_launcher_foreground.svg, original artwork), given its canvas, its
planks and its light; the sky and the sea are made from noise. No picture of a game and none from elsewhere is used.
"""
import math
import random
import re

import build

OVER = 2  # drawn this much larger, then reduced: the edges
# The parts of the icon in the order of its file; the wake and the bow wave after them are the sea's here.
PARTS = ["hull", "spar", "mast", "mast", "mast"] + ["sail"] * 8 + ["flag"]


def outlines(scale, left, top):
    """[(part, [(x, y)])] of the icon's paths in px."""
    found = []
    for part, path in zip(PARTS, re.findall(r'<path [^>]*\bd="([^"]+)"', build.ICON_MASTER.read_text(encoding="utf-8"))):
        points = []
        for command, numbers in re.findall(r"([MLCZ])([^MLCZ]*)", path):
            at = [float(n) for n in re.findall(r"-?[\d.]+", numbers)]
            at = list(zip(at[::2], at[1::2]))
            if command != "C":
                points += at
                continue
            for i in range(0, len(at), 3):
                p0, (p1, p2, p3) = points[-1], at[i:i + 3]
                for step in range(1, 17):
                    t = step / 16
                    u = 1 - t
                    points.append(tuple(u ** 3 * a + 3 * u * u * t * b + 3 * u * t * t * c + t ** 3 * d
                                        for a, b, c, d in zip(p0, p1, p2, p3)))
        found.append((part, [((x - left) * scale, (y - top) * scale) for x, y in points]))
    return found


def bake(spec, target, noise):
    from PIL import Image, ImageChops, ImageDraw, ImageFilter

    width, height = (side * OVER for side in spec["size"])
    pigment = {name: build.rgb(value) for name, value in spec["pigments"].items()}
    rng = random.Random("seascape")
    horizon, sun_x = round(spec["horizon"] * height), round(spec["sun"] * width)

    def ramp(stops, size):
        """A picture of `size` whose rows run through `stops`: [(where, pigment)]."""
        column = Image.new("RGB", (1, size[1]))
        for y in range(size[1]):
            t = y / max(1, size[1] - 1)
            for (a, low), (b, high) in zip(stops, stops[1:]):
                if t <= b:
                    k = (t - a) / (b - a)
                    column.putpixel((0, y), tuple(round(p + (q - p) * k) for p, q in zip(pigment[low], pigment[high])))
                    break
        return column.resize(size)

    def glow(centre, radius, power, strength):
        """An L mask, 255 * strength at `centre`, falling to nothing at `radius` (x, y)."""
        small = Image.new("L", (128, 128))
        small.putdata([round(255 * strength * max(0.0, 1 - math.hypot(x - 63.5, y - 63.5) / 63.5) ** power)
                       for y in range(128) for x in range(128)])
        mask = Image.new("L", (width, height))
        mask.paste(small.resize((radius[0] * 2, radius[1] * 2), Image.BICUBIC), (centre[0] - radius[0], centre[1] - radius[1]))
        return mask

    def clouds(size, layers, low, high):
        """An L mask of drifting banks: noise layers [cell w, cell h, weight] on a small tile, cut between low and high."""
        small = (512, 256)
        values = [0.0] * (small[0] * small[1])
        for cell_w, cell_h, weight in layers:
            values = [v + weight * n for v, n in zip(values, noise(rng, small, (small[0] // cell_w, small[1] // cell_h)))]
        mask = Image.new("L", small)
        mask.putdata([round(255 * min(1.0, max(0.0, (v - low) / (high - low)))) for v in values])
        return mask.resize(size, Image.BICUBIC)

    def lay(colour, mask):
        picture.paste(Image.new("RGB", picture.size, pigment[colour]), (0, 0), mask)

    # The sky: night above, the last light on the horizon round the sun, banks of cloud lit from below.
    picture = Image.new("RGB", (width, height))
    picture.paste(ramp([(0, "skyTop"), (0.55, "skyMid"), (1, "skyLow")], (width, horizon)), (0, 0))
    lay("light", glow((sun_x, horizon), (round(width * .62), round(height * .62)), 1.7, .8))
    band = Image.new("L", picture.size)
    band.paste(clouds((width, round(horizon * 1.05)), [[128, 32, .9], [64, 16, .7], [32, 8, .35], [16, 4, .15]], .05, 1.0), (0, 0))
    lay("cloud", band.point(lambda v: v * .62))
    rims = ImageChops.subtract(band, ImageChops.offset(band, 0, round(-height * .012)))
    lay("glint", ImageChops.multiply(rims.point(lambda v: min(255, v * 4)), glow((sun_x, horizon), (round(width * .5), round(height * .55)), .8, 1)).point(lambda v: v * .55))
    lay("glint", glow((sun_x, horizon), (round(width * .13), round(height * .2)), 1.6, .95))

    # The sea: dark, its swells longer and further apart the nearer they are, the sun's path broken on them.
    picture.paste(ramp([(0, "seaFar"), (0.3, "seaMid"), (1, "seaNear")], (width, height - horizon)), (0, horizon))
    path = Image.new("L", picture.size)
    draw, swell = ImageDraw.Draw(path), Image.new("L", picture.size)
    dark = ImageDraw.Draw(swell)
    y = horizon + 2.0
    while y < height:
        near = (y - horizon) / (height - horizon)  # 0 at the horizon, 1 at the foot
        for _ in range(round(150 - 100 * near)):
            x, long, thick = rng.uniform(0, width), (6 + 90 * near) * OVER * rng.uniform(.5, 1.6), max(1, (.6 + 3.2 * near) * OVER * rng.uniform(.6, 1.2))
            dark.ellipse([x - long, y - thick, x + long, y + thick], fill=round(rng.uniform(40, 130)))
        for _ in range(26):
            spread = width * (.018 + .1 * near)
            x, long, thick = rng.gauss(sun_x, spread), (4 + 34 * near) * OVER * rng.uniform(.4, 1.5), max(1, (.5 + 1.7 * near) * OVER * rng.uniform(.6, 1.1))
            draw.ellipse([x - long, y - thick, x + long, y + thick], fill=round(rng.uniform(90, 235) * (1 - .55 * near)))
        y += (1.2 + 13 * near) * OVER
    lay("seaDeep", swell.filter(ImageFilter.GaussianBlur(1.2 * OVER)))
    lay("light", path.filter(ImageFilter.GaussianBlur(.8 * OVER)).point(lambda v: v * .85))
    lay("light", glow((sun_x, horizon), (round(width * .3), round(height * .06)), 1.4, .7))

    # The ship.
    scale = spec["ship"]["scale"] * OVER
    left, top = spec["ship"]["x"], spec["ship"]["y"]
    parts = outlines(scale, 54 - left * spec["size"][0] / spec["ship"]["scale"], 62 - top * spec["size"][1] / spec["ship"]["scale"])
    whole = Image.new("L", picture.size)
    for _, points in parts:
        ImageDraw.Draw(whole).polygon(points, fill=255)
    # the light through the haze round her, her reflection below
    lay("light", ImageChops.subtract(whole.filter(ImageFilter.GaussianBlur(26 * OVER)), whole).point(lambda v: v * .35))
    water = round(max(y for _, y in parts[0][1]) - 1.2 * scale)
    mirror = whole.crop((0, water - round(.5 * height), width, water)).transpose(Image.FLIP_TOP_BOTTOM).resize((width, round(.26 * height)))
    shade = Image.new("L", picture.size)
    shade.paste(mirror, (0, water))
    fade = Image.new("L", (1, height))
    fade.putdata([0 if y < water else round(max(0, 200 - 260 * (y - water) / (.26 * height))) for y in range(height)])
    broken = ImageChops.multiply(shade.filter(ImageFilter.GaussianBlur(5 * OVER)), fade.resize(picture.size))
    lay("seaDeep", broken)

    ink = ImageDraw.Draw(picture)
    line = lambda a, b, w, colour: ink.line([a, b], fill=pigment[colour], width=max(1, round(w * scale)))
    at = lambda x, y: ((x - (54 - left * spec["size"][0] / spec["ship"]["scale"])) * scale, (y - (62 - top * spec["size"][1] / spec["ship"]["scale"])) * scale)
    # standing rigging behind the canvas: stays from the mastheads to the spar, each other and the stern, shrouds to the rail
    heads, feet, spar = [at(38.4, 37), at(49.4, 22.8), at(62.7, 31)], [at(42.1, 63.4), at(54.8, 61.6), at(66.8, 60)], at(84.2, 47.9)
    for a, b in [(heads[2], spar), (heads[2], at(79.5, 52)), (heads[1], at(66, 57)), (heads[0], at(53, 57)), (heads[0], at(29.5, 61)), (heads[1], heads[2])]:
        line(a, b, .13, "rope")
    for head, foot in zip(heads, feet):
        low = (head[0] + (foot[0] - head[0]) * .12, head[1] + (foot[1] - head[1]) * .12)
        for reach in (-4.4, -3.2, -2.0, 2.2, 3.4):
            line(low, (foot[0] + reach * scale, foot[1] - (.6 + reach * .13) * scale), .1, "rope")

    for part, points in sorted(parts, key=lambda p: ["mast", "spar", "flag", "hull", "sail"].index(p[0])):
        xs, ys = [p[0] for p in points], [p[1] for p in points]
        box = (math.floor(min(xs)) - 2, math.floor(min(ys)) - 2, math.ceil(max(xs)) + 2, math.ceil(max(ys)) + 2)
        size = (box[2] - box[0], box[3] - box[1])
        mask = Image.new("L", size)
        inside = [(x - box[0], y - box[1]) for x, y in points]
        ImageDraw.Draw(mask).polygon(inside, fill=255)
        if part in ("mast", "spar"):
            picture.paste(Image.new("RGB", size, pigment["mast"]), box, mask)
            continue
        if part == "flag":
            picture.paste(Image.new("RGB", size, pigment["flag"]), box, mask)
            continue
        if part == "hull":
            side = ramp([(0, "hullTop"), (.55, "hullTop"), (1, "hullLow")], size)
            pen = ImageDraw.Draw(side)
            # the wale and the planks follow the sheer: the hull's upper edge from stern to stem, moved down
            sheer = inside[1:33]
            for down, wide, colour in [(.9, .5, "wale"), (3.6, .3, "wale"), (5.4, .18, "plank"), (6.6, .18, "plank"), (1.9, .12, "plank"), (2.9, .12, "plank")]:
                pen.line([(x, y + down * scale) for x, y in sheer], fill=pigment[colour], width=max(1, round(wide * scale)), joint="curve")
            for i in range(3, 29, 3):  # the ports, a lamp behind each
                x, y = sheer[i]
                pen.rectangle([x - .55 * scale, y + 1.95 * scale, x + .55 * scale, y + 2.95 * scale], fill=pigment["port"])
                pen.rectangle([x - .32 * scale, y + 2.15 * scale, x + .32 * scale, y + 2.75 * scale], fill=pigment["lamp"])
            picture.paste(side, box, mask)
            continue
        # A sail: the light of the low sun comes through it from her bow; it darkens to the after edge and to the yard,
        # its cloths are seams along its own bulge, a reef band under the yard.
        cloth = Image.new("RGB", (64, 1))
        for i in range(64):
            t = i / 63
            low, high, k = ("sailShade", "sail", t / .6) if t < .6 else ("sail", "sailLit", (t - .6) / .4)
            cloth.putpixel((i, 0), tuple(round(a + (b - a) * k) for a, b in zip(pigment[low], pigment[high])))
        cloth = cloth.resize(size, Image.BICUBIC)
        pen = ImageDraw.Draw(cloth, "RGBA")
        yard, foot = (inside[0], inside[1]), (inside[18], inside[17])
        if len(inside) >= 34:
            luff, leech = inside[1:18], inside[18:35]
            leech = leech[::-1]
            rows = min(len(luff), len(leech))
            for k in (.2, .4, .6, .8):
                pen.line([tuple(a + (b - a) * k for a, b in zip(leech[i], luff[i])) for i in range(rows)], fill=(*pigment["seam"], 70), width=max(1, round(.12 * scale)))
            for i, alpha in ((3, 90), (4, 50)):
                pen.line([leech[i], luff[i]], fill=(*pigment["seam"], alpha), width=max(1, round(.14 * scale)))
        shadow = Image.new("L", (1, 16))
        shadow.putdata([round(110 * max(0, 1 - i / 5)) + (round(40 * (i - 11) / 4) if i > 11 else 0) for i in range(16)])
        cloth.paste(Image.new("RGB", size, pigment["seam"]), (0, 0), shadow.resize(size, Image.BICUBIC))
        picture.paste(cloth, box, mask)
        if len(inside) >= 34:
            a, b = points[0], points[1]
            grow = lambda p, q: (p[0] + (p[0] - q[0]) * .05, p[1] + (p[1] - q[1]) * .05)
            line(grow(a, b), grow(b, a), .42, "mast")

    # Her water: the foam along the side and at the stem, over the hull's foot.
    foam = Image.new("L", picture.size)
    pen = ImageDraw.Draw(foam)
    hull = parts[0][1]
    stern, stem = min(x for x, _ in hull), max(x for x, _ in hull)
    for _ in range(1500):
        t = rng.random()
        x = stern - 7 * scale + (stem - stern + 6 * scale) * t
        rise = 1.5 * scale * max(0, 1 - abs(t - .93) / .1) * rng.random()
        y = water + rng.gauss(0, .3 * scale) - rise + (1 - t) * .6 * scale
        long, thick = scale * rng.uniform(.2, 1.4), scale * rng.uniform(.02, .08)
        pen.ellipse([x - long, y - thick, x + long, y + thick], fill=round(rng.uniform(20, 170)))
    band = Image.new("L", picture.size)
    ImageDraw.Draw(band).rectangle([stern - 6 * scale, water - .1 * scale, stem - 1.5 * scale, water + 2.2 * scale], fill=235)
    lay("seaMid", band.filter(ImageFilter.GaussianBlur(.45 * scale)))
    lay("foam", foam.filter(ImageFilter.GaussianBlur(.09 * scale)).point(lambda v: v * .85))

    grain = Image.new("L", (256, 256))
    grain.putdata([rng.randrange(256) for _ in range(256 * 256)])
    picture = picture.resize(spec["size"], Image.LANCZOS)
    tile = Image.new("L", picture.size)
    for x in range(0, tile.width, 256):
        for y in range(0, tile.height, 256):
            tile.paste(grain, (x, y))
    picture = Image.blend(picture, Image.merge("RGB", [ImageChops.overlay(channel, tile) for channel in picture.split()]), .05)
    picture.save(target, quality=88, optimize=True)
