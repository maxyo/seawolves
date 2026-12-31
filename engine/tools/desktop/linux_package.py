#!/usr/bin/env python3
"""Build the Release desktop engine and package it for players: seawolves-<VERSION>-linux-<arch>.tar.gz.

    linux_package.py --build-dir DIR --out DIR --max-glibc 2.34 --max-glibcxx 3.4.29 --max-cxxabi 1.3.13
                     [--jobs N] [--no-build]

A binary runs only on systems whose glibc and libstdc++ are at least as new as the newest symbol versions it was
linked against, so the release builds in a container of an old distribution (release.yml, job "linux", once per
architecture on a runner of that architecture) and this script refuses a package that needs more than the stated
versions. The package's architecture is the built engine's (ARCHES). Libraries built with the engine (FFmpeg,
mimalloc) are packaged in lib/; every other dependency must be one of SYSTEM or the architecture's dynamic loader,
which a desktop with an X11 or XWayland session has and which must come from the system (the GL libraries belong to
the driver, glibc and libstdc++ to the distribution). Any other dependency stops the packaging: it would fail on a
player's machine.

The archive: engine, the run script `seawolves`, lib/, layers/ and relief_models/ as the build makes them, the
licences (the repository's LICENSE and NOTICE, engine/third_party/licenses, the build's engine-licenses, licenses and
FFmpeg's configure.txt), README.txt and build-info.json (version, commit, dirty, platform, the versions it needs),
which the publication checks. Its entries are sorted and dated by the commit, so a rebuild of the same binaries
gives the same bytes. SHA256SUMS in --out names the archive.
"""
import argparse
import gzip
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile

ENGINE = Path(__file__).resolve().parents[2]
ROOT = ENGINE.parent
sys.path.insert(0, str(ENGINE / 'tools'))
from build_stamp import binary_stamp, checkout_stamp  # noqa: E402
from pins import sha256  # noqa: E402

# The ELF machine of the built engine (readelf -h) -> the package's platform, the dynamic loader it names and the
# architecture README.txt states.
ARCHES = {'Advanced Micro Devices X86-64': ('linux-x86_64', 'ld-linux-x86-64.so.2', 'x86-64'),
          'AArch64': ('linux-arm64', 'ld-linux-aarch64.so.1', 'arm64')}
# Built by this build (cmake/ffmpeg.cmake, cmake/host.cmake): packaged.
BUNDLED = ('libavformat.so.', 'libavcodec.so.', 'libswscale.so.', 'libswresample.so.', 'libavutil.so.',
           'libmimalloc.so.')
# The system's besides the dynamic loader (ARCHES): glibc, the compiler runtime, the GL dispatch libraries of the
# driver, X11, SDL2 and zlib.
SYSTEM = {'libc.so.6', 'libm.so.6', 'libmvec.so.1', 'libdl.so.2', 'libpthread.so.0', 'librt.so.1',
          'libstdc++.so.6', 'libgcc_s.so.1', 'libz.so.1', 'libSDL2-2.0.so.0',
          'libX11.so.6', 'libXext.so.6', 'libSM.so.6', 'libICE.so.6',
          'libOpenGL.so.0', 'libGLX.so.0', 'libGL.so.1', 'libEGL.so.1', 'libGLESv2.so.2'}
FAMILIES = ('GLIBC', 'GLIBCXX', 'CXXABI')
# readelf and ldd translate their output: parse it in the C locale.
C_LOCALE = dict(os.environ, LC_ALL='C')


def version_tuple(text):
    return tuple(int(part) for part in text.split('.'))


def run(*command, **kwargs):
    print('+', ' '.join(str(part) for part in command), flush=True)
    subprocess.run([str(part) for part in command], check=True, **kwargs)


def build(build_dir, jobs):
    # The configure step builds FFmpeg (cmake/ffmpeg.cmake): it takes the same job count.
    run('cmake', '-S', ENGINE, '-B', build_dir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        f'-DPython3_EXECUTABLE={sys.executable}', env=dict(os.environ, CMAKE_BUILD_PARALLEL_LEVEL=str(jobs)))
    # relief_models is not a dependency of the desktop engine (it reads them only when engine.ini names them).
    run('cmake', '--build', build_dir, '--parallel', jobs, '--target', 'engine', 'storm_relief_model_files')


