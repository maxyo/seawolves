#!/usr/bin/env python3
"""Build everything that is derived from the design sources in this directory.

    python3 mobile-ui/design/build.py            # regenerate the UI pack
    python3 mobile-ui/design/build.py --check    # validate only: specs, tokens, textures, strings, unused icons
    python3 mobile-ui/design/build.py --check --game DIR
                                                 # and no script name of ours is a name of the game in DIR
    python3 mobile-ui/design/build.py --engine-root DIR
                                                 # another engine tree than engine/ (the UI string keys of its
                                                 # screens are checked); --no-engine-check skips that check explicitly

    python3 mobile-ui/design/build.py --script-header FILE
                                                 # only write the capability header of the interface scripts

Sources:  tokens.json, icons/*.svg, capabilities.json, scripts.json, components/*/{spec.json,template.rml,style.rcss},
          screens/<name>/{spec.json,template.rml,style.rcss}, base.rcss, overlay.rml, screen.rml, hud.rml, hud-layout.json,
          gallery/*.rml, fonts/, textures/ (baked from textures-src/ by bake_textures.py), images/,
          icon-atlas/ (baked from icons/ by bake_icons.py), themes/<name>/textures/ (bake_textures.py)
Outputs:  <repo>/build/ui-pack/        the runtime pack the application ships as assets/ui

A theme is the look of one game (tokens.json `themes`, by the key of its engine profile): its colours, its materials
(bake.json `themes`) and, if it has them, its fonts. The pack holds the files it changes under themes/<name>/, listed in
pack.json `themes`; the runtime reads those in the place of the base's (engine Config::theme). The markup is the same in
every theme.
"""
import argparse
import fnmatch
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path
from xml.etree import ElementTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
import plates

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tools/android"))
import game_settings_assets  # noqa: E402
PROGRAM = HERE.parent / "PROGRAM"  # the interface scripts the engine attaches to the game's program
DEFAULT_PACK = REPO / "build" / "ui-pack"
REF = re.compile(r"@\{([A-Za-z][A-Za-z0-9_.]*)(?:/([0-9.]+))?(?:\|([a-z]+))?\}")


class DesignError(Exception):
    pass


def load_tokens():
    tokens = json.loads((HERE / "tokens.json").read_text(encoding="utf-8"))
    tokens.pop("$comment", None)
    tokens.pop("themes")  # load_themes
    seen = {}
    for name, value in tokens["color"].items():
        if not re.fullmatch(r"#[0-9a-f]{6}", value):
            raise DesignError(f"tokens.json: color.{name} must be lower-case #rrggbb, got {value}")
        if value in seen:
            raise DesignError(f"tokens.json: color.{name} repeats the value of color.{seen[value]}; one colour, one token")
        seen[value] = name
    return tokens


def font_roles(font):
    """The roles of the text faces: `<role>` names the family, `<role>Files` its files in fonts/."""
    return [key.removesuffix("Files") for key in font if key.endswith("Files")]


def load_themes(tokens):
    """{theme: the tokens with its own colours and fonts over the base's}."""
    themes = json.loads((HERE / "tokens.json").read_text(encoding="utf-8"))["themes"]
    themes.pop("$comment", None)
    shared = themes.pop("shared")
    everywhere = {name for name in tokens["color"] if any(fnmatch.fnmatchcase(name, one) for one in shared)}
    idle = [one for one in shared if not fnmatch.filter(tokens["color"], one)]
    if idle:
        raise DesignError(f"tokens.json: themes.shared names no colour: {idle}")
    themed = {}
    for theme, groups in themes.items():
        if not set(groups) <= {"color", "font"}:
            raise DesignError(f"tokens.json: themes.{theme} may hold `color` and `font` only, got {sorted(groups)}")
        its = dict(tokens)
        if "color" in groups:
            its["color"] = theme_colours(theme, groups["color"], tokens["color"], everywhere)
        if "font" in groups:
            its["font"] = theme_fonts(theme, groups["font"], tokens["font"])
        themed[theme] = its
    return themed


def theme_colours(theme, own, base, everywhere):
    where = f"tokens.json: themes.{theme}.color"
    for name, value in own.items():
        if name not in base:
            raise DesignError(f"{where}.{name} is no colour of the base palette")
        if name in everywhere:
            raise DesignError(f"{where}.{name} is the same in every game (themes.shared)")
        if not re.fullmatch(r"#[0-9a-f]{6}", value):
            raise DesignError(f"{where}.{name} must be lower-case #rrggbb, got {value}")
    left_out = [name for name in base if name not in own and name not in everywhere]
    if left_out:
        raise DesignError(f"{where} leaves out {', '.join(left_out)}: the base's would show between its own colours "
                          "(give it one, or name it in themes.shared)")
    return {**base, **own}


def theme_fonts(theme, own, base):
    """The fonts of a theme: a role's family and its files come together."""
    where = f"tokens.json: themes.{theme}.font"
    known = {role + end for role in font_roles(base) for end in ("", "Files")}
    if not set(own) <= known:
        raise DesignError(f"{where}: expected some of {sorted(known)}, got {sorted(set(own) - known)}")
    for role in font_roles(base):
        if (role in own) != (f"{role}Files" in own):
            raise DesignError(f"{where}: {role} and {role}Files go together")
        for file in own.get(f"{role}Files", []):
            if not (HERE / "fonts" / file).exists():
                raise DesignError(f"{where}.{role}Files: no fonts/{file}")
    return {**base, **own}


def theme_prewarm(text, base, own):
    """The list of the fonts made ahead with a theme's families in the place of the base's."""
    families = {base[role].lower(): own[role].lower() for role in font_roles(base)}
    return re.sub(r'(?<="family":")[^"]*', lambda family: families.get(family[0], family[0]), text)


def rgb(value):
    return int(value[1:3], 16), int(value[3:5], 16), int(value[5:7], 16)


def lookup(tree, path, where):
    node = tree
    for part in path.split("."):
        if not isinstance(node, dict) or part not in node:
            raise DesignError(f"{where}: unknown token @{{{path}}}")
        node = node[part]
    return node


def substitute(text, tokens, target, where, extra=None):
    """Replaces @{group.name}, @{color.name/alpha}, @{color.name|gray} and @{…|json}. target: 'rcss'."""
    tree = dict(tokens)
    if extra:
        tree.update(extra)

    def replace(match):
        path, alpha, mode = match.group(1), match.group(2), match.group(3)
        value = lookup(tree, path, where)
        if mode == "json":
            return json.dumps(value, ensure_ascii=False)
        if mode == "gray":  # baked filter: grayscale(1) of the colour (Rec. 709 luma, as RmlUi's filter computes it)
            if not path.startswith("color."):
                raise DesignError(f"{where}: |gray takes a colour, not @{{{path}}}")
            r, g, b = rgb(value)
            luma = round(0.2126 * r + 0.7152 * g + 0.0722 * b)
            value = f"#{luma:02x}{luma:02x}{luma:02x}"
        elif mode is not None:
            raise DesignError(f"{where}: unknown token mode |{mode}")
        if path.startswith("color."):
            if alpha is None:
                return value
            r, g, b = rgb(value)
            if target == "rcss":  # RCSS takes the alpha as 0-255
                return f"rgba({r},{g},{b},{round(float(alpha) * 255)})"
            return f"rgba({r},{g},{b},{alpha})"
        if alpha is not None or isinstance(value, (dict, list)):
            raise DesignError(f"{where}: @{{{match.group(0)[2:-1]}}} is not a plain value")
        if isinstance(value, float) and value == int(value):
            value = int(value)
        return str(value)

    return REF.sub(replace, text)


# --------------------------------------------------------------------------- textures


# The master of the app's icon: the ship of the front page's picture (seascape.py) has its outline.
ICON_MASTER = HERE.parents[1] / "android" / "game" / "icon" / "ic_launcher_foreground.svg"


def laid_over(base, own):
    """`own` over `base`, key by key also inside."""
    return base | {key: laid_over(base[key], value) if isinstance(value, dict) and key in base else value
                   for key, value in own.items()}


def load_bake_specs(theme=None):
    """{texture: its spec}; what a theme draws otherwise (bake.json `themes`) lies over the base's, key by key."""
    specs = json.loads((HERE / "textures-src" / "bake.json").read_text(encoding="utf-8"))
    specs.pop("$comment", None)
    themes = specs.pop("themes")
    own = themes.get(theme, {})
    if not set(own) <= set(specs):
        raise DesignError(f"bake.json: themes.{theme} names a texture the base has not: {sorted(set(own) - set(specs))}")
    return laid_over(specs, own)


def bake_digest(name, spec, tokens):
    """What a baked texture is made of: its source picture (one made here: the script that draws it, or nothing for a
    grain), its spec and the colours it uses."""
    if "plates" in spec:
        digest = hashlib.sha256((HERE / "plates.py").read_bytes())
        used = [token for metal in spec["colours"].values() for token in metal]
    elif "seascape" in spec:
        digest = hashlib.sha256((HERE / "seascape.py").read_bytes() + ICON_MASTER.read_bytes())
        used = []
    else:
        digest = hashlib.sha256(b"" if "grain" in spec else (HERE / "textures-src" / name).read_bytes())
        used = [token for token, _ in spec["shade"]] + spec.get("ground", [])
    colours = {token: tokens["color"][token] for token in used}
    digest.update(json.dumps([spec, colours], sort_keys=True).encode())
    return digest.hexdigest()


def baked_folders(tokens, themes):
    """{folder: ({texture: (spec, digest)}, tokens)}: textures/ of the base and, for each theme that changes a texture,
    themes/<theme>/textures/ with only the changed ones."""
    digests = lambda theme, its: {name: (spec, bake_digest(name, spec, its)) for name, spec in load_bake_specs(theme).items()}
    base = digests(None, tokens)
    folders = {"textures": (base, tokens)}
    for theme, its in themes.items():
        changed = {name: baked for name, baked in digests(theme, its).items() if baked[1] != base[name][1]}
        if changed:
            folders[f"themes/{theme}/textures"] = (changed, its)
    return folders


def check_baked_textures(tokens, themes):
    """The texture folders hold pictures baked by bake_textures.py (Pillow); fail when one is stale."""
    folders = baked_folders(tokens, themes)
    for folder, (textures, _) in folders.items():
        recorded_path = HERE / folder / "baked.json"
        recorded = json.loads(recorded_path.read_text(encoding="utf-8")) if recorded_path.exists() else {}
        for name, (_, digest) in textures.items():
            if recorded.get(name) != digest or not (HERE / folder / name).exists():
                raise DesignError(f"{folder}/{name} is stale (its source, bake.json or a colour changed): run mobile-ui/design/bake_textures.py")
    left = {path.relative_to(HERE).as_posix() for path in HERE.glob("themes/*/textures/*") if path.name != "baked.json"}
    left -= {f"{folder}/{name}" for folder, (textures, _) in folders.items() for name in textures}
    if left:
        raise DesignError(f"no theme uses {sorted(left)}: run mobile-ui/design/bake_textures.py")


