# Audio backend (miniaudio)

The miniaudio backend (`service_backend.cpp`) is the only SoundService implementation on Android and the
Linux host. It opens an explicit real-device backend list (Android AAudio/OpenSL ES; no null fallback) or
renders offline PCM for tests. A device that refuses to start or stop is logged
(`Audio device did not start: ...`) and the mixer stays silent until the next activation.

## Sources and licences

`tests/audio/run.py` downloads the sources into the ignored build directory and verifies their SHA256:

- miniaudio 0.11.23 (`mackron/miniaudio` tag), SHA256
  `7e4f3f13c8fe66df2080ac3dd12a89193e3c2463cb7f067c798abd7331cd8ee6`; use its MIT-0 alternative.
- stb_vorbis (`nothings/stb` commit `2c980bb59875b0d32144a71867fbdebb2f77cd20`), SHA256
  `4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636`; use its MIT alternative.

Distributed binaries retain both notices and the patches in `tools/android/patches/miniaudio-0.11.23-*.patch`
(`error-cleanup`, `custom-decoders-last`, `resampler-blocks`), which are applied to a build copy only. Vorbis floor-0 and chained streams
are unsupported.

## FFmpeg decoding backend

`ffmpeg_decoder.cpp` is a miniaudio decoding backend on the engine's FFmpeg (`cmake/ffmpeg.cmake`, the build that plays
the game videos) for what miniaudio's decoders do not open: WMA in ASF (Caribbean Legend's street noise), and audio in
Matroska/WebM and AVI. It recognises a file by its content and is given both to the header probe (`Mixer::load`) and
to the resource manager (`Backend`), so decoded samples and streams read the same. `custom-decoders-last.patch` makes
miniaudio ask it after its own decoders (it asks custom backends first): wav, mp3 and ogg open as they did, at the same
cost. A file nothing opens is refused with the reason (the container or the codec, e.g. "audio codec flac ... has no
decoder in this FFmpeg build"); there is no fallback to another file. The decoders the FFmpeg build has are listed in
`tools/ffmpeg/README.md`.

The length is the one the container declares; reads deliver exactly that many frames (silence after a decoder that
ends early, a cut after one that runs on), so length, cursor, seek and loop agree. A seek decodes forward from the
cursor, or from the start for a backward one: exact, at the cost of the distance.

## Tests

```sh
python3 tools/ci/run_host_tests.py --only audio audio.sanitize
```

(`tests/audio/run.py` builds the library with the host compiler and runs `audio-probe`, `audio-service-check` and
`audio-ffmpeg-check`; the host checks give it the patched miniaudio and the engine's FFmpeg.)

Prerequisites: C++17 compiler, Python 3, ffmpeg with libmp3lame, libvorbis, wmav2 and flac. Fixtures are synthesized;
no game assets are used. `audio-probe <fixture-directory> --device` (`tests/audio/probe.cpp`) opens the real audio
output; on Android deploy the ARM64 binary, fixtures and matching `libc++_shared.so` and set `LD_LIBRARY_PATH`.

## Which voices sound

Of all the voices played, at most 64 are mixed: by priority, then by loudness at the listener. The rest pass in time
and sound from there when they come in. A voice under -60 dB is never one of the 64, and a streamed one gives its place
only to a voice four times louder, as reopening its file is work. In a sea battle the loops of distant ships are
otherwise closed and opened again with each shot.

## engine.ini `[sound]`

- `cache_mb` (4..512, default 48): LRU budget of decoded samples (16-bit, at 48 kHz); samples in use are never evicted.
- `stream_threshold_mb` (1..64, default 2): decoded samples longer than this are streamed.
- `async_decode` (default 1): files are made (a bank's sample), read, decoded, opened as streams and closed on a worker
  thread, a voice standing at its start until then; `0` does it in `SoundPlay` on the game thread.