def architecture(path):
    """(platform, dynamic loader, README name) of an ELF file's machine."""
    text = subprocess.run(['readelf', '-h', '-W', str(path)], capture_output=True, text=True, check=True,
                          env=C_LOCALE).stdout
    machine = re.search(r'^\s*Machine:\s*(.+?)\s*$', text, re.M).group(1)
    if machine not in ARCHES:
        raise SystemExit(f'{path}: machine {machine}, not one the desktop package is made for ({", ".join(ARCHES)})')
    return ARCHES[machine]


def needed(path):
    """The sonames an ELF file names (DT_NEEDED)."""
    text = subprocess.run(['readelf', '-d', '-W', str(path)], capture_output=True, text=True, check=True,
                          env=C_LOCALE).stdout
    return re.findall(r'\(NEEDED\)\s+Shared library: \[([^\]]+)\]', text)


def requirements(path):
    """The newest GLIBC, GLIBCXX and CXXABI version the file requires, per family."""
    text = subprocess.run(['readelf', '-V', '-W', str(path)], capture_output=True, text=True, check=True,
                          env=C_LOCALE).stdout
    newest = {}
    for family, version in re.findall(r'Name: (GLIBC|GLIBCXX|CXXABI)_([0-9.]+)', text):
        if family not in newest or version_tuple(version) > version_tuple(newest[family]):
            newest[family] = version
    return newest


def resolved(binary):
    """soname -> path of every library the dynamic loader finds for the binary on this (the build) system."""
    text = subprocess.run(['ldd', str(binary)], capture_output=True, text=True, check=True,
                          env=C_LOCALE).stdout
    found = {}
    for soname, path in re.findall(r'^\s*(\S+) => (\S+) \(0x', text, re.M):
        found[soname] = Path(path)
    missing = re.findall(r'^\s*(\S+) => not found', text, re.M)
    if missing:
        raise SystemExit(f'{binary}: the build system lacks {", ".join(missing)}')
    return found


def collect_libraries(engine, system):
    """The bundled libraries of the engine as {soname: path}; refuses a dependency that is neither ours nor system."""
    found = resolved(engine)
    bundled, queue, seen = {}, [engine], set()
    while queue:
        elf = queue.pop()
        for soname in needed(elf):
            if soname in seen:
                continue
            seen.add(soname)
            if soname.startswith(BUNDLED):
                if soname not in found:
                    raise SystemExit(f'{soname} (needed by {elf.name}) was not found by the loader')
                bundled[soname] = found[soname]
                queue.append(found[soname])
            elif soname not in system:
                raise SystemExit(f'{elf.name} needs {soname}, which is neither built here nor a system library every '
                                 'desktop has: bundle it (BUNDLED) or stop depending on it')
    return bundled


def check_requirements(files, limits):
    """Print what each ELF file needs and return the newest per family; refuse a version above the limits."""
    over, newest = [], {}
    for path in files:
        needs = requirements(path)
        print(f'{path.name}: ' + ', '.join(f'{family}_{needs[family]}' for family in FAMILIES if family in needs))
        for family, version in needs.items():
            if version_tuple(version) > version_tuple(limits[family]):
                over.append(f'{path.name} needs {family}_{version}, above {family}_{limits[family]}')
            if family not in newest or version_tuple(version) > version_tuple(newest[family]):
                newest[family] = version
    if over:
        raise SystemExit('The package would not start on the systems it promises:\n  ' + '\n  '.join(over))
    return newest