# Pictures only the application's own screens show.
ON_DRAW = {"textures/front.jpg"}

IMAGE_REF = re.compile(r"images/[A-Za-z0-9_.-]+")


def check_images():
    """images/ holds the pack's own PNG pictures, shipped as they are: every one is named by a component or
    screen source and every name there is a file, so a typo never draws an empty box."""
    shipped = {f"images/{path.name}" for path in (HERE / "images").iterdir()}
    named = set()
    for path in sorted(HERE.glob("components/*/*")) + sorted(HERE.glob("screens/*/*")):
        named.update(IMAGE_REF.findall(path.read_text(encoding="utf-8")))
    problems = [f"{name} is not a .png" for name in sorted(shipped) if not name.endswith(".png")]
    problems += [f"{name} is named by a source but missing" for name in sorted(named - shipped)]
    problems += [f"{name} is not used by any component or screen" for name in sorted(shipped - named)]
    if problems:
        raise DesignError("; ".join(problems))


# --------------------------------------------------------------------------- icons


SVG_NAMESPACE = "{http://www.w3.org/2000/svg}"
# What a cut is drawn with unless its element says otherwise.
ICON_CUT = 'fill="none" stroke="#000" stroke-width="1.4" stroke-linecap="round" stroke-linejoin="round"'


def svg_text(element):
    return ElementTree.tostring(element, encoding="unicode").strip()


def icon_file(path):
    """The elements of one icon's drawing."""
    try:
        root = ElementTree.parse(path).getroot()
    except ElementTree.ParseError as error:
        raise DesignError(f"icons/{path.name}: {error}")
    if root.get("viewBox") != "0 0 48 48":
        raise DesignError(f"icons/{path.name}: the box is viewBox=\"0 0 48 48\"")
    for element in root.iter():
        element.tag = element.tag.removeprefix(SVG_NAMESPACE)
    return root


def icon_layers(name, seen=()):
    """icons/<name>.svg as (layers, accent). A top-level <g> is a layer, back to front: its shapes are the silhouette,
    a <g data-cut> in it the lines cut into it; data-tone is how much of the icon's colour the layer shows (0..1). <use data-icon="other" transform> puts another icon's layers there. <g data-accent> is the
    coloured layer over the glyph."""
    path = HERE / "icons" / f"{name}.svg"
    if name in seen:
        raise DesignError(f"icons/{name}.svg includes itself")
    if not path.exists():
        raise DesignError(f"icons/{seen[-1] if seen else name}.svg: no icon '{name}'")
    text = svg_text
    layers, accent = [], ""
    for child in icon_file(path):
        turn = f' transform="{child.get("transform")}"' if child.get("transform") else ""
        if child.tag == "use":
            under, painted = icon_layers(child.get("data-icon"), (*seen, name))
            if painted:
                raise DesignError(f"icons/{name}.svg: '{child.get('data-icon')}' has an accent and cannot be included")
            layers += [{**layer, **{part: f"<g{turn}>{layer[part]}</g>" for part in ("fill", "cut")}}
                       for layer in under]
        elif child.tag == "g" and child.get("data-accent"):
            accent += "".join(text(shape) for shape in child)
        elif child.tag == "g":
            cuts = [shape for shape in child if shape.get("data-cut")]
            drawn = "".join(f"<g {ICON_CUT}>" + "".join(text(shape) for shape in cut) + "</g>" for cut in cuts)
            layers.append({
                "fill": f"<g{turn}>" + "".join(text(shape) for shape in child
                                               if shape not in cuts) + "</g>",
                "cut": f"<g{turn}>{drawn}</g>", "tone": float(child.get("data-tone", 1)),
            })
        else:
            raise DesignError(f"icons/{name}.svg: <{child.tag}> outside a layer")
    if not layers:
        raise DesignError(f"icons/{name}.svg is empty")
    return layers, accent


def icon_symbols():
    """The one icon source: icons/ (one-colour icons as layers; a file named _part is only for including) and
    icons/colour/ (full-colour pictures, named by their whole id)."""
    symbols = []
    for path in sorted((HERE / "icons").glob("*.svg")):
        if path.stem.startswith("_"):
            continue
        ident = "i-" + path.stem
        layers, accent = icon_layers(path.stem)
        symbols.append((ident, "".join(layer["fill"] for layer in layers), bool(accent), layers))
        if accent:
            symbols.append((ident + "-acc", accent, False, None))
    for path in sorted((HERE / "icons" / "colour").glob("*.svg")):
        symbols.append((path.stem, "".join(svg_text(child) for child in icon_file(path)), False, None))
    return symbols


def build_icons():
    """What bake_icons.py bakes: {"symbols": {id: {svg, acc?, layers?}}}."""
    symbols = {}
    for ident, body, accent, layers in icon_symbols():
        symbols[ident] = {"svg": f'<symbol id="{ident}" viewBox="0 0 48 48">{body}</symbol>'}
        if accent:
            symbols[ident]["acc"] = True
        if layers:
            symbols[ident]["layers"] = layers
    return {"symbols": symbols}


ICON_BAKE_TOOL = ("src/libs/ui/tools/icon_bake.cpp", "src/libs/ui/tools/icon_layers.hpp")


def icon_digest(icon_pack, engine_root):
    """What the icon atlas is made of: the symbols and the bake tool (its sizes, its rasteriser's use)."""
    digest = hashlib.sha256(json.dumps(icon_pack, sort_keys=True).encode())
    for source in ICON_BAKE_TOOL:
        digest.update((engine_root / source).read_bytes())
    return digest.hexdigest()


def load_icon_atlas(icon_pack, engine_root):
    """icon-atlas/ holds the icons rasterised by bake_icons.py; fail when it is stale. Returns the ids it holds."""
    atlas = json.loads((HERE / "icon-atlas" / "atlas.json").read_text(encoding="utf-8"))
    if atlas.get("digest") != icon_digest(icon_pack, engine_root):
        raise DesignError("icon-atlas/ is stale (icons/ or the bake tool changed): run mobile-ui/design/bake_icons.py")
    for page in atlas["pages"]:
        if not (HERE / "icon-atlas" / page["file"]).exists():
            raise DesignError(f"icon-atlas/{page['file']} is missing: run mobile-ui/design/bake_icons.py")
    return set(atlas["icons"])


# --------------------------------------------------------------------------- signs

SIGNS_FACE, SIGNS_SHEET = "SeawolvesSigns.ttf", "SeawolvesSigns.png"


def load_signs():
    """signs.json: the icons that are characters of the text."""
    signs = json.loads((HERE / "signs.json").read_text(encoding="utf-8"))
    if len(set(signs["icons"])) != len(signs["icons"]):
        raise DesignError("signs.json: an icon is listed twice")
    if not 0xE000 <= signs["first"] <= 0xF8FF - len(signs["icons"]):
        raise DesignError("signs.json: the characters are not private-use ones")
    return signs


def signs_baked(signs):
    """What bake_signs.py makes the face and the sheet of."""
    symbols = build_icons()["symbols"]
    unknown = [icon for icon in signs["icons"] if f"i-{icon}" not in symbols]
    if unknown:
        raise DesignError(f"signs.json: no icons {', '.join(unknown)}")
    drawn = json.dumps([symbols[f"i-{icon}"] for icon in signs["icons"]], sort_keys=True)
    return {"first": signs["first"], "icons": hashlib.sha256(drawn.encode()).hexdigest()}


def check_signs():
    baked = HERE / "fonts/signs-baked.json"
    if not baked.is_file() or json.loads(baked.read_text(encoding="utf-8")) != signs_baked(load_signs()):
        raise DesignError("fonts/SeawolvesSigns.* are stale (signs.json or its icons changed): run "
                          "mobile-ui/design/bake_signs.py")


# ------------------------------------------------------------------------- strings

STRING_KEY_IN_TEMPLATE = re.compile(r"""\btr\(\s*'([^']+)'\s*\)""")
STRING_KEY_IN_CODE = re.compile(r"""\b(?:Text|StringKey)\(\s*"([^"]+)"\s*\)""")
# The engine outside its UI library raises alerts by key (platform/android_ui_sink.hpp ui::alert).
STRING_KEY_IN_SCRIPT = re.compile(r"""\bUiText\(\s*"([^"]+)"\s*\)""")
STRING_KEY_IN_ALERT = re.compile(r"""\bui::alert\(\s*"([^"]+)"\s*\)""")
# The application asks MenuText for whole keys, one or a choice of two; a literal followed by + is only a key's start.
STRING_KEY_CALL_IN_APP = re.compile(r"""\b(?:get|format)\(\s*(?:[^"();]*\?\s*)?"([a-z]+\.[^"]+)"(?!\s*\+)(?:\s*:\s*"([a-z]+\.[^"]+)"(?!\s*\+))?""")


# game-settings/settings.json names a language as the games do.
SETTINGS_LANGUAGES = {"russian": "ru", "english": "en", "german": "de", "french": "fr", "spanish": "es", "italian": "it"}


