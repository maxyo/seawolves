#!/usr/bin/env python3
"""The one list of our settings with their words (game-settings/settings.json) and what is made of it.

  game_settings_assets.py layer <game-settings dir> <out dir>    the desktop engine's layer: the additions to the games'
      own options screens (screens/*.json written out as ini lines), their scripts and the words
  game_settings_assets.py --check                                the list and every screen's description

The touch interface's pack takes its words from here too (mobile-ui/design/build.py). What the files say:
game-settings/README.md. A mistake in them stops the build with the entry's name.
"""
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys

ROOT = Path(__file__).resolve().parents[2] / 'game-settings'
LINE = 200  # an ini line of node names: the engine reads a value into 255 bytes
# What the games' bitmap fonts have no letter for, and so leave out of a text, and what stands for it there.
GAME_LETTERS = str.maketrans({'—': '-', '×': 'x', '«': '"', '»': '"', '“': '"', '„': '"', '’': "'"})
# The Japanese fonts have the narrow forms of these alone.
JAPANESE_LETTERS = str.maketrans('、。「」（）：', '､｡｢｣():')


class SettingsError(ValueError):
    pass


def load(root: Path):
    """settings.json, checked: every text in every language, every reference to a setting that is there."""
    listed = json.loads((root / 'settings.json').read_text(encoding='utf-8'))
    languages, settings = listed['languages'], listed['settings']

    def words(value, where):
        if not isinstance(value, list) or len(value) != len(languages) or not all(
                isinstance(text, str) and text.strip() for text in value):
            raise SettingsError(f'settings.json {where}: not one text for each of {", ".join(languages)}')

    for name, value in listed['words'].items():
        words(value, f'words.{name}')
    for name, value in listed['headings'].items():
        if not isinstance(value, str):
            words(value, f'headings.{name}')
        elif value not in settings:
            raise SettingsError(f'settings.json headings.{name}: no setting {value}')
    known = {'heading', 'label', 'alone', 'hint', 'values', 'unit', 'step', 'needs', 'unavailable'}
    for name, entry in settings.items():
        if set(entry) - known or entry['heading'] not in listed['headings']:
            raise SettingsError(f'settings.json {name}: unknown {sorted(set(entry) - known) or entry["heading"]}')
        for key in ('label', 'alone', 'hint', 'unavailable'):
            if key in entry:
                words(entry[key], f'{name}.{key}')
        for value, text in entry.get('values', {}).items():
            words(text, f'{name}.values.{value}')
        if 'needs' in entry:
            words(entry['needs']['text'], f'{name}.needs')
            if entry['needs']['setting'] not in settings:
                raise SettingsError(f'settings.json {name}.needs: no setting {entry["needs"]["setting"]}')
    return listed


def check_options(root: Path, listed):
    """Every graphics option of the engine (its table in engine/README.md) is in the list."""
    table = (root.resolve().parents[1] / 'engine/README.md').read_text(encoding='utf-8').split('| option | values |', 1)
    names = re.findall(r'^\| `(\w+)` \|', table[-1].split('\n\n', 1)[0], re.M)
    if not names:
        raise SettingsError('engine/README.md: no table of the graphics options')
    if missing := [name for name in names if name not in listed['settings']]:
        raise SettingsError(f'settings.json: no words for the engine\'s {", ".join(missing)}')


def heading(listed, name):
    value = listed['headings'][name]
    return listed['settings'][value]['label'] if isinstance(value, str) else value


def texts(listed):
    """language -> {string id: text}: every text of the list under the id that screens and scripts name it by."""
    ids = {f'settings.word.{name}': value for name, value in listed['words'].items()}
    ids |= {f'settings.heading.{name}': heading(listed, name) for name in listed['headings']}
    for name, entry in listed['settings'].items():
        ids[f'settings.{name}'] = entry['label']
        for key in ('alone', 'hint', 'unavailable'):
            if key in entry:
                ids[f'settings.{name}.{key}'] = entry[key]
        if 'needs' in entry:
            ids[f'settings.{name}.needs'] = entry['needs']['text']
        for value, text in entry.get('values', {}).items():
            ids[f'settings.{name}.v{value}'] = text
    return {language: {key: value[n] for key, value in ids.items()} for n, language in enumerate(listed['languages'])}


