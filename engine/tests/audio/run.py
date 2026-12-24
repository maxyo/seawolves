#!/usr/bin/env python3
"""Isolated synthetic audio checks; no game data, SDK download or terms acceptance. The audio library is linked with the
engine's FFmpeg (--ffmpeg: its prefix), as the engine links it."""

import argparse
import os
import pathlib
import shutil
import struct
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser()
p.add_argument('--build-dir', type=pathlib.Path, default=ROOT / 'build/audio')
# The pinned miniaudio as the engine compiles it, patched (tests/CMakeLists.txt passes the build's copy).
p.add_argument('--miniaudio', type=pathlib.Path, required=True)
p.add_argument('--ffmpeg', type=pathlib.Path, required=True)
p.add_argument('--cxx', default=os.environ.get('CXX', 'g++'))
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
if shutil.which("ffmpeg") is None:
    raise SystemExit("Host audio tests require ffmpeg with libmp3lame, libvorbis, wmav2 and flac encoders.")
build = a.build_dir.resolve()
build.mkdir(parents=True, exist_ok=True)
miniaudio = a.miniaudio.resolve()
ffmpeg = a.ffmpeg.resolve()

# A check that cannot finish (a decoder or stream worker that stops making progress) fails after this many seconds.
DEADLOCK_GUARD = 300


def run(cmd, timeout=None):
    subprocess.run(list(map(str, cmd)), check=True, timeout=timeout)


flags = ['-std=c++17', '-O1', '-g', '-pthread', '-I' + str(miniaudio), '-I' + str(miniaudio / 'extras'),
         '-I' + str(ROOT / 'android/audio'), '-isystem', str(ffmpeg / 'include')]
libraries = ['-L' + str(ffmpeg / 'lib'), '-Wl,-rpath,' + str(ffmpeg / 'lib'), '-lavformat', '-lavcodec', '-lswresample',
             '-lavutil', '-ldl', '-lm']
if a.sanitize:
    flags += ['-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
run([a.cxx, *flags, '-c', ROOT / 'android/audio/implementation.cpp', '-o', build / 'implementation.o'])
run([a.cxx, *flags, '-Wall', '-Wextra', '-Werror', '-c', ROOT / 'android/audio/ffmpeg_decoder.cpp', '-o',
     build / 'ffmpeg_decoder.o'])
run(
    [
        a.cxx,
        *flags,
        build / 'implementation.o',
        build / 'ffmpeg_decoder.o',
        ROOT / 'tests/audio/probe.cpp',
        '-Wl,--no-undefined',
        *libraries,
        '-o',
        build / 'audio-probe',
    ]
)
run(
    [
        a.cxx,
        *flags,
        build / 'implementation.o',
        build / 'ffmpeg_decoder.o',
        ROOT / 'android/audio/service_backend.cpp',
        ROOT / 'tests/audio/service.cpp',
        '-Wl,--no-undefined',
        *libraries,
        '-o',
        build / 'audio-service-check',
    ]
)
run(
    [
        a.cxx,
        *flags,
        build / 'implementation.o',
        build / 'ffmpeg_decoder.o',
        ROOT / 'android/audio/service_backend.cpp',
        ROOT / 'tests/audio/ffmpeg.cpp',
        '-Wl,--no-undefined',
        *libraries,
        '-o',
        build / 'audio-ffmpeg-check',
    ]
)
fixtures = build / 'fixtures'
fixtures.mkdir(exist_ok=True)
# All codec files derive from our generated mono sine wave.
run(
    [
        'ffmpeg',
        '-nostdin',
        '-v',
        'error',
        '-y',
        '-f',
        'lavfi',
        '-i',
        'sine=frequency=440:sample_rate=48000:duration=3',
        '-ac',
        '1',
        '-c:a',
        'pcm_s16le',
        fixtures / 'tone.wav',
    ]
)
for ext, codec in [('mp3', 'libmp3lame'), ('ogg', 'libvorbis')]:
    run(
        [
            'ffmpeg',
            '-nostdin',
            '-v',
            'error',
            '-y',
            '-i',
            fixtures / 'tone.wav',
            '-c:a',
            codec,
            fixtures / ('tone.' + ext),
        ]
    )
for ext, codec in [('wav', 'pcm_s16le'), ('mp3', 'libmp3lame'), ('ogg', 'libvorbis')]:
    run(
        [
            'ffmpeg',
            '-nostdin',
            '-v',
            'error',
            '-y',
            '-i',
            fixtures / 'tone.wav',
            '-ar',
            '44100',
            '-c:a',
            codec,
            fixtures / ('tone441.' + ext),
        ]
    )
# WMA in ASF (what the game's street noise is), a codec the engine's FFmpeg has no decoder for (FLAC in Matroska) and a
# file that is no audio at all.
for name, rate in [('tone', 48000), ('tone441', 44100)]:
    run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-i', fixtures / 'tone.wav', '-ar', rate, '-c:a', 'wmav2',
         fixtures / (name + '.wma')])
run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-i', fixtures / 'tone.wav', '-c:a', 'flac', fixtures / 'tone.mka'])
# tone.wma with the play duration of its ASF header (File Properties object: after the object's GUID and size, the file
# id, file size, creation date, packet count; then play duration, send duration, preroll in ms) set shorter and longer
# than the audio in it.
header = bytearray((fixtures / 'tone.wma').read_bytes())
properties = header.index(bytes.fromhex('A1DCAB8C47A9CF118EE400C00C205365')) + 24 + 16 + 8 + 8 + 8
preroll_ms = struct.unpack_from('<Q', header, properties + 16)[0]
for name, seconds in [('short', 2), ('long', 3.5)]:
    struct.pack_into('<Q', header, properties, round(seconds * 1000 + preroll_ms) * 10000)
    (fixtures / f'tone_{name}.wma').write_bytes(header)
(fixtures / 'junk.bin').write_text('this is not audio\n' * 2000)
run([build / 'audio-probe', fixtures], DEADLOCK_GUARD)
run([build / 'audio-service-check', fixtures], DEADLOCK_GUARD)
run([build / 'audio-ffmpeg-check', fixtures], DEADLOCK_GUARD)

long_fixtures = build / 'long-fixtures'
long_fixtures.mkdir(exist_ok=True)
for ext, codec in [('mp3', 'libmp3lame'), ('ogg', 'libvorbis')]:
    run(
        [
            'ffmpeg',
            '-nostdin',
            '-v',
            'error',
            '-y',
            '-f',
            'lavfi',
            '-i',
            'sine=frequency=440:sample_rate=48000:duration=180',
            '-ac',
            '1',
            '-c:a',
            codec,
            long_fixtures / ('tone.' + ext),
        ]
    )
peaks = []
for directory in [fixtures, long_fixtures]:
    output = subprocess.check_output([str(build / 'audio-probe'), str(directory), '--stream-memory'], text=True)
    peaks.append(int(output.strip().split('=')[1]))
if peaks[1] - peaks[0] > 8192:
    raise SystemExit(f'Streaming memory grew by more than 8 MiB: {peaks}')
print(f'Two-stream peak RSS KiB (3s, 180s): {peaks}; growth <= 8 MiB PASS')
