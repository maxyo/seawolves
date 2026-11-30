"""The engine build stamp (cmake/build_stamp.cmake) for the Python packagers: the stamp a binary built from a checkout
carries, and the stamp a built binary does carry."""
from pathlib import Path
import re
import subprocess


def checkout_stamp(root):
    """"<commit>" or "<commit>+dirty", as a build of the checkout at root writes it."""
    commit = subprocess.check_output(['git', '-C', str(root), 'rev-parse', 'HEAD'], text=True).strip()
    dirty = subprocess.check_output(['git', '-C', str(root), 'status', '--porcelain', '--untracked-files=no'],
                                    text=True).strip()
    return commit + ('+dirty' if dirty else '')


def binary_stamp(path):
    """The one stamp a binary carries; a binary without one (or with two) was not built by engine/."""
    found = set(re.findall(rb'storm-build-stamp:([0-9a-f]{40}(?:\+dirty)?)', Path(path).read_bytes()))
    if len(found) != 1:
        raise SystemExit(f'{path}: no single engine build stamp (not built by engine/)')
    return found.pop().decode()
