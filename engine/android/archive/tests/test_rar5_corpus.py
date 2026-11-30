#!/usr/bin/env python3
"""The reader on RAR5 archives made by RAR itself. Too large to commit: the folder is local, made by scripts that stay
with it. NOT_RUN (77) without it.

dict-128m.rar, dict-256m.rar, dict-1g.rar (src/far-*.bin.sha256): dictionaries of 128 MiB, 256 MiB and 1 GiB, each
holding one file whose last 4 MiB repeat its first 4 MiB far back (the match distance is beyond 64 MiB).
solid-1g.rar, solid-64m.rar (solid.sha256): one SOLID stream of ten files of 550 MiB (5.4 GiB, so past 2 and 4 GiB),
dictionaries of 1 GiB and 64 MiB: the window wraps five times and a 32-bit position would break.

The archive is installed as the game's resources beside two stored files (the rest of a game root); the SHA-256
of every unpacked file is the one stored with the fixtures.

game-1g.rar, game-64m.rar (Program, Resource/Models) and sound-1g.rar, sound-64m.rar (Resource/Models, then
Resource/Sounds: thousands of WAV files, which RAR passes through its delta filter): solid, maximum compression,
made from the game copy that the environment variable STORM_RAR_GAME names (read only); every unpacked file must
equal the copy's file of the same path. Prints the peak memory of this process.

NOT_RUN (77) when a fixture or the game copy is missing; what could run, runs.
"""

import argparse
import filecmp
import hashlib
import os
from pathlib import Path
import resource
import sys
import tempfile

import rar5_fixture
import reader

NOT_RUN = 77
# archive, stored checksum, the dictionary in MiB
CASES = [('dict-128m.rar', 'far-104m.bin', 128), ('dict-256m.rar', 'far-204m.bin', 256), ('dict-1g.rar', 'far-704m.bin', 1024)]
SOLID = [('solid-1g.rar', 1024), ('solid-64m.rar', 64)]
# archive, the dictionary in MiB, the folders of the game copy it holds
GAME = [
    ('game-1g.rar', 1024, ['Program', 'Resource/Models']),
    ('game-64m.rar', 64, ['Program', 'Resource/Models']),
    ('sound-1g.rar', 1024, ['Resource/Models', 'Resource/Sounds']),
    ('sound-64m.rar', 64, ['Resource/Models', 'Resource/Sounds']),
]
NEVER_WRITTEN = {'.exe', '.bat'}  # the reader does not install executables and scripts (root_output); the Models hold six

p = argparse.ArgumentParser()
p.add_argument('--library', required=True)
p.add_argument('--fixtures', type=Path, required=True)
p.add_argument('--only', choices=[name for name, *_ in CASES + SOLID + GAME])
args = p.parse_args()
if not args.fixtures.is_dir():
    print(f'NOT_RUN: no RAR fixtures in {args.fixtures}')
    sys.exit(NOT_RUN)


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        while chunk := file.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


game = os.environ.get('STORM_RAR_GAME')
missing = []


def present(name, needs_game=False):
    if not (args.fixtures / name).is_file() or (needs_game and not (game and Path(game).is_dir())):
        missing.append(name)
        return False
    return True


lib = reader.load(args.library)
for name, source, dictionary in CASES:
    if args.only and args.only != name or not present(name):
        continue
    with tempfile.TemporaryDirectory(prefix='storm-rar5-') as tmp:
        tmp = Path(tmp)
        (tmp / 'source').mkdir()
        (tmp / 'out').mkdir()
        rar = (args.fixtures / name).read_bytes()
        (tmp / 'source/game.rar').write_bytes(rar5_fixture.game_around(rar, 'RESOURCE/' + source))
        # The budget of a phone that can hold the dictionary; ratio: these files are compressible text.
        bounds = reader.limits(memory=(dictionary + 512) << 20, ratio=1 << 20)
        code, error = reader.install(lib, tmp / 'source', tmp / 'out', bounds=bounds)
        assert code == 0, (name, code, error)
        expected = (args.fixtures / 'src' / (source + '.sha256')).read_text().split()[0]
        assert sha256_of(tmp / 'out/RESOURCE' / source) == expected, name
        print(f'{name}: unpacked, SHA-256 matches; peak memory of the process so far {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss // 1024} MiB')
for name, dictionary in SOLID:
    if args.only and args.only != name or not present(name):
        continue
    with tempfile.TemporaryDirectory(prefix='storm-rar5-') as tmp:
        tmp = Path(tmp)
        (tmp / 'source').mkdir()
        (tmp / 'out').mkdir()
        rar = (args.fixtures / name).read_bytes()
        (tmp / 'source/game.rar').write_bytes(rar5_fixture.solid_game_around(rar, 'RESOURCE/'))
        bounds = reader.limits(memory=(dictionary + 512) << 20, ratio=1 << 20)
        code, error = reader.install(lib, tmp / 'source', tmp / 'out', bounds=bounds)
        assert code == 0, (name, code, error)
        checksums = [line.split() for line in (args.fixtures / 'solid.sha256').read_text().splitlines()]
        assert len(checksums) == 10, checksums
        for digest, member, size in checksums:
            path = tmp / 'out/RESOURCE' / member
            assert path.stat().st_size == int(size), (name, member)
            assert sha256_of(path) == digest, (name, member)
        print(f'{name}: ten files unpacked, SHA-256 match; peak memory of the process so far {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss // 1024} MiB')
for name, dictionary, folders in GAME:
    if args.only and args.only != name or not present(name, needs_game=True):
        continue
    with tempfile.TemporaryDirectory(prefix='storm-rar5-') as tmp:
        tmp = Path(tmp)
        (tmp / 'source').mkdir()
        (tmp / 'out').mkdir()
        rar = (args.fixtures / name).read_bytes()
        (tmp / 'source/game.rar').write_bytes(rar5_fixture.solid_game_around(rar, '', program='Program' not in folders))
        del rar
        bounds = reader.limits(memory=(dictionary + 512) << 20, ratio=1 << 20)
        code, error = reader.install(lib, tmp / 'source', tmp / 'out', bounds=bounds)
        assert code == 0, (name, code, error)
        count = 0
        for folder in folders:
            copy = Path(game) / folder
            expected = {path.relative_to(game) for path in copy.rglob('*') if path.is_file() and path.suffix.lower() not in NEVER_WRITTEN}
            # The reader names the game's top folders PROGRAM and RESOURCE.
            staged = lambda path: tmp / 'out' / path.parts[0].upper() / Path(*path.parts[1:])
            unpacked = {path for path in expected if staged(path).is_file()}
            top = tmp / 'out' / folder.split('/')[0].upper()
            total = sum(1 for path in (top / Path(*folder.split('/')[1:])).rglob('*') if path.is_file())
            assert unpacked == expected and total == len(expected), (name, folder, len(unpacked), total, sorted(expected - unpacked)[:5])
            for path in sorted(expected):
                assert filecmp.cmp(staged(path), Path(game) / path, shallow=False), (name, str(path))
            count += len(expected)
        print(f'{name}: {count} files unpacked, each equal to the game copy; peak memory of the process so far {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss // 1024} MiB')
if missing:
    print(f'NOT_RUN: missing {", ".join(missing)} (fixtures in {args.fixtures}, game copy in STORM_RAR_GAME)')
    sys.exit(NOT_RUN)
