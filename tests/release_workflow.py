"""Offline Linux tests of the exact release steps. Requires Bash and PyYAML."""

import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

import yaml


WORKFLOW = Path(__file__).resolve().parents[1] / ".github/workflows/release.yml"
SHA = "a" * 40
PLATFORMS = {"windows-x64", "linux-x64", "macos-arm64", "macos-x64"}

# No network client or GitHub CLI is present in the test PATH.
FAKE_CLI = r"""
gh() {
  if [[ "$1" == api && "$2" == "repos/test/project/commits/tags/$GITHUB_REF_NAME" ]]; then
    printf '%s\n' "$REMOTE_COMMIT"
  elif [[ "$1" == release && "$2" == create && "$3" == "$GITHUB_REF_NAME" && "$4" == --verify-tag ]]; then
    printf '%s\n' "$@" > simulated-arguments
  else
    return 1
  fi
}
"""


class Publication(unittest.TestCase):
    def setUp(self):
        workflow = yaml.load(WORKFLOW.read_text(encoding="utf-8"), Loader=yaml.BaseLoader)
        self.jobs = workflow["jobs"]
        publish = self.jobs["publish"]
        self.assertEqual(workflow["permissions"], {"contents": "read"})
        self.assertEqual(publish["permissions"], {"contents": "write"})
        self.assertEqual(publish["needs"], "build")
        self.assertIn("github.ref_type == 'tag'", publish["if"])
        self.assertIn("github.event_name == 'push'", publish["if"])
        self.assertIn("needs.build.result == 'success'", publish["if"])
        self.assertEqual({item["platform"] for item in self.jobs["build"]["strategy"]["matrix"]["include"]},
                         PLATFORMS)
        self.verify, self.publish = [step["run"] for step in publish["steps"] if "run" in step]

        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.work = Path(temp.name)
        bin_dir = self.work / "bin"
        bin_dir.mkdir()
        for command in ("mkdir", "cmp", "tr", "sha256sum", "cp"):
            (bin_dir / command).symlink_to(shutil.which(command))
        self.environment = {"PATH": str(bin_dir), "GH_REPO": "test/project", "GITHUB_SHA": SHA,
                            "REMOTE_COMMIT": SHA, "GITHUB_REF_NAME": "v1.0.0"}
        self.files = {}
        for platform in PLATFORMS:
            folder = self.work / "artifacts" / f"AgentUsageMonitor-{platform}-{SHA}"
            folder.mkdir(parents=True)
            suffix = "tar.gz" if platform == "linux-x64" else "zip"
            archive = folder / f"AgentUsageMonitor-1.0.0-{platform}.{suffix}"
            archive.write_bytes(b"offline workflow fixture")
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            (folder / (archive.name + ".sha256")).write_bytes(f"{digest}  {archive.name}\n".encode())
            self.files[platform] = archive

    def step(self, script):
        return subprocess.run(["/bin/bash", "--noprofile", "--norc", "-c", FAKE_CLI + script],
                              cwd=self.work, env=self.environment, capture_output=True, text=True)

    def test_exact_asset_set(self):
        (self.files["linux-x64"].parent / "unrelated.txt").touch()
        for step in (self.verify, self.publish):
            result = self.step(step)
            self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.work / "simulated-arguments").read_text().splitlines()
        expected = {"verified/" + file.name + suffix for file in self.files.values() for suffix in ("", ".sha256")}
        self.assertEqual(set(args[-8:]), expected)

    def test_missing_architecture(self):
        self.files["macos-x64"].unlink()
        self.assertNotEqual(self.step(self.verify).returncode, 0)

    def test_changed_package(self):
        self.files["windows-x64"].write_bytes(b"modified fixture")
        self.assertNotEqual(self.step(self.verify).returncode, 0)

    def test_invalid_tag(self):
        self.environment["GITHUB_REF_NAME"] = "v1.0.0-preview"
        self.assertNotEqual(self.step(self.verify).returncode, 0)

    def test_mismatched_version(self):
        self.environment["GITHUB_REF_NAME"] = "v1.0.1"
        self.assertNotEqual(self.step(self.verify).returncode, 0)

    def test_moved_tag(self):
        self.assertEqual(self.step(self.verify).returncode, 0)
        self.environment["REMOTE_COMMIT"] = "b" * 40
        self.assertNotEqual(self.step(self.publish).returncode, 0)
        self.assertFalse((self.work / "simulated-arguments").exists())


if __name__ == "__main__":
    unittest.main()