def add_tree(entries, source, prefix):
    for path in sorted(source.rglob('*')):
        if path.is_file():
            name = f'{prefix}/{path.relative_to(source).as_posix()}'
            if name in entries:
                sys.exit(f'{name} comes from both {entries[name]} and {path}')
            entries[name] = path


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build-dir', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--max-glibc', required=True)
    p.add_argument('--max-glibcxx', required=True)
    p.add_argument('--max-cxxabi', required=True)
    p.add_argument('--jobs', type=int, default=int(os.environ.get('STORM_BUILD_JOBS', os.cpu_count())))
    p.add_argument('--no-build', action='store_true', help='package the build directory as it is')
    a = p.parse_args()
    limits = {'GLIBC': a.max_glibc, 'GLIBCXX': a.max_glibcxx, 'CXXABI': a.max_cxxabi}
    if a.out.exists() and any(a.out.iterdir()):
        sys.exit(f'{a.out} is not empty')
    version = (ROOT / 'VERSION').read_text().strip()
    build_dir = a.build_dir.resolve()
    if not a.no_build:
        build(build_dir, a.jobs)

    engine = (build_dir / 'engine').resolve()
    stamp = binary_stamp(engine)
    if stamp != checkout_stamp(ROOT):
        sys.exit(f'{engine} was built from {stamp}, the checkout is at {checkout_stamp(ROOT)}: rebuild it')
    platform, loader, arch_name = architecture(engine)
    libraries = collect_libraries(engine, SYSTEM | {loader})
    newest = check_requirements([engine, *libraries.values()], limits)
    ffmpeg = {path.parent.parent for soname, path in libraries.items() if soname.startswith('libavcodec.so.')}
    if len(ffmpeg) != 1 or not (next(iter(ffmpeg)) / 'configure.txt').is_file():
        sys.exit(f'no FFmpeg build with its configure.txt behind {libraries}')

    name = f'seawolves-{version}-{platform}'
    here = Path(__file__).resolve().parent / 'linux'
    executables = {f'{name}/engine': engine, f'{name}/seawolves': here / 'seawolves'}
    for soname, path in libraries.items():
        executables[f'{name}/lib/{soname}'] = path
    files = {f'{name}/LICENSE': ROOT / 'LICENSE', f'{name}/NOTICE': ROOT / 'NOTICE'}
    for directory in ('layers', 'relief_models'):
        if not any((build_dir / directory).iterdir()):
            sys.exit(f'{build_dir / directory} is empty')
        add_tree(files, build_dir / directory, f'{name}/{directory}')
    add_tree(files, ENGINE / 'third_party/licenses', f'{name}/licenses')
    for built in ('engine-licenses', 'licenses'):  # the engine's libraries, the interface's
        add_tree(files, build_dir / built, f'{name}/licenses')
    for notice in (ROOT / 'app/mobile-ui/design/fonts').glob('OFL-*.txt'):  # the interface's fonts
        files[f'{name}/licenses/{notice.name}'] = notice
    files[f'{name}/licenses/FFmpeg-configure.txt'] = next(iter(ffmpeg)) / 'configure.txt'
    readme = (here / 'README.txt').read_text().replace('{version}', version).replace('{glibc}', limits['GLIBC']) \
        .replace('{arch}', arch_name)
    commit, dirty = stamp.removesuffix('+dirty'), stamp.endswith('+dirty')
    info = {'version': version, 'commit': commit, 'dirty': dirty, 'platform': platform,
            'requires': {family.lower(): newest[family] for family in FAMILIES if family in newest}}
    generated = {f'{name}/README.txt': readme.encode(),
                 f'{name}/build-info.json': (json.dumps(info, indent=2) + '\n').encode()}

    mtime = int(subprocess.check_output(['git', '-C', str(ROOT), 'log', '-1', '--format=%ct', commit], text=True))
    a.out.mkdir(parents=True, exist_ok=True)
    archive = a.out / f'{name}.tar.gz'

    def entry(path, size, mode):
        member = tarfile.TarInfo(path)
        member.size, member.mode, member.mtime = size, mode, mtime
        return member

    with open(archive, 'wb') as raw, gzip.GzipFile(fileobj=raw, mode='wb', mtime=mtime, filename='') as zipped, \
            tarfile.open(fileobj=zipped, mode='w', format=tarfile.PAX_FORMAT) as tar:
        paths = [*executables, *files, *generated]
        for directory in sorted({str(parent) for path in paths for parent in Path(path).parents if str(parent) != '.'}):
            member = tarfile.TarInfo(directory)
            member.type, member.mode, member.mtime = tarfile.DIRTYPE, 0o755, mtime
            tar.addfile(member)
        everything = {**{path: (source, 0o755) for path, source in executables.items()},
                      **{path: (source, 0o644) for path, source in files.items()}}
        for path in sorted(paths):
            if path in generated:
                tar.addfile(entry(path, len(generated[path]), 0o644), io.BytesIO(generated[path]))
                continue
            source, mode = everything[path]
            with open(source, 'rb') as data:
                tar.addfile(entry(path, source.stat().st_size, mode), data)
    digest = sha256(archive)
    (a.out / 'SHA256SUMS').write_text(f'{digest}  {archive.name}\n')
    print(f'{archive} SHA-256 {digest}; needs {", ".join(f"{k}_{v}" for k, v in newest.items())}; '
          f'bundled {", ".join(sorted(libraries))}')


if __name__ == '__main__':
    main()
