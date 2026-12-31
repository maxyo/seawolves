# Safe game archive import library

`libstorm_archive.so` reads installer/archive **data** into an empty private staging directory. It never
launches an installer, loads an extracted library, evaluates installer scripts or applies registry/run
entries, and there is no external-helper fallback.

The Android app owns document selection, copying SAF documents into private input storage (one directory per
source set) and publishing a validated staging directory. Delete a failed/cancelled staging directory in full.
Never extract into a live game, saved-game directory or an existing game set.

## Build and package

```sh
python3 android/archive/build.py \
  --build-dir /absolute/build/archive-loader/ndk \
  --ndk /absolute/android-ndk-r30 --jobs 4
```

The script takes the SHA-256-pinned upstream releases declared in `sources/CMakeLists.txt` (fetched once per
machine into the shared source copies of `storm_fetch_declare`, `cmake/StormBuildCache.cmake`; the fixes in
`patches/` applied in the build directory's own view, so an edited patch reaches the next build) and links
`output/libstorm_archive.so` for Android API 26 (16 KiB ELF alignment, shared libc++). Package that `.so`, the
engine's matching `libc++_shared.so` and the notices in `licenses/` (the build checks they are the pinned
releases' own). Omit `--ndk` for a host library. Standalone CMake expects the pinned sources and prepared prefix
from `build.py`.

### Patches

- `innoextract-1.9-bounds.patch`: bounds on untrusted installer metadata (string length, entry and image
  counts, total parsed metadata, LZMA dictionary size), reported as the reader's own `Failure` with its status
  (`inno_bounds.hpp`), and the fix of innoextract 1.9's unbounded volume signature loop.
- `libarchive-3.8.10-no-exit.patch`: libarchive's fatal-error hook unwinds to the reader instead of exiting the
  app, also on the one out-of-memory `abort()`.
- `libarchive-3.8.10-undecryptable-zip.patch`: a ZIP entry no passphrase can open in this build (WinZip AES
  without a crypto library, PKWARE strong encryption) fails with `ENOTSUP`, so the reader tells it from a wrong
  password by the error code.
- `libarchive-3.8.10-rar5-large-dictionary.patch`: RAR5 dictionaries up to 1 GiB (the format's own maximum)
  instead of 64 MiB, within the memory the caller allows (`window-memory` option, set from the call's
  `memoryBytes` less what the decoder's block read-ahead and filter output keep free): the match distance can no
  longer wrap, the window-sized filter buffer nothing used is not allocated, and what the header declares beyond what is
  implemented (larger exponents, RAR 7's extension bits, another compression version) is refused instead of
  decoded as version 0. A refusal is `UNSUPPORTED_COMPRESSION` (13) with the memory needed and allowed. The same
  patch ends an empty member of a solid archive without decoding (libarchive read the next header as a block), and a
  member whose last bytes leave through a filter when the decoder reaches the end of its stream (libarchive read
  the next member's header as a block).

## Android JNI contract

Class `org.stormengine.port.NativeArchives`, `System.loadLibrary("storm_archive")`.

```java
static native Result discover(String source, String emptyScratch, String passwordOrNull,
                              AssetManager patchLayerOrNull, long[] limits, Progress callbackOrNull);
static native Result patchLayer(AssetManager patchLayer);
static native Result removeTree(String absolutePath);
static native String checkSave(String path);
static native String unsafePath(String relativePath); // null: safe by safe_names.hpp, else why not
static native String unsafeName(String name);         // the same for one name
static native boolean carriedSaveName(String name);   // the engine's rules for names in a save folder
static native boolean reservedSaveName(String name);
static native String foldedSaveName(String name);
static native Result extractRoot(String source, String scratch, String passwordOrNull,
                                 String rootId, String emptyPrivateStaging,
                                 long[] limits, Progress callbackOrNull);
static final class Result {
    final int status; final String error; final String document; // document: null when there is none
    static Result of(int status, String error, String document); // made by the JNI bridge
}
interface Progress {
    boolean onProgress(int stage, String path, long bytes, long totalBytes, long filesCreated);
}
```

Calls are synchronous (use a worker thread). The callback runs on that thread and returns **true to
cancel**; it may fire with an empty path, and `filesCreated` counts opened output files. Results are
`Result`s (status, error, document; `removeTree` has no document); success is only status 0 from
`extractRoot`. The error is a message for the log: the status and the result document say what happened, and the
app decides by them alone (its `ArchiveStatus` holds the codes by name). Both the C enum of `storm_archive.h` and
`ArchiveStatus` are generated from `tools/android/app_contract.json` (`archive_status`).

| Status | Meaning |
|---|---|
| 0 | Success |
| 1 | Input/output failure |
| 2 | Unsupported archive, installer version, or feature |
| 3 | Unsupported executable installer; no code was run |
| 4 | Encrypted input a password may open (see passwords) |
| 5 | Invalid/corrupt input, unsafe path/link, duplicate, conflicting roots, or source changed since discovery |
| 6 | Entry, byte, size, ratio, depth or time limit |
| 7 | Cancelled |
| 8 | Missing volume: `extractRoot` names them, `{"missing_volumes":[…]}` |
| 9 | Required game structure missing |
| 10 | Not enough free storage |
| 11 | Encrypted input no password opens in this reader (see passwords) |
| 12 | The reader's memory ran out (`memoryBytes` of codec allocations, or a larger installer dictionary) |

Statuses 4, 6, 7 and 10 to 12 end the call; other container failures during discovery become `issues`.

### The list of games

Class `org.stormengine.port.GameLibrary` (`library_jni.cpp`): the application's games by the engine's own rules
(`platform/app_games.hpp`), in this library because the launcher asks them without loading the engine. An error is an
`IOException`; a list that a full disk does not take is none, it is returned with `saved: false`. `tests/library` builds
this part alone for a host JVM, with a library that kills the process at a chosen change of the file system, fails that
change, or fails every one from it on.

### discover

Finds **every complete game root** (a folder holding `engine.ini`, `PROGRAM/` and `RESOURCE/`, ASCII
case-insensitive). `source` is a directory (searched recursively) or one file in a directory (only that file
and its own volumes are read). It recognises loose folders, ZIP/7z/RAR/tar(.gz/.bz2/.xz)/CAB/ISO archives by
signature, Inno Setup installers with sibling volumes, multi-volume sets (`game.7z.001`, `game.part1.rar`,
`game.rar` + `game.r00`; split ZIP `.z01` is unsupported; the rules, shared with the torrent library, are in
`volume_names.hpp`) and containers inside containers up to `maxDepth`
levels (members written to `scratch/<n>/`). Each root is a separate candidate; roots are never merged.

```json
{"candidates":[{"id":"…","kind":"archive","format":"zip","location":["download.zip","repack.7z"],
   "root":"Game/","title":"…","version":"…","languages":["english","russian"],
   "default_language":"russian","file_count":46418,"unpacked_bytes":12734518486,
   "patch_markers":["Patch_1.3_readme.txt"],"ready":true,"missing_volumes":[],
   "identified":true,"patch_set":{"id":"teho-1.7.3-x64","version":"ver. 1.7.3 (26.11.21) x64"},
   "tested_versions":["ver. 1.7.3 (26.11.21) x64"]}],
 "patch_sets":[{"id":"teho-1.7.3-x64","game":"…","version":"ver. 1.7.3 (26.11.21) x64",
   "identify":["program/_lsc_on_off.h"]}],
 "issues":[{"location":["menu.exe"],"status":3,"error":"…","missing_volumes":[]}],
 "partial_roots":[{"location":["half.zip"],"root":"Game/","has_engine_ini":false,
   "has_program":true,"has_resource":true}],
 "scratch_bytes":3624000000}
```

`kind` is `folder`, `archive` or `inno`; an Inno root with missing volumes is `ready:false` and names them.
`file_count`/`unpacked_bytes` are exactly what `extractRoot` writes.

**Script patch identification.** The layer is the engine's script patch layer (`storm_archive_layer`; the
app's is the APK's `assets/script-patches`, read through the AssetManager it passes; host checks read a
directory with `storm_archive_layer_directory`; engine `src/libs/util/include/platform/layer_files.hpp`,
`tools/script_patches/README.md`). Discovery loads it as the engine does and identifies every copy with the
engine's own rule, `script_patches::identify`, over the copy's identify files (whole files up to 1 MiB, keyed
as the engine's resource index keys the installed file): the launcher's verdict and the set the engine
applies at start-up cannot differ. Per candidate, `identified` says the identify files were read (loose
folders and random-access archives: ZIP, ISO, CAB) and `patch_set` is the set that identifies the copy, or
`null` when no set does (the game would run unpatched). Copies inside installers and solid archives (7z, RAR,
tar) are not read before extraction: `identified:false`, `patch_set:null` (unknown, not "untested"); an
identify file over 1 MiB is unknown as well. `tested_versions` are the versions of the sets for the game the copy
names itself (`title` equal to the set's `game`), which the launcher names when no set identifies the copy; empty
for another game and for a copy not identified. `patch_sets` lists the layer's sets. A `null` layer means the caller does not identify copies (the archive host checks, and
the app's download-library check «does this set hold a game»): every candidate is `identified:false` and
`patch_sets` is `null`. A layer path that is not a directory fails with status 1, a damaged layer (or two
sets identifying one copy) with status 5; neither is ever reported as "no set".

`patchLayer(assets)` returns the document `{"patch_sets":[…]}` (the same entries) for a caller that
copies a copy's identify files itself before discovery (the app's picked-folder import).

### extractRoot

Writes exactly the root named by the opaque `id` (from the same source and scratch) into an empty staging
directory as `RESOURCE/`, `PROGRAM/`, `engine.ini`, `options`; wrappers and other files are skipped,
executable/library/shell extensions are excluded. The caller deletes scratch afterwards.

### removeTree

`removeTree(path)` returns its status after removing the file or tree at an absolute path (nothing to do
when it is absent). It works on the bytes of each name and never follows a link, so it removes trees that Java
cannot list: a directory written by an older reader with names that are not UTF-8 (ART's `File.list` aborts on them
under CheckJNI and garbles them otherwise). The app removes its import transaction directories with it.

### Save names

`carriedSaveName(name)`, `reservedSaveName(name)` and `foldedSaveName(name)` answer by the engine's own rules for the
names in a save folder (`src/libs/core/src/save_trash.hpp`, `platform/storage.hpp`): which names the save export and
restore carry, which are the engine's working files, and how a name compares. The app keeps no copy of them.

### checkSave

`checkSave(path)` returns null when the engine would load the save at `path`, else the reason, which names the
field of the save layout at fault (`packedSize`, `extOffset`, …). It runs the engine's own reader
(`src/libs/core/src/save_file.hpp` `checkFile`: size limit, script state, extended data) and only reads the file.
«Восстановить сохранение» refuses a file with it before anything is written to the saves.

### Limits, space, passwords

`long[9]`, all positive: `[totalBytes, fileBytes, entries, seconds, scratchBytes, maxDepth, maxRatio,
reserveBytes, memoryBytes]` (`storm_archive_source_limits`); the app passes 64 GiB, 4 GiB, 200000, 3600, 32 GiB, 3,
100, 64 MiB and what the device gives (`ArchiveInstaller`: the ActivityManager's available memory less its
low-memory threshold, at least 768 MiB). Decoded bytes of one container
may not exceed `maxRatio` × its input size + 1 MiB. Free space must cover the data plus `reserveBytes`;
status 10 returns `{"no_space":{"step":"nested"|"install","needed_bytes":N,"available_bytes":M}}`.

Encrypted input returns `{"encrypted":{"location":[…],"password_given":bool}}` with status 4 when a password may
open it, ZIP's traditional (ZipCrypto) encryption: pass the password to both calls (a wrong one shows as status 4
again, from `extractRoot` when the ZIP's directory is not encrypted). Status 11 is encryption no password opens:
libarchive is built without a crypto library, so it decrypts nothing of 7z and RAR (data or headers), nor WinZip
AES or PKWARE strong encryption (they fail with `ENOTSUP`, `patches/`), nor encrypted Inno installers. The reader
decides by the format, the entries' encryption flags and libarchive's error code, never by a message. Archive/codec
memory is capped at `memoryBytes` (one process-wide cap, set by each call); some installers use a 512 MiB LZMA
dictionary, so expect memory pressure on low-memory phones (status 12). A RAR5 dictionary is held whole for the
unpack (window and filter buffer, committed at once): the reader refuses one the cap cannot hold with status 13.

## Formats

* Inno Setup via innoextract 1.9 (Unicode versions through 6.0.5; ANSI and unknown versions fail). Only
  literal `{app}` paths; no GOG Galaxy reassembly, external file entries, component selection or multipart
  logical files. All `.bin` volumes must sit beside `setup.exe` with their exact names.
* ZIP/ZIP64, 7z, tar variants, Microsoft CAB, RAR/RAR5, ISO9660 via libarchive 3.8.10 (codecs: zlib, bzip2,
  liblzma, built-ins). Not every RAR/CAB/7z variant is supported.
* Generic EXE/SFX, NSIS, MSI, InstallShield CAB and unknown packers are unsupported.

Paths must be relative, without traversal, control characters (C0, DEL, C1), drive/ADS colons, empty components
or trailing dots/spaces (1024 bytes, 32 components, 255 bytes per component). Links, special files, existing
outputs and ASCII case collisions are rejected. These checks run on the decoded name (below).

## Entry names

Every name the reader validates, reports or writes is UTF-8: a folder import of the same game copy gives the same
names. libarchive converts names to the calling thread's locale and is built without iconv: on Android that is
UTF-8, on a glibc host whatever the process set (under the C locale every Unicode name would fail), so the reader
runs it under `C.UTF-8` (`uselocale`, its own thread only) and reads the same everywhere. libarchive then gives
UTF-8 for the formats that store Unicode names: 7z, RAR 5, RAR 4 Unicode names,
ZIP with the UTF-8 flag (bit 11) or the Info-ZIP Unicode path field, pax, Joliet. A name that is not valid in its
declared encoding is an error naming the entry.

Other formats store names in a code page they do not record: ZIP without the flag (the format says DOS, which is
what Windows' ZIP folders, 7-Zip and WinRAR write on a Russian system), RAR 4 without Unicode names, tar, CAB and
plain ISO 9660. A name there that is valid UTF-8 is taken as UTF-8; any other name is read as Russian DOS (CP866)
and as Windows (CP1251) text, and the reading that is Cyrillic text wins: every byte above 0x7F a Cyrillic letter
of Russian, Ukrainian or Belarusian or one of `№ « » – —`, no word mixing Latin and Cyrillic letters, and the most
letters. When both readings are equally good (a lower-case word of the letters а–п in CP1251 reads as р–я in
CP866), CP866 is taken. A name that reads as neither is an error naming the entry (`\xNN` for its bytes); it is
never written under a guessed or raw name. The reader logs, per container, how many names it read in which code
page (tag `StormArchive`). Names in other legacy code pages (KOI8-R, Western, CJK) are not recognised: they fail,
or, when their bytes happen to form Cyrillic words (KOI8-R), are read as CP1251. libarchive's own `hdrcharset`
option would need iconv, which Android's libc offers only from API 28 and without these code pages; the two
tables are in `names.cpp`.

## Tests

`python3 tools/ci/run_host_tests.py --only archive` (or `tests/archive/run.py --build-dir DIR`) builds the host
reader with `build.py --host-testing` and runs everything below except the local-installer cases. By hand:

```sh
# formats and adversarial fixtures (discover, then extract_root, as the app imports)
python3 android/archive/tests/test_archives.py --library /absolute/build/reader/libstorm_archive.so -v
# discovery/nested extraction; host library built with -DSTORM_ARCHIVE_TESTING=ON (simulated free space)
python3 android/archive/tests/test_discovery.py --library /absolute/build/reader/libstorm_archive.so \
  [--libarchive-tests <libarchive of build/pinned/sources.json>/libarchive/test] [--inno-installer /absolute/setup.exe] -v
# entry names that are not UTF-8, Unicode names under the C locale, tree removal
python3 android/archive/tests/test_names.py --library /absolute/build/reader/libstorm_archive.so \
  [--libarchive-tests <libarchive of build/pinned/sources.json>/libarchive/test] -v
# allocation failures (STORM_ARCHIVE_TESTING=ON, host only)
python3 android/archive/tests/test_oom.py --library /absolute/build/reader/libstorm_archive.so \
  --report /absolute/build/archive-oom.json
```

The RAR5 cases of `test_archives.py` write their archives by code (`tests/rar5_fixture.py`: the real container and a
real LZ77 block that libarchive's decoder reads; no `rar` program is needed), so a window of any declared size runs.
`build.py --host-testing --sanitize` builds the host reader under AddressSanitizer and UBSan (undefined behaviour
aborts); run the tests with `LD_PRELOAD="$(cc -print-file-name=libasan.so) $(cc -print-file-name=libstdc++.so)" ASAN_OPTIONS=detect_leaks=0` (without libstdc++ preloaded ASan aborts at the first C++ exception).

`--inno-installer` adds a local reference Inno 5.6 installer (missing volumes, damaged volumes, cancellation); no
game assets are in the tests. Host JNI check:

```sh
cmake -S android/archive -B /absolute/build/reader -DSTORM_ARCHIVE_HOST_JNI=ON
cmake --build /absolute/build/reader --parallel 4
javac -d /absolute/build/jni-test android/archive/tests/NativeArchives.java
java -Xcheck:jni -Djava.library.path=/absolute/build/reader \
  -cp /absolute/build/jni-test org.stormengine.port.NativeArchives
```

## Upstream and licenses

Versions, URLs and SHA-256 digests are pinned in `sources/CMakeLists.txt`; the original notices are in `licenses/`.

| Dependency | License | Upstream |
|---|---|---|
| innoextract 1.9 | zlib | https://constexpr.org/innoextract/ |
| libarchive 3.8.10 | BSD notices in COPYING | https://www.libarchive.org/ |
| XZ liblzma 5.8.4 | 0BSD | https://tukaani.org/xz/ |
| bzip2 1.0.8 | bzip2 BSD-style license | https://sourceware.org/bzip2/ |
| Boost 1.90.0 filesystem/iostreams/headers | BSL-1.0 | https://www.boost.org/ |
| zlib 1.3.2 | zlib | https://zlib.net/ |
| zstd 1.5.7, its decoder (pin `zstd`, `cmake/zstd.cmake`; the save check of `save_file.hpp`) | BSD-3-Clause | https://github.com/facebook/zstd |
