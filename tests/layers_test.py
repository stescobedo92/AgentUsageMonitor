"""Offline tests of the layer rules, first on the real source, then on violations."""

from pathlib import Path
import tempfile
import unittest

from tools import check_layers


class LayersTest(unittest.TestCase):
    def problems(self, files):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name, text in files.items():
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            return check_layers.check(root)

    def test_application_source(self):
        self.assertEqual(check_layers.check(), [])

    def test_the_real_source_is_scanned(self):
        layers = {path.relative_to(check_layers.ROOT).parts[0] for path in check_layers.ROOT.rglob("*.h")}
        self.assertLessEqual({"core", "platform", "collectors", "ui"}, layers)

    def test_allows_inward_includes(self):
        self.assertEqual(self.problems({
            "core/a.h": "", "platform/b.h": '#include "core/a.h"\n',
            "collectors/c.cpp": '#include "platform/b.h"\n', "ui/linux/tray.h": "",
            "ui/linux/main.cpp": '#include "tray.h"\n#include "collectors/d.h"\n', "collectors/d.h": ""}), [])

    def test_rejects_outward_sideways_and_missing_includes(self):
        for name, include in (("core/x.cpp", "platform/b.h"), ("platform/x.cpp", "collectors/b.h"),
                              ("collectors/x.cpp", "notify/b.h"), ("ui/x.cpp", "cli/b.h"),
                              ("ui/linux/x.cpp", "ui/windows/b.h"), ("ui/x.cpp", "ui/linux/b.h"),
                              ("core/x.cpp", "../ui/b.h"), ("core/x.cpp", "absent.h")):
            with self.subTest(name=name, include=include):
                files = {name: f'#include "{include}"\n'}
                if not include.startswith("..") and "/" in include:
                    files[include] = ""
                self.assertEqual(len(self.problems(files)), 1)

    def test_rejects_forbidden_calls(self):
        for code in ('std::system("x");', "CreateProcessW(a);", "ShellExecuteExW(&i);", "execv (a, b);",
                     "NtQueryInformationProcess(h);", 'open("/proc/1/cmdline");', 'path / "environ";',
                     "GetWindowTextW(w, b, 9);", "TerminateProcess(h, 1);", "AdjustTokenPrivileges(t);",
                     "OpenProcess(PROCESS_VM_READ, 0, 1);", "OpenProcess(PROCESS_ALL_ACCESS, 0, 1);",
                     "task_for_pid(a, b, &c);", "proc_pidinfo(1, PROC_PIDVNODEPATHINFO, 0, &i, n);",
                     "CGWindowListCopyWindowInfo(a, b);", 'open("/proc/1/mem");', "WinHttpOpen(a);", "socket(AF_INET, 0, 0);", "ptrace(0);"):
            with self.subTest(code=code):
                self.assertEqual(len(self.problems({"process/x.cpp": code + "\n"})), 1)

    def test_ignores_comments_and_similar_names(self):
        self.assertEqual(self.problems({"core/x.cpp": """
            // system("x") is never called. See https://example.com//path
            /* CreateProcessW( */ throw std::system_error(code); const char* url = "https://a//b";
            auto environment = read("PATH"); skill(1);
        """}), [])

    def test_rejects_files_outside_layers(self):
        self.assertEqual(len(self.problems({"loose.cpp": "", "other/x.cpp": ""})), 2)


if __name__ == "__main__":
    unittest.main()
