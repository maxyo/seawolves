"""RAR5 archives written by code, for the reader's host checks: the real container, header checksums and a real
LZ77 block (literals, then matches at one distance, optionally a delta filter), decoded by libarchive's own RAR5
decoder. No `rar` program exists here; this proves what the decoder does with a window of any declared size, not
that WinRAR's own streams decode alike."""

import struct
import zlib

PERIOD = 251  # the match distance; no power of two, so a window wrap shifts the phase of the data when wrong
MAX_MATCH = 4097  # the longest match the single length code used here gives
FILTER_BLOCK = 0x400000  # the longest block of a filter


def vint(n):
    out = bytearray()
    while n >= 0x80:
        out.append(n & 0x7F | 0x80)
        n >>= 7
    return bytes(out + bytes([n]))


def block(body):
    sized = vint(len(body)) + body
    return struct.pack('<I', zlib.crc32(sized)) + sized


def pattern():
    return bytes((k * 7 + 3) % 255 for k in range(PERIOD))


def expected(size, filter_length=0):
    """The file's bytes: the pattern repeating, the first filter_length bytes passed through the delta filter."""
    data = bytearray((pattern() * (size // PERIOD + 1))[:size])
    total = 0
    for i in range(filter_length):
        total = (total - data[i]) & 255
        data[i] = total
    return bytes(data)


class Bits:
    def __init__(self):
        self.out, self.value, self.count = bytearray(), 0, 0

    def put(self, value, width):
        self.value = self.value << width | value
        self.count += width
        while self.count >= 8:
            self.count -= 8
            self.out.append(self.value >> self.count & 255)
            self.value &= (1 << self.count) - 1

    def finish(self):
        """(bytes, number of valid bits in the last byte)."""
        used = self.count or 8
        if self.count:
            self.out.append(self.value << (8 - self.count) & 255)
        return bytes(self.out), used


def slot_of(distance):
    """(distance slot, extra value, extra bit count) of a match distance, the inverse of the decoder's."""
    n = distance - 1
    if n < 4:
        return n, 0, 0
    top = n.bit_length() - 1
    slot = 2 * top + (n >> (top - 1) & 1)
    dbits = slot // 2 - 1
    return slot, n - ((2 | slot & 1) << dbits), dbits


def tables(slots):
    """The Huffman tables of a block (see compressed()), written to a new Bits: the match distance slots in `slots`."""
    lengths = [9] * 255 + [0] + [9] + [0] * 5 + [0] * 43 + [1]  # literal symbols, 256 (filter), 257..261, 262.. (43 zero)
    lengths += [1 if s in slots else 0 for s in range(64)]
    lengths += [4] * 16
    lengths += [1, 1] + [0] * 42
    assert len(lengths) == 430
    bd = {0: 0, 1: 1, 4: 2, 9: 3}  # 2-bit codes of the table coder's symbols, by canonical order
    bits = Bits()
    for symbol in range(20):
        bits.put(2 if symbol in bd else 0, 4)
    for length in lengths:
        bits.put(bd[length], 2)
    return bits


def block_head(data, used, last):
    flags = used - 1 | 2 << 3 | 0x40 * last | 0x80
    return bytes([flags, 0x5A ^ flags ^ (len(data) & 255) ^ (len(data) >> 8 & 255) ^ (len(data) >> 16)]) + struct.pack('<I', len(data))[:3]


def compressed(size, filter_length=0, distance=PERIOD, literals=True, flip=None, trailer=False):
    """The packed data of a file of expected(size, filter_length): one block, its own Huffman tables.

    Literal codes are 9 bits (symbols 0..254 and 256, the filter), the match symbol 1 bit; a match is that bit,
    9 length bits (3586..4097 less what the decoder adds for far distances), the distance slot symbol and its
    extra bits. literals=False starts with a match straight away, so the bytes are what the window held before
    (zeros): the file is that many zeros. flip: the index of a pattern literal written as another byte.
    trailer: the member ends with a last block of its own that holds only tables, no symbol (RAR 7 writes one after
    the block of a filtered end), and the block with the data is not marked as the last."""
    assert filter_length <= min(size, FILTER_BLOCK)
    slot, extra, dbits = slot_of(distance)
    slots = sorted({slot, slot ^ 1})
    bits = tables(slots)
    if filter_length:
        bits.put(256 + 255, 9)  # symbol 256
        bits.put(0, 2), bits.put(0, 8)  # start 0
        bits.put(2, 2)
        for byte in struct.pack('<I', filter_length)[:3]:
            bits.put(byte, 8)
        bits.put(0, 3)  # delta
        bits.put(0, 5)  # one channel
    remaining = size
    if literals:
        for index, byte in enumerate(pattern()):
            bits.put(256 + (byte ^ 1 if index == flip else byte), 9)
        remaining -= PERIOD
    far = (distance > 0x100) + (distance > 0x2000) + (distance > 0x40000)
    matches = -(-remaining // MAX_MATCH)
    for i in range(matches):
        length = remaining // (matches - i)
        remaining -= length
        assert 3586 <= length - far <= MAX_MATCH
        bits.put(0, 1)
        bits.put(length - far - 3586, 9)
        bits.put(slots.index(slot), 1)
        if dbits >= 4:
            bits.put(extra >> 4, dbits - 4)  # the top bits, then the low four through the table of 16
            bits.put(extra & 15, 4)
        elif dbits:
            bits.put(extra, dbits)
    data, used = bits.finish()
    packed = block_head(data, used, not trailer) + data
    if trailer:
        data, used = tables(slots).finish()
        packed += block_head(data, used, True) + data
    return packed


def info(dictionary_steps, method=3):
    """The compression information of a file: no solid flag, version 0, a dictionary of 128 KiB << dictionary_steps."""
    return dictionary_steps << 10 | method << 7


SOLID = 0x40  # the compression info flag of a file that continues the previous one's window


def file_header(name, packed, size, crc, compression_info=0):
    """The header and data of one file; the compression info of a stored one is 0."""
    name = name.encode()
    # type, flags (data area), data size, file flags (CRC32), unpacked size, attributes
    head = b''.join(map(vint, (2, 2, len(packed), 4, size, 0))) + struct.pack('<I', crc)
    # compression info, host OS, name length
    head += b''.join(map(vint, (compression_info, 0, len(name)))) + name
    return block(head) + packed


def archive(files, solid=False):
    """A RAR5 of files: (name, content bytes) are stored; (name, packed, size, crc, compression info) as given."""
    out = b'Rar!\x1a\x07\x01\x00' + block(bytes([1, 0, 4 if solid else 0]))
    for entry in files:
        if len(entry) == 2:
            name, content = entry
            out += file_header(name, content, len(content), zlib.crc32(content))
        else:
            out += file_header(*entry)
    return out + block(bytes([5, 0, 0]))  # the end of the archive: the decoder reads ahead of a block into it


def read_vint(data, at):
    value = shift = 0
    while True:
        byte = data[at]
        at += 1
        value |= (byte & 0x7F) << shift
        if byte < 0x80:
            return value, at
        shift += 7


def renamed_member(rar, start, rename):
    """The file header at `start` of a RAR5 made by RAR with its name passed through `rename`, header CRC32 rewritten,
    and its packed data as it is: (bytes, offset after the member), or None when the block there is not a file."""
    size, body = read_vint(rar, start + 4)
    header = rar[body : body + size]
    kind, at = read_vint(header, 0)
    if kind != 2:
        return None
    flags, at = read_vint(header, at)
    assert flags & 2, 'a file header with a data area'
    if flags & 1:
        _, at = read_vint(header, at)  # the size of the extra area
    packed, at = read_vint(header, at)
    file_flags, at = read_vint(header, at)
    _, at = read_vint(header, at)  # unpacked size
    _, at = read_vint(header, at)  # attributes
    at += 4 * bool(file_flags & 2) + 4 * bool(file_flags & 4)
    _, at = read_vint(header, at)  # compression info
    _, at = read_vint(header, at)  # host OS
    length, name_at = read_vint(header, at)
    name = rename(header[name_at : name_at + length].decode()).encode()
    renamed = header[:at] + vint(len(name)) + name + header[name_at + length :]
    data_start = body + size
    return block(renamed) + rar[data_start : data_start + packed], data_start + packed


def game_around(rar, name):
    """A RAR5 that holds the one file of the archive `rar` (made by RAR) as `name`, next to the small stored files a
    game root needs: the file's header is rewritten (name, header CRC32), its packed data is kept as it is."""
    assert rar.startswith(b'Rar!\x1a\x07\x01\x00')
    size, body = read_vint(rar, 8 + 4)  # the main header: CRC32, size
    main_end = body + size
    member, end = renamed_member(rar, main_end, lambda _: name)
    return rar[:main_end] + stored_game_files() + member + rar[end:]


def solid_game_around(rar, folder, program=True):
    """The same for a solid archive of many files: every file of `rar` goes under `folder` (a path ending in /);
    program=False when the archive holds the game's PROGRAM folder itself."""
    assert rar.startswith(b'Rar!\x1a\x07\x01\x00')
    size, body = read_vint(rar, 8 + 4)
    main_end = at = body + size
    members = []
    while member := renamed_member(rar, at, lambda name: folder + name):
        members.append(member[0])
        at = member[1]
    return rar[:main_end] + stored_game_files(program) + b''.join(members) + rar[at:]


def stored_game_files(program=True):
    """The small stored files that, beside a game's resources, make a game root."""
    files = [('engine.ini', b'[engine]\n')] + [('PROGRAM/game.c', b'void game() {}')] * program
    return b''.join(file_header(n, c, len(c), zlib.crc32(c)) for n, c in files)
