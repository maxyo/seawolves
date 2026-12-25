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
GAME_LETTERS = str.maketrans({'—': '-', '×': 'x', '«': '"', '»': '"', '“': '"', '„': '"'})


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
        self.items, self.sections, self.nodes, self.script = [], [], [], []
        self.names = {}
        for n, _ in enumerate(source['pages'], 1):
            self.names |= {f'tab{n}': f'GS_TAB{n}', f'page{n}': f'GS_PAGE{n}'}

    def fail(self, text):
        raise SettingsError(f'screens/{self.name}.json: {text}')

    def node(self, template, names, lines=(), links=()):
        name = _fill(template['name'], names) if 'name' in template else names['node']
        self.items.append(f'item = {template["priority"]},{template["type"]},{name}')
        body = [_fill(line, names) for line in template['lines']]
        self.sections += [f'[{name}]', *body, *lines, *(links if template.get('focus') else ())]
        self.nodes.append(name)
        return name

    def nodes_of(self, kind, names, lines=(), links=()):
        return [self.node(template, names, lines, links) for template in self.style[kind]['nodes']]

    def setting(self, name):
        entry = self.listed['settings'].get(name)
        if entry is None or 'hint' not in entry:
            self.fail(f'{name} is not in settings.json with a label and a hint')
        return entry

    def row(self, kind, name, page):
        """The script's side of a row."""
        entry, node = self.setting(name), f'GS_{name.upper()}'
        at = f'screen.rows.{node}'
        facts = {'setting': name, 'kind': kind, 'page': str(page), 'unit': entry.get('unit', ''),
                 'step': str(entry.get('step', 1))}
        if 'needs' in entry:
            facts |= {'needs': entry['needs']['setting'], 'needsNot': str(entry['needs']['not'])}
        facts['unavailable'] = f'settings.{name}.unavailable' if 'unavailable' in entry else 'settings.word.unavailable'
        self.script += [f'{at}.{key} = "{value}";' for key, value in facts.items()]
        if kind != 'check':
            for n, value in enumerate(entry.get('values', {})):
                self.script.append(f'{at}.values.v{n} = "{value}";')
        return node

    def page(self, number, page):
        """A page of ours: its rows from `top` down, and the keys' way through them."""
        lines = {'images': [], 'strings': []}
        y, grid = self.source['top'], []  # grid: rows of (kind, setting, names)
        for spec in page['rows']:
            kind = next(iter(spec))
            if kind == 'space':
                y += spec['space']
                continue
            style = self.style[kind]
            if kind == 'heading':
                if spec['heading'] not in self.listed['headings']:
                    self.fail(f'no heading {spec["heading"]}')
                names = {'y': y, 'text': f'settings.heading.{spec["heading"]}'}
                for what, made in lines.items():
                    made += [_fill(line, names) for line in style[what]]
            else:
                settings = spec[kind] if isinstance(spec[kind], list) else [spec[kind]]
                columns = style['at'] if kind == 'check' else [0]
                # A row's text ends where the next one begins, the last one's at the panel's edge.
                ends = [*columns[1:len(settings)], style.get('right', 0)]
                grid.append([(kind, name, {'x': x, 'y': y, 'end': end})
                             for name, x, end in zip(settings, columns, ends, strict=False)])
            y += style['step']
        for r, cells in enumerate(grid):
            for c, (kind, name, names) in enumerate(cells):
                node = self.row(kind, name, number)
                names |= {'node': node, 'text': f'settings.{name}'}

                def beside(row, column=c):
                    return f'GS_{grid[row][min(column, len(grid[row]) - 1)][1].upper()}'
                links = [f'command = upstep,select:{beside(r - 1) if r else self.names[f"tab{number}"]}',
                         f'command = downstep,select:{beside(r + 1) if r + 1 < len(grid) else self.source["below"]}']
                if kind == 'check':
                    links += [f'command = {step},select:{beside(r, to)}' for step, to in (
                        ('leftstep', c - 1), ('rightstep', c + 1)) if 0 <= to < len(cells)]
                # one press is one change; a slider goes on while it is held
                buttons = [] if kind == 'slider' else ['bOncePerPress = 1']
                if kind == 'radio':
                    values = list(self.setting(name).get('values', {}))
                    at = self.style['radio']['at'].get(str(len(values))) or self.fail(f'{name}: no columns for its values')
                    names['textoffset'] = self.style['radio']['textoffset'][str(len(values))]
                    for n, value in enumerate(values):
                        buttons += [_fill(line, {'n': n + 1, 'x': at[n], 'text': f'settings.{name}.v{value}'})
                                    for line in self.style['radio']['button']]
                for made in self.nodes_of(kind, names, buttons, links):
                    self.script.append(f'screen.pages.p{number}.nodes.{made} = "";')
        first, last = (f'GS_{grid[row][0][1].upper()}' for row in (0, -1))
        return lines, first, last

    def write(self):
        for number, page in enumerate(self.source['pages'], 1):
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
        if len(set(self.nodes)) != len(self.nodes):
            self.fail('two nodes of one name: a setting is on it twice')
        edits = json.loads(json.dumps(self.source['edits']), object_hook=lambda entry: {
            key: _fill(value, self.names) if isinstance(value, str) else value for key, value in entry.items()})
        nodelist, line = [], ''
        for node in self.nodes:
            if line and len(line) + len(node) > LINE:
                nodelist, line = nodelist + [f'nodelist = {line}'], ''
            line += (',' if line else '') + node
        edits += [{'section': 'MAIN', 'add': self.items},
                  {'section': self.source['window'], 'add': nodelist + [f'nodelist = {line}']}]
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
        if not path.is_file() or name in ('README.md', 'settings.json') or name.startswith('screens/'):
            continue
        if path.is_symlink() or not (name == 'scripts.json' or re.fullmatch(r'PROGRAM/interface/settings/\w+\.[ch]', name)):
            raise SettingsError('Ineligible file of the settings layer: ' + name)
        files[name] = path.read_bytes()
    for path in sorted((root / 'screens').glob('*.json')):
        screen = _Screen(listed, path.stem, json.loads(path.read_text(encoding='utf-8')))
        files[f'screens/{path.name}'] = screen.write()
        files[f'PROGRAM/{screen.source["script"]}'] = screen.rows()
    words = {language: {key: text.translate(GAME_LETTERS) for key, text in entries.items()}
             for language, entries in texts(listed).items()}
    files['words.json'] = json.dumps(words, ensure_ascii=False, indent=1).encode() + b'\n'
    # The scripts and the descriptions are GPL-3.0-only: the layer carries the text.
    files['LICENSE'] = (root.resolve().parents[1] / 'LICENSES/GPL-3.0-only.txt').read_bytes()
    files['manifest.json'] = json.dumps({name: hashlib.sha256(data).hexdigest() for name, data in files.items()},
                                        sort_keys=True, indent=2).encode() + b'\n'
    return files


def main():
    if sys.argv[1:] == ['--check']:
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
