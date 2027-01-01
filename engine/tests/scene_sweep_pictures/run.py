#!/usr/bin/env python3
"""The scene sweep's picture and renderer checks (tools/scene_sweep/run.py frame_reasons, check_renderer) on
synthetic frames and log lines: a scene with its lower part not drawn or without its HUD fails, every variant is
judged, dark interiors, dialogues and the boot scenes pass; a sweep on the GPU refuses OpenGL ES, lavapipe or a
missing renderer line, and each --render mode refuses the others; a load over --memory-limit fails, and so does one
whose engine does not say what it took."""

import importlib.util
from pathlib import Path
import random
import threading
import types

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('scene_sweep', root / 'tools/scene_sweep/run.py')
sweep = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sweep)
from PIL import Image, ImageDraw  # noqa: E402  (run.py has checked that Pillow is there)

W, H = 1280, 720


# Where the scene reports the compass: centre, size, the game's screen (TEHO's top right; Caribbean Legend's can be
# at the bottom right, with silver rims).
TOP_RIGHT = (1190, 70, 128, 128, W, H)
BOTTOM_RIGHT = (1130, 570, 256, 256, W, H)
GOLD, SILVER = (220, 170, 60), (200, 200, 205)


def frame(
    upper=(120, 170, 220), lower=(30, 80, 100), portrait=True, compass=True, at=TOP_RIGHT, rim=GOLD
):
    """A noisy two-part scene with the game's HUD elements where the scene reports them."""
    rng = random.Random(1)
    image = Image.new('RGB', (W, H))
    draw = ImageDraw.Draw(image)
    for y in range(0, H, 8):
        base = upper if y < H // 2 else lower
        for x in range(0, W, 8):
            n = rng.randint(-12, 12) if base != (0, 0, 0) else 0
            draw.rectangle((x, y, x + 7, y + 7), fill=tuple(max(0, min(255, c + n)) for c in base))
    if portrait:
        draw.ellipse((8, 8, 92, 92), outline=rim, width=8)
    if compass:
        x, y, size = at[0], at[1], at[2] * 0.45
        draw.ellipse((x - size, y - size, x + size, y + size), outline=rim, width=10)
    return image


def reasons(image, kind, at=TOP_RIGHT, dialogue=False):
    return sweep.frame_reasons(image, None, kind, compass=at, dialogue=dialogue)[0]


def expect(name, found, wanted):
    ok = all(any(w in r for r in found) for w in wanted) if wanted else not found
    if not ok:
        raise AssertionError(f'{name}: expected {wanted or "no reason"}, got {found}')
    print(f'PASS {name}: {found or "no reason"}')


expect('a sea scene with its HUD', reasons(frame(), 'sea'), [])
expect('the sea not drawn (black under the sky)', reasons(frame(lower=(0, 0, 0)), 'sea'), ['black lower part'])
expect(
    'the sea drawn but the HUD not',
    reasons(frame(portrait=False, compass=False), 'sea'),
    ['HUD not drawn (portrait and compass missing)'],
)
expect('at sea the compass alone missing', reasons(frame(compass=False), 'ship'), ['compass missing'])
expect(
    'silver rims, the compass at the bottom right',
    reasons(frame(at=BOTTOM_RIGHT, rim=SILVER), 'sea', BOTTOM_RIGHT),
    [],
)
expect(
    'the compass drawn elsewhere than the game puts it',
    reasons(frame(at=TOP_RIGHT, rim=SILVER), 'sea', BOTTOM_RIGHT),
    ['compass missing'],
)
expect('a sea scene that reports no navigator', reasons(frame(), 'sea', None), ['the scene reports no navigator'])
expect('a location with its portrait', reasons(frame(compass=False), 'loc'), [])
expect('a location without portrait', reasons(frame(portrait=False, compass=False), 'loc'), ['portrait missing'])
expect(
    'a dialogue the scene reports (no portrait)',
    reasons(frame(portrait=False, compass=False), 'loc', dialogue=True),
    [],
)
expect('a dark interior (dark everywhere)', reasons(frame(upper=(4, 4, 4), lower=(0, 0, 0), compass=False), 'loc'), [])
expect('the main menu has no HUD', reasons(frame(portrait=False, compass=False), 'menu'), [])
expect('a black frame', reasons(frame(upper=(0, 0, 0), lower=(0, 0, 0)), 'sea'), ['black frame'])
same = frame()
digest = sweep.frame_reasons(same, None, 'sea', compass=TOP_RIGHT)[1]
expect(
    'the same frame as the previous scene',
    sweep.frame_reasons(same, digest, 'sea', compass=TOP_RIGHT)[0],
    ['identical'],
)


