# audio_import and storm-audio-import

The engine's reader of FMOD Studio banks (`*.bank`) and the host tool around it. No FMOD code, SDK or runtime is
used or linked. The library (`include/audio_import/audio_import.hpp`) finds the FSB5 images of a bank and remuxes
their Vorbis samples into standalone Ogg Vorbis, reads the string table (`*.strings.bank`, path/GUID pairs) and the
bank's event data (`readBankEvents`). Every malformed or unsupported input throws `ImportError` (nothing is skipped
silently).

## Dependencies

The library links zlib (CRC-32, the packed setup table) only: the Ogg framing and the Vorbis header packets are
written here (`ogg.hpp`), so the engine needs neither libogg nor libvorbis. The host tool
(`tools/audio-import`) adds libogg and libvorbis (BSD-3-Clause, pins `libogg` and `libvorbis` in `engine/pins.json`,
compiled by `tools/audio-import/cmake/xiph.cmake`) for the setup table and WAV encoding, and nlohmann/json; they
are never packaged. Licences: `engine/third_party/README.md`.

## Host tool and checks

```sh
cmake -S tools/audio-import -B build/audio-import -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/audio-import
build/audio-import/storm-audio-import bank <file.bank> <out-dir>      # *.ogg + manifest.json
build/audio-import/storm-audio-import strings <Master.strings.bank> <out.json>
build/audio-import/storm-audio-import events <file.bank> <Master.strings.bank> <out.json>
build/audio-import/storm-audio-import wav <in.wav> <out.ogg> [quality]  # default 0.5
build/audio-import/storm-audio-import scan <Banks-dir> <out-dir>      # all banks + string tables
build/audio-import/storm-audio-import setup-table <out.inc>           # the built-in Vorbis setup table
```

`manifest.json` lists each sample's file, channels, rate, frame count, FSB5 loop points and status. A sample that
fails is reported with its error and the tool exits non-zero. The host checks: `audio_import.check` (inputs made in
the check, decoded with stb_vorbis) and `audio_import.corpus` (every bank and WAV of the game in `$STORM_GAME_DIR`;
not run without one).

## Formats

**Bank.** RIFF form `FEV `. The `SNDH` chunk is an FMOD struct array
(`u16 count<<1|1`, `u16 element size` = 8) of absolute file offset and size of
each FSB5 image (stored in `SND ` chunks after alignment padding). The FSB5 is
located through this table, not by searching for its magic.

**FSB5** (as described by python-fsb5, MIT, Simon Pinfold, and the public
vgmstream notes): 60-byte header (64 for version 0), 64-bit sample headers
(frequency code, channels, data offset/16, frame count) with chained metadata
chunks (1 channels, 2 frequency, 3 loop start/end, 11 Vorbis setup CRC-32 plus
seek table; others are listed in `chunkTypes` and ignored), a name table and
the sample data. Only Vorbis (codec 15) is remuxed; the importer was written
here because no C/C++ library for FSB5 exists that fits the engine
(python-fsb5 is Python, fsbex is Rust, vgmstream is a full player).

**FSB5 Vorbis remux.** Sample data is `u16 size + packet` repeated, ended by
size 0. The three Vorbis header packets are rebuilt (below), a comment header
carries `TITLE`, `LOOPSTART`, `LOOPEND`, and the audio packets are copied
unchanged into Ogg pages with granule positions from
`vorbis_packet_blocksize` (first packet 0, then `+= (previous + current) / 4`).
The last granule is the FSB5 frame count, so decoders trim the encoder padding.

**Ogg.** Pages per RFC 3533 (CRC-32 polynomial 0x04c11db7); a page closes at 4096 body bytes or 255 segments,
the identification header has the first page to itself and the other two headers share the second. The
identification header is rebuilt from channels, rate and the setup's block sizes (bitrate hints zero); granule
positions come from each audio packet's mode and the setup's block flags.

