#!/usr/bin/env python3
"""The scene sweep's judgement of a game's known defects (tools/known_game_defects.json, tools/scene_sweep/run.py
classify): a listed script error is KNOWN only for its game, in its file and at its place (a line, or a function where
the game is still updated), with one of its messages; anything else still fails the scene. And the inventory takes no
location without a models folder as a scene (inventory.locations)."""

import importlib.util
from pathlib import Path
import tempfile

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('scene_sweep', root / 'tools/scene_sweep/run.py')
sweep = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sweep)

SUBTRACTION = (
    "script error: RUNTIME ERROR in ships\\ships.c(358): '-' is not defined for string and int; the value is left"
    ' [function Ship_SimulateSailsSpeed]'
)


def check_script_defects():
    assert sweep.status_of('newgame:intro', [SUBTRACTION], 'caribbean_legend') == 'known'
    assert sweep.status_of('sea:Barbados', [SUBTRACTION], 'caribbean_legend') == 'known'
    # Another game, no game named yet, another function, another message, another file: failures.
    assert sweep.status_of('newgame:intro', [SUBTRACTION], 'legacy') == 'fail'
    assert sweep.status_of('newgame:intro', [SUBTRACTION], None) == 'fail'
    assert sweep.status_of('newgame:intro', [SUBTRACTION.replace('SailsSpeed', 'Sails')], 'caribbean_legend') == 'fail'
    assert sweep.status_of('newgame:intro', [SUBTRACTION.replace("'-'", "'+'")], 'caribbean_legend') == 'fail'
    assert sweep.status_of('newgame:intro', [SUBTRACTION.replace('ships.c', 'ship.c')], 'caribbean_legend') == 'fail'
    assert sweep.status_of('newgame:intro', [SUBTRACTION.split(' [')[0]], 'caribbean_legend') == 'fail'
    # An update of the game moves the line; the entry stays.
    assert sweep.status_of('newgame:intro', [SUBTRACTION.replace('(358)', '(412)')], 'caribbean_legend') == 'known'
    # A game of one fixed version: by the line.
    fixed = 'script error: RUNTIME ERROR in Loc_ai\\LAi_utilites.c(2288): missed attribute: label'
    assert sweep.status_of('loc:Terrain', [fixed], 'legacy') == 'known'
    assert sweep.status_of('loc:Terrain', [fixed.replace('(2288)', '(2289)')], 'legacy') == 'fail'
    # A known error beside an unknown one: the scene fails, and only the unknown one is its failure.
    other = 'script error: RUNTIME ERROR in ships\\ships.c(358): invalid index 7'
    failing, known = sweep.classify('newgame:intro', [SUBTRACTION, other], 'caribbean_legend')
    assert failing == [other] and len(known) == 1
    # An entry bound to one scene is known there only.
    label = 'script error: RUNTIME ERROR in scripts\\utils.c(3455): missed attribute: label'
    label += ' [function GetLocationLabelByRef]'
    assert sweep.status_of('loc:Terrain', [label], 'caribbean_legend') == 'known'
    assert sweep.status_of('loc:SentJons_town', [label], 'caribbean_legend') == 'fail'
    # An entry with a list of scene patterns is known in each of them only.
    deck = 'script error: RUNTIME ERROR in weather\\WhrUtils.c(189): assertion failed: x [function BigDebugLog]'
    assert sweep.status_of('loc:Deck_Near_Ship', [deck], 'caribbean_legend') == 'known'
    assert sweep.status_of('night:Cabin', [deck], 'caribbean_legend') == 'known'
    assert sweep.status_of('loc:SentJons_town', [deck], 'caribbean_legend') == 'fail'


def check_script_function():
    # The function comes from the game's own script, whatever the case of its path; the lines before any function and
    # a file the game lacks have none.
    with tempfile.TemporaryDirectory() as directory:
        scripts = Path(directory) / 'Program' / 'Ships'
        scripts.mkdir(parents=True)
        (scripts / 'ships.c').write_text(
            '#define A 1\nvoid First(ref a)\n{\n\tif (a) Call(a);\n}\n\nref Second()\n{\n\treturn a - 1;\n}\n'
        )

        def reason(line, script='ships\\ships.c'):
            text = f'RUNTIME ERROR in {script}({line}): null ap'
            return sweep.log_reasons([('error.log', text)], Path(directory))[0].removeprefix(f'script error: {text}')

        assert [reason(line) for line in (1, 4, 9)] == ['', ' [function First]', ' [function Second]']
        assert reason(4, 'ships\\other.c') == ''


def check_texture_entries_are_the_engines():
    # The engine logs no error for its game's unshipped textures; a reason about one is a failure of the sweep's.
    texture = next(defect for defect in sweep.KNOWN_DEFECTS if 'texture' in defect)
    reason = f"missing texture: Can't load texture resource\\textures\\{texture['texture']}.tx"
    assert sweep.status_of('loc:x', [reason], texture['game']) == 'fail'
    for defect in sweep.KNOWN_DEFECTS:
        assert len({'texture', 'placeholder', 'script', 'error'} & defect.keys()) == 1 and defect['reason'], defect
        if 'script' in defect:
            assert len({'line', 'function'} & defect.keys()) == 1, defect
        if 'placeholder' in defect:
            # The engine compares a path with these as they are: lower case, forward slashes.
            assert defect['object'] and defect['model'].endswith('.gm'), defect
            for key in ('model', 'placeholder', 'drawn_as'):
                assert defect[key] == defect[key].lower().replace('\\', '/'), defect


def check_locations_without_models():
    with tempfile.TemporaryDirectory() as directory:
        init = Path(directory) / 'PROGRAM' / 'locations'
        (init / 'init').mkdir(parents=True)
        (init / 'locations_init.c').write_text('void InitLocations()\n{\n\tn = LocationInitTest(0);\n}\n')
        (init / 'init' / 'test.c').write_text(
            'int LocationInitTest(int n)\n{\n'
            '\tLocations[n].id = "Place";\n\tLocations[n].filespath.models = "locations\\\\town";\n'
            '\tLocations[n].models.always.town = "town";\n\tn = n + 1;\n'
            # locations_init.c gives every location light groups under "models": no models folder all the same
            '\tLocations[n].id = "Stand_in";\n\tLocations[n].models.day.lights.candles = "candle";\n\tn = n + 1;\n'
            '\treturn n;\n}\n'
        )
        assert [scene.id for scene in sweep.inventory.locations(Path(directory))] == ['loc:Place']


check_script_defects()
check_script_function()
check_texture_entries_are_the_engines()
check_locations_without_models()
print("PASS a known script defect is its game's, at its file, place and message; no location without a models folder")
