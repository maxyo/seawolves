# FFmpeg for in-game video and sounds

`build.py` builds the minimal FFmpeg used by `src/libs/video` and by the audio library's decoding backend
(`android/audio/ffmpeg_decoder.cpp`: sounds miniaudio cannot open) from the pinned source
(pin `ffmpeg` in `pins.json`, fetched by `cmake/ffmpeg.cmake`). CMake runs it at
configure time (`cmake/ffmpeg.cmake`); `tests/video/run.py` runs it for the host check.

## Cache

A build is stored under `<cache>/<target>-<key>/` (`include/`, `lib/`, `configure.txt`,
`COPYING.LGPLv2.1`). The key hashes the source revision, the configure flags, the first line of
the compiler's `--version` (its identity, not the NDK's directory) and `BUILD_FORMAT` in `build.py`; any change builds a new prefix, an unchanged one is reused
by every build directory and worktree pointing at the same cache. The default cache is
`$STORM_DEPS_CACHE/ffmpeg-cache` (`~/.cache/storm-deps/ffmpeg-cache`); override with
`-DSTORM_FFMPEG_CACHE=`. A lock file serialises concurrent builds of one target. Compiles go
through `tools/ccache/launcher` (not part of the key; see `tools/ccache/README.md`).

## Licence

LGPL-2.1-or-later only: no `--enable-gpl`, `--enable-version3` or `--enable-nonfree`.
`build.py` fails unless the configured `FFMPEG_LICENSE` is "LGPL version 2.1 or later". The
libraries ship as unmodified shared objects so that they can be replaced. Notice for the APK:
`third_party/licenses/FFmpeg-LGPL-2.1.txt`; the build's `configure.txt` is packaged next to it
as `FFmpeg-configure.txt`.

## Configure flags

Common to every target:

```text
--disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network
--disable-avdevice --disable-avfilter --disable-debug
--enable-shared --disable-static --enable-pic
--enable-avcodec --enable-avformat --enable-swscale --enable-swresample --enable-pthreads
--enable-demuxer=asf,avi,matroska
--enable-decoder=wmv3,vc1,wmv2,wmav2,wmapro,mp3float,vp8,vp9,vorbis,opus
--enable-parser=mpegaudio
```

Each component is there because a game video needs it (ffprobe over the game files;
`tests/video/run.py --game-videos` decodes every one of them):

| component | game files |
| --- | --- |
| demuxer `asf`, decoder `wmav2` | TEHO `RESOURCE/VIDEOS/*.wmv` except `Pirate.wmv` and `court.wmv`; Caribbean Legend's `Resource/Sounds/Outside/Market.wma` (WMA2 in ASF, the sound backend) |
| decoder `wmv3` (pulls in `vc1`) | TEHO AkellaLogo, Blackmark, Title, Credits_ru, intro_Sharle, Door, England, France, Holland, Spain, Jessika, Reef, Outro_home, Outro_stay, Pirate, court (640x480 / 640x384, VC-1 Main) |
| decoder `wmv2` | TEHO Artefact, BlackPearl, Idol, Temple (640x384), Ending, Siege, VDDrepair (720x480) |
| decoder `wmapro` | TEHO Jessika (ASF), court (AVI, WMA Pro 48 kHz without its codec header: repaired by the player, `src/libs/video/README.md`) |
| demuxer `avi` | TEHO Pirate, court (`.wmv` name, RIFF AVI inside) |
| decoder `mp3float`, parser `mpegaudio` | TEHO Pirate (MP3 24 kHz stereo in AVI; the AVI demuxer splits the chunks into MP3 frames with the parser) |
| demuxer `matroska` (WebM), decoders `vp9`, `vorbis` | WebM videos of later games on this engine, `Resource/Videos/*.webm` (VP9 1920x1080, Vorbis 48 kHz) |
| decoder `vp8` | the same games' VP8 + Vorbis videos |
| decoder `opus` | the same games' VP9 + Opus videos (`Resource/Videos/tutorial/*.webm`) |

`vc1` costs nothing extra: FFmpeg's `wmv3` decoder is the VC-1 decoder. Other bitstream filters and
parsers the decoders need (e.g. `vp9_superframe_split`) come with the decoders' own dependencies. No
protocols: the player reads through its own I/O callbacks. `tests/video/run.py` checks that every
software decoder of the player's policy (`kPolicy`, `src/libs/video/src/player.cpp`) is in `build.py`'s decoder list.

`android-arm64` adds:

```text
--enable-cross-compile --target-os=android --arch=aarch64 --cpu=armv8-a
--enable-jni --enable-mediacodec --enable-decoder=vp8_mediacodec,vp9_mediacodec
--extra-ldflags=-Wl,-z,max-page-size=16384
```

MediaCodec gives hardware VP8/VP9 decoding (policy: `src/libs/video/README.md`); the
libraries link `libmediandk.so` and `libandroid.so` from the platform. The NEON assembly is on.
The 16 KiB page alignment is required of every library in the APK.

`android-x86_64` (emulator debug builds only; release APKs are arm64) has the same Android flags
with `--arch=x86_64 --disable-x86asm` instead of the arm64 CPU flags (no nasm on the development
hosts, so the x86 SIMD paths are off).

`host` adds `--disable-x86asm` (no nasm on the development hosts; the host build serves tests, the
desktop development build and the Linux packages; on an arm64 host the option changes nothing).

`windows-x86_64` (the Windows desktop engine, cross-compiled with mingw-w64: `x86_64-w64-mingw32-gcc` on `PATH`)
adds:

```text
--enable-cross-compile --target-os=mingw32 --arch=x86_64 --cross-prefix=x86_64-w64-mingw32-
--disable-x86asm --disable-pthreads --enable-w32threads --extra-ldflags=-static
```

Windows' own threads and the compiler's runtimes linked in: the DLLs (`bin/av*-<major>.dll`, import libraries `lib/lib*.dll.a`) need
nothing beside them but the system's. No nasm, as for `host`.