**Vorbis setup headers.** FSB5 keeps only the CRC-32 of the setup packet.
The setup packet is a function of the encoder settings (libvorbis version, channels, rate band, quality band),
not of the audio. The build makes the table once per machine (`cmake/vorbis_setups.cmake`, into
`${STORM_DEPS_CACHE}/vorbis-setups-<key>`): the host tool runs the pinned libvorbis encoder over its whole quality
range (-0.1 .. 1.0 in hundredths) for mono and stereo at 44.1 and 48 kHz and keeps every distinct setup with its
block sizes and mode block flags (105 setups, 384 KB, 60 KB zlib-packed in the binary, inflated on first use). The
range is what the banks seen need: their 183 samples are mono or stereo at 48 kHz, and libvorbis makes the same setups
at 44.1 and 48 kHz. A sample whose CRC is not in the table fails with an error naming the CRC. No pre-extracted
third-party table (python-fsb5, vgmstream) is used.

**String table** (`STDT` chunk of `*.strings.bank`; layout derived from bank
data, no FMOD code): `u32` version 1; a struct array of 8-byte trie records
(`u24` label offset into the pool or `0xffffff` for an empty label, `u8` first
label char in lower case, `u24` first child record or string index for a leaf,
`u8` child count); a struct array of 16-byte GUIDs (`FMOD_GUID` layout) indexed
by string index; `u16` pool size and the NUL-terminated labels; `u16` count and
the `u24` record of each string index; `u16` count and the `u24` parent of each
record. A path is the concatenation of labels from the root to its leaf. The
parser checks the trie against both index tables.

**WAV.** RIFF/WAVE PCM 8/16/24/32-bit, float 32-bit, and
`WAVE_FORMAT_EXTENSIBLE` with those subformats; encoded with libvorbis VBR.

**Bank events** (`readBankEvents`; layouts derived from bank bytes only). Objects are LISTs whose chunks begin with
the object's GUID; arrays are `u16 count << 1 | flag` followed by `u16` element size when the count is not zero.
- `EVNT/EVTB`: event GUID, 16 bytes, timeline GUID, input bus GUID, master track GUID, ..., last 8 bytes min and max
  distance (`f32`).
- `TMLN/TLNB`: timeline GUID, two arrays of placements (`{instrument GUID, u32 start, u32 length}`, frames at
  48 kHz), `u16`, an array of 26-byte regions (`{GUID, u32 start, u16, u32 end}`; the first one is the loop region).
- `WAIT` (`WAIB`: instrument GUID, waveform GUID) and `MUIT` (`MUIB` GUID; `PLST`: `u32` count, `u32` mode, array
  of `{instrument GUID, f32 weight %}`), each with `INST`: owner GUID, `f32` volume dB, `f32` pitch semitones,
  `i32` loop count (-1 endless), 8 bytes, `f32` play probability %, ..., at 84 `u16` 0x18 and the track GUID.
- `WAVS/WAV `: waveform GUID, `u32`, `u16` FSB5 image, `u16` sample index, ...
- `GBUS`/`MBUS` (track, event master): `GBSB`/`MBSB` GUID; `BUS `: `u32`, `u32`, two arrays of effect GUIDs, `u16`,
  `f32` volume dB.
- `PARM/PRMB`: parameter GUID, `u32` kind (16: listener distance), `u32`, `u16` name length, name (no NUL), `f32`
  minimum, `f32` maximum.
- `PMLO`: `PMLB` (GUID, parameter GUID), `CTRO` (array of controller GUIDs). `CTRS/CTRL`: GUID, target GUID
  (track, master, instrument or effect), curve GUID, `u32` property (0: volume dB; 1000 and up: effect settings).
  `CRVS/CURV`: GUID, GUID, array of 16-byte points `{f32 x, f32 y, f32 shape, u32}`.
Not interpreted: point shapes, modulators (`MODU`), effects (`BEFF`), transitions (`TRNB`), buses' routing.

## Limitations

Only Vorbis FSB5 banks are converted (PCM/MPEG/other codecs raise an error).
Of the event logic only what "Bank events" lists is read; snapshots and effects are not. Strings tables larger than the
`u16` counts allow have not been seen and are rejected by the size checks.
