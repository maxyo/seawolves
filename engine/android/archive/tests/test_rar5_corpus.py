#!/usr/bin/env python3
"""The reader on RAR5 archives made by RAR itself with dictionaries of 128 MiB, 256 MiB and 1 GiB, each holding one
file whose last 4 MiB repeat its first 4 MiB far back (the match distance is beyond 64 MiB). Too large to commit:
the folder is local (dict-128m.rar, dict-256m.rar, dict-1g.rar and src/far-*.bin.sha256, made by a script that
stays with them). NOT_RUN (77) without it.

The archive is installed as the game's one resource beside two stored files (the rest of a game root); the SHA-256
of the unpacked file is the one stored with the fixtures. Prints the peak memory of this process.
"""

import argparse
import hashlib
from pathlib import Path
import resource
import sys
import tempfile

import rar5_fixture
import reader

NOT_RUN = 77
# archive, stored checksum, the dictionary in MiB
CASES = [('dict-128m.rar', 'far-104m.bin', 128), ('dict-256m.rar', 'far-204m.bin', 256), ('dict-1g.rar', 'far-704m.bin', 1024)]

p = argparse.ArgumentParser()
p.add_argument('--library', required=True)
p.add_argument('--fixtures', type=Path, required=True)
p.add_argument('--only', choices=[name for name, _, _ in CASES])
args = p.parse_args()
if not args.fixtures.is_dir():
    print(f'NOT_RUN: no RAR fixtures in {args.fixtures}')
    sys.exit(NOT_RUN)
lib = reader.load(args.library)
for name, source, dictionary in CASES:
    if args.only and args.only != name:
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
        digest = hashlib.sha256()
        with open(tmp / 'out/RESOURCE' / source, 'rb') as file:
            while chunk := file.read(1 << 20):
                digest.update(chunk)
        expected = (args.fixtures / 'src' / (source + '.sha256')).read_text().split()[0]
        assert digest.hexdigest() == expected, (name, digest.hexdigest(), expected)
        print(f'{name}: unpacked, SHA-256 matches; peak memory of the process so far {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss // 1024} MiB')
