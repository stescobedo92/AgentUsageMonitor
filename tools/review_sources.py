"""Verify source files and reviewed images offline."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "docs" / "source-files.txt"
# Exact PNGs in sha256sum format. Add one only after inspecting its pixels and metadata.
IMAGES = ROOT / "docs" / "reviewed-images.txt"
LOCAL_DIRS = {".git", ".vs", ".vscode", ".idea", "out", "build", "dist", "packages",
              "vcpkg_installed", "__pycache__", "CMakeFiles", "Testing"}
SOURCE_TYPES = {".cpp", ".h", ".mm", ".manifest", ".rc", ".xaml", ".cmake", ".md", ".py", ".ps1"}
SPECIAL_FILES = {".clang-tidy", ".gitattributes", ".gitignore", "CMakePresets.json", "vcpkg.json", "benchmarks/budget.json",
                 ".github/workflows/release.yml", "docs/reviewed-images.txt", "docs/source-files.txt"}
SENSITIVE = re.compile(
    rb"-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----|(?:gh[pousr]_|github_pat_|sk-(?:proj-)?)[a-zA-Z0-9_-]{20,}"
    rb"|AKIA[A-Z0-9]{16}|(?i:(?:api[_-]?key|password|access[_-]?token)\s*[:=]\s*['\"][^'\"]{8,})"
    rb"|(?i:[a-z]:[\\/]Users[\\/]|/(?:home|Users)/[^/\s]+/)"
)


def reviewed_images():
    images = {}
    for line in IMAGES.read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r"([0-9a-f]{64})  (docs/(?:[a-z0-9-]+/)+[a-z0-9-]+\.png)", line)
        if not match or match[2] in images:
            raise ValueError("Invalid or repeated line in the reviewed image list")
        images[match[2]] = match[1]
    return images


def check(show_hashes):
    names = MANIFEST.read_text(encoding="utf-8").splitlines()
    if names != sorted(set(names)):
        raise ValueError("The inventory must be sorted and unique")
    images = reviewed_images()
    if not set(images) <= set(names):
        raise ValueError("The reviewed image list names a file outside the inventory")

    actual = set()
    for base, dirs, files in os.walk(ROOT, followlinks=False):
        directory = Path(base)
        dirs[:] = [name for name in dirs if name not in LOCAL_DIRS]
        for name in dirs:
            child = directory / name
            if child.is_symlink() or (hasattr(child, "is_junction") and child.is_junction()):
                raise ValueError("Unexpected directory link")
        actual.update((directory / name).relative_to(ROOT).as_posix() for name in files)
    if set(names) != actual:
        for name in sorted(actual.symmetric_difference(names)):
            print("Unlisted" if name in actual else "Missing", repr(name), file=sys.stderr)
        raise ValueError("Review the inventory before including files")

    for name in names:
        path = ROOT / name
        if (name not in images and name not in SPECIAL_FILES and
                path.name != "CMakeLists.txt" and path.suffix not in SOURCE_TYPES):
            raise ValueError(f"Unexpected file type in {name}")
        if path.is_symlink() or not path.is_file() or path.stat().st_nlink != 1:
            raise ValueError(f"Unexpected link or file type in {name}")
        data = path.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if name in images:
            if digest != images[name]:
                raise ValueError(f"Image changed, review its pixels and metadata: {name}")
        else:
            data.decode("utf-8")
            if b"\x00" in data or SENSITIVE.search(data):
                raise ValueError(f"Binary data, local path or possible secret in {name}")
        if show_hashes:
            print(f"{digest}  {name}")
    print(f"Verified {len(names)} inventory entries", file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hashes", action="store_true", help="Write SHA-256 checksums to stdout")
    try:
        check(parser.parse_args().hashes)
    except (ValueError, OSError) as error:
        sys.exit(str(error))
