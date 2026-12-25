#!/usr/bin/env python3
"""Bakes the interface's own faces (fonts/Seawolves*.ttf) from Alegreya and Bona Nova SC.

    python3 mobile-ui/design/bake_fonts.py SOURCES   # run after changing FACES or CHARACTERS; needs fontTools

The interface's text runtime reads no OpenType features, so what they would do is baked into plain faces: lining
figures of one width, small capitals in place of the lower case (the carved face), pair kerning in the old `kern`
table FreeType reads, and one set of line metrics for all faces, so that a change of face never moves a line.

SOURCES is a folder with the files named in SOURCE_FILES, from https://github.com/google/fonts at SOURCE_COMMIT
(ofl/alegreya, ofl/bonanovasc); their digests are checked. Both are under the SIL OFL 1.1 (fonts/OFL-*.txt).
"""
import argparse
import hashlib
import sys
from pathlib import Path

from fontTools.subset import Options, Subsetter
from fontTools.ttLib import TTFont, newTable
from fontTools.ttLib.scaleUpem import scale_upem
from fontTools.ttLib.tables._k_e_r_n import KernTable_format_0
from fontTools.varLib import instancer

FONTS = Path(__file__).resolve().parent / "fonts"
SOURCE_COMMIT = "ba5b6e57f9ba58c967fbe54dafb5eaa12fcc77c9"
SOURCE_FILES = {
    "Alegreya[wght].ttf": "ba5564634b93a8f8ba57b48cd4f1ae7417d2b4656fbac779028679b00de3cf12",
    "Alegreya-Italic[wght].ttf": "fa915eec76227935dc5fb678953c94b71287c360928013cfdb441dfe52f5a391",
    "BonaNovaSC-Bold.ttf": "bf71dbb726e75b34b3f09aaf799107937af5c0f401f3fc6bca80cbbed55fe36c",
}
# Output, source, family, weight class, weight on the source's axis, scale, small capitals. Alegreya draws its
# letters small for the size: 1.12 gives the lower case the height the layouts are measured for.
FACES = (
    ("SeawolvesText-Regular.ttf", "Alegreya[wght].ttf", "Seawolves Text", "Regular", 500, 1.12, False),
    ("SeawolvesText-Bold.ttf", "Alegreya[wght].ttf", "Seawolves Text", "Bold", 750, 1.12, False),
    ("SeawolvesText-Italic.ttf", "Alegreya-Italic[wght].ttf", "Seawolves Text", "Italic", 500, 1.12, False),
    ("SeawolvesCarved-Regular.ttf", "BonaNovaSC-Bold.ttf", "Seawolves Carved", "Regular", None, 1.0, True),
)
ASCENT, DESCENT = 1.069, 0.293  # of the em
# What the text runtime does not do: it neither breaks at a zero-width space nor sets an accent over the letter before
# it (the marks' places are an OpenType feature), so both take no place and draw nothing instead of a box.
UNSEEN = {0x200B} | set(range(0x300, 0x370))
# The interface's six languages, the signs its and the games' texts use and the spaces between groups of digits.
CHARACTERS = (
    set(range(0x20, 0x7F)) | set(range(0xA0, 0x180)) | set(range(0x400, 0x460)) | {0x490, 0x491}
    | set(map(ord, "–—‘’‚“”„†•…‰‹›€№™←↑→↓−≈≤≥×·′″\u2009\u202f\u2011")) | UNSEEN
)
# A format 0 table counts its length in 16 bits, which holds 10 920 pairs of 6 bytes.
MAX_PAIRS = 10800
# Pairs above this are the sources' overflowed values, not kerning.
MAX_KERN = 2000


def subtables(lookup):
    return [getattr(table, "ExtSubTable", table) for table in lookup.SubTable]


def freeze(font, tag, digits):
    """Points the figures (or everything but the figures) at the glyphs the feature would choose."""
    gsub = font["GSUB"].table
    swaps = {}
    for record in gsub.FeatureList.FeatureRecord:
        if record.FeatureTag == tag:
            for index in record.Feature.LookupListIndex:
                for table in subtables(gsub.LookupList.Lookup[index]):
                    if table.LookupType == 1:
                        swaps.update(table.mapping)
    if not swaps:
        sys.exit(f"bake_fonts: the source has no single substitutions under {tag}")
    for cmap in font["cmap"].tables:
        for code, glyph in list(cmap.cmap.items()):
            if (0x30 <= code <= 0x39) == digits and glyph in swaps:
                cmap.cmap[code] = swaps[glyph]


def advance(value):
    return getattr(value, "XAdvance", 0) if value else 0


