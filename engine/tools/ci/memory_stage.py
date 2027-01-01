#!/usr/bin/env python3
"""The memory part of the gate's boot stage: the heaviest places load within what a phone has.

  tools/ci/memory_stage.py [--device NAME ...] [--build DIR] [--out DIR] [--no-build]

A computer has memory to spare, so a place a phone is killed in loads here without a word. This stage starts an engine
with the memory budgets of a phone (engine.ini device_memory_mb) and an empty texture cache, enters a large town of each
game (the scene sweep, tools/scene_sweep) and fails when a load takes more than such a phone can give, the process and
the GPU together, from its start until 30 s after it (--memory-limit). The limit is on that sum, not one the system
enforces (a cgroup, ulimit): the GPU's share is not the process's here, and on a phone it is.

The engine is a build of its own (default <worktree>/build/boot-memory): the sanitizers of the boot stage multiply the
process's memory. It draws with Vulkan, as phones do, on the host's GPU.

Inputs: STORM_GAME_DIR and STORM_CL_GAME_DIR, installed copies of To Each His Own and of Caribbean Legend. A game that
is not set is NOT_RUN and said so; with none the stage exits with 77.
"""

import argparse
import json
import os
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import boot_stage  # noqa: E402

root = Path(__file__).resolve().parents[2]
PLACES = (('STORM_GAME_DIR', 'loc:FortFrance_town'), ('STORM_CL_GAME_DIR', 'loc:BasTer_town'))
# The memory the system of a phone sold with 8 or 12 GB reports, in MB. The shares below were measured on the larger one;
# the smaller one's limit is taken from them and is close to what Basse-Terre needs: on demand, not by default.
DEVICES = {'8gb': 7500, '12gb': 11100}
# The part of it a game gets before the system starts to end processes: measured on phones, what the game held in a
# quiet place and what the system had left, together.
# Nothing is added for the desktop: with its allocators set as in check(), the engine holds no more in the quiet main
# menu here than on the phone.
GAME_SHARE = 0.4
BUDGET = 400  # seconds for one game


def limit(device_mb):
    return round(device_mb * GAME_SHARE)


def check(engine, out, game, place, device):
    """One place on one device: its failure as a text, None when it passed."""
    out.mkdir(parents=True, exist_ok=True)
    report = out / 'report.json'
    report.unlink(missing_ok=True)
    memory = DEVICES[device]
    # What is held is measured, not what the desktop's allocators keep for later. mimalloc (Android has its own) gives
    # freed memory back at once, and from ordinary pages: what is freed on a large page stays. The C library's, which
    # serves the third-party code, has a fixed threshold: its own grows with what is freed until whole textures stay in
    # its heap.
    environment = dict(
        os.environ,
        MIMALLOC_PURGE_DELAY='0',
        MIMALLOC_ALLOW_LARGE_OS_PAGES='0',
        MIMALLOC_RESERVE_HUGE_OS_PAGES='0',
        MALLOC_MMAP_THRESHOLD_='131072',
    )
    # fmt: off
    command = [
        sys.executable, root / 'tools/scene_sweep/run.py', '--game', game, '--engine', engine, '--out', out,
        '--only', place, '--single-session', '--render', 'vulkan', '--settle', '30000', '--timeout', '240',
        '--device-memory', memory, '--memory-limit', limit(memory),
    ]
    # fmt: on
    started = time.monotonic()
    code = boot_stage.run_sweep(command, BUDGET, environment)
    if code is None:
        return f'{place} took more than {BUDGET} s'
    scenes = json.loads(report.read_text())['scenes'] if report.is_file() else {}
    entry = scenes.get(place)
    if entry is None:
        return f'{place} was not reached (the sweep exited with {code}): {out}'
    peaks = ', '.join(
        f'{name} {scene["load_memory_mb"]} MB' for name, scene in scenes.items() if 'load_memory_mb' in scene
    )
    print(f'memory: {device}: {peaks}; limit {limit(memory)} MB; {time.monotonic() - started:.0f} s', flush=True)
    if code:
        reasons = [reason for scene in scenes.values() if scene['status'] == 'fail' for reason in scene['reasons']]
        return f'{place} on {device}: {"; ".join(reasons[:3]) or f"the sweep exited with {code}"}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--device', nargs='+', choices=DEVICES, default=['12gb'], help='the phones (default 12gb)')
    parser.add_argument('--build', type=Path, default=root / 'build/boot-memory')
    parser.add_argument('--out', type=Path, default=root / 'build/gate/memory')
    parser.add_argument('--no-build', action='store_true', help='use the engine already built in --build')
    args = parser.parse_args()
    games = []
    for variable, place in PLACES:
        if os.environ.get(variable):
            games.append((Path(os.environ[variable]), place))
        else:
            print(f'NOT_RUN memory:{place} ({variable} is not set)', flush=True)
    if not games:
        sys.exit(77)
    for game, _ in games:
        if not game.is_dir():
            sys.exit(f'MEMORY STAGE FAILED: the game is missing: {game}')
    if not args.no_build:
        boot_stage.build(args.build.resolve(), sanitize=False)
    engine = args.build.resolve() / 'engine'
    failures = [
        failure
        for device in args.device
        for game, place in games
        if (failure := check(engine, args.out / device / place.split(':')[1], game, place, device))
    ]
    if failures:
        sys.exit('MEMORY STAGE FAILED: ' + '\n'.join(failures))
    print('memory: passed', flush=True)


if __name__ == '__main__':
    main()
