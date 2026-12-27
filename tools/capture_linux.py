"""Capture GTK windows with synthetic data on a private virtual display.

Run inside dbus-run-session and xvfb-run so no real desktop is involved:
  dbus-run-session -- xvfb-run -a -s "-screen 0 1280x1000x24" \\
    /usr/bin/python3 tools/capture_linux.py <executable> <output directory>
Requires xdotool and ImageMagick.
"""

import argparse
import contextlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import synthetic_agents
import synthetic_profile

WATCHER = "org.kde.StatusNotifierWatcher"


class Watcher(dbus.service.Object):
    item = None

    @dbus.service.method(WATCHER, in_signature="s", out_signature="", sender_keyword="sender")
    def RegisterStatusNotifierItem(self, path, sender):
        self.item = (sender, path)

    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="ss", out_signature="v")
    def Get(self, interface, key):
        return dbus.Boolean(True)


def find(title):
    result = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", f"^{title}$"],
                            capture_output=True, text=True)
    return result.stdout.split()


def wait(check):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        GLib.MainContext.default().iteration(False)
        value = check()
        if value:
            return value
        time.sleep(0.05)
    raise TimeoutError("The desktop did not reach the expected state")


def save(title, path):
    window = wait(lambda: find(title))[0]
    time.sleep(1)
    subprocess.run(["import", "-window", window, "-strip", str(path)], check=True)
    print("Saved", path.name)


def save_icon(bus, sender, path):
    # The desktop draws the icon, so take the pixels the app sends to it.
    item = dbus.Interface(bus.get_object(sender, "/StatusNotifierItem"), "org.freedesktop.DBus.Properties")
    width, height, pixels = item.Get(WATCHER.replace("Watcher", "Item"), "IconPixmap", byte_arrays=True)[0]
    argb = bytes(pixels)
    rgba = b"".join(argb[i + 1:i + 4] + argb[i:i + 1] for i in range(0, len(argb), 4))
    subprocess.run(["convert", "-size", f"{width}x{height}", "-depth", "8", "rgba:-", "-strip", str(path)],
                   input=rgba, check=True)
    print("Saved", path.name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--scenario", choices=synthetic_profile.SCENARIOS, default="full")
    parser.add_argument("--prefix", default="")
    parser.add_argument("--update", action="store_true",
                        help="also change the counters and save the window again without using it")
    parser.add_argument("--agents", type=Path, metavar="WAITING_PROGRAM",
                        help="also run harmless programs with the names of agents")
    options = parser.parse_args()
    options.output.mkdir(parents=True, exist_ok=True)

    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    owner = dbus.service.BusName(WATCHER, bus)
    host = Watcher(bus, "/StatusNotifierWatcher")
    with tempfile.TemporaryDirectory() as home:
        profile = Path(home) / "profile"
        synthetic_profile.create(profile, options.scenario)
        environment = dict(os.environ, HOME=home, GSETTINGS_BACKEND="memory", GDK_BACKEND="x11",
                           GSK_RENDERER="cairo", GTK_A11Y="none", PATH=f"{profile / 'bin'}:/usr/bin:/bin")
        for name in ("CODEX_HOME", "CODEX_SQLITE_HOME", "CLAUDE_CONFIG_DIR", "XDG_DATA_HOME"):
            environment[name] = str(profile)
        # Hides the real agents of this computer.
        environment["AUM_TEST_ROOT"] = str(os.getpid())
        agents = (synthetic_agents.Agents(options.agents.resolve(strict=True), home, profile)
                  if options.agents else contextlib.nullcontext())
        with agents:
            app = subprocess.Popen([options.executable], env=environment, stderr=subprocess.DEVNULL)
            try:
                sender, path = wait(lambda: host.item)
                time.sleep(0.5)
                dbus.Interface(bus.get_object(sender, path), WATCHER.replace("Watcher", "Item")).Activate(0, 0)
                save_icon(bus, sender, options.output / f"{options.prefix}tray-icon.png")
                save("Usage", options.output / f"{options.prefix}panel.png")
                menu = dbus.Interface(bus.get_object(sender, "/MenuBar"), "com.canonical.dbusmenu")
                menu.Event(2, "clicked", dbus.Int32(0, variant_level=1), 0)
                save("Agent Usage Monitor", options.output / f"{options.prefix}window.png")
                if options.update:
                    synthetic_profile.update(profile)
                    time.sleep(3)
                    save("Agent Usage Monitor", options.output / f"{options.prefix}window-updated.png")
            finally:
                app.terminate()
                app.wait(5)
    del owner


if __name__ == "__main__":
    main()