def kerning(font):
    """The pairs of the GPOS `kern` feature between the glyphs the cmap reaches."""
    gpos = font["GPOS"].table
    glyphs = set(font.getBestCmap().values())
    lookups = {
        index for record in gpos.FeatureList.FeatureRecord if record.FeatureTag == "kern"
        for index in record.Feature.LookupListIndex
    }
    total = {}
    for index in sorted(lookups):
        found = {}  # within a lookup the first table that knows the pair wins
        for table in subtables(gpos.LookupList.Lookup[index]):
            if table.LookupType != 2:
                continue
            if table.Format == 1:
                for left, pairs in zip(table.Coverage.glyphs, table.PairSet):
                    if left in glyphs:
                        for pair in pairs.PairValueRecord:
                            if pair.SecondGlyph in glyphs:
                                found.setdefault((left, pair.SecondGlyph), advance(pair.Value1))
                continue
            classes = {}
            for glyph in sorted(glyphs):
                classes.setdefault(table.ClassDef2.classDefs.get(glyph, 0), []).append(glyph)
            for left in table.Coverage.glyphs:
                if left in glyphs:
                    records = table.Class1Record[table.ClassDef1.classDefs.get(left, 0)].Class2Record
                    for number, rights in classes.items():
                        for right in rights:
                            found.setdefault((left, right), advance(records[number].Value1))
        for pair, value in found.items():
            total[pair] = total.get(pair, 0) + value
    return {pair: value for pair, value in total.items() if value and abs(value) < MAX_KERN}


def kern_table(font, pairs):
    """The pairs that can meet, the strongest first when the table cannot hold them all."""
    code_of = {}
    for code, glyph in sorted(font.getBestCmap().items()):
        code_of.setdefault(glyph, code)

    def script(glyph):
        code = code_of.get(glyph, 0)
        return "cyrillic" if 0x400 <= code < 0x530 else "latin" if chr(code).isalpha() else ""

    kept = [
        (pair, value) for pair, value in sorted(pairs.items())
        if pair[0] in code_of and pair[1] in code_of and len({script(pair[0]), script(pair[1])} - {""}) < 2
    ]
    kept = sorted(kept, key=lambda item: -abs(item[1]))[:MAX_PAIRS]
    table = newTable("kern")
    table.version = 0
    pairs_table = KernTable_format_0()
    pairs_table.version, pairs_table.coverage, pairs_table.apple, pairs_table.tupleIndex = 0, 1, False, None
    pairs_table.kernTable = dict(kept)
    table.kernTables = [pairs_table]
    return table


def bake(source, target, family, style, weight, scale, small_capitals):
    font = TTFont(source, recalcTimestamp=False)
    if weight is not None:
        font = instancer.instantiateVariableFont(font, {"wght": weight})
    if small_capitals:
        freeze(font, "smcp", digits=False)
    freeze(font, "lnum", digits=True)
    freeze(font, "tnum", digits=True)
    pairs = kerning(font)
    for table in font["cmap"].tables:  # not every source has the narrow no-break space: it is a thin one
        if table.isUnicode() and 0x2009 in table.cmap:
            table.cmap.setdefault(0x202F, table.cmap[0x2009])
        if table.isUnicode():  # nor the hyphen no line ends after
            table.cmap.setdefault(0x2011, table.cmap[0x2D])
            table.cmap.update(dict.fromkeys(UNSEEN, "uni200B"))
    font["hmtx"]["uni200B"] = (0, 0)

    options = Options()
    options.layout_features = []
    options.name_IDs = ["*"]
    options.hinting = False
    options.glyph_names = False
    options.notdef_outline = True
    options.recalc_timestamp = False
    subsetter = Subsetter(options)
    subsetter.populate(unicodes=CHARACTERS)
    subsetter.subset(font)

    em = font["head"].unitsPerEm
    if scale != 1:
        scale_upem(font, round(em * scale))
        font["head"].unitsPerEm = em
    font["kern"] = kern_table(font, {pair: round(value * scale) for pair, value in pairs.items()})

    ascent, descent = round(ASCENT * em), round(DESCENT * em)
    hhea, os2 = font["hhea"], font["OS/2"]
    hhea.ascent, hhea.descent, hhea.lineGap = ascent, -descent, 0
    os2.sTypoAscender, os2.sTypoDescender, os2.sTypoLineGap = ascent, -descent, 0
    os2.usWinAscent, os2.usWinDescent = ascent, descent
    bold, italic = style == "Bold", style == "Italic"
    os2.usWeightClass = 700 if bold else 400
    os2.fsSelection = 0x20 if bold else 0x01 if italic else 0x40
    font["head"].macStyle = 1 if bold else 2 if italic else 0

    names = font["name"]
    names.names = [record for record in names.names if record.nameID in (0, 13, 14)]  # copyright and licence
    full = f"{family} {style}"
    for number, text in ((1, family), (2, style), (3, full), (4, full), (6, full.replace(" ", "", 1).replace(" ", "-"))):
        names.setName(text, number, 3, 1, 0x409)
    font.save(target)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("sources", type=Path)
    sources = parser.parse_args().sources
    for name, digest in SOURCE_FILES.items():
        if hashlib.sha256((sources / name).read_bytes()).hexdigest() != digest:
            sys.exit(f"bake_fonts: {name} is not the file of google/fonts {SOURCE_COMMIT}")
    for target, source, *face in FACES:
        bake(sources / source, FONTS / target, *face)
        print(target)


if __name__ == "__main__":
    main()
