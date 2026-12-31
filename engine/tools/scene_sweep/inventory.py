"""Scene inventory of a game directory, derived from its scripts.

Locations come from the init functions that PROGRAM/locations/locations_init.c
calls, islands from PROGRAM/islands/islands_init.c, so mods and new content are
picked up without editing this tool. scene_sweep.c reports the size of the
game's own tables after a new game and run.py fails the sweep when the two
disagree.
"""

from dataclasses import dataclass, field
import functools
import hashlib
from pathlib import Path
import re

# A definition in the games' scripts, which start each at the first column: "ref Name(", "void Name (".
FUNCTION = re.compile(r'(?:[A-Za-z_]\w*[ \t]+[&*]?)+?([A-Za-z_]\w*)[ \t]*\(')

LAND_KINDS = ('loc', 'night', 'combat', 'surface', 'saveload')
# Kinds that are entered from land (see SceneSweep_StartSea in scene_sweep.c).
SEA_KINDS = ('sea', 'battle', 'boarding', 'map', 'storm')
BOOT_SCENES = ('menu:main', 'newgame:intro')
# run.py --save: the main menu, then the save loaded from it instead of a new game.
SAVE_BOOT_SCENES = ('menu:main', 'save:boot')


def boot_scenes(save):
    return SAVE_BOOT_SCENES if save else BOOT_SCENES


@dataclass
class Scene:
    id: str  # "kind:name", the line passed to scene_sweep.c
    category: str
    fingerprint: str = ''  # changes when the scene's definition or model files change
    source: str = ''  # script file that defines it
    # on_demand: only an --only pattern that matches the id selects it (not a category, not a whole sweep)
    attributes: dict = field(default_factory=dict)

    @property
    def kind(self):
        return self.id.split(':', 1)[0]


def read_script(path):
    data = path.read_bytes()
    try:
        return data.decode('utf-8')
    except UnicodeDecodeError:
        return data.decode('cp1251')


@functools.cache
def find_case_insensitive(root, relative):
    """Resolves a script path the way the engine does: backslashes, any letter case."""
    current = root
    for part in re.split(r'[\\/]+', relative.strip('\\/')):
        if not current.is_dir():
            return None
        match = next((entry for entry in current.iterdir() if entry.name.lower() == part.lower()), None)
        if match is None:
            return None
        current = match
    return current


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', lambda match: '\n' * match.group().count('\n'), text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def table_blocks(text, table=None):
    """Yields (id, block text) for each entry a script defines with `<object>.id = ...;`.

    The object is `table[n]` when `table` is given, otherwise anything (init
    functions also fill locations through a reference). The id is a string literal
    or a variable that was last assigned one (`sLocID = "..."; rLoc.id = sLocID;`).
    """
    target = rf'{table}\[\w+\]' if table else r'[A-Za-z_]\w*(?:\[\w+\])?'
    starts = []
    for match in re.finditer(rf'(?<![.\w]){target}\.id\s*=\s*(?:"([^"]*)"|([A-Za-z_]\w*))\s*;', text, flags=re.I):
        name = match.group(1)
        if name is None:
            assigned = re.findall(rf'\b{match.group(2)}\s*=\s*"([^"]*)"\s*;', text[: match.start()])
            if not assigned:
                raise SystemExit(f'cannot resolve the id assigned by `{match.group().strip()}`')
            name = assigned[-1]
        starts.append((match.start(), name))
    for index, (start, name) in enumerate(starts):
        end = starts[index + 1][0] if index + 1 < len(starts) else len(text)
        yield name, text[start:end]


def attribute(block, name):
    match = re.search(rf'\.{re.escape(name)}\s*=\s*"([^"]*)"\s*;', block, flags=re.I)
    return match.group(1) if match else ''


@functools.cache
def directory_fingerprint(path):
    if path is None or not path.is_dir():
        return 'missing'
    digest = hashlib.sha1()
    for entry in sorted(path.iterdir()):
        if entry.is_file():
            status = entry.stat()
            digest.update(f'{entry.name}:{status.st_size}:{status.st_mtime_ns};'.encode())
    return digest.hexdigest()


def fingerprint(game, block, models):
    digest = hashlib.sha1(block.encode())
    if models:
        digest.update(directory_fingerprint(find_case_insensitive(game, 'RESOURCE/MODELS/' + models)).encode())
    return digest.hexdigest()


def program_directory(game):
    """The game's script folder (PROGRAM or Program)."""
    program = find_case_insensitive(game, 'PROGRAM')
    if program is None:
        raise SystemExit(f'{game} has no PROGRAM folder: not a game directory')
    return program


@functools.cache
def script_function(game, script, line):
    """The function of the game's script that holds this line (the last definition at the start of a line up to it),
    or None: the script's path is the one the engine reports, relative to the scripts' folder."""
    path = find_case_insensitive(program_directory(game), script.replace('\\', '/'))
    if path is None:
        return None
    definitions = [match for text in read_script(path).split('\n')[:line] if (match := FUNCTION.match(text))]
    return definitions[-1][1] if definitions else None


