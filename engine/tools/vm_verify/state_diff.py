#!/usr/bin/env python3
"""Compare two script state images (STORM_VM_STATE_DIR dumps: the script part of a save, uncompressed) and name what
differs: the name codec, a variable's value, an attribute's path.

  python3 tools/vm_verify/state_diff.py A.state B.state [--limit N]

Exit 0 when the images are equal byte for byte."""

import argparse
from pathlib import Path
import struct
import sys

# S_TOKEN_TYPE values of the variable types, as every save stores them (src/libs/core/src/token.h).
INTEGER, FLOAT, STRING, OBJECT, REFERENCE, AREFERENCE, PTR, FREF = 6, 7, 8, 9, 10, 11, 12, 138


# A state of the wide number model begins with this mark and a format word; its ints and floats are 8 bytes. From format
# 3 on its attributes may hold a value and the attribute references and the events follow the variables
# (src/libs/core/src/save_state.hpp).
WIDE_MARK, WIDE_FORMATS, HOLDING_FORMAT = b'\xff\xff\xff\xff\xff', (1, 3), 3
NONE = 0xFFFFFFFF


class Reader:
    def __init__(self, data):
        self.data, self.at = data, 0
        self.integer, self.real, self.format = '<i', '<f', 0
        if data.startswith(WIDE_MARK):
            self.at = len(WIDE_MARK)
            self.format = self.number('<I')
            if self.format not in WIDE_FORMATS:
                raise ValueError(f'unknown format word {self.format}')
            self.integer, self.real = '<q', '<d'

    def take(self, size):
        chunk = self.data[self.at : self.at + size]
        if len(chunk) != size:
            raise ValueError(f'truncated at byte {self.at}')
        self.at += size
        return chunk

    def number(self, layout):
        return struct.unpack(layout, self.take(struct.calcsize(layout)))[0]

    def vdword(self):
        first = self.take(1)[0]
        if first < 0xFE:
            return first
        return self.number('<H' if first == 0xFE else '<I')

    def string(self):
        size = self.vdword()
        return None if size == 0 else self.take(size)[:-1].decode('cp1251', 'replace')


def attributes(reader, codec, path, out):
    count = reader.vdword()
    code = reader.vdword()
    if reader.format == HOLDING_FORMAT and reader.vdword():
        value(reader, reader.number('<I'), codec, path, out)
    else:
        out[path] = reader.string()
    seen = {}
    for _ in range(count):
        mark = reader.at
        reader.vdword()
        child = reader.vdword()
        reader.at = mark
        name = codec.get(child, f'#{child}')
        index = seen.get(name, 0)  # an object may hold several attributes of one name
        seen[name] = index + 1
        attributes(reader, codec, f'{path}.{name}' + (f'#{index}' if index else ''), out)
    out[path + '/'] = ' '.join(f'{name}x{n}' if n > 1 else name for name, n in seen.items())  # the children's order


def value(reader, kind, codec, path, out):
    if kind == INTEGER:
        out[path] = struct.unpack(reader.integer, reader.take(struct.calcsize(reader.integer)))[0]
    elif kind == FLOAT:
        size = struct.calcsize(reader.real)
        out[path] = struct.unpack(reader.real, reader.take(size))[0], reader.data[reader.at - size : reader.at].hex()
    elif kind == PTR:
        out[path] = struct.unpack('<Q', reader.take(8))[0]
    elif kind == STRING:
        out[path] = reader.string()
    elif kind == OBJECT:
        out[path] = 'entity %d' % struct.unpack('<Q', reader.take(8))[0]
        attributes(reader, codec, path + ':', out)
    elif kind == REFERENCE:
        target = reader.vdword()
        out[path] = 'ref none' if target == NONE else f'ref {target}[{reader.vdword()}]'
    elif kind == AREFERENCE:
        target = reader.vdword()
        out[path] = 'aref none' if target == NONE else f'aref {target}[{reader.vdword()}].{reader.string()}'
    elif kind == FREF:
        out[path] = f'fref {reader.string()}'
    else:
        raise ValueError(f'{path}: unknown type {kind} at byte {reader.at}')