def more_languages(root: Path, listed):
    """languages/<name>.json, of the languages only some games have: language -> {string id: text}, as `texts` has it. A
    file has every text but those that are the same in all the list's languages (MSAA 4x)."""
    known, more = texts(listed), {}
    same = {key: text for key, text in known['english'].items() if len({words[key] for words in known.values()}) == 1}
    wanted = set(known['english']) - set(same)
    for path in sorted((root / 'languages').glob('*.json')):
        words = json.loads(path.read_text(encoding='utf-8'))
        if path.stem in known or set(words) != wanted:
            raise SettingsError(f'languages/{path.name}: missing {sorted(wanted - set(words))}, '
                                f'unknown {sorted(set(words) - wanted)}, or a language of settings.json')
        if empty := [key for key, text in words.items() if not isinstance(text, str) or not text.strip()]:
            raise SettingsError(f'languages/{path.name}: no text in {empty}')
        more[path.stem] = same | words
    return more


def _fill(line, names):
    """`line` with its {name} and {name+number} written out; other braces are the ini's own."""
    def value(match):
        name, shift = match[1], match[2]
        if name not in names:
            return match[0]
        return str(names[name]) if shift is None else str(int(names[name] + float(shift)))
    return re.sub(r'\{([a-z]+\d?)([+-][\d.]+)?\}', value, line)


