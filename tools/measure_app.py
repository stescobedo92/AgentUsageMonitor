"""Measure startup, idle CPU and memory of a running build with synthetic data.

Windows: python tools/measure_app.py <executable>
Linux:   dbus-run-session -- xvfb-run -a /usr/bin/python3 tools/measure_app.py <executable>

Startup ends when the app has registered its tray icon (Linux) or created its
windows (Windows). It excludes a cold file cache, which needs a restart or
administrator rights to reproduce.
"""

import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import synthetic_profile

LOCATIONS = ("CODEX_HOME", "CODEX_SQLITE_HOME", "CLAUDE_CONFIG_DIR", "XDG_DATA_HOME")


class Windows:
    def __init__(self, titles):
        import ctypes
        from ctypes import wintypes
        self.c, self.w = ctypes, wintypes
        self.titles = set(titles)
        self.user = ctypes.WinDLL("user32", use_last_error=True)
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self.callback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        self.user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
        self.user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
        self.user.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
        for name in ("K32GetProcessMemoryInfo", "GetProcessTimes", "QueryProcessCycleTime", "GetProcessHandleCount"):
            getattr(self.kernel, name).restype = wintypes.BOOL

    def environment(self, home, profile):
        values = {name: str(profile) for name in LOCATIONS + ("USERPROFILE", "APPDATA", "LOCALAPPDATA")}
        values["PATH"] = f"{profile / 'bin'};{os.environ['SystemRoot']}\\System32"
        return values

    def windows(self, process):
        found = {}

        def visit(window, _):
            owner = self.w.DWORD()
            self.user.GetWindowThreadProcessId(window, self.c.byref(owner))
            if owner.value == process.pid:
                text = self.c.create_unicode_buffer(128)
                self.user.GetWindowTextW(window, text, 128)
                found[text.value] = window
            return True

        self.user.EnumWindows(self.callback(visit), 0)
        return found

    def ready(self, process):
        return self.titles <= self.windows(process).keys()

    def open(self, process):
        # The message that Windows sends when the notification icon is selected.
        self.user.PostMessageW(self.windows(process)["Agent Usage Monitor"], 0x8001, 0, 0x10400)

    def sample(self, process):
        c, w = self.c, self.w

        class Memory(c.Structure):
            _fields_ = [("cb", w.DWORD), ("faults", w.DWORD)] + [(name, c.c_size_t) for name in (
                "peak_ws", "ws", "peak_paged", "paged", "peak_nonpaged", "nonpaged", "pagefile", "peak_pagefile",
                "private")]

        handle = w.HANDLE(int(process._handle))
        memory = Memory(cb=c.sizeof(Memory))
        times = [w.FILETIME() for _ in range(4)]
        cycles, handles = c.c_ulonglong(), w.DWORD()
        if not (self.kernel.K32GetProcessMemoryInfo(handle, c.byref(memory), memory.cb) and
                self.kernel.GetProcessTimes(handle, *(c.byref(item) for item in times)) and
                self.kernel.QueryProcessCycleTime(handle, c.byref(cycles)) and
                self.kernel.GetProcessHandleCount(handle, c.byref(handles))):
            raise c.WinError(c.get_last_error())
        cpu = sum((item.dwHighDateTime << 32) + item.dwLowDateTime for item in times[2:]) / 1e4
        return {"cpu_ms": cpu, "megacycles": cycles.value / 1e6, "private_mib": memory.private / 2**20,
                "resident_mib": memory.ws / 2**20, "handles": handles.value}


