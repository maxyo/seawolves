#!/usr/bin/env python3
"""Publish the GitHub release of a tag from the APK its release workflow run just built.

    publish_release.py --tag v1.0.0-alpha.1 --artifact <downloaded android-release-apk> --commit <tag commit>
        --apksigner <build-tools>/apksigner --out <empty directory> [--desktop <downloaded desktop package>]...
        [--repository <account>/<name>] [--dry-run]

Run by the release workflow's publish job on the tag's checkout. It publishes nothing unless all of this holds:

- the tag is a release tag for VERSION, names this commit, its CHANGELOG section is dated and its versionCode is
  above every earlier one (release_version.py check; `--dry-run` rehearses a tag that does not exist yet);
- the artifact (the signing job's, sign_release.py) is exactly the release APK, SHA256SUMS and build-manifest.json; the APK matches
  its checksum and the manifest (this commit, a clean tree, release build of the Release engine, the tag's
  versionName and versionCode) and its packaged build-info;
- the APK has one signer, the main release key (release_signing.py);
- each --desktop artifact (a desktop package job's) is exactly one seawolves-<version>-<platform> archive of a
  known platform (DESKTOP) and its SHA256SUMS line; the archive matches it, and its build-info.json names this
  version, this commit, a clean tree and that platform. A platform comes once.

It stages the assets in --out (seawolves-<version>-arm64.apk, the desktop archives, SHA256SUMS for all of them,
RELEASE-NOTES.md from the supported game versions the READMEs name and the CHANGELOG section, with the checksums, the
signing certificate and the exact sources) and,
unless --dry-run, creates the release of the existing tag, marked latest (an alpha, a beta and an rc too), downloads every
asset back and compares it. An existing release is never replaced.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_version  # noqa: E402
from release_signing import SigningError, check_signature  # noqa: E402

APK = 'seawolves-arm64-release.apk'
# The desktop packages a release carries: platform -> archive suffix (engine/tools/desktop/linux_package.py,
# windows_package.py).
DESKTOP = {'linux-x86_64': '.tar.gz', 'linux-arm64': '.tar.gz', 'windows-x86_64': '.zip'}
REPOSITORY = 'maxyo/seawolves'
# The paragraph of each README that names the supported game versions; the notes of a release open with both.
GAME_VERSIONS = {'README.ru.md': '**Поддерживаемые версии игр:**', 'README.md': '**Supported game versions:**'}


class PublishError(Exception):
    pass


def require(condition, reason):
    if not condition:
        raise PublishError(reason)


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        for block in iter(lambda: file.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def check_artifact(directory, commit, version, name=APK):
    """Validate a downloaded artifact of the release run (the signed APK, or the build's unsigned one for
    sign_release.py); return (apk path, its SHA-256)."""
    entries = list(directory.iterdir())
    require({path.name for path in entries} == {name, 'SHA256SUMS', 'build-manifest.json'},
            f'unexpected artifact contents: {sorted(path.name for path in entries)}')
    require(all(path.is_file() and not path.is_symlink() for path in entries), 'artifact entries must be regular files')
    apk = directory / name
    digest = sha256(apk)
    require((directory / 'SHA256SUMS').read_text() == f'{digest}  {name}\n', 'SHA256SUMS does not match the APK')
    manifest = json.loads((directory / 'build-manifest.json').read_text())
    expected = {'apk_sha256': digest, 'commit': commit, 'dirty': False,
                'build_type': 'release', 'native_build_type': 'Release', 'abi': 'arm64-v8a',
                'game_resources_included': False,
                'version_code': version.code, 'version_name': version.text}
    for field, value in expected.items():
        require(manifest.get(field) == value, f'build manifest {field} is {manifest.get(field)!r}, expected {value!r}')
    with zipfile.ZipFile(apk) as z:
        info = json.loads(z.read('assets/build-info.json'))
    for field, value in {'testLoop': False, 'commit': commit,
                         'versionCode': version.code, 'versionName': version.text}.items():
        require(info.get(field) == value, f'APK build-info {field} is {info.get(field)!r}, expected {value!r}')
    return apk, digest


def check_desktop(directory, commit, version):
    """Validate a downloaded desktop package artifact; return (platform, archive path, its SHA-256)."""
    entries = list(directory.iterdir())
    archives = [path for path in entries if path.name != 'SHA256SUMS']
    require(len(entries) == 2 and len(archives) == 1,
            f'unexpected desktop artifact contents: {sorted(path.name for path in entries)}')
    require(all(path.is_file() and not path.is_symlink() for path in entries), 'artifact entries must be regular files')
    archive = archives[0]
    platform = next((name for name, suffix in DESKTOP.items()
                     if archive.name == f'seawolves-{version.text}-{name}{suffix}'), None)
    require(platform, f'{archive.name} is not a desktop package of {version.text} ({", ".join(DESKTOP)})')
    digest = sha256(archive)
    require((directory / 'SHA256SUMS').read_text() == f'{digest}  {archive.name}\n',
            f'SHA256SUMS does not match {archive.name}')
    member = f'seawolves-{version.text}-{platform}/build-info.json'
    try:
        if archive.name.endswith('.zip'):
            with zipfile.ZipFile(archive) as z:
                info = json.loads(z.read(member))
        else:
            with tarfile.open(archive) as tar:
                info = json.loads(tar.extractfile(member).read())
    except (KeyError, AttributeError, OSError, zipfile.BadZipFile, tarfile.TarError, json.JSONDecodeError) as error:
        raise PublishError(f'{archive.name}: no readable {member} ({error})')
    for field, value in {'version': version.text, 'commit': commit, 'dirty': False, 'platform': platform}.items():
        require(info.get(field) == value, f'{archive.name} build-info {field} is {info.get(field)!r}, expected {value!r}')
    return platform, archive, digest


def game_versions(root=release_version.ROOT):
    paragraphs = []
    for name, heading in GAME_VERSIONS.items():
        found = [text for text in (root / name).read_text().split('\n\n') if text.startswith(heading)]
        require(len(found) == 1, f'{name} needs exactly one paragraph "{heading} …", found {len(found)}')
        paragraphs.append(' '.join(found[0].split()))
    return '\n\n'.join(paragraphs)


def release_notes(games, section, version, apk_name, digest, certificate, commit, repository, desktop):
    return (f'{games}\n\n{section}\n\n---\n\n'
            f'- APK: `{apk_name}`, versionName `{version.text}`, versionCode `{version.code}`\n'
            f'- SHA-256: `{digest}`\n'
            f'- Signing certificate SHA-256: `{certificate}`\n'
            + ''.join(f'- `{name}` SHA-256: `{desktop_digest}`\n' for name, desktop_digest in desktop) +
            f'- Source (application and engine): [seawolves@{commit[:12]}](https://github.com/{repository}/tree/{commit})\n')


def gh(*args):
    result = subprocess.run(['gh', *args], stdout=subprocess.PIPE, text=True)
    require(result.returncode == 0, 'gh ' + ' '.join(args) + f' failed ({result.returncode})')
    return result.stdout


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--tag', required=True)
    p.add_argument('--artifact', type=Path, required=True)
    p.add_argument('--commit', required=True)
    p.add_argument('--apksigner', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--desktop', type=Path, action='append', default=[], help='a desktop package artifact (repeatable)')
    p.add_argument('--repository', default=REPOSITORY)
    p.add_argument('--dry-run', action='store_true', help='stage and check everything, publish nothing')
    a = p.parse_args()
    try:
        require(re.fullmatch(r'[0-9a-f]{40}', a.commit), 'invalid commit SHA')
        require(release_version.git('rev-parse', 'HEAD') == a.commit, 'the checkout is not the commit being released')
        require(not a.out.exists() or not any(a.out.iterdir()), f'{a.out} is not empty')
        version, section = release_version.check(a.tag, rehearse=a.dry_run)
        games = game_versions()
        apk, digest = check_artifact(a.artifact, a.commit, version)
        certificate = check_signature(a.apksigner, apk)
        desktop = [check_desktop(directory, a.commit, version) for directory in a.desktop]
        platforms = [platform for platform, _, _ in desktop]
        require(len(set(platforms)) == len(platforms), f'a desktop platform comes twice: {platforms}')
        a.out.mkdir(parents=True, exist_ok=True)
        name = f'seawolves-{version.text}-arm64.apk'
        assets = {name: (apk, digest),
                  **{archive.name: (archive, archive_digest) for _, archive, archive_digest in desktop}}
        for asset, (source, asset_digest) in assets.items():
            shutil.copyfile(source, a.out / asset)
            require(sha256(a.out / asset) == asset_digest, f'the staged {asset} differs from the verified one')
        (a.out / 'SHA256SUMS').write_text(
            ''.join(f'{asset_digest}  {asset}\n' for asset, (_, asset_digest) in assets.items()))
        notes = a.out / 'RELEASE-NOTES.md'
        notes.write_text(release_notes(games, section, version, name, digest, certificate, a.commit, a.repository,
                                       [(archive.name, archive_digest) for _, archive, archive_digest in desktop]))
        if a.dry_run:
            print(f'Dry run: release {a.tag} staged in {a.out} (versionCode {version.code}, APK SHA-256 {digest}, '
                  f'main key {certificate}, desktop {", ".join(platforms) or "none"}); nothing published')
            return
        exists = subprocess.run(['gh', 'release', 'view', a.tag, '--repo', a.repository],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        require(exists.returncode != 0, f'release {a.tag} exists already; a release is never replaced')
        gh('release', 'create', a.tag, *(str(a.out / asset) for asset in assets), str(a.out / 'SHA256SUMS'),
           '--repo', a.repository, '--verify-tag', '--title', version.text, '--notes-file', str(notes), '--latest')
        with tempfile.TemporaryDirectory(prefix='release-download-') as back:
            for asset, (_, asset_digest) in assets.items():
                gh('release', 'download', a.tag, '--repo', a.repository, '--pattern', asset, '--dir', back)
                require(sha256(Path(back) / asset) == asset_digest,
                        f'{asset} downloaded from {a.tag} differs from the verified one')
        url = json.loads(gh('release', 'view', a.tag, '--repo', a.repository, '--json', 'url'))['url']
        print(f'Published release {url}\nAPK {name} SHA-256 {digest} (every asset downloaded back and compared)\n'
              + ''.join(f'{asset} SHA-256 {asset_digest}\n' for asset, (_, asset_digest) in list(assets.items())[1:]) +
              f'Signer certificate SHA-256 {certificate} (main release key)\nCommit {a.commit}')
    except (PublishError, release_version.ReleaseError, SigningError) as error:
        sys.exit(f'publish_release: {error}')


if __name__ == '__main__':
    main()