def load_strings(engine_root, check_engine=True):
    """UI strings: strings/<lang>.json, one flat {key: text} table per shipped language.
    Every language must define exactly the same keys, and every key a template (tr('key'))
    or the application's Java (MenuText.get("key") / format("key", …))
    or the engine's UI code (Text("key") / StringKey("key") under src/libs/ui/src, ui::alert("key")
    anywhere in the engine) names must exist:
    anything else is a build error, never a missing text at run time. Missing engine sources are an
    error too, unless check_engine is False (--no-engine-check)."""
    tables = {path.stem: json.loads(path.read_text(encoding="utf-8")) for path in sorted((HERE / "strings").glob("*.json"))}
    if not tables:
        raise DesignError("strings/: no language tables")
    problems = []
    # The settings the desktop shows too, under the keys game-settings/README.md lists.
    for language, table in game_settings_assets.texts(game_settings_assets.load(game_settings_assets.ROOT)).items():
        own = tables[SETTINGS_LANGUAGES[language]]
        problems += [f"strings/{SETTINGS_LANGUAGES[language]}.json: '{key}' is a key of game-settings/settings.json" for key in sorted(own.keys() & table.keys())]
        own.update(table)
    keys = set().union(*(table.keys() for table in tables.values()))
    for language, table in tables.items():
        for key in sorted(keys - table.keys()):
            problems.append(f"strings/{language}.json: key '{key}' is missing")
        for key, text in table.items():
            if not isinstance(text, str) or not text:
                problems.append(f"strings/{language}.json: '{key}' must be a non-empty string")
    used = {}
    for path in sorted(HERE.glob("components/*/template.rml")) + sorted(HERE.glob("screens/*/template.rml")) + sorted(HERE.glob("gallery/*.rml")):
        for key in STRING_KEY_IN_TEMPLATE.findall(path.read_text(encoding="utf-8")):
            used.setdefault(key, str(path.relative_to(HERE)))
    for path in sorted(PROGRAM.rglob("*.c")):
        for key in STRING_KEY_IN_SCRIPT.findall(path.read_text(encoding="utf-8")):
            used.setdefault(key, str(path.relative_to(REPO)))
    for path in sorted((REPO / "android/game/src").rglob("*.java")):
        text = path.read_text(encoding="utf-8")
        for key in (key for call in STRING_KEY_CALL_IN_APP.findall(text) if "MenuText" in text for key in call if key):
            used.setdefault(key, str(path.relative_to(REPO)))
    sources = engine_root / "src/libs/ui/src"
    if not check_engine:
        print("design build: UI string keys used by the engine screens are NOT checked (--no-engine-check)", file=sys.stderr)
    elif not sources.is_dir():
        raise DesignError(f"no engine sources at {sources}: pass --engine-root DIR (the engine tree), "
                          "or --no-engine-check to skip checking the engine's UI string keys")
    else:
        for path in sorted(sources.rglob("*.cpp")):
            for key in STRING_KEY_IN_CODE.findall(path.read_text(encoding="utf-8")):
                used.setdefault(key, f"engine {path.relative_to(engine_root)}")
        for path in sorted(p for part in ("libs", "apps") for suffix in ("*.cpp", "*.hpp") for p in (engine_root / "src" / part).rglob(suffix)):
            for key in STRING_KEY_IN_ALERT.findall(path.read_text(encoding="utf-8", errors="replace")):
                used.setdefault(key, f"engine {path.relative_to(engine_root)}")
    for key, where in sorted(used.items()):
        if key not in keys:
            problems.append(f"{where}: UI string '{key}' is not defined in strings/")
    if problems:
        raise DesignError("\n".join(problems))
    return tables


def check_hud_contract(engine_root, check_engine=True):
    """Every element an engine HUD scene may show (the engine's src/libs/ui/src/hud/layout-elements.json,
    which its HUD host checks hold the scenes to) must be in that scene of hud-layout.json: a missing
    one is a build error, never the error toast of a device («the layout has no element …»)."""
    if not check_engine:
        print("design build: the engine HUD scenes' elements are NOT checked against hud-layout.json (--no-engine-check)", file=sys.stderr)
        return
    contract = engine_root / "src/libs/ui/src/hud/layout-elements.json"
    if not contract.is_file():
        raise DesignError(f"no {contract}: the engine tree lists no HUD layout elements (pass the right --engine-root)")
    declared = json.loads(contract.read_text(encoding="utf-8"))["scenes"]
    scenes = json.loads((HERE / "hud-layout.json").read_text(encoding="utf-8"))["scenes"]

    def ids(elements):
        for element in elements:
            yield element.get("id")
            yield from ids(element.get("children", []))

    problems = []
    for scene, wanted in declared.items():
        if scene not in scenes:
            problems.append(f"hud-layout.json: no scene '{scene}' (the engine shows it; {contract.name})")
            continue
        present = set(ids(scenes[scene]["elements"]))
        for element in wanted:
            if element not in present:
                problems.append(f"hud-layout.json: scene '{scene}' has no element '{element}' (the engine shows it; {contract.name})")
    if problems:
        raise DesignError("\n".join(problems))


# ------------------------------------------------------------------ source checks

COLOUR_LITERAL = re.compile(r"#[0-9a-fA-F]{3,8}\b|rgba?\(")
COLOUR_ESCAPE = "colour-literal:"  # `/* colour-literal: why */` on the same line allows one


# RmlUi properties the runtime does not draw: box-shadow renders a layer and saves it as a texture (the runtime's
# `shadow` property draws the same shadow by a shader), mask-image saves a layer as a mask.
REFUSED_PROPERTY = re.compile(r"(?<![-\w])(box-shadow|mask-image)\s*:")
REFUSED_INSTEAD = {"box-shadow": "write `shadow:` (the same syntax)", "mask-image": "the runtime draws no masks"}


def check_colour_literals():
    """Colours in component and screen sources, base rules, the overlay, gallery pages and the HUD
    layout are token references only; a raw value is a build error. So is a property the runtime refuses."""
    sources = sorted(HERE.glob("components/*/*")) + sorted(HERE.glob("screens/*/*"))
    sources += [HERE / "base.rcss", HERE / "overlay.rml", HERE / "screen.rml", HERE / "hud.rml", HERE / "hud-layout.json"]
    sources += sorted(HERE.glob("gallery/*.rml"))
    problems = []
    for path in sources:
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if COLOUR_LITERAL.search(line) and COLOUR_ESCAPE not in line:
                problems.append(f"{path.relative_to(HERE)}:{number}: raw colour {COLOUR_LITERAL.search(line).group(0)!r}; "
                                "use @{color.name} (add a token to tokens.json if none fits)")
            refused = REFUSED_PROPERTY.search(line)
            if refused:
                problems.append(f"{path.relative_to(HERE)}:{number}: `{refused.group(1)}` is not drawn by the runtime; "
                                f"{REFUSED_INSTEAD[refused.group(1)]}")
    if problems:
        raise DesignError("\n".join(problems))


GENERIC_ATTRIBUTES = {"id", "class", "style", "props", "slot", "rmlui-layout-boundary"}  # engine components.cpp IsGenericAttribute
HUD_BEHAVIORS = {"hold", "swipe"}  # behaviours a HUD layout element may add (engine behaviors.cpp)
ATTRIBUTE = re.compile(r"""\s+([a-zA-Z_][-a-zA-Z0-9_:]*)\??\s*=\s*("[^"]*"|'[^']*')""")  # name?= is conditional
TAG = re.compile(r"<(c-[a-z0-9-]+)")


def check_references(components, icon_ids):
    """Every component tag, prop, enum value and icon id named in the gallery pages, the
    component templates and the HUD layout must exist: a typo is a build error, never a
    silently ignored attribute or an empty picture."""
    specs = {spec["tag"]: spec for spec in components}
    problems = []

    def kebab(name):
        return re.sub(r"[A-Z]", lambda m: "-" + m.group(0).lower(), name)

    def icons_in(value, where):
        if isinstance(value, dict):
            for key, item in value.items():
                if key in ("icon", "emptyIcon") and isinstance(item, str) and item and "{{" not in item and item not in icon_ids:
                    problems.append(f"{where}: unknown icon '{item}'")
                elif key == "flag" and isinstance(item, str) and f"nation-{item}" not in icon_ids:
                    problems.append(f"{where}: unknown flag icon 'nation-{item}'")
                icons_in(item, where)
        elif isinstance(value, list):
            for item in value:
                icons_in(item, where)

    def check_props(tag, props, where, enums=True):
        spec = specs[tag]
        for name, value in props.items():
            prop = spec["props"].get(name)
            if prop is None:
                problems.append(f"{where}: <{tag}> has no prop '{name}'")
                continue
            if enums and prop.get("type") == "enum" and isinstance(value, (str, int)) and "{{" not in str(value) \
                    and value not in prop["options"] and str(value) not in [str(o) for o in prop["options"]]:
                problems.append(f"{where}: <{tag}> {name}={value!r} is not one of {prop['options']}")
            if name in ("icon", "emptyIcon", "action") and isinstance(value, str) and value and "{{" not in value \
                    and value not in icon_ids and (name != "action" or tag == "c-list-row"):
                problems.append(f"{where}: unknown icon '{value}'")
        icons_in(props, where)

    def check_markup(path):
        text = path.read_text(encoding="utf-8")
        where = str(path.relative_to(HERE))
        for match in TAG.finditer(text):
            tag = match.group(1)
            line = text.count("\n", 0, match.start()) + 1
            if tag not in specs:
                problems.append(f"{where}:{line}: unknown component <{tag}>")
                continue
            props, at = {}, match.end()
            by_attribute = {kebab(name): name for name in specs[tag]["props"]}
            while True:
                attribute = ATTRIBUTE.match(text, at)
                if not attribute:
                    break
                at = attribute.end()
                name, value = attribute.group(1), attribute.group(2)[1:-1]
                if name in GENERIC_ATTRIBUTES or name.startswith("data-"):
                    if name == "props" and "{{" not in value:
                        try:
                            props.update(json.loads(value.replace("&#39;", "'")))
                        except json.JSONDecodeError as error:
                            problems.append(f"{where}:{line}: <{tag}> props is not JSON ({error})")
                    continue
                if name not in by_attribute:
                    problems.append(f"{where}:{line}: <{tag}> has no prop '{name}'")
                    continue
                prop = by_attribute[name]
                if specs[tag]["props"][prop].get("type") == "json" and "{{" not in value:
                    try:
                        value = json.loads(value)
                    except json.JSONDecodeError as error:
                        problems.append(f"{where}:{line}: <{tag}> {name} is not JSON ({error})")
                        continue
                props[prop] = value
            check_props(tag, props, f"{where}:{line}")
        for match in re.finditer(r'<c-icon\b[^>]*\bicon="([^"{]+)"', text):
            if match.group(1) not in icon_ids:
                problems.append(f"{where}: unknown icon '{match.group(1)}'")

    for path in (sorted(HERE.glob("gallery/*.rml")) + sorted(HERE.glob("components/*/template.rml")) +
                 sorted(HERE.glob("screens/*/template.rml"))):
        check_markup(path)
    for spec in components:
        icons_in(spec.get("constants", {}), f"components/{spec['_folder']}/spec.json")

    layout = json.loads((HERE / "hud-layout.json").read_text(encoding="utf-8"))

    def check_element(element, where):
        tag = element.get("component")
        if tag not in specs:
            problems.append(f"{where}: unknown component {tag!r}")
            return
        check_props(tag, element.get("props", {}), where + " props")
        check_props(tag, element.get("sample", {}), where + " sample")
        if element.get("behavior", "hold") not in HUD_BEHAVIORS:
            problems.append(f"{where}: behavior must be one of {sorted(HUD_BEHAVIORS)}, got {element.get('behavior')!r}")
        if not isinstance(element.get("data", {}), dict):
            problems.append(f"{where}: data must be an object of data-* attribute values")
        for child in element.get("children", []):
            check_element(child, f"{where}/{child.get('id')}")

    for scene, data in layout["scenes"].items():
        for element in data["elements"]:
            check_element(element, f"hud-layout.json: {scene}/{element.get('id')}")
    if problems:
        raise DesignError("\n".join(dict.fromkeys(problems)))


