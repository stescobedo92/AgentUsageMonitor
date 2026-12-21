"""Verify source files and reviewed README images offline."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "docs" / "source-files.txt"
LOCAL_DIRS = {".git", ".vs", ".vscode", ".idea", "out", "build", "dist", "packages",
              "vcpkg_installed", "__pycache__", "CMakeFiles", "Testing"}
SOURCE_TYPES = {".cpp", ".h", ".mm", ".manifest", ".rc", ".xaml", ".cmake", ".md", ".py", ".ps1"}
SPECIAL_FILES = {".gitattributes", ".gitignore", "CMakePresets.json", "vcpkg.json",
                 ".github/workflows/release.yml", "docs/source-files.txt"}
# Pin the exact PNGs after inspecting both the visible content and metadata.
REVIEWED_IMAGES = {
    "docs/images/agent-usage-monitor.png": "f7a71dac42363165f7282b5691fb5dc6bca09c437172fb3291b5ea4514193a18",
    "docs/images/linux-panel.png": "9f46315917f9690bce75f2e78b9fcf77f1260a2b7c99169ab7be1c9b04cef911",
    "docs/images/linux-window.png": "28c6161cdde5e03a17cd0dddedbed8e26eb70eafd312eaf119a6790c5549ef3b",
    "docs/images/windows-panel.png": "d8da61beea65212fc1fd7f0ff75b1a597f8a9aab0318efb84358d832c599dc71",
    "docs/images/windows-window.png": "063da82b6f7c37fdc56c3482db9ee3bfa22485acb2dd27f34d8e96272a82d40d",
}
SENSITIVE = re.compile(
    rb"-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----|(?:gh[pousr]_|github_pat_|sk-(?:proj-)?)[a-zA-Z0-9_-]{20,}"
    rb"|AKIA[A-Z0-9]{16}|(?i:(?:api[_-]?key|password|access[_-]?token)\s*[:=]\s*['\"][^'\"]{8,})"
    rb"|(?i:[a-z]:[\\/]Users[\\/]|/(?:home|Users)/[^/\s]+/)"
)


def check(show_hashes):
    names = MANIFEST.read_text(encoding="utf-8").splitlines()
    if names != sorted(set(names)):
        raise ValueError("The inventory must be sorted and unique")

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
        if (name not in REVIEWED_IMAGES and name not in SPECIAL_FILES and
                path.name != "CMakeLists.txt" and path.suffix not in SOURCE_TYPES):
            raise ValueError(f"Unexpected file type in {name}")
        if path.is_symlink() or not path.is_file() or path.stat().st_nlink != 1:
            raise ValueError(f"Unexpected link or file type in {name}")
        data = path.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if name in REVIEWED_IMAGES:
            if digest != REVIEWED_IMAGES[name]:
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