class _Screen:
    """One screen's description (screens/<name>.json) written out: ini lines for the engine, rows for the script."""

    def __init__(self, listed, name, source):
        self.listed, self.name, self.source, self.style = listed, name, source, source['style']
        self.items, self.sections, self.nodes, self.script = [], [], {}, []  # nodes: window -> its nodes of ours
        self.window, self.names = source.get('window'), {}
        for n, _ in enumerate(source['pages'], 1):
            self.names |= {f'tab{n}': f'GS_TAB{n}', f'page{n}': f'GS_PAGE{n}'}

    def fail(self, text):
        raise SettingsError(f'screens/{self.name}.json: {text}')

    def node(self, template, names, lines=(), links=()):
        name = _fill(template['name'], names) if 'name' in template else names['node']
        self.items.append(f'item = {template["priority"]},{template["type"]},{name}')
        body = [_fill(line, names) for line in template['lines']]
        self.sections += [f'[{name}]', *body, *lines, *(links if template.get('focus') else ())]
        if any(name in nodes for nodes in self.nodes.values()):
            self.fail(f'two nodes named {name}: a setting is on it twice')
        self.nodes.setdefault(self.window, []).append(name)
        return name

    def nodes_of(self, kind, names, lines=(), links=()):
        return [self.node(template, names, lines, links) for template in self.style[kind]['nodes']]

    def setting(self, name):
        entry = self.listed['settings'].get(name)
        if entry is None or 'hint' not in entry:
            self.fail(f'{name} is not in settings.json with a label and a hint')
        return entry

    def facts(self, at, facts):
        self.script += [f'{at}.{key} = "{value}";' for key, value in facts.items()]

    def row(self, kind, name, page, spec, nodes):
        """The script's side of a row: `spec` as the page has it, `nodes` what each node beside the row's own is."""
        entry, node = self.setting(name), f'GS_{name.upper()}'
        at = f'screen.rows.{node}'
        facts = {'setting': name, 'kind': kind, 'page': str(page), 'unit': entry.get('unit', ''),
                 'step': str(entry.get('step', 1)), 'label': spec.get('label', f'settings.{name}'),
                 'hint': spec.get('hint', f'settings.{name}.hint')}
        if needs := spec.get('needs') or entry.get('needs'):
            text = needs['text'] if isinstance(needs['text'], str) else f'settings.{name}.needs'
            facts |= {'needs': needs['setting'], 'needsNot': str(needs['not']), 'needsText': text}
        facts['unavailable'] = f'settings.{name}.unavailable' if 'unavailable' in entry else 'settings.word.unavailable'
        self.facts(at, facts)
        self.facts('screen.of', dict.fromkeys(nodes, node))
        self.facts(f'{at}.nodes', {what: made for made, what in nodes.items()})
        values = spec.get('values') or {value: f'settings.{name}.v{value}' for value in entry.get('values', {})}
        if kind != 'check':
            self.facts(f'{at}.values', {f'v{n}': value for n, value in enumerate(values)})
            self.facts(f'{at}.words', {f'v{value}': word for value, word in values.items()})
        return node

    def focus(self, style, node):
        """The node of a row that the keys stand on."""
        return next(_fill(template['name'], {'node': node}) for template in style['nodes'] if template.get('focus'))

    def page(self, number, page):
        """A page of ours: its rows from `top` down, and the keys' way through them."""
        lines = {'images': [], 'strings': []}
        y, grid = page.get('top', self.source.get('top')), []  # grid: rows of (style, setting, names, spec)
        above = page.get('above') or self.names[f'tab{number}']
        below = page.get('below') or self.source['below']
        for spec in page['rows']:
            look = next(iter(spec))
            if look == 'space':
                y += spec['space']
                continue
            style = self.style[look]
            if look == 'heading':
                if spec['heading'] not in self.listed['headings']:
                    self.fail(f'no heading {spec["heading"]}')
                names = {'y': y, 'text': f'settings.heading.{spec["heading"]}'}
                for what, made in lines.items():
                    made += [_fill(line, names) for line in style[what]]
            else:
                settings = spec[look] if isinstance(spec[look], list) else [spec[look]]
                columns = style['at'] if style.get('right') else [0]
                # A row's text ends where the next one begins, the last one's at the panel's edge.
                ends = [*columns[1:len(settings)], style.get('right', 0)]
                grid.append([(look, name, page.get('names', {'x': x}) | {'y': y, 'end': end}, spec)
                             for name, x, end in zip(settings, columns, ends, strict=False)])
            y += style['step']

        def beside(row, column):
            look, name = grid[row][min(column, len(grid[row]) - 1)][:2]
            return self.focus(self.style[look], f'GS_{name.upper()}')

        for r, cells in enumerate(grid):
            for c, (look, name, names, spec) in enumerate(cells):
                style, node = self.style[look], f'GS_{name.upper()}'
                kind = style.get('kind', look)
                names |= {'node': node, 'text': spec.get('label', f'settings.{name}')}
                links = [f'command = upstep,select:{beside(r - 1, c) if r else above}',
                         f'command = downstep,select:{beside(r + 1, c) if r + 1 < len(grid) else below}']
                if kind == 'check':
                    links += [f'command = {step},select:{beside(r, to)}' for step, to in (
                        ('leftstep', c - 1), ('rightstep', c + 1)) if 0 <= to < len(cells)]
                # one press is one change; a slider goes on while it is held
                buttons = [] if kind == 'slider' else ['bOncePerPress = 1']
                if kind == 'radio':
                    values = list(self.setting(name).get('values', {}))
                    at = style['at'].get(str(len(values))) or self.fail(f'{name}: no columns for its values')
                    names['textoffset'] = style['textoffset'][str(len(values))]
                    for n, value in enumerate(values):
                        buttons += [_fill(line, {'n': n + 1, 'x': at[n], 'text': f'settings.{name}.v{value}'})
                                    for line in style['button']]
                made = self.nodes_of(look, names, buttons, links)
                self.row(kind, name, page.get('group', number), spec,
                         {each: each.removeprefix(node + '_').lower() for each in made if each != node})
                if 'tab' in page:
                    self.facts(f'screen.pages.p{number}.nodes', dict.fromkeys(made, ''))
        return lines, beside(0, 0), beside(-1, 0)

    def write(self):
        for number, page in enumerate(self.source['pages'], 1):
            self.window = page.get('window', self.source.get('window'))
            if 'tab' not in page:
                _, first, last = self.page(number, page)
                self.facts(f'screen.ends.{page["name"]}', {'first': first, 'last': last})
                continue
            tab, body = self.names[f'tab{number}'], self.names[f'page{number}']
            if 'rows' in page:
                lines, first, last = self.page(number, page)
            else:
                lines, first, last = {'images': [], 'strings': []}, page['first'], page['last']
                self.script += [f'screen.pages.p{number}.nodes.{node} = "";' for node in page['nodes']]
            for what, made in lines.items():
                node = self.node(self.style[what], {'node': f'{body}_{what.upper()}'}, made)
                self.script.append(f'screen.pages.p{number}.nodes.{node} = "";')
            self.nodes_of('tab', {'node': tab, 'x': self.style['tab']['at'][number - 1],
                                  'text': f'settings.word.{page["tab"]}'},
                          links=[f'command = upstep,select:{self.source["above"]}',
                                 f'command = downstep,select:{first}'])
            self.script += [f'screen.pages.p{number}.tab = "{tab}";', f'screen.pages.p{number}.last = "{last}";']
        for template in self.source.get('nodes', []):
            self.window = template['window']
            self.node(template, {})
        for spec in self.source.get('rows', []):
            self.row(spec['kind'], spec['setting'], spec['page'], spec, spec['nodes'])
        for node, facts in self.source.get('idle', {}).items():
            at = f'screen.idle.{node}'
            self.facts(at, {key: value for key, value in facts.items() if isinstance(value, str)})
            self.facts(f'{at}.hide', dict.fromkeys(facts.get('hide', []), ''))
        edits = json.loads(json.dumps(self.source['edits']), object_hook=lambda entry: {
            key: _fill(value, self.names) if isinstance(value, str) else value for key, value in entry.items()})
        windows, moved = [], []
        for window, nodes in self.nodes.items():
            nodelist, line = [], ''
            for node in nodes:
                if line and len(line) + len(node) > LINE:
                    nodelist, line = nodelist + [f'nodelist = {line}'], ''
                line += (',' if line else '') + node
            nodelist.append(f'nodelist = {line}')
            # A window sets its nodes' show as it is made: it goes behind them in the list.
            windows.append(f'item = WINDOW,{window}')
            if window in self.source.get('windows', []):  # of ours: closed until the script opens it
                self.sections += [f'[{window}]', 'show = 0', *nodelist]
            else:
                edits.append({'section': window, 'add': nodelist})
                moved.append(windows[-1])
        edits.append({'section': 'MAIN', 'remove': moved, 'add': self.items + windows})
        return json.dumps({'screen': self.source['screen'], 'edits': edits, 'sections': self.sections},
                          ensure_ascii=False, indent=1).encode() + b'\n'

    def rows(self):
        body = '\n'.join(f'\t{line}' for line in self.script)
        return (f'// Made by game_settings_assets.py from screens/{self.name}.json: the rows of ours on the screen and its '
                f'pages.\nvoid GameSettings_Rows(ref screen)\n{{\n{body}\n}}\n').encode()