def shard(render):
    return types.SimpleNamespace(
        index=0,
        runs=1,
        work=Path('/work'),
        logs=Path('/work/logs'),
        arguments=types.SimpleNamespace(render=render),
        context={'lock': threading.Lock(), 'render': set()},
    )


def log(backend, device):
    return [
        (
            'system.log',
            f'[x] [system] [info] [storm-bgfx] program cache: /c/1, 0 binaries (0.0 MB of 64 MB) for {device}',
        ),
        ('system.log', f'[x] [system] [info] [storm-bgfx] bgfx renderer={backend} 1280x720 originBottomLeft=0'),
    ]


def renderer(name, render, lines, refused):
    target = shard(render)
    try:
        sweep.Shard.check_renderer(target, lines)
    except RuntimeError as error:
        if not refused:
            raise
        print(f'PASS {name}: refused ({str(error)[:90]})')
        return
    if refused:
        raise AssertionError(f'{name}: accepted {target.context["render"]}')
    print(f'PASS {name}: {", ".join(target.context["render"])}')


nvidia = (
    'NVIDIA GeForce RTX 5070 Ti, Vulkan 1.4.329, driver 0x94d8c080, vendor 0x10de device 0x2c05 | pipeline cache 3f3d'
)
nvidia_gl = 'NVIDIA Corporation | NVIDIA GeForce RTX 5070 Ti/PCIe/SSE2 | OpenGL ES 3.2 NVIDIA 595.99.02 | bgfx API 168'
mesa = 'Mesa | llvmpipe (LLVM 21.1.8, 256 bits) | OpenGL ES 3.2 Mesa 26.0.8 | bgfx API 168'
lavapipe = 'llvmpipe (LLVM 21.1.8, 256 bits), Vulkan 1.4.335'
renderer('gles-gpu on OpenGL ES on the GPU', 'gles-gpu', log('OpenGL ES 3.2', nvidia_gl), False)
renderer('gles-gpu without VirtualGL (llvmpipe)', 'gles-gpu', log('OpenGL ES 3.0', mesa), True)
renderer('gles-gpu on Vulkan', 'gles-gpu', log('Vulkan', nvidia), True)
renderer('vulkan on a GPU', 'vulkan', log('Vulkan', nvidia), False)
renderer('vulkan fallen back to OpenGL ES', 'vulkan', log('OpenGL ES 3.0', mesa), True)
renderer('vulkan on lavapipe', 'vulkan', log('Vulkan', lavapipe), True)
renderer('no renderer line before the first capture', 'vulkan', log('Vulkan', nvidia)[1:], True)
renderer('llvmpipe on llvmpipe', 'llvmpipe', log('OpenGL ES 3.0', mesa), False)
renderer('llvmpipe on the GPU', 'llvmpipe', log('Vulkan', nvidia), True)
renderer('llvmpipe on OpenGL ES on the GPU', 'llvmpipe', log('OpenGL ES 3.2', nvidia_gl), True)

def memory(name, lines, limit, wanted):
    peak = sweep.load_memory([('system.log', line) for line in lines])
    expect(name, sweep.memory_reasons(peak, limit), wanted)


said = '[2026-01-01 00:00:00.000] [fact.memory] [info] load memory{}: 9 s, peak_total_mb={} at_s=8.5 (anon_mb=1 swap_mb=0)'
load = [said.format('', 4000), 'memory: rss_mb=9000', said.format(' (final)', 5001)]
memory('a load over the memory limit', load, 5000, ['took 5001 MB, over the limit of 5000 MB'])
memory('a load within the memory limit', load, 5001, [])
memory('a load without a limit', load, None, [])
memory('a load whose engine says no memory', ['memory: rss_mb=100'], 5000, ['did not log'])
print('PASS scene sweep picture, renderer and memory checks')
