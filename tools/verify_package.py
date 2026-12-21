"""Check a Release archive and its checksum without extracting any files."""

import argparse
import gzip
import hashlib
import io
from pathlib import Path
import re
import stat
import tarfile
import zipfile

if __package__:
    from .review_sources import SENSITIVE
else:
    from review_sources import SENSITIVE


MAX_ARCHIVE = 32 * 1024 * 1024
MAX_UNPACKED = 64 * 1024 * 1024
MAX_ENTRIES = 32
MAC_BINARY = "AgentUsageMonitor.app/Contents/MacOS/AgentUsageMonitor"
REQUIRED = {
    "windows-x64": {
        "AgentUsageMonitor.exe", "Microsoft.WindowsAppRuntime.Bootstrap.dll",
        "notices/windows-app-sdk.txt",
    },
    "macos-arm64": {MAC_BINARY, "AgentUsageMonitor.app/Contents/Info.plist"},
    "macos-x64": {MAC_BINARY, "AgentUsageMonitor.app/Contents/Info.plist"},
    "linux-x64": {"AgentUsageMonitor"},
}


def check_content(data):
    # Include UTF-16 strings in compiled resources. Never echo matching data.
    if SENSITIVE.search(data) or SENSITIVE.search(data.replace(b"\0", b"")):
        raise ValueError("Possible private material or profile path in package")


def entries(archive):
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as package:
            if len(package.infolist()) > MAX_ENTRIES:
                raise ValueError("Too many archive entries")
            for member in package.infolist():
                mode = member.external_attr >> 16
                if (member.filename != member.orig_filename or member.flag_bits & 1 or
                        member.compress_type not in (zipfile.ZIP_DEFLATED, zipfile.ZIP_STORED) or
                        stat.S_IFMT(mode) not in (0, stat.S_IFDIR if member.is_dir() else stat.S_IFREG)):
                    raise ValueError("Unexpected ZIP entry type")
                yield member.filename, member.is_dir(), mode, member.file_size
            # Full reads verify CRCs after checking declared names and sizes.
            for member in package.infolist():
                if not member.is_dir():
                    check_content(package.read(member))
    else:
        with gzip.open(archive, "rb") as compressed:
            data = compressed.read(MAX_UNPACKED + 1)
        if len(data) > MAX_UNPACKED:
            raise ValueError("Archive exceeds the size limit")
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as package:
            for member in package:
                if member.type not in (tarfile.REGTYPE, tarfile.AREGTYPE, tarfile.DIRTYPE) or member.sparse:
                    raise ValueError("Unexpected tar entry type")
                yield member.name, member.isdir(), member.mode, member.size
                if member.isfile():
                    with package.extractfile(member) as content:
                        check_content(content.read())


def verify(directory, platform, system_libraries):
    suffix = ".tar.gz" if platform == "linux-x64" else ".zip"
    archives = [path for path in directory.iterdir() if path.name != "_CPack_Packages"]
    if (directory.is_symlink() or len(archives) != 2 or
            any(p.is_symlink() or not p.is_file() or p.stat().st_nlink != 1 for p in archives)):
        raise ValueError("Expected exactly one archive and one checksum")
    archive, checksum = sorted(archives)
    pattern = rf"AgentUsageMonitor-[0-9]+\.[0-9]+\.[0-9]+-{platform}{re.escape(suffix)}"
    if not re.fullmatch(pattern, archive.name) or checksum.name != archive.name + ".sha256":
        raise ValueError("Unexpected package name or platform")
    if archive.stat().st_size > MAX_ARCHIVE or checksum.stat().st_size > 256:
        raise ValueError("Archive or checksum exceeds the size limit")
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    if checksum.read_text(encoding="ascii").split() != [digest, archive.name]:
        raise ValueError("SHA-256 mismatch")

    root = archive.name.removesuffix(suffix)
    expected = REQUIRED[platform] | {"USAGE.md"}
    if not system_libraries:
        expected.update({"notices/sqlite3.txt", "notices/nlohmann-json.txt"})
    seen = set()
    allowed_dirs = {root}
    for name in expected:
        allowed_dirs.update((Path(root) / parent).as_posix() for parent in Path(name).parents)
    if platform.startswith("macos-"):
        allowed_dirs.add(root + "/AgentUsageMonitor.app/Contents/Resources")
    total = 0
    for count, (name, is_dir, mode, size) in enumerate(entries(archive), 1):
        total += size
        if count > MAX_ENTRIES or size < 0 or total > MAX_UNPACKED or mode & 0o7000:
            raise ValueError("Invalid archive size, count or permissions")
        if is_dir and size == 0 and name.removesuffix("/") in allowed_dirs:
            continue
        relative = name.removeprefix(root + "/")
        if is_dir or relative == name or relative not in expected or relative in seen or not size:
            raise ValueError("Unexpected, empty or duplicate package entry")
        if relative in {MAC_BINARY, "AgentUsageMonitor"} and not mode & stat.S_IXUSR:
            raise ValueError("Missing executable permission")
        seen.add(relative)
    if seen != expected:
        raise ValueError(f"Missing files: {sorted(expected - seen)}")
    print(f"{archive.name} verified ({len(seen)} files, SHA-256 {digest})")
    return archive.name


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("platform", choices=REQUIRED)
    parser.add_argument("--github-output", type=Path)
    parser.add_argument("--system-libraries", action="store_true",
                        help="Check a local build made without the vcpkg toolchain")
    args = parser.parse_args()
    verified = verify(args.directory, args.platform, args.system_libraries)
    if args.github_output:
        with args.github_output.open("a", encoding="utf-8") as output:
            print(f"archive={verified}", file=output)
