"""Offline package verifier regression tests using only generated fixtures."""

from contextlib import redirect_stdout
import hashlib
import io
from pathlib import Path
import stat
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from tools import verify_package as package


class PackageTest(unittest.TestCase):
    def setUp(self):
        storage = tempfile.TemporaryDirectory()
        self.addCleanup(storage.cleanup)
        self.directory = Path(storage.name)
        self.root = "AgentUsageMonitor-1.0.0-windows-x64"
        self.archive = self.directory / (self.root + ".zip")

    def checksum(self):
        digest = hashlib.sha256(self.archive.read_bytes()).hexdigest()
        path = self.archive.with_name(self.archive.name + ".sha256")
        path.write_text(f"{digest}  {self.archive.name}\n", encoding="ascii")
        return path

    def build(self, extra=None, mode=stat.S_IFREG | 0o644, missing=None, body=b"fixture"):
        with zipfile.ZipFile(self.archive, "w") as output:
            files = package.REQUIRED["windows-x64"] | {"USAGE.md", "notices/sqlite3.txt", "notices/nlohmann-json.txt"}
            for name in sorted(files - {missing}):
                output.writestr(f"{self.root}/{name}", body)
            if extra:
                item = zipfile.ZipInfo(f"{self.root}/{extra}")
                item.external_attr = mode << 16
                output.writestr(item, b"fixture")
        return self.checksum()

    def verify(self):
        with redirect_stdout(io.StringIO()):
            return package.verify(self.directory, "windows-x64", False)

    def test_exact_manifest(self):
        self.build()
        self.assertEqual(self.verify(), self.archive.name)

    def test_missing_dependency_and_unlisted_files(self):
        self.build(missing="Microsoft.WindowsAppRuntime.Bootstrap.dll")
        with self.assertRaises(ValueError):
            self.verify()
        for name in ("stats-cache.json", "state_5.sqlite", "auth.json", "../other", ".env"):
            with self.subTest(name=name):
                self.build(extra=name)
                with self.assertRaises(ValueError):
                    self.verify()

    def test_checksum_and_extra_output(self):
        self.build().write_text("0" * 64, encoding="ascii")
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            self.verify()
        self.build()
        (self.directory / "extra.sha256").touch()
        with self.assertRaises(ValueError):
            self.verify()

    def test_rejects_zip_link_and_setuid(self):
        for mode in (stat.S_IFLNK | 0o777, stat.S_IFREG | 0o4755):
            self.build("USAGE.md", mode, missing="USAGE.md")
            with self.assertRaises(ValueError):
                self.verify()

    def test_size_checked_before_zip_decompression(self):
        self.build()
        with patch.object(package, "MAX_UNPACKED", 2), patch.object(zipfile.ZipFile, "read") as read:
            with self.assertRaisesRegex(ValueError, "size"):
                self.verify()
            read.assert_not_called()

    def test_profile_paths_are_rejected_inside_expected_files(self):
        for path in ("/" + "home/test/source.cpp", "D:/" + "Users/sample/build.pdb"):
            for encoding in ("ascii", "utf-16le"):
                self.build(body=path.encode(encoding))
                with self.assertRaisesRegex(ValueError, "profile path"):
                    self.verify()

    def test_linux_requires_executable_and_rejects_links(self):
        self.root = "AgentUsageMonitor-1.0.0-linux-x64"
        self.archive = self.directory / (self.root + ".tar.gz")
        for kind, mode in ((tarfile.REGTYPE, 0o644), (tarfile.SYMTYPE, 0o755)):
            with tarfile.open(self.archive, "w:gz") as output:
                info = tarfile.TarInfo(self.root + "/AgentUsageMonitor")
                info.type, info.mode, info.size = kind, mode, 1
                output.addfile(info, io.BytesIO(b"x"))
            self.checksum()
            with self.assertRaisesRegex(ValueError, "permission|entry type"):
                package.verify(self.directory, "linux-x64", True)

    def test_macos_layout_uses_distinct_architecture_names(self):
        for platform in ("macos-arm64", "macos-x64"):
            self.root = f"AgentUsageMonitor-1.0.0-{platform}"
            self.archive = self.directory / (self.root + ".zip")
            with zipfile.ZipFile(self.archive, "w") as output:
                for name in (package.MAC_BINARY, "AgentUsageMonitor.app/Contents/Info.plist",
                             "USAGE.md", "notices/sqlite3.txt", "notices/nlohmann-json.txt"):
                    member = zipfile.ZipInfo(f"{self.root}/{name}")
                    member.external_attr = (0o100755 if name == package.MAC_BINARY else 0o100644) << 16
                    output.writestr(member, b"layout fixture")
            checksum = self.checksum()
            with redirect_stdout(io.StringIO()):
                self.assertEqual(package.verify(self.directory, platform, False), self.archive.name)
            other = "macos-x64" if platform == "macos-arm64" else "macos-arm64"
            with self.assertRaisesRegex(ValueError, "platform"):
                package.verify(self.directory, other, False)
            self.archive.unlink()
            checksum.unlink()