def attribute_references(reader, codec, out):
    for number in range(reader.vdword()):
        path = f'attribute reference {number}'
        out[path] = f'{reader.vdword()}[{reader.vdword()}].{reader.string()}'
        value(reader, reader.number('<I'), codec, path + ' ->', out)


def place(reader):
    return f'{reader.string()}[{reader.number("<I")}]'


def events(reader, codec, out):
    for number in range(reader.vdword()):
        out[f'event handler {number}'] = f'{reader.string()} -> {reader.string()}'
    for number in range(reader.vdword()):
        path = f'posted event {number}'
        out[path] = reader.string(), reader.number('<I'), reader.number('<B')
        for index, letter in enumerate(reader.string() or ''):
            argument = f'{path} argument {index}'
            if letter in 'lfp':
                out[argument] = reader.number({'l': '<q', 'f': '<d', 'p': '<Q'}[letter])
            elif letter == 's':
                out[argument] = reader.string()
            else:
                kind = reader.vdword()
                if letter == 'a' and kind == 2:
                    attributes(reader, codec, argument, out)
                elif kind:
                    out[argument] = place(reader) + (f'.{reader.string()}' if letter == 'a' else '')
                else:
                    out[argument] = None


def parse(path):
    """{'codec': [names in saved order], 'values': {variable or attribute path: value}}."""
    reader = Reader(Path(path).read_bytes())
    state = {'program': reader.string(), 'codec': [reader.string() for _ in range(reader.vdword())]}
    # The codes as the loader assigns them: the names in saved order, numbered inside their bucket.
    codec, position = {}, {}
    for name in state['codec']:
        bucket = bucket_of(name.encode('cp1251', 'replace'))
        codec[(bucket << 16) | position.get(bucket, 0)] = name
        position[bucket] = position.get(bucket, 0) + 1
    state['segments'] = [reader.string() for _ in range(reader.vdword())]
    values = state['values'] = {}
    for _ in range(reader.vdword()):
        name = reader.string()
        kind, count = struct.unpack('<II', reader.take(8))
        if count > 1:
            for index in range(count):
                value(reader, kind, codec, f'{name}[{index}]', values)
        else:
            value(reader, kind, codec, name, values)
    if reader.format == HOLDING_FORMAT:
        attribute_references(reader, codec, values)
        events(reader, codec, values)
    if reader.at != len(reader.data):
        raise ValueError(f'{path}: {len(reader.data) - reader.at} bytes after the last variable')
    return state


def bucket_of(name):
    hval = 0
    for byte in name:
        if 65 <= byte <= 90:
            byte += 32
        if byte > 127:
            byte -= 256  # the engine's chars are signed
        hval = ((hval << 4) + byte) & 0xFFFFFFFF
        g = hval & 0xF0000000
        if g:
            hval ^= g >> 24
            hval ^= g
    return hval & 511


def differences(a, b, limit):
    lines = []
    for key in ('program', 'segments'):
        if a[key] != b[key]:
            lines.append(f'{key}: {a[key]!r} / {b[key]!r}')
    if a['codec'] != b['codec']:
        only_a, only_b = set(a['codec']) - set(b['codec']), set(b['codec']) - set(a['codec'])
        lines.append(
            f'name codec: {len(a["codec"])} / {len(b["codec"])} names; only in A: {sorted(only_a)[:8]}; '
            f'only in B: {sorted(only_b)[:8]}' + ('' if only_a or only_b else '; same names in another order')
        )
    keys = list(a['values'])
    keys += [key for key in b['values'] if key not in a['values']]
    count = 0
    for key in keys:
        left, right = a['values'].get(key, '<absent>'), b['values'].get(key, '<absent>')
        if left != right:
            count += 1
            if count <= limit:
                lines.append(f'{key}: {left!r} / {right!r}')
    if count > limit:
        lines.append(f'... and {count - limit} more values')
    return lines


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('a', type=Path)
    parser.add_argument('b', type=Path)
    parser.add_argument('--limit', type=int, default=40)
    args = parser.parse_args()
    if args.a.read_bytes() == args.b.read_bytes():
        print('equal')
        sys.exit(0)
    lines = differences(parse(args.a), parse(args.b), args.limit)
    print('\n'.join(lines) if lines else 'the bytes differ, the parsed states do not')
    sys.exit(1)