def collect(root: Path):
    """The desktop engine's layer: path -> bytes."""
    listed, files = load(root), {}
    for path in sorted(root.rglob('*')):
        name = path.relative_to(root).as_posix()
        if not path.is_file() or name in ('README.md', 'settings.json') or name.startswith(('screens/', 'languages/')):
            continue
        if path.is_symlink() or not (name == 'scripts.json' or re.fullmatch(r'PROGRAM/interface/settings/\w+\.[ch]', name)):
            raise SettingsError('Ineligible file of the settings layer: ' + name)
        files[name] = path.read_bytes()
    for path in sorted((root / 'screens').glob('*.json')):
        screen = _Screen(listed, path.stem, json.loads(path.read_text(encoding='utf-8')))
        files[f'screens/{path.name}'] = screen.write()
        files[f'PROGRAM/{screen.source["script"]}'] = screen.rows()
    words = {language: {key: text.translate(GAME_LETTERS | (JAPANESE_LETTERS if language == 'japanese' else {}))
                        for key, text in entries.items()}
             for language, entries in (texts(listed) | more_languages(root, listed)).items()}
    files['words.json'] = json.dumps(words, ensure_ascii=False, indent=1).encode() + b'\n'
    # The scripts and the descriptions are GPL-3.0-only: the layer carries the text.
    files['LICENSE'] = (root.resolve().parents[1] / 'LICENSES/GPL-3.0-only.txt').read_bytes()
    files['manifest.json'] = json.dumps({name: hashlib.sha256(data).hexdigest() for name, data in files.items()},
                                        sort_keys=True, indent=2).encode() + b'\n'
    return files


def main():
    if sys.argv[1:] == ['--check']:
        check_options(ROOT, load(ROOT))
        collect(ROOT)
        return
    if len(sys.argv) != 4 or sys.argv[1] != 'layer':
        sys.exit(__doc__)
    root, out = Path(sys.argv[2]).resolve(), Path(sys.argv[3])
    if out.exists():
        shutil.rmtree(out)
    for name, data in collect(root).items():
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        (out / name).write_bytes(data)


if __name__ == '__main__':
    main()