# Icons whose ids are built at run time from a game value, by prefix: where the prefix is put together.
RUNTIME_ICON_PREFIXES = {
    "perk-": "design/scripts.json: the character binding's perkIcons, by the perk id",
    "suit-": "screens/pieces/template.rml: suit-{{p.suit}}",
    "c-sky-": "components/compass/template.rml: 'c-sky-' + weather",
    "nation-": "the flags: \"nation-\" + the nation (engine screens/maps.cpp, hud/spyglass.cpp, …)",
    "ship-": "the ship tokens: \"ship-\" + the adapter's ship kind (interface/touch/hud/sea.c)",
}
QUOTED = re.compile(r"""["']([A-Za-z0-9_-]+)["']""")


def check_unused_icons(icon_ids, engine_root, check_engine=True):
    """Every icon of icons/ is drawn by something outside the gallery: a quoted id or name (the id without
    "i-") in a component, a screen, the HUD layout, the touch interface's scripts and their list or the engine's UI
    code, or an id the code builds from one of RUNTIME_ICON_PREFIXES. A gallery page alone does not keep an icon in the
    pack."""
    if not check_engine:
        print("design build: unused icons are NOT checked (--no-engine-check)", file=sys.stderr)
        return
    design = [*HERE.glob("components/*/*"), *HERE.glob("screens/*/*"),
              *(HERE / name for name in ("hud.rml", "overlay.rml", "screen.rml", "hud-layout.json", "base.rcss",
                                         "scripts.json")),
              *(HERE.parent / "PROGRAM/interface/touch").rglob("*.c")]
    engine = [p for part in ("ui/src", "xinterface/src") for p in (engine_root / "src/libs" / part).rglob("*")
              if p.suffix in (".cpp", ".h", ".hpp", ".inc", ".json")]
    texts = [path.read_text(encoding="utf-8", errors="replace") for path in sorted(design) + sorted(engine) if path.is_file()]
    quoted = {token for text in texts for token in QUOTED.findall(text)}
    everything = "\n".join(texts)
    problems = [f"RUNTIME_ICON_PREFIXES: no source builds '{prefix}' icons any more ({where})"
                for prefix, where in RUNTIME_ICON_PREFIXES.items() if prefix not in everything]
    for ident in sorted(icon_ids):
        name = ident[2:] if ident.startswith("i-") else ident
        if ident in quoted or name in quoted or any(name.startswith(prefix) for prefix in RUNTIME_ICON_PREFIXES):
            continue
        problems.append(f"icons/: '{ident}' is drawn by nothing outside the gallery: remove it")
    if problems:
        raise DesignError("\n".join(problems))


# ---------------------------------------------------------------------- components


def load_components(tokens, only=None, root="components"):
    """Specs of components/, or of screens/: the <s-…> screens and screen parts that C++ fills."""
    components = []
    for folder in sorted(path for path in (HERE / root).iterdir() if path.is_dir()):
        if only and folder.name not in only:
            continue
        where = f"{root}/{folder.name}"
        spec_text = substitute((folder / "spec.json").read_text(encoding="utf-8"), tokens, "rcss", where + "/spec.json")
        spec = json.loads(spec_text)
        for key in ("tag", "props"):
            if key not in spec:
                raise DesignError(f"{where}/spec.json lacks '{key}'")
        for name, prop in spec["props"].items():
            if prop.get("type", "text") not in ("text", "bool", "int", "number", "enum", "json"):
                raise DesignError(f"{where}: prop {name} has unknown type {prop.get('type')}")
            if prop.get("type") == "enum" and not prop.get("options"):
                raise DesignError(f"{where}: enum prop {name} lacks options")
        spec["template"] = substitute((folder / "template.rml").read_text(encoding="utf-8"), tokens, "rcss", where + "/template.rml",
                                      {"spec": spec.get("constants", {})})
        style = folder / "style.rcss"
        spec["_style"] = substitute(style.read_text(encoding="utf-8"), tokens, "rcss", where + "/style.rcss",
                                    {"spec": spec.get("constants", {})}) if style.exists() else ""
        spec["_folder"] = folder.name
        components.append(spec)
    return components


def resolve_shapes(specs, tokens):
    """{"$of": "c-tag.prop"} in a shape is that prop's shape: a structure passed on to a component is declared once,
    by the component."""
    by_tag = {spec["tag"]: spec for spec in specs}

    def target(ref, stack):
        tag, _, prop = ref.partition(".")
        if ref in stack:
            raise DesignError(f"shape {ref}: refers to itself through {' -> '.join(stack)}")
        spec = by_tag.get(tag)
        if spec is None:
            folder = HERE / ("components" if tag.startswith("c-") else "screens") / tag[2:]
            if not (folder / "spec.json").exists():
                raise DesignError(f"shape {{$of: {ref}}}: no component {tag}")
            spec = by_tag[tag] = json.loads(substitute((folder / "spec.json").read_text(encoding="utf-8"), tokens,
                                                       "rcss", f"{folder.name}/spec.json"))
        shape = spec["props"].get(prop, {}).get("shape")
        if shape is None:
            raise DesignError(f"shape {{$of: {ref}}}: {tag} has no json prop {prop} with a shape")
        return resolve(shape, stack + [ref])

    def resolve(shape, stack):
        if isinstance(shape, dict) and list(shape) == ["$of"]:
            return target(shape["$of"], stack)
        if isinstance(shape, dict):
            return {key: resolve(value, stack) for key, value in shape.items()}
        if isinstance(shape, list):
            return [resolve(value, stack) for value in shape]
        return shape

    for spec in specs:
        for name, prop in spec["props"].items():
            if "shape" in prop:
                prop["shape"] = resolve(prop["shape"], [f"{spec['tag']}.{name}"])


# ------------------------------------------------------------------------ interface scripts

CAPABILITY_ID = re.compile(r"^[a-z][a-z0-9_]*$")


def load_capabilities():
    """capabilities.json: {id: what it is}, the one list of the touch interface's capability ids."""
    capabilities = json.loads((HERE / "capabilities.json").read_text(encoding="utf-8"))
    for ident, text in capabilities.items():
        if not CAPABILITY_ID.match(ident) or not isinstance(text, str) or not text:
            raise DesignError(f"capabilities.json: '{ident}' needs an id of [a-z0-9_] and a description")
    return capabilities


def capability_header(capabilities):
    """The capability ids for the scripts (PROGRAM/interface/touch/capabilities.h, generated when packaged)."""
    lines = ["// Generated by mobile-ui/design/build.py from capabilities.json: the touch interface's capability ids.", ""]
    lines += [f'#define TOUCH_CAP_{ident.upper()} "{ident}"' for ident in sorted(capabilities)]
    return "\n".join(lines) + "\n"


TOUCH = "interface/touch/"
# The layers of the interface's scripts, in the order they are attached; what each may call is SHARED_LAYERS below.
LAYERS = ("core", "lib", "contracts", "lineages", "screens", "hud", "universal", "games")
# universal/: the screens of every game window (the generic layout, the Other sheet): they read the engine's model
# of any game's window, and nothing that names a game.
SHARED_LAYERS = {"core", "lib", "contracts", "screens", "hud", "universal"}
UNIVERSAL_INTERFACES = {"*", "*other"}
# The language's built-ins the shared layers call. Short on purpose: a shared script that needs another one is a
# decision, taken by adding it here.
SHARED_BUILTINS = {"GetEventData", "DeleteAttribute", "CheckAttribute", "makearef", "sti", "stf", "makeint",
                   "makefloat", "CopyAttributes", "GetAttributeName", "GetAttributeValue", "GetAttributesNum",
                   "GetAttributeN", "abs", "strlen", "strcut", "findSubStr", "Sprintf"}
GAME_NAMES = re.compile(r"\b(teho|gpk|coas|cl|caribbean legend|to each his own|sea dogs|city of abandoned ships|"
                        r"корсары|каждому сво[её])\b", re.IGNORECASE)
SCRIPT_TYPE = r"(?:void|int|float|string|object|aref|ref|bool)"
KEYWORDS = {"if", "while", "for", "switch", "return", "else", "case", "native", "extern"}