class Linux:
    def __init__(self, _):
        import dbus
        import dbus.mainloop.glib
        import dbus.service
        from gi.repository import GLib
        name = "org.kde.StatusNotifierWatcher"

        class Watcher(dbus.service.Object):
            def __init__(self, *arguments):
                super().__init__(*arguments)
                self.items = set()

            @dbus.service.method(name, in_signature="s", out_signature="", sender_keyword="sender")
            def RegisterStatusNotifierItem(self, path, sender):
                self.items.add(sender)

            @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="ss", out_signature="v")
            def Get(self, interface, key):
                return dbus.Boolean(True)

        dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
        self.bus = dbus.SessionBus()
        self.owner = dbus.service.BusName(name, self.bus)
        self.watcher = Watcher(self.bus, "/StatusNotifierWatcher")
        self.daemon = dbus.Interface(self.bus.get_object("org.freedesktop.DBus", "/org/freedesktop/DBus"),
                                     "org.freedesktop.DBus")
        self.context = GLib.MainContext.default()

    def environment(self, home, profile):
        values = {name: str(profile) for name in LOCATIONS}
        values.update(HOME=str(home), GSETTINGS_BACKEND="memory", GDK_BACKEND="x11", GSK_RENDERER="cairo",
                      GTK_A11Y="none", PATH=f"{profile / 'bin'}:/usr/bin:/bin")
        return values

    def ready(self, process):
        self.context.iteration(False)
        # Forget each new item after one check. Items of stopped runs have no owner.
        items, self.watcher.items = self.watcher.items, set()
        self.current = next((item for item in items if self.bus.name_has_owner(item) and
                             self.daemon.GetConnectionUnixProcessID(item) == process.pid), None)
        return self.current is not None

    def open(self, _):
        import dbus
        dbus.Interface(self.bus.get_object(self.current, "/StatusNotifierItem"),
                       "org.kde.StatusNotifierItem").Activate(0, 0)

    def sample(self, process):
        base = Path("/proc") / str(process.pid)
        fields = (base / "stat").read_text().rpartition(")")[2].split()
        rollup = dict(line.split(":", 1) for line in (base / "smaps_rollup").read_text().splitlines()[1:])
        # The process file counts only the first thread.
        threads = {task.name: dict(line.split(":", 1) for line in (task / "status").read_text().splitlines())
                   for task in (base / "task").iterdir()}
        kib = lambda key: int(rollup[key].split()[0]) / 1024
        return {"cpu_ms": (int(fields[11]) + int(fields[12])) * 1000 / os.sysconf("SC_CLK_TCK"),
                "private_mib": kib("Private_Clean") + kib("Private_Dirty"), "resident_mib": kib("Rss"),
                "wakeups": {name: int(thread["voluntary_ctxt_switches"]) for name, thread in threads.items()},
                "threads": len(threads), "handles": len(list((base / "fd").iterdir()))}


def launch(platform, executable, home, profile):
    environment = dict(os.environ, **platform.environment(home, profile))
    start = time.perf_counter()
    process = subprocess.Popen([executable], env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        while not platform.ready(process):
            if process.poll() is not None:
                raise RuntimeError(f"The app exited with code {process.returncode}")
            if time.perf_counter() - start > 20:
                raise TimeoutError("The app did not become ready")
            time.sleep(0.001)
        return process, (time.perf_counter() - start) * 1000
    except BaseException:
        stop(process)
        raise


def stop(process):
    if process.poll() is None:
        process.kill()
    process.wait(10)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--runs", type=int, default=15)
    parser.add_argument("--settle", type=float, default=8)
    parser.add_argument("--idle", type=float, default=30)
    parser.add_argument("--open", action="store_true", help="open the panel first, so the numbers are loaded")
    parser.add_argument("--titles", nargs="+", default=["Agent Usage Monitor", "Local usage"],
                        help="Windows that must exist (Windows only)")
    options = parser.parse_args()
    executable = options.executable.resolve(strict=True)
    platform = (Windows if os.name == "nt" else Linux)(options.titles)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as home:
        profile = Path(home).resolve() / "profile"
        synthetic_profile.create(profile, "full")
        startup = []
        for _ in range(options.runs):
            process, elapsed = launch(platform, executable, home, profile)
            stop(process)
            startup.append(elapsed)
        process, _ = launch(platform, executable, home, profile)
        try:
            if options.open:
                platform.open(process)
            time.sleep(options.settle)
            before = platform.sample(process)
            time.sleep(options.idle)
            if process.poll() is not None:
                raise RuntimeError(f"The app ended during the measurement with code {process.returncode}")
            after = platform.sample(process)
        finally:
            stop(process)
    if "wakeups" in after:
        # Threads that ended in between are not counted.
        after["wakeups"] = sum(count - before["wakeups"].get(name, 0) for name, count in after["wakeups"].items())
        before["wakeups"] = 0
    counters = {"cpu_ms", "megacycles", "wakeups"}
    result = {
        "executable_bytes": executable.stat().st_size,
        "startup_ms": {"first": round(startup[0], 1), "median": round(statistics.median(startup), 1),
                       "min": round(min(startup), 1), "max": round(max(startup), 1), "runs": len(startup)},
        "idle_seconds": options.idle,
        "idle": {key: round(after[key] - before[key], 2) for key in after if key in counters},
        "at_rest": {key: round(after[key], 1) for key in after if key not in counters},
    }
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
