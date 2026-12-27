"""Offline tests of the source and image inventory with generated files."""

from contextlib import redirect_stderr
import hashlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools import review_sources as review

IMAGE = "docs/screenshots/sample/window.png"


class ReviewTest(unittest.TestCase):
    def setUp(self):
        storage = tempfile.TemporaryDirectory()
        self.addCleanup(storage.cleanup)
        self.root = Path(storage.name)
        for name, value in (("ROOT", self.root), ("MANIFEST", self.root / "docs/source-files.txt"),
                            ("IMAGES", self.root / "docs/reviewed-images.txt")):
            patcher = patch.object(review, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.write(IMAGE, b"\x89PNG fixture")
        self.write("main.cpp", b"int main() {}\n")
        self.pin(hashlib.sha256(b"\x89PNG fixture").hexdigest())

    def write(self, name, data):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def pin(self, digest, name=IMAGE, extra=()):
        self.write("docs/reviewed-images.txt", f"{digest}  {name}\n".encode("ascii"))
        names = sorted(["docs/reviewed-images.txt", "docs/source-files.txt", "main.cpp", IMAGE, *extra])
        self.write("docs/source-files.txt", ("\n".join(names) + "\n").encode("ascii"))

    def check(self):
        with redirect_stderr(io.StringIO()):
            review.check(False)

    def test_accepts_pinned_image(self):
        self.check()

    def test_rejects_changed_image(self):
        self.write(IMAGE, b"\x89PNG other")
        with self.assertRaisesRegex(ValueError, "Image changed"):
            self.check()

    def test_rejects_image_without_a_pin(self):
        other = "docs/screenshots/sample/other.png"
        self.write(other, b"\x89PNG other")
        with self.assertRaisesRegex(ValueError, "inventory"):
            self.check()
        self.pin(hashlib.sha256(b"\x89PNG fixture").hexdigest(), extra=[other])
        with self.assertRaisesRegex(ValueError, "file type"):
            self.check()

    def test_rejects_malformed_or_foreign_pins(self):
        digest = "0" * 64
        for name in ("main.cpp", "docs/../main.png", "docs/screenshots/missing/a.png"):
            with self.subTest(name=name):
                self.pin(digest, name)
                with self.assertRaises(ValueError):
                    self.check()
        self.pin("0" * 63)
        with self.assertRaisesRegex(ValueError, "Invalid or repeated"):
            self.check()

    def test_rejects_secret_and_local_path(self):
        for text in ("gh" + "p_" + "a" * 24, "C:/" + "Users/sample/file"):
            with self.subTest(text=text[:4]):
                self.write("main.cpp", text.encode("ascii"))
                with self.assertRaisesRegex(ValueError, "local path or possible secret"):
                    self.check()


if __name__ == "__main__":
    unittest.main()
