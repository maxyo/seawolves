#!/usr/bin/env python3
"""Build the Release desktop engine for Windows x86-64 and package it for players:
seawolves-<VERSION>-windows-x86_64.zip.

    windows_package.py --build-dir DIR --out DIR [--jobs N] [--no-build]

The engine is cross-compiled on Linux with mingw-w64 (cmake/toolchains/windows-x86_64.cmake; README.md, "Windows").
Every DLL it was built with (SDL2, mimalloc, FFmpeg) lies beside engine.exe; every other DLL it or they import must
be one of SYSTEM, which every Windows 10 has. Any other import stops the packaging: it would fail on a player's
machine. The compiler's runtimes are linked statically (cmake/windows.cmake), so none of them may be imported.

The archive holds one folder: engine.exe and the DLLs, layers/ and relief_models/ as the build makes them, the
licences (as linux_package.py collects them), README.txt and build-info.json (version, commit, dirty, platform),
which the publication checks. Its entries are sorted and dated by the commit, so a rebuild of the same binaries gives
the same bytes. SHA256SUMS in --out names the archive.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import zipfile

ENGINE = Path(__file__).resolve().parents[2]
ROOT = ENGINE.parent
sys.path.insert(0, str(ENGINE / 'tools'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_stamp import binary_stamp, checkout_stamp  # noqa: E402
from linux_package import add_tree  # noqa: E402
from pins import sha256  # noqa: E402

PLATFORM = 'windows-x86_64'
OBJDUMP = 'x86_64-w64-mingw32-objdump'
# The system's DLLs the engine and its DLLs may import (compared without case, as Windows does).
SYSTEM = {name.lower() for name in (
    'KERNEL32.dll', 'USER32.dll', 'GDI32.dll', 'ADVAPI32.dll', 'SHELL32.dll', 'ole32.dll', 'OLEAUT32.dll',
    'IMM32.dll', 'VERSION.dll', 'WINMM.dll', 'SETUPAPI.dll', 'msvcrt.dll', 'bcrypt.dll')}


def run(*command, **kwargs):
    print('+', ' '.join(str(part) for part in command), flush=True)
    subprocess.run([str(part) for part in command], check=True, **kwargs)


def build(build_dir, jobs):
    # The configure step builds FFmpeg (cmake/ffmpeg.cmake): it takes the same job count.
    run('cmake', '-S', ENGINE, '-B', build_dir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        f'-DCMAKE_TOOLCHAIN_FILE={ENGINE / "cmake/toolchains/windows-x86_64.cmake"}',
        f'-DPython3_EXECUTABLE={sys.executable}', env=dict(os.environ, CMAKE_BUILD_PARALLEL_LEVEL=str(jobs)))
    run('cmake', '--build', build_dir, '--parallel', jobs, '--target', 'engine', 'storm_relief_model_files')


def imports(path):
    """The DLL names a PE file imports."""
    text = subprocess.run([OBJDUMP, '-p', str(path)], capture_output=True, text=True, check=True,
                          env=dict(os.environ, LC_ALL='C')).stdout
    return re.findall(r'^\s*DLL Name: (\S+)$', text, re.M)


def collect_dlls(build_dir, engine):
    """The DLLs of the build the engine needs, as {name: path}; refuses an import that is neither built nor SYSTEM."""
    built = {path.name.lower(): path for path in build_dir.glob('*.dll')}
    bundled, queue, seen = {}, [engine], set()
    while queue:
        pe = queue.pop()
        for name in imports(pe):
            key = name.lower()
            if key in seen:
                continue
            seen.add(key)
            if key in built:
                bundled[built[key].name] = built[key]
                queue.append(built[key])
            elif key not in SYSTEM:
                raise SystemExit(f'{pe.name} imports {name}, which is neither built here nor a system DLL every '
                                 'Windows has: build it, or stop depending on it')
    return bundled


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build-dir', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--jobs', type=int, default=int(os.environ.get('STORM_BUILD_JOBS', os.cpu_count())))
    p.add_argument('--no-build', action='store_true', help='package the build directory as it is')
    a = p.parse_args()
    if a.out.exists() and any(a.out.iterdir()):
        sys.exit(f'{a.out} is not empty')
    version = (ROOT / 'VERSION').read_text().strip()
    build_dir = a.build_dir.resolve()
    if not a.no_build:
        build(build_dir, a.jobs)

    engine = build_dir / 'engine.exe'
    stamp = binary_stamp(engine)
    if stamp != checkout_stamp(ROOT):
        sys.exit(f'{engine} was built from {stamp}, the checkout is at {checkout_stamp(ROOT)}: rebuild it')
    dlls = collect_dlls(build_dir, engine)
    configure = build_dir / 'runtime/ffmpeg/configure.txt'
    if not any(name.lower().startswith('avcodec-') for name in dlls) or not configure.is_file():
        sys.exit(f'no FFmpeg DLLs with their configure.txt in {build_dir}')

    name = f'seawolves-{version}-{PLATFORM}'
    files = {f'{name}/engine.exe': engine, f'{name}/LICENSE': ROOT / 'LICENSE', f'{name}/NOTICE': ROOT / 'NOTICE'}
    for dll, path in dlls.items():
        files[f'{name}/{dll}'] = path
    for directory in ('layers', 'relief_models'):
        if not any((build_dir / directory).iterdir()):
            sys.exit(f'{build_dir / directory} is empty')
        add_tree(files, build_dir / directory, f'{name}/{directory}')
    add_tree(files, ENGINE / 'third_party/licenses', f'{name}/licenses')
    for built in ('engine-licenses', 'licenses'):  # the engine's libraries, the interface's
        add_tree(files, build_dir / built, f'{name}/licenses')
    for notice in (ROOT / 'app/mobile-ui/design/fonts').glob('OFL-*.txt'):  # the interface's fonts
        files[f'{name}/licenses/{notice.name}'] = notice
    files[f'{name}/licenses/FFmpeg-configure.txt'] = configure
    readme = (Path(__file__).resolve().parent / 'windows/README.txt').read_text().replace('{version}', version)
    commit, dirty = stamp.removesuffix('+dirty'), stamp.endswith('+dirty')
    info = {'version': version, 'commit': commit, 'dirty': dirty, 'platform': PLATFORM}
    generated = {f'{name}/README.txt': readme.replace('\n', '\r\n').encode(),
                 f'{name}/build-info.json': (json.dumps(info, indent=2) + '\n').encode()}

    mtime = int(subprocess.check_output(['git', '-C', str(ROOT), 'log', '-1', '--format=%ct', commit], text=True))
    date = time.gmtime(max(mtime, 315532800))[:6]  # a zip's dates start in 1980
    a.out.mkdir(parents=True, exist_ok=True)
    archive = a.out / f'{name}.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as out:
        for path in sorted([*files, *generated]):
            entry = zipfile.ZipInfo(path, date)
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.external_attr = 0o644 << 16
            out.writestr(entry, generated[path] if path in generated else files[path].read_bytes())
    digest = sha256(archive)
    (a.out / 'SHA256SUMS').write_text(f'{digest}  {archive.name}\n')
    print(f'{archive} SHA-256 {digest}; bundled {", ".join(sorted(dlls))}')


if __name__ == '__main__':
    main()
