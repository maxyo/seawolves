#!/usr/bin/env python3
"""Bakes the signs of the text (signs.json): the icons a text names the screen's buttons by.

    python3 mobile-ui/design/bake_signs.py    # run after changing signs.json or icon-atlas/; needs fontTools, Pillow

Two pictures of the same icons, both of one colour, the text's: the face fonts/SeawolvesSigns.ttf, which the interface's
text falls back to, its outlines traced from the largest pictures of icon-atlas/; and the sheet fonts/SeawolvesSigns.png, a
row of cells for the texts the game draws in its own fonts. fonts/signs-baked.json records what they were made of (build.py
checks it).
"""
import json
import math
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from PIL import Image, ImageChops

import build
from bake_fonts import ASCENT, DESCENT

EM = 1000
SIZE, BOTTOM, BEARING = 1.26, -0.27, 0.04  # of the em: the icon's side, its lower edge, the room at each side
TOLERANCE = 0.3  # px of the picture traced: how far a straight run may lie from the outline
CELL = 64        # px of a cell of the sheet


def picture(atlas, pages, icon, level):
    """The icon's shape (its metal and its accent together), 0…255."""
    parts = [Image.new("L", (atlas["levels"][level],) * 2)]
    for name, places in atlas["icons"]["i-" + icon].items():
        if name == "shadow":
            continue
        x, y, page = places[level]
        side = atlas["levels"][level]
        parts.append(pages[page].crop((x, y, x + side, y + side)).split()[-1])
    shape = parts[0]
    for part in parts[1:]:
        shape = ImageChops.lighter(shape, part)
    return shape


def outlines(shape):
    """Closed lines around what covers more than half of its pixel, the shape on their right hand; places between two
    pixels by their coverage."""
    side = shape.width
    data = shape.tobytes()

    def at(x, y):
        return data[y * side + x] / 255 if 0 <= x < side and 0 <= y < side else 0.0

    def crossing(a, b):
        va, vb = at(*a), at(*b)
        t = (0.5 - va) / (vb - va)
        return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)

    follows = {}  # a side of a cell the outline crosses -> the next one
    for y in range(-1, side):
        for x in range(-1, side):
            corners = [(x, y), (x + 1, y), (x + 1, y + 1), (x, y + 1)]
            inside = [at(*corner) > 0.5 for corner in corners]
            sides = [tuple(sorted((corners[k], corners[(k + 1) % 4]))) for k in range(4)]
            enters = [k for k in range(4) if not inside[k] and inside[(k + 1) % 4]]
            for k in range(4):
                if inside[k] and not inside[(k + 1) % 4]:
                    follows[sides[k]] = sides[min(enters, key=lambda other: (other - k) % 4)]
    lines = []
    while follows:
        start = edge = next(iter(follows))
        line = []
        while edge in follows:
            line.append(crossing(*edge))
            edge = follows.pop(edge)
        if edge != start:
            sys.exit("bake_signs: an outline does not close")
        lines.append(line)
    return lines


def simplified(line):
    """The line without the points a straight run passes within TOLERANCE of."""
    def run(first, last):
        (ax, ay), (bx, by) = line[first], line[last % len(line)]
        length = math.hypot(bx - ax, by - ay)
        far, found = TOLERANCE, None
        for k in range(first + 1, last):
            x, y = line[k]
            away = abs((bx - ax) * (ay - y) - (ax - x) * (by - ay)) / length if length else math.hypot(x - ax, y - ay)
            if away > far:
                far, found = away, k
        return run(first, found) + run(found, last) if found else [line[first]]

    middle = max(range(len(line)), key=lambda k: math.dist(line[0], line[k]))
    return run(0, middle) + run(middle, len(line))


def main():
    signs = build.load_signs()
    atlas = json.loads((build.HERE / "icon-atlas/atlas.json").read_text(encoding="utf-8"))
    pages = [Image.open(build.HERE / "icon-atlas" / page["file"]) for page in atlas["pages"]]
    glyphs, advances = {".notdef": TTGlyphPen(None).glyph()}, {".notdef": (EM, 0)}
    sheet = Image.new("L", (CELL * len(signs["icons"]), CELL))
    traced, celled = atlas["levels"].index(max(atlas["levels"])), atlas["levels"].index(CELL)
    for n, icon in enumerate(signs["icons"]):
        shape = picture(atlas, pages, icon, traced)
        scale = SIZE * EM / shape.width
        left, _, right, _ = shape.point(lambda value: 255 if value > 127 else 0).getbbox()
        pen = TTGlyphPen(None)
        for line in map(simplified, outlines(shape)):
            if len(line) < 3:
                continue
            points = [(round(BEARING * EM + (x + 0.5 - left) * scale), round((BOTTOM + SIZE) * EM - (y + 0.5) * scale))
                      for x, y in line]
            pen.moveTo(points[0])
            for point in points[1:]:
                pen.lineTo(point)
            pen.closePath()
        glyphs[icon] = pen.glyph()
        advances[icon] = (round(2 * BEARING * EM + (right - left) * scale), round(BEARING * EM))
        sheet.paste(picture(atlas, pages, icon, celled), (n * CELL, 0))
    font = FontBuilder(EM, isTTF=True)
    font.setupGlyphOrder(list(glyphs))
    font.setupCharacterMap({signs["first"] + n: icon for n, icon in enumerate(signs["icons"])})
    font.setupGlyf(glyphs)
    font.setupHorizontalMetrics(advances)
    font.setupHorizontalHeader(ascent=round(ASCENT * EM), descent=-round(DESCENT * EM))
    font.setupNameTable({"familyName": "Seawolves Signs", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=round(ASCENT * EM), sTypoDescender=-round(DESCENT * EM), sTypoLineGap=0,
                  usWinAscent=round(ASCENT * EM), usWinDescent=round(DESCENT * EM))
    font.setupPost()
    font.font["head"].created = font.font["head"].modified = 0  # the same input, the same file
    font.font.recalcTimestamp = False
    font.save(build.HERE / "fonts" / build.SIGNS_FACE)
    sheet.save(build.HERE / "fonts" / build.SIGNS_SHEET, optimize=True)
    (build.HERE / "fonts/signs-baked.json").write_text(json.dumps(build.signs_baked(signs)) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
