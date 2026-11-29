#!/usr/bin/env python3
"""No compiled OpenGL ES fragment shader declares more vec4 uniform registers than GLES 3.0 promises (224,
GL_MAX_FRAGMENT_UNIFORM_VECTORS' minimum), without a GPU: a program past it fails to link on such a device.

Reads the build's blobs (shaders-gen/storm_shaders/fs_*.bin, bgfx's shader binary format: its uniform table lists
every uniform the program keeps with its register count).
"""

import struct
import sys
from pathlib import Path

GLES3_FRAGMENT_VECTORS = 224
SAMPLER = 0  # bgfx::UniformType::Sampler (the low bits of the type byte): no vec4 register


def registers(blob):
    """The vec4 registers of a bgfx shader binary's uniforms (format 14: the magic, then four words)."""
    at = 20
    count = struct.unpack_from('<H', blob, at)[0]
    at += 2
    total = 0
    for _ in range(count):
        at += 1 + blob[at]  # the name
        kind = blob[at]
        _num, _reg, regs = struct.unpack_from('<HHH', blob, at + 1)
        at += 11  # type, num, register index, register count, texture info, texture format
        if kind & 0x0F != SAMPLER:
            total += regs
    return total


def main():
    if len(sys.argv) != 2:
        sys.exit(f'usage: {sys.argv[0]} <build>/renderer_bgfx/shaders-gen/storm_shaders')
    shaders = sorted(p for p in Path(sys.argv[1]).glob('fs_*.bin') if not p.name.endswith('.spv.bin'))
    if not shaders:
        sys.exit(f'FAIL: no compiled fragment shaders (fs_*.bin) in {sys.argv[1]}')
    worst = max((registers(p.read_bytes()), p.name) for p in shaders)
    over = [(registers(p.read_bytes()), p.name) for p in shaders]
    over = [o for o in over if o[0] > GLES3_FRAGMENT_VECTORS]
    for regs, name in over:
        print(f'FAIL: {name}: {regs} vec4 uniforms, over GLES 3.0\'s {GLES3_FRAGMENT_VECTORS}')
    if over:
        sys.exit(1)
    print(f'{len(shaders)} fragment shaders within {GLES3_FRAGMENT_VECTORS} vec4 uniforms; the most: {worst[1]} {worst[0]}')


if __name__ == '__main__':
    main()