def defines(scripts, kind, name):
    return re.search(rf'^\s*{kind}\s+{name}\s*\(', scripts, flags=re.M) is not None


def game_calls(game):
    """The sweep's files for the calls that differ between games, chosen by what the game's scripts define:
    the main menu (commands by name or interface nodes), the weather (named per hour, or made from the hour) and the
    save's describer (by label, or by label and kind of save)."""
    program = program_directory(game)

    menu_script = find_case_insensitive(program, 'interface/mainmenu.c')
    interface_script = find_case_insensitive(program, 'interface/interface.c')
    interface_all = strip_comments(read_script(interface_script)) if interface_script else ''
    interface = strip_comments(read_script(menu_script)) if menu_script else ''
    folder = find_case_insensitive(program, 'weather')
    weather = ''.join(strip_comments(read_script(path)) for path in sorted(folder.glob('*.c'))) if folder else ''
    if defines(interface, 'void', 'ProcCommand'):
        menu = 'menu_by_command.c'
    elif defines(interface, 'void', 'ProcessCommandExecute') and '"NEW_GAME"' in interface:
        menu = 'menu_by_node.c'
    else:
        raise SystemExit(f'{game}: interface/mainmenu.c has no main menu command handler the sweep knows (ProcCommand, ProcessCommandExecute)')
    if re.search(r'^\s*string\s+GetSaveDataString\s*\(\s*string\s+\w+\s*,\s*string\s+\w+\s*\)', interface_all, flags=re.M):
        save = 'save_by_kind.c'
    elif defines(interface_all, 'string', 'GetSaveDataString'):
        save = 'save_by_label.c'
    else:
        raise SystemExit(f'{game}: interface/interface.c defines no GetSaveDataString the sweep knows')
    if defines(weather, 'void', 'SetNextWeather'):
        hours = 'weather_by_name.c'
    elif defines(weather, 'bool', 'Whr_IsStorm'):
        hours = 'weather_by_hour.c'
    else:
        raise SystemExit(f'{game}: the weather scripts define neither SetNextWeather nor Whr_IsStorm')
    return [menu, hours, save]


def locations(game):
    program = program_directory(game)
    init = find_case_insensitive(program, 'locations/locations_init.c')
    if init is None:
        raise SystemExit(f'{program}/locations/locations_init.c not found: not a game directory')
    called = {name.lower() for name in re.findall(r'=\s*(LocationInit\w+)\s*\(', strip_comments(read_script(init)))}
    scenes = {}
    for path in sorted(init.parent.rglob('*.c')):
        text = strip_comments(read_script(path))
        for match in re.finditer(r'\bint\s+(LocationInit\w+)\s*\(', text):
            if match.group(1).lower() not in called:
                continue
            called.discard(match.group(1).lower())
            # The function runs to the next top-level definition or the end of the file.
            following = re.search(r'^\w[\w\s]*\([^;{]*\)\s*\{', text[match.end() :], flags=re.M)
            body = text[match.start() : match.end() + following.start() if following else len(text)]
            for name, block in table_blocks(body):
                if not name or name.upper() == 'NONE' or f'loc:{name}' in scenes:
                    continue
                # A location without a models folder is no place to enter: the main menu's stand-in (shown by
                # messages, never loaded), the template the fort's boarding fills with a town. Entered as it is, the
                # load fails. (Every location gets light groups under "models" from locations_init.c: not a sign.)
                models = attribute(block, 'filespath.models')
                if not models:
                    continue
                kind = attribute(block, 'type').lower() or 'untyped'
                scenes[f'loc:{name}'] = Scene(
                    f'loc:{name}',
                    kind,
                    fingerprint(game, block, models),
                    str(path.relative_to(game)),
                    {
                        'island': attribute(block, 'islandId'),
                        'models': models,
                        'sea': attribute(block, 'environment.sea').lower() != 'false',
                    },
                )
    if called:
        raise SystemExit(
            'location init functions called by locations_init.c but not found: ' + ', '.join(sorted(called))
        )
    return list(scenes.values())


def islands(game):
    program = program_directory(game)
    path = find_case_insensitive(program, 'islands/islands_init.c')
    if path is None:
        raise SystemExit(f'{program}/islands/islands_init.c not found: not a game directory')
    result = []
    for name, block in table_blocks(strip_comments(read_script(path)), 'Islands'):
        if name and name not in result:
            models = attribute(block, 'filespath.models')
            result.append((name, fingerprint(game, block, models), str(path.relative_to(game))))
    return result


def tree_fingerprint(game, *relative):
    digest = hashlib.sha1()
    for item in relative:
        root = find_case_insensitive(game, item)
        for path in sorted(root.rglob('*')) if root else []:
            if path.is_file():
                status = path.stat()
                digest.update(f'{path.relative_to(game)}:{status.st_size}:{status.st_mtime_ns};'.encode())
    return digest.hexdigest()