def script_code(text):
    """A script without its comments, and its string literals apart (both are kept out of the code)."""
    code, strings, i = [], [], 0
    pattern = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:[^"\\\n]|\\.)*"', re.DOTALL)
    for match in pattern.finditer(text):
        code.append(text[i:match.start()])
        if match.group().startswith('"'):
            strings.append(match.group()[1:-1])
            code.append('""')
        else:
            code.append("\n" * match.group().count("\n"))  # lines kept: names are reported by line
        i = match.end()
    code.append(text[i:])
    return re.sub(r"(?m)^[ \t]*#.*$", "", "".join(code)), strings  # directives are not code


def declared(code):
    """(name, offset) of every name a declaration of `code` declares: each declarator of `string a = f(x), b;`, of a
    parameter list and of a range-for."""
    names = []
    for match in re.finditer(r"\b" + SCRIPT_TYPE + r"\s+&?([A-Za-z_]\w*)", code):
        names.append((match.group(1), match.start(1)))
        depth, i = 0, match.end()
        while i < len(code) and code[i] not in ";{}":
            char = code[i]
            if char in "([":
                depth += 1
            elif char in ")]":
                depth -= 1
                if depth < 0:
                    break
            elif char == "," and depth == 0:
                following = re.match(r"\s*(?:" + SCRIPT_TYPE + r"\s+)?&?([A-Za-z_]\w*)", code[i + 1:])
                if following:
                    names.append((following.group(1), i + 1 + following.start(1)))
            i += 1
    return names


def top_level(code):
    """`code` with the text inside braces blanked, its lines and offsets kept: the declarations at a script's top."""
    out, depth = [], 0
    for char in code:
        if char == "{":
            depth += 1
            out.append("{" if depth == 1 else " ")
        elif char == "}":
            depth -= 1
            out.append(" ")
        else:
            out.append(char if depth == 0 or char == "\n" else " ")
    return "".join(out)


TOP_FUNCTION = re.compile(r"(?:native\s+|extern\s+)?" + SCRIPT_TYPE + r"\s+([A-Za-z_]\w*)\s*\(([^)]*)\)")
TOP_GLOBAL = re.compile(r"(?m)(?:^|(?<=;))[ \t]*" + SCRIPT_TYPE + r"\s+[A-Za-z_]\w*\s*(?:\[[^\]]*\])?\s*(?:[=,][^;]*)?;")


def script_definitions(code):
    """Top-level names of a script: {name: arguments} of functions (natives, externs, bodies) and {global: offset}."""
    functions, globals_ = {}, {}
    top = top_level(code)
    for match in TOP_FUNCTION.finditer(top):
        arguments = [part for part in match.group(2).split(",") if part.strip()]
        functions[match.group(1)] = len(arguments)
    top = re.sub(r"\([^)]*\)", lambda match: re.sub(r"[^\n]", " ", match.group()), top)  # parameter lists
    for statement in TOP_GLOBAL.finditer(top):
        for name, offset in declared(statement.group()):
            globals_.setdefault(name, statement.start() + offset)
    return functions, globals_


def game_names(program):
    """{lower name: {kind: (name, file, line)}} of the functions, globals and defines of every script file of a game's
    program directory, the first of each name and kind."""
    found = {}
    files = sorted(path for path in program.rglob("*") if path.suffix.lower() in (".c", ".h") and path.is_file())
    for path in files:
        text = path.read_text("cp1251", errors="replace")
        where = path.relative_to(program)
        names = [("define", match.group(1), match.start(1))
                 for match in re.finditer(r"(?m)^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)", text)]
        code = script_code(text)[0]
        globals_ = script_definitions(code)[1]
        top = top_level(code)
        names += [("function", match.group(1), match.start(1)) for match in TOP_FUNCTION.finditer(top)]
        names += [("global", name, offset) for name, offset in globals_.items()]
        for kind, name, offset in names:
            source = text if kind == "define" else code
            found.setdefault(name.lower(), {}).setdefault(kind, (name, where, source.count("\n", 0, offset) + 1))
    if not files:
        raise DesignError(f"--game: no script files below {program}")
    return found


def check_script_names(games):
    """The names of the interface scripts against every script file of the games, whichever segments of a game are
    loaded when the scripts compile: a function or global of ours is no function, global or define of a game (names are
    case-insensitive and program-wide), and a parameter or local of ours is no function of a game. A local or parameter
    named like a game's global or define is the local, in the game's compiler as in ours."""
    listed = json.loads((HERE / "scripts.json").read_text(encoding="utf-8"))
    ours = []
    for segment in listed["segments"]:
        code = script_code((PROGRAM / segment["file"]).read_text("utf-8"))[0]
        globals_ = script_definitions(code)[1]
        top = top_level(code)
        program_wide = {match.group(1).lower(): match.start(1) for match in TOP_FUNCTION.finditer(top)}
        program_wide.update({name.lower(): offset for name, offset in globals_.items()})
        seen = set()
        for name, offset in sorted(declared(code) + [(match.group(1), match.start(1)) for match in
                                                     TOP_FUNCTION.finditer(top)], key=lambda item: item[1]):
            if name.lower() not in seen:
                seen.add(name.lower())
                kinds = ("function", "global", "define") if program_wide.get(name.lower()) == offset else ("function",)
                ours.append((segment["file"], code.count("\n", 0, offset) + 1, name, kinds))
    problems = []
    for game in games:
        program = next((path for path in game.iterdir() if path.is_dir() and path.name.lower() == "program"), None)
        if program is None:
            raise DesignError(f"--game {game}: no program directory")
        names = game_names(program)
        for file, line, name, kinds in ours:
            for kind, (theirs, where, their_line) in names.get(name.lower(), {}).items():
                if kind not in kinds:
                    continue
                problems.append(f"{file}:{line}: '{name}' is the {kind} {theirs} of {game.name}/{program.name}/"
                                f"{where.as_posix()}:{their_line}")
    if problems:
        raise DesignError("\n".join(problems))


def camel(stem):
    return "".join(part[:1].upper() + part[1:] for part in stem.split("_"))


def script_layer(file):
    """The layer of a listed script: its directory below interface/touch/. The game hooks written before this structure
    (interface/android_*.c) count as a lineage; they are not under the naming rules until they move below touch/."""
    if not file.startswith(TOUCH):
        return "lineages", None
    parts = file[len(TOUCH):].split("/")
    if len(parts) < 2 or parts[0] not in LAYERS:
        raise DesignError(f"scripts.json {file}: not in a layer directory below {TOUCH} ({', '.join(LAYERS)})")
    return parts[0], parts


def script_prefixes(parts):
    """The prefixes a script's own names take, by its place."""
    layer, stem = parts[0], Path(parts[-1]).stem
    if layer == "core":
        return ("Ui",)
    if layer == "lib":
        return ("TouchLib_",)
    if layer == "contracts":
        return (f"TouchAdp{camel(stem)}_",)
    if layer == "lineages":
        own = {"legacy": "TouchLeg", "cl": "TouchCl"}.get(parts[1])
        if own is None or len(parts) != 3:
            raise DesignError(f"lineage {'/'.join(parts)}: lineages are legacy/<family>.c or cl/<family>.c "
                              "(lib.c: what the lineage's adapters share)")
        return (f"TouchAdp{camel(stem)}_", f"{own}{camel(stem)}_", f"{own}{camel(stem)}")
    if layer == "hud":
        return (f"TouchHud{camel(stem)}_", f"TouchHud{camel(stem)}")
    return (f"Touch{camel(stem)}_", f"Touch{camel(stem)}")


def lint_script(file, parts, text, uses, natives, contracts):
    """The rules of one script below interface/touch/ (SCRIPTS layering): its names, its calls, no game names, no
    UiModel outside the adapters, no writes into objects that are not its own."""
    problems = []
    code, strings = script_code(text)
    functions, globals_ = script_definitions(code)
    prefixes = script_prefixes(parts)
    layer = parts[0]
    for name in sorted(set(functions) | set(globals_)):
        own = name in prefixes or name.startswith(tuple(p for p in prefixes if p.endswith("_") or layer == "core"))
        if not own:
            problems.append(f"{file}: '{name}' does not start with {' or '.join(prefixes)}")
    if layer == "contracts" and not all(re.search(r"\bextern\s+" + SCRIPT_TYPE + r"\s+" + name + r"\b", code)
                                        for name in functions):
        problems.append(f"{file}: a contract declares extern functions only")
    if layer == "lineages":
        family = Path(parts[-1]).stem
        for name, arguments in functions.items():
            if name.startswith("TouchAdp") and contracts.get(family, {}).get(name) != arguments:
                problems.append(f"{file}: {name}/{arguments} is not declared so in contracts/{family}.c")
    for word in GAME_NAMES.findall(code + "\n" + "\n".join(strings)):
        problems.append(f"{file}: names a game ('{word}'); shared code and adapters are chosen by requirements")
    if layer in SHARED_LAYERS - {"core", "universal"} and re.search(r"\bUiScreens\b|\.model\b", code):
        problems.append(f"{file}: reads the model; only lineages/ and games/ read the game's widgets")
    if layer in SHARED_LAYERS:
        allowed = set(functions) | natives | SHARED_BUILTINS
        for family in uses:
            allowed |= set(contracts.get(family, {}))
        for match in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", code):
            name = match.group(1)
            if name in KEYWORDS or name in allowed or name.startswith("TouchLib_"):
                continue
            if re.match(SCRIPT_TYPE + r"$", name):
                continue
            problems.append(f"{file}: calls {name}; a shared layer calls natives, TouchLib_*, the contracts it uses "
                            "and the language's built-ins only")
    locals_ = {name for name, _ in declared(code)}
    code = re.sub(r"=\s*\{[^{}]*\}", "= 0", code)  # an object literal's fields are its own
    for match in re.finditer(r"(?:^|[;{}])\s*([A-Za-z_]\w*)\s*(?:[.\[][^;=]*)?=(?!=)", code):
        root = match.group(1)
        if root not in locals_ and not root.startswith("Touch"):
            problems.append(f"{file}: writes into {root}, which is not its own")
    for match in re.finditer(r"\b(?:DeleteAttribute|CopyAttributes)\s*\(\s*&?\s*([A-Za-z_]\w*)", code):
        if match.group(1) not in locals_ and not match.group(1).startswith("Touch"):
            problems.append(f"{file}: writes into {match.group(1)}, which is not its own")
    return problems, set(functions) | set(globals_)


def object_arguments(texts):
    """Calls of our functions and natives that pass an object (declared `object`) bare to an `aref` parameter: the call
    compiles, and the callee reads and writes another object than the one named. {file: text} -> problems."""
    codes = {file: script_code(text)[0] for file, text in texts.items()}
    params, globals_ = {}, set()
    for code in codes.values():
        top = top_level(code)
        for match in TOP_FUNCTION.finditer(top):
            params[match.group(1).lower()] = [re.match(r"\s*aref\b", part) is not None
                                              for part in match.group(2).split(",")]
        globals_ |= set(re.findall(r"\bobject\s+([A-Za-z_]\w*)", top))
    problems = []
    for file, code in codes.items():
        top = top_level(code)
        for function in TOP_FUNCTION.finditer(top):
            body_start = top.find("{", function.end())
            if body_start < 0 or top[function.end():body_start].strip():
                continue  # a declaration without a body
            depth, end = 0, body_start
            while True:
                depth += {"{": 1, "}": -1}.get(code[end], 0)
                if depth == 0:
                    break
                end += 1
            scope = code[function.start():end]
            objects = set(re.findall(r"\bobject\s+([A-Za-z_]\w*)", scope))
            others = {name for name, _ in declared(scope)} - objects
            named = (globals_ - others) | objects
            for match in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", scope):
                kinds = params.get(match.group(1).lower())
                if not kinds or match.start() == function.start(1) - function.start():
                    continue  # not ours, or the function's own name
                depth, i, start, arguments = 1, match.end(), match.end(), []
                while i < len(scope) and depth:
                    if scope[i] in "([":
                        depth += 1
                    elif scope[i] in ")]":
                        depth -= 1
                    if (scope[i] == "," and depth == 1) or depth == 0:
                        arguments.append(scope[start:i].strip())
                        start = i + 1
                    i += 1
                for k, argument in enumerate(arguments):
                    if k < len(kinds) and kinds[k] and argument in named:
                        line = code.count("\n", 0, function.start() + match.start()) + 1
                        problems.append(f"{file}:{line}: {match.group(1)} takes the object {argument} without '&' "
                                        "(it would read and write another object)")
    return problems


def check_scripts(capabilities, screens):
    """scripts.json: the segments the engine attaches to the game's program, in order (the engine reads their
    requirements, contracts and screens), and the rules of the scripts below interface/touch/. Every listed file
    exists; every script there is listed; the layers come in order and only core and lib are core; every contract used
    has its header and a provider before the user; adapters bind, screens name a capability and a pack screen."""
    listed = json.loads((HERE / "scripts.json").read_text(encoding="utf-8"))
    tags = {spec["tag"] for spec in screens}
    problems, provided, bound, names, hud_scenes = [], {}, {}, {}, set()
    files = [segment["file"] for segment in listed["segments"]]
    on_disk = {str(path.relative_to(PROGRAM)) for path in (PROGRAM / TOUCH).rglob("*.c")}
    problems += [f"scripts.json: {file} is not listed (or is dead)" for file in sorted(on_disk - set(files))]
    natives, contracts, rank = set(), {}, 0
    for path in sorted((PROGRAM / TOUCH / "core").glob("*.c")):
        natives |= set(re.findall(r"\bnative\s+" + SCRIPT_TYPE + r"\s+(Ui\w*)\s*\(", path.read_text("utf-8")))
    for path in sorted((PROGRAM / TOUCH / "contracts").glob("*.c")):
        contracts[path.stem] = script_definitions(script_code(path.read_text("utf-8"))[0])[0]
    for segment in listed["segments"]:
        file = segment["file"]
        where = f"scripts.json {file}"
        if not (PROGRAM / file).is_file():
            problems.append(f"{where}: no such file under PROGRAM/")
            continue
        layer, parts = script_layer(file)
        if LAYERS.index(layer) < rank:
            problems.append(f"{where}: {layer} comes before {LAYERS[rank]} (order: {', '.join(LAYERS)})")
        rank = max(rank, LAYERS.index(layer))
        if segment.get("core") and layer not in ("core", "lib", "universal"):
            problems.append(f"{where}: only core/, lib/ and universal/ are core")
        for contract in segment.get("provides", []):
            family = contract.removeprefix("adapter:")
            if layer != "lineages" or parts is None or Path(file).stem != family:
                problems.append(f"{where}: provides {contract}, which only lineages/<lineage>/{family}.c do")
            elif f"{TOUCH}contracts/{family}.c" not in files[:files.index(file)]:
                problems.append(f"{where}: provides {contract} before its contracts/{family}.c is listed")
            provided.setdefault(contract, file)
        uses = [contract.removeprefix("adapter:") for contract in segment.get("uses", [])]
        for contract in segment.get("uses", []):
            if contract not in provided:
                problems.append(f"{where}: uses {contract}, which no segment listed before it provides")
        for contract in segment.get("optional", []):
            family = contract.removeprefix("adapter:")
            if f"{TOUCH}contracts/{family}.c" not in files[:files.index(file)]:
                problems.append(f"{where}: optional {contract} before its contracts/{family}.c is listed")
        # A segment's bindings are of the contracts it provides, and of those it uses where it is a game set's segment
        # (the windows only that game has, read by the common adapter), a part that provides one contract and binds
        # the window of another it serves (a part each set replaces: the window's binding with the reader), or the
        # common bindings of windows a game's set binds otherwise (a segment of bindings only, which that set replaces).
        replaced = any(other.get("replaces") == file for other in listed["segments"])
        binds_uses = segment.get("set") or segment.get("provides") or replaced
        binders = segment.get("provides", []) + (segment.get("uses", []) if binds_uses else [])
        for binding in segment.get("binds", []):
            if not binders:
                problems.append(f"{where}: binds {binding['capability']} but provides no contract (nor uses one in a "
                                "game's set)")
            if binding["capability"] not in capabilities:
                problems.append(f"{where}: capability '{binding['capability']}' is not in capabilities.json")
            bound.setdefault(binding["capability"], set()).update(binders)
        for screen in segment.get("screens", []):
            if screen["capability"] not in capabilities:
                problems.append(f"{where}: capability '{screen['capability']}' is not in capabilities.json")
            if layer == "hud":
                # A HUD scene draws a gameplay mode's layout scene (hud-layout.json), no game interface.
                if not screen["capability"].startswith("hud_") or screen != {
                        "capability": screen["capability"], "component": "hud", "interface": "hud", "nodes": []}:
                    problems.append(f"{where}: a HUD scene is {{capability: hud_<scene>, component: hud, "
                                    "interface: hud, nodes: []}")
                hud_scenes.add(screen["capability"])
                continue
            if screen["component"] not in tags:
                problems.append(f"{where}: no pack screen <{screen['component']}>")
            if layer == "universal":
                if screen.get("interface") not in UNIVERSAL_INTERFACES or screen.get("nodes") != []:
                    problems.append(f"{where}: a universal screen is of interface {' or '.join(sorted(UNIVERSAL_INTERFACES))} "
                                    "with no nodes")
                continue
            if "interface" in screen and layer != "games":
                problems.append(f"{where}: only a game's own screen binds its interface itself; others use an adapter")
            if "interface" not in screen and not bound.get(screen["capability"], set()) & set(segment.get("uses", [])):
                problems.append(f"{where}: screen {screen['capability']} has no binding by a contract it uses")
        if parts is not None:
            found, defined = lint_script(file, parts, (PROGRAM / file).read_text("utf-8"), uses, natives, contracts)
            problems += found
            for name in defined:
                key = name.lower()
                if key in names and not (name.startswith("TouchAdp") and layer == "lineages") and \
                        not (layer == "contracts" or names[key].startswith(f"{TOUCH}contracts/")):
                    problems.append(f"{where}: '{name}' is defined in {names[key]} too")
                names.setdefault(key, file)
    # Every HUD scene the engine draws by gameplay mode has its script: without one those modes have only the
    # game-menu button.
    problems += [f"capabilities.json: the HUD scene {ident} has no script in scripts.json"
                 for ident in sorted(capabilities) if ident.startswith("hud_") and ident not in hud_scenes]
    problems += object_arguments({file: (PROGRAM / file).read_text("utf-8") for file in files
                                  if file.startswith(TOUCH) and (PROGRAM / file).is_file()})
    if problems:
        raise DesignError("\n".join(problems))


# ------------------------------------------------------------------------ HUD layout


def hud_length(value, where):
    """A length of a HUD element (a size, or an edge of a stretched axis): dp, or '<n>%' of the safe area."""
    if isinstance(value, str):
        if not re.fullmatch(r"\d+(\.\d+)?%", value):
            raise DesignError(f"{where} must be a number of dp or '<n>%', got {value!r}")
        return value
    return f"{value:g}dp"


def hud_rcss(element, where):
    """The position style of one HUD element inside the safe area of c-scene."""
    h, _, v = element.get("anchor", "").partition("-")
    if h not in ("left", "right", "center", "stretch") or v not in ("top", "bottom", "center", "stretch"):
        raise DesignError(f"{where}: anchor must be <left|right|center|stretch>-<top|bottom|center|stretch>, got {element.get('anchor')!r}")
    parts = ["position: absolute;"]
    shifts = []
    for side, axis, size, shift in ((h, ("left", "right"), "width", "X"), (v, ("top", "bottom"), "height", "Y")):
        if side == "stretch":  # both edges: the box grows and shrinks with the screen
            if axis[0] not in element or axis[1] not in element or size in element:
                raise DesignError(f"{where}: a stretched axis needs '{axis[0]}' and '{axis[1]}' and no '{size}'")
            parts.append(f"{axis[0]}: {hud_length(element[axis[0]], f'{where}: {axis[0]}')}; {axis[1]}: {hud_length(element[axis[1]], f'{where}: {axis[1]}')};")
        elif side == "center":
            offset = element.get(shift.lower(), 0)
            parts.append(f"{axis[0]}: 50%;")
            if size in element:  # a fixed box is centred exactly; otherwise by its own size
                parts.append(f"margin-{axis[0]}: {offset - element[size] / 2:g}dp;")
            else:
                shifts.append(f"translate{shift}(-50%)")
                if offset:
                    parts.append(f"margin-{axis[0]}: {offset:g}dp;")
        else:
            if side not in element:
                raise DesignError(f"{where}: anchor {element['anchor']} needs the offset '{side}'")
            parts.append(f"{side}: {element[side]:g}dp;")
    for size, css in (("width", "width"), ("height", "height"), ("maxWidth", "max-width"), ("maxHeight", "max-height")):
        if size in element:
            parts.append(f"{css}: {hud_length(element[size], f'{where}: {size}')};")
    if shifts:
        parts.append(f"transform: {' '.join(shifts)};")
    return " ".join(parts)


def hud_mirrored(element, notice_spec):
    """The element for «Под левую руку» (the layout mirrored left to right): the anchor's side and the
    left/right offsets swap, a centred offset changes sign; and the props that name a side follow
    (MIRROR_PROPS): a plate's alignment, a self-placed notice's side margins, a floating stick's rest point.
    Returns (element with the mirrored placement, the props that change)."""
    mirrored = dict(element)
    h, _, v = element.get("anchor", "").partition("-")
    if h in ("left", "right"):
        mirrored["anchor"] = ("right" if h == "left" else "left") + "-" + v
    for side in ("left", "right"):
        mirrored.pop(side, None)
    if "left" in element:
        mirrored["right"] = element["left"]
    if "right" in element:
        mirrored["left"] = element["right"]
    if h == "center" and element.get("x"):
        mirrored["x"] = -element["x"]
    props = element.get("props", {})
    changed = {}
    component = element["component"]
    if component == "c-hud-plate":
        align = props.get("align", "left")
        if align in ("left", "right"):
            changed["align"] = "right" if align == "left" else "left"
    if component == "c-notice" and props.get("place") == "hud":
        left, right = notice_spec["safe"][props.get("scene", "land")]
        changed["safeLeft"], changed["safeRight"] = props.get("safeRight", right), props.get("safeLeft", left)
    if component == "c-stick" and props.get("floating"):
        changed["mirrored"] = True  # its rest point counts from the zone's right edge
    return mirrored, changed


# Screens the HUD overlap check lays every scene out on (dp): the narrowest phone we support,
# a tall flagship phone (3200x1440 at 3.75), the design reference and a tablet.
HUD_CHECK_SCREENS = ((640, 360), (780, 360), (853, 384), (915, 412), (1280, 800))


def hud_rect(element, width, height, where, notice_spec=None):
    """The box (x0, y0, x1, y1) in dp that an element can take at its biggest on a width × height
    safe area: its own box, the declared `extent` of a box sized by its content, and a party list
    (`party`: max items, item size, gaps) wrapped as the plate wraps it."""
    def length(value, full):
        return float(value[:-1]) * full / 100 if isinstance(value, str) else float(value)

    extent = element.get("extent", {})
    if element["component"] == "c-notice" and element.get("props", {}).get("place") == "hud":
        # self-placed: the notice spec's offset and side margins of its scene
        scene = element["props"].get("scene", "land")
        left, right = notice_spec["safe"][scene]
        if "height" not in extent:
            raise DesignError(f"{where}: a placed notice needs extent.height for the overlap check")
        # under a top-centre plate the lines start lower (props.offset, as C-Notice's template)
        top = element["props"].get("offset", notice_spec["offsetHud"])
        return (left, top, width - right, top + extent["height"])
    h, _, v = element["anchor"].partition("-")

    def axis(side, size, start, end, full, cap):
        if side == "stretch":
            lo = length(element[start], full)
            return lo, full - length(element[end], full)
        span = element.get(size, extent.get(size))
        if span is None:
            raise DesignError(f"{where}: no {size} (nor extent.{size}) for the overlap check")
        span = length(span, full)
        if cap in element:
            span = min(span, length(element[cap], full))
        if side == "center":
            centre = full / 2 + element.get("x" if size == "width" else "y", 0)
            return centre - span / 2, centre + span / 2
        if side == start:
            lo = length(element[start], full)
            return lo, lo + span
        hi = full - length(element[end], full)
        return hi - span, hi

    x0, x1 = axis(h, "width", "left", "right", width, "maxWidth")
    y0, y1 = axis(v, "height", "top", "bottom", height, "maxHeight")
    party = element.get("party")
    if party:
        # a column wraps into further columns below the plate's height (a row into further rows)
        count, (item_w, item_h), (gap_w, gap_h) = party["max"], party["item"], party["gap"]
        if element.get("props", {}).get("direction", "column") == "column":
            per = max(1, int((y1 - y0 + gap_h) // (item_h + gap_h)))
            lines = -(-count // per)
            x1 = x0 + lines * item_w + (lines - 1) * gap_w
            y1 = y0 + min(count, per) * (item_h + gap_h) - gap_h
        else:
            inset = element.get("props", {}).get("pad", 0) + 2  # c-hud-plate's own side padding
            x0, x1 = x0 + inset, x1 - inset
            per = max(1, int((x1 - x0 + gap_w) // (item_w + gap_w)))
            lines = -(-count // per)
            y1 = y0 + lines * item_h + (lines - 1) * gap_h
            x1 = x0 + min(count, per) * (item_w + gap_w) - gap_w
    return (x0, y0, x1, y1)


def floating_rest(element, zone, rest_specs):
    """The box a floating stick (props.floating) shows at rest in its zone: restLeft / restBottom
    from the zone's bottom left corner, `size` wide, as high (the helm: its capsule's height)."""
    props = element["props"]
    size = props["size"]
    height = rest_specs["c-stick"]["helmHeight"] if props.get("kind") == "helm" else size
    x0, y1 = zone[0] + props.get("restLeft", 0), zone[3] - props.get("restBottom", 0)
    return (x0, y1 - height, x0 + size, y1)


def hud_rest_specs(tokens):
    """The component constants floating_rest measures a stick at rest by."""
    return {"c-stick": json.loads(substitute((HERE / "components/stick/spec.json").read_text(encoding="utf-8"), tokens, "rcss",
                                             "components/stick/spec.json"))["constants"]}


def check_hud_overlap(layout, notice_spec, rest_specs):
    """The overlaps of HUD elements on the screens of HUD_CHECK_SCREENS, as text; the rules are in
    README.md, "HUD layout and the safe area"."""
    areas = {name: area for name, area in layout.get("areas", {}).items() if not name.startswith("$")}
    found = []
    for width, height in HUD_CHECK_SCREENS:
        for name, scene in layout["scenes"].items():
            boxes = []
            for element in scene["elements"]:
                if element.get("overlay"):
                    continue
                where = f"hud-layout.json: {name}/{element.get('id')}"
                placed = dict(element)
                if "area" in element:
                    area = areas[element["area"]]
                    for side in area["anchor"].split("-"):
                        placed[side] = area[side] + element[side]
                boxes.append((element, hud_rect(placed, width, height, where, notice_spec)))
            # a band that follows a list begins right of its last column; under its minimum width
            # it drops under the top row (sea.cpp FollowFleet, notice spec "band")
            # (under a status it keeps clear of the buttons there too)
            rects = {e["id"]: r for e, r in boxes}
            under_status = {}
            for k, (element, r) in enumerate(boxes):
                after = rects[element["follows"]][2] + 8 if element.get("follows") in rects else 0
                r = (max(r[0], after), r[1], r[2], r[3])
                band = notice_spec.get("band", {}).get(element.get("props", {}).get("scene", "")) if element["component"] == "c-notice" else None
                if band and r[2] - r[0] < band["min"]:
                    drop = band["dropped"]
                    r = (max(drop["left"], after), drop["top"], width - drop["right"], drop["top"] + r[3] - r[1])
                    under_status[element["id"]] = width - drop["underStatus"]
                boxes[k] = (element, r)
            def meet(p, q):
                return p[0] < q[2] and q[0] < p[2] and p[1] < q[3] and q[1] < p[3]

            # the event lines start 8 dp under a shown top status (script_scene.cpp StatusClear): where they would
            # meet one, they are checked in that lower place too
            def lines(e):
                return e["component"] == "c-notice" and e.get("props", {}).get("place") == "hud"

            statuses = [(e, r) for e, r in boxes if e.get("toastsBelow")]
            for a, ra in boxes:
                if not lines(a):
                    continue
                for s, rs in statuses:
                    if not meet(ra, rs):
                        continue
                    pushed = (ra[0], rs[3] + 8, under_status.get(a["id"], ra[2]), rs[3] + 8 + ra[3] - ra[1])
                    for b, rb in boxes:
                        if b["id"] in s.get("replaces", []) or s["id"] in b.get("replaces", []):
                            continue  # never shown beside the status
                        if a["id"] in b.get("under", []) or (b.get("props", {}).get("floating") and not b.get("clear")):
                            continue  # the lines come and go over a resting stick, as below
                        if b is not a and not b.get("toastsBelow") and meet(pushed, rb):
                            found.append(f"{width}x{height} {name}: {a['id']} under {s['id']} overlaps {b['id']}")

            ids = [e["id"] for e, _ in boxes]
            for i, (a, ra) in enumerate(boxes):
                floating = a.get("props", {}).get("floating")
                if floating:
                    rest = floating_rest(a, ra, rest_specs)
                    if rest[0] < ra[0] or rest[1] < ra[1] or rest[2] > ra[2] or rest[3] > ra[3]:
                        found.append(f"{width}x{height} {name}: the {a['id']} control at rest leaves its zone")
                for over in a.get("under", []):
                    if over not in ids[i + 1:]:
                        found.append(f"{width}x{height} {name}: {a['id']} lies under {over}, which is not listed after it")
                zone = floating and not a.get("clear")
                for b, rb in boxes[i + 1:]:
                    if b["id"] in a.get("replaces", []) or a["id"] in b.get("replaces", []):
                        continue
                    if (lines(a) and b.get("toastsBelow")) or (lines(b) and a.get("toastsBelow")):
                        continue  # the lines move under the status (above)
                    if zone and a["id"] in b.get("offWith", []):
                        rb = floating_rest(b, rb, rest_specs)  # its zone is off while this one is shown
                    if zone or b["id"] in a.get("under", []):
                        # event lines come and go over a resting (dimmed) stick; controls and plates stay
                        if b["component"] != "c-notice" and meet(floating_rest(a, ra, rest_specs), rb):
                            found.append(f"{width}x{height} {name}: the {a['id']} control at rest overlaps {b['id']}")
                    elif meet(ra, rb):
                        found.append(f"{width}x{height} {name}: {a['id']} overlaps {b['id']}")
    return found


def build_hud(tokens):
    """hud-layout.json for the pack (with the ready `rcss` of every element) and one
    generated gallery page per scene, laid out from the same data."""
    layout = json.loads(substitute((HERE / "hud-layout.json").read_text(encoding="utf-8"), tokens, "rcss", "hud-layout.json"))
    notice = json.loads(substitute((HERE / "components/notice/spec.json").read_text(encoding="utf-8"), tokens, "rcss", "components/notice/spec.json"))
    overlaps = check_hud_overlap(layout, notice["constants"], hud_rest_specs(tokens))
    if overlaps:
        raise DesignError("HUD elements overlap (hud-layout.json; with every party list at its maximum):\n  " + "\n  ".join(overlaps))
    pages = {}

    def tag(element, style):
        props = dict(element.get("props", {}), **element.get("sample", {}))
        attrs = f' id="{element["id"]}"' if "id" in element else ""
        if props:
            attrs += " props='" + json.dumps(props, ensure_ascii=False).replace("'", "&#39;") + "'"
        if "behavior" in element:
            attrs += f' data-behavior="{element["behavior"]}"'
        for key, value in element.get("data", {}).items():
            attrs += f' data-{key}="{value}"'
        if style:
            attrs += f' style="{style}"'
        inner = "".join(tag(child, "width: 100%;") for child in element.get("children", []))
        return f'<{element["component"]}{attrs}>{inner}</{element["component"]}>'

    areas = {name: area for name, area in layout.get("areas", {}).items() if not name.startswith("$")}

    def placed(element, where):
        """An element in a shared area: its offsets are from the area's corner, and the area's
        own offsets (one source for every scene that uses it) are added."""
        if "area" not in element:
            return element
        area = areas.get(element["area"])
        if area is None:
            raise DesignError(f"{where}: unknown area {element['area']!r}")
        if element.get("anchor") != area.get("anchor") or any(side in area["anchor"] for side in ("stretch", "center")):
            raise DesignError(f"{where}: an element of area {element['area']!r} takes its anchor {area.get('anchor')!r} (left|right-top|bottom)")
        result = dict(element)
        for side in area["anchor"].split("-"):
            if side not in element:
                raise DesignError(f"{where}: anchor {element['anchor']} needs the offset '{side}'")
            result[side] = area[side] + element[side]
        # Inside the area: the scenes that share it fill the same place.
        h, _, v = area["anchor"].partition("-")
        for side, size in ((h, "width"), (v, "height")):
            if not isinstance(element.get(size), (int, float)) or element[side] < 0 or element[side] + element[size] > area[size]:
                raise DesignError(f"{where}: does not lie inside area {element['area']!r} ({size} {area[size]})")
        return result

    for name, scene in layout["scenes"].items():
        lines, mirrored_lines = [], []
        for element in scene["elements"]:
            where = f"hud-layout.json: {name}/{element.get('id')}"
            selfplaced = element["component"] == "c-notice" and element.get("props", {}).get("place") == "hud"
            mirror, mirror_props = hud_mirrored(placed(element, where), notice["constants"])
            element["rcss"] = "" if selfplaced else hud_rcss(placed(element, where), where)
            # «Под левую руку»: the runtime takes these instead (UI host, Host::SetDisplayOptions)
            element["rcssMirrored"] = "" if selfplaced else hud_rcss(mirror, where + " (mirrored)")
            element["propsMirrored"] = mirror_props
            # A top status the toasts must not cover (the cabin captain, the boarding bars): while it is
            # shown, the host's toast stack starts below it (toastClear: its bottom from the safe top, dp).
            for key in ("clear", "under", "offWith"):
                element.pop(key, None)  # the overlap check's alone
            if element.pop("toastsBelow", False):
                height = element.get("height", element.get("extent", {}).get("height"))
                if not element.get("anchor", "").endswith("-top") or not isinstance(element.get("top"), (int, float)) or not isinstance(height, (int, float)):
                    raise DesignError(f"{where}: toastsBelow needs a top anchor, a numeric top and a height (or extent height)")
                element["toastClear"] = element["top"] + height
            if element.get("gallery", True):
                lines.append("  " + tag(element, element["rcss"]))
                mirrored_lines.append("  " + tag(dict(element, props=dict(element.get("props", {}), **mirror_props)), element["rcssMirrored"]))
        for suffix, body in (("", lines), ("-mirrored", mirrored_lines)):
            pages[f"gallery/hud-{name}{suffix}.rml"] = (
                "<rml>\n<head>\n"
                f"<title>HUD: {name}{' (left-handed)' if suffix else ''}</title>\n"
                '<link type="text/rcss" href="../kit.rcss"/>\n'
                "</head>\n<body>\n"
                f"<!-- Generated by build.py from hud-layout.json (scene {name}). -->\n"
                f'<c-scene kind="{scene.get("backdrop", "land")}">\n' + "\n".join(body) + "\n</c-scene>\n</body>\n</rml>\n")
    return json.dumps(layout, ensure_ascii=False, indent=1), pages


# ---------------------------------------------------------------------------- pack


def build_pack(tokens, components, icon_pack, strings, only=None):
    files = {}
    for language, table in strings.items():
        files[f"strings/{language}.json"] = json.dumps(table, ensure_ascii=False, indent=1, sort_keys=True)
    styles = [plates.sprite_sheet(load_bake_specs()["plates.png"]),
              substitute((HERE / "base.rcss").read_text(encoding="utf-8"), tokens, "rcss", "base.rcss")]
    entries = []
    for spec in components:
        if spec["_style"]:
            styles.append(f"/* ---- {spec['tag']} ---- */\n{spec['_style']}")
        entries.append({key: value for key, value in spec.items() if not key.startswith("_") and key != "doc"})
        for prop in entries[-1]["props"].values():
            prop.pop("doc", None)
    files["kit.rcss"] = "\n".join(styles)
    files["components.json"] = json.dumps({"components": entries}, ensure_ascii=False, indent=1)
    files["scripts.json"] = (HERE / "scripts.json").read_text(encoding="utf-8")
    files["hud-layout.json"], hud_pages = build_hud(tokens)
    for document in ("overlay.rml", "screen.rml", "hud.rml"):
        files[document] = substitute((HERE / document).read_text(encoding="utf-8"), tokens, "rcss", document)
    documents = []
    for source in sorted((HERE / "gallery").glob("*.rml")):
        if only and source.stem not in only:
            continue
        files[f"gallery/{source.name}"] = substitute(source.read_text(encoding="utf-8"), tokens, "rcss", f"gallery/{source.name}")
        documents.append(f"gallery/{source.name}")
    if not only:
        files.update(hud_pages)
        documents += sorted(hud_pages)
    fonts = list(dict.fromkeys(file for role in font_roles(tokens["font"]) for file in tokens["font"][f"{role}Files"]))
    # The fonts the screens and the HUD draw, made ahead by the runtime (engine src/libs/ui/src/prewarm.h,
    # Host::Prewarm): written and checked by the engine's storm_ui_pack_check --prewarm over the recorded models.
    prewarm = None
    if not only:
        text = (HERE / "prewarm.json").read_text(encoding="utf-8")
        listed = json.loads(text)
        if not isinstance(listed, dict) or not isinstance(listed.get("layoutWidth"), (int, float)) or \
                not isinstance(listed.get("fonts"), list) or set(listed) != {"layoutWidth", "fonts"}:
            raise DesignError("prewarm.json: expected {layoutWidth, fonts: [font uses]}")
        files["prewarm.json"] = text
        prewarm = "prewarm.json"
    signs = load_signs()
    files["signs.json"] = json.dumps({"face": f"fonts/{SIGNS_FACE}", "sheet": f"fonts/{SIGNS_SHEET}",
                                      "first": signs["first"], "icons": signs["icons"]}, indent=1)
    pictures = [folder for folder, shipped in (("textures", not only or {"screen", "header", "panel", "card", "dialog"} & only), ("images", not only))
                if shipped]  # as main() copies them
    shipped = [f"{folder}/{path.name}" for folder in pictures
               for path in sorted((HERE / folder).iterdir()) if path.suffix in (".png", ".jpg")]
    files["pack.json"] = json.dumps({
        "fonts": [f"fonts/{name}" for name in fonts],
        "components": "components.json",
        "icons": "icon-atlas/atlas.json",
        # Decoded when the pack loads, not when first drawn; the front page's picture, which the game never shows, when drawn.
        "images": [path for path in shipped if path not in ON_DRAW],
        "imagesOnDraw": [path for path in shipped if path in ON_DRAW],
        "scripts": "scripts.json",
        "signs": "signs.json",
        "overlay": "overlay.rml",
        "screen": "screen.rml",
        "hud": "hud.rml",
        "strings": {language: f"strings/{language}.json" for language in sorted(strings)},
        "hudLayout": "hud-layout.json",
        "gallery": documents,
        "settings": tokens["time"],
        **({"prewarm": prewarm} if prewarm else {}),
    }, ensure_ascii=False, indent=1)
    return files, fonts


def add_themes(pack, themed, folders):
    """Puts into the pack what each theme changes: {theme: its whole pack} -> themes/<theme>/<path> and pack.json `themes`
    ({theme: [paths]}; its textures are copied by main). The gallery is drawn in the base look only."""
    listed = {}
    for theme, files in themed.items():
        changed = {path: text for path, text in files.items()
                   if text != pack[path] and not path.startswith("gallery/")}
        pack.update({f"themes/{theme}/{path}": text for path, text in changed.items()})
        textures, _ = folders.get(f"themes/{theme}/textures", ({}, None))
        listed[theme] = sorted(changed) + [f"textures/{name}" for name in sorted(textures)]
    index = json.loads(pack["pack.json"])
    index["themes"] = listed
    pack["pack.json"] = json.dumps(index, ensure_ascii=False, indent=1)


def write_tree(root, files):
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="validate the sources without writing the pack")
    parser.add_argument("--pack", type=Path, default=DEFAULT_PACK, help="where to write the runtime UI pack")
    parser.add_argument("--engine-root", type=Path, default=REPO.parent / "engine", metavar="DIR",
                        help="engine tree whose screens are checked for undefined UI string keys (default: engine/)")
    parser.add_argument("--no-engine-check", action="store_true",
                        help="do not check the engine's UI string keys")
    parser.add_argument("--only", metavar="NAMES", help="comma-separated component folders: build a partial pack with just these "
                        "(and their gallery pages); for work on one component")
    parser.add_argument("--game", type=Path, action="append", default=[], metavar="DIR",
                        help="an installed game (repeatable): no name the interface scripts declare is a function, "
                        "global or define of any of its script files")
    parser.add_argument("--script-header", type=Path, metavar="FILE", help="only write the capability header of the "
                        "interface scripts to FILE")
    args = parser.parse_args()
    if args.script_header:
        try:
            text = capability_header(load_capabilities())
        except (DesignError, json.JSONDecodeError) as error:
            print(f"design build failed: {error}", file=sys.stderr)
            return 1
        args.script_header.parent.mkdir(parents=True, exist_ok=True)
        args.script_header.write_text(text, encoding="utf-8")
        return 0
    try:
        tokens = load_tokens()
        check_colour_literals()
        themes = load_themes(tokens)
        check_baked_textures(tokens, themes)
        check_images()
        only = set(args.only.split(",")) | {"icon"} if args.only else None
        components = load_components(tokens, only)
        icon_pack = build_icons()
        screens = [] if only else load_components(tokens, root="screens")
        resolve_shapes(components + screens, tokens)
        if not only:
            check_scripts(load_capabilities(), screens)
            check_script_names(args.game)
        baked = load_icon_atlas(icon_pack, args.engine_root)
        check_signs()
        if not only:
            # Against the atlas: an icon a template names but the atlas lacks fails here, not as a blank on a screen.
            check_references(components + screens, {ident[2:] if ident.startswith("i-") else ident for ident in baked})
        if not only:
            check_unused_icons([ident for ident in icon_pack["symbols"] if not ident.endswith("-acc")],
                               args.engine_root, not args.no_engine_check)
        strings = load_strings(args.engine_root, not args.no_engine_check)
        check_hud_contract(args.engine_root, not args.no_engine_check)
        pack, fonts = build_pack(tokens, components + screens, icon_pack, strings, only)
        if not only:
            themed = {}
            for theme, its in themes.items():
                parts = load_components(its) + load_components(its, root="screens")
                resolve_shapes(parts, its)
                themed[theme], its_fonts = build_pack(its, parts, icon_pack, strings)
                themed[theme]["prewarm.json"] = theme_prewarm(themed[theme]["prewarm.json"], tokens["font"], its["font"])
                fonts += [font for font in its_fonts if font not in fonts]
            add_themes(pack, themed, baked_folders(tokens, themes))
    except (DesignError, json.JSONDecodeError, KeyError) as error:
        print(f"design build failed: {error}", file=sys.stderr)
        return 1
    if args.check:
        return 0
    if args.pack.exists():
        shutil.rmtree(args.pack)
    write_tree(args.pack, pack)
    (args.pack / "fonts").mkdir(parents=True, exist_ok=True)
    for name in [*fonts, SIGNS_FACE, SIGNS_SHEET]:
        shutil.copyfile(HERE / "fonts" / name, args.pack / "fonts" / name)
    if not only or {"screen", "header", "panel", "card", "dialog"} & only:
        shutil.copytree(HERE / "textures", args.pack / "textures", ignore=shutil.ignore_patterns("baked.json"))
    if not only:
        shutil.copytree(HERE / "images", args.pack / "images")
        shutil.copytree(HERE / "themes", args.pack / "themes", ignore=shutil.ignore_patterns("baked.json"), dirs_exist_ok=True)
    shutil.copytree(HERE / "icon-atlas", args.pack / "icon-atlas")
    print(f"pack: {len(pack)} files, {len(components)} components, {len(baked)} icons -> {args.pack}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