def first_of_each_category(scenes):
    seen = {}
    for scene in scenes:
        seen.setdefault(scene.category, scene)
    return list(seen.values())


def build(game):
    """Every scene of the game: all locations, the sea around every island, and the
    special scenes (night, land combat, underwater surface, sea at sunset, sunrise and midnight, ship wakes, wading, sea battle,
    boarding, sea duel, world map, storm)."""
    land = locations(game)
    scenes = list(land)
    sea = islands(game)
    for name, mark, source in sea:
        scenes.append(Scene(f'sea:{name}', 'sea', mark, source))
    scripts = tree_fingerprint(game, 'PROGRAM')
    # One location of every type again at midnight (night models, lights, sky); every other one can be named
    # (--only night:<id>).
    first = {scene.id for scene in first_of_each_category(land)}
    for scene in land:
        name = scene.id.split(':', 1)[1]
        scenes.append(
            Scene(f'night:{name}', 'night', scene.fingerprint, scene.source, {'on_demand': scene.id not in first}))
    # Land combat where the game stages it: outdoors, in a town, underground. The decks' fights are the boarding's
    # (boarding:<island>): a deck loaded as a plain location lacks what the game's boarding sets up (README).
    for category in ('jungle', 'town', 'cave'):
        scene = next((item for item in land if item.category == category), None)
        if scene:
            scenes.append(
                Scene('combat:' + scene.id.split(':', 1)[1], 'combat', scene.fingerprint + scripts, scene.source)
            )
    # The game's own save and load in the first town: the town again from the loaded save.
    scene = next((item for item in land if item.category == 'town'), None)
    if scene:
        scenes.append(
            Scene('saveload:' + scene.id.split(':', 1)[1], 'save and load', scene.fingerprint + scripts, scene.source)
        )
    # The sea surface seen from below, in the first underwater location with a sea (SEA's underwater mode).
    scene = next((item for item in land if item.category == 'underwater' and item.attributes['sea']), None)
    if scene:
        scenes.append(
            Scene('surface:' + scene.id.split(':', 1)[1], 'underwater surface', scene.fingerprint, scene.source)
        )
    if sea:
        name, mark, source = sea[0]
        scenes.append(Scene(f'battle:{name}', 'sea battle', mark + scripts, source))
        scenes.append(Scene(f'boarding:{name}', 'boarding', mark + scripts, source))
    worldmap = tree_fingerprint(game, 'PROGRAM/worldmap', 'RESOURCE/MODELS/worldmap')
    scenes.append(Scene('map:world', 'world map', worldmap))
    weather = tree_fingerprint(game, 'PROGRAM/weather')
    scenes.append(Scene('dusk:open', 'sea at sunset', weather))
    scenes.append(Scene('dawn:open', 'sea at sunrise', weather))
    scenes.append(Scene('skynight:open', 'sky at night', weather))
    scenes.append(Scene('skyday:open', 'sky at noon', weather))
    scenes.append(Scene('moon:open', 'sea at midnight', weather))
    scenes.append(Scene('ship:night', 'ship at night', weather + tree_fingerprint(game, 'PROGRAM/sea_ai')))
    # The hero's ship's wake at two speeds and from three sides, coming to rest, and with the camera
    # going round the ship (its reflections); the hero wading in at a shore.
    ships = weather + tree_fingerprint(game, 'PROGRAM/sea_ai', 'PROGRAM/ships')
    for view in ('stern-full', 'stern-half', 'beam-full', 'beam-half', 'high-full', 'beam-full-stop', 'orbit-full', 'pitch-full'):
        scenes.append(Scene(f'wake:{view}', 'ship wake', ships))
    # Every shore's wading scene can be named (--only wade:<id>); a sweep without --only takes the first one.
    shores = [item for item in land if item.category == 'seashore' and item.attributes['sea']]
    for index, scene in enumerate(shores):
        name = scene.id.split(':', 1)[1]
        scenes.append(
            Scene('wade:' + name, 'wading', scene.fingerprint + scripts, scene.source, {'on_demand': index > 0})
        )
    storm = worldmap + tree_fingerprint(game, 'PROGRAM/weather')
    scenes.append(Scene('storm:world', 'storm', storm))
    scenes.append(Scene('storm:low', 'storm', storm))
    scenes.append(Scene('storm:crest', 'storm', storm))
    scenes.append(Scene('crest:open', 'crest close up', weather + tree_fingerprint(game, 'PROGRAM/sea_ai')))
    # Two ships placed by run.py --duel in the open sea: the sea battle's aiming, ranges and ship physics.
    scenes.append(Scene('duel:open', 'sea duel', ships))
    return scenes


def tables(game):
    """Sizes of the game's own tables, as scene_sweep.c reports them."""
    return {'locations': len(locations(game)), 'islands': len(islands(game))}
