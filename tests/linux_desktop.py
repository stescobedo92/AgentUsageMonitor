"""Run with dbus-run-session and xvfb-run in an isolated session.

Arguments: the app and, to test the live view, the built waiting_program.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import synthetic_agents


dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
watcher = 'org.kde.StatusNotifierWatcher'


class Watcher(dbus.service.Object):
    item = None

    @dbus.service.method(watcher, in_signature='s', out_signature='', sender_keyword='sender')
    def RegisterStatusNotifierItem(self, path, sender):
        self.item = (sender, path)

    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ss', out_signature='v')
    def Get(self, interface, key):
        assert key == 'IsStatusNotifierHostRegistered'
        return dbus.Boolean(True)


def visible(name):
    return subprocess.run(['xdotool', 'search', '--onlyvisible', '--name', '^' + name + '$'],
                          stdout=subprocess.DEVNULL).returncode == 0


def wait(check):
    limit = time.monotonic() + 10
    while time.monotonic() < limit:
        GLib.MainContext.default().iteration(False)
        if check():
            return
        time.sleep(0.025)
    raise AssertionError("The desktop did not reach the expected state")


def rows(name):
    """Return the pixels below the summary, which contains the time."""
    window = subprocess.check_output(['xdotool', 'search', '--onlyvisible', '--name', '^' + name + '$'], text=True)
    return subprocess.check_output(['import', '-window', window.split()[0], '-crop', '700x300+0+140', '-strip', 'rgb:-'])


def check_automatic_update(cache, file):
    name = 'Agent Usage Monitor'
    time.sleep(1.5)
    before = rows(name)
    time.sleep(1.5)
    assert rows(name) == before, 'The window changed without new data'
    cache['modelUsage']['sample']['inputTokens'] = 888
    file.write_text(json.dumps(cache), encoding='utf8')
    wait(lambda: rows(name) != before)
    print('Automatic update OK')


def check_live_agents(agents):
    name = 'Agent Usage Monitor'
    before = rows(name)
    with agents:
        wait(lambda: rows(name) != before)
    wait(lambda: rows(name) == before)
    print('Live agents OK')


def check_tray(process, host):
    wait(lambda: host.item is not None)
    time.sleep(0.35)
    assert not visible('Agent Usage Monitor')
    sender, path = host.item
    item = bus.get_object(sender, path)
    props = dbus.Interface(item, 'org.freedesktop.DBus.Properties').GetAll('org.kde.StatusNotifierItem')
    assert props['Menu'] == '/MenuBar' and len(props['IconPixmap'][0][2]) == 4096
    dbus.Interface(item, 'org.kde.StatusNotifierItem').Activate(0, 0)
    wait(lambda: visible('Usage'))
    menu = dbus.Interface(bus.get_object(sender, '/MenuBar'), 'com.canonical.dbusmenu')
    _, root = menu.GetLayout(0, -1, dbus.Array([], signature='s'))
    assert [row[1]['label'] for row in root[2]] == ['Show usage', 'Open window', 'Exit']
    for operation, args in (
        (menu.GetGroupProperties, ([1] * 65, dbus.Array([], signature='s'))),
        (menu.EventGroup, ([(3, 'clicked', dbus.Int32(0, variant_level=1), 0)] * 65,)),
    ):
        try:
            operation(*args)
        except dbus.DBusException as error:
            assert error.get_dbus_name() == 'org.freedesktop.DBus.Error.LimitsExceeded'
        else:
            raise AssertionError('Oversized menu batch was accepted')
    assert process.poll() is None
    print('Oversized requests rejected before dispatch OK')
    menu.Event(2, 'clicked', dbus.Int32(0, variant_level=1), 0)
    wait(lambda: visible('Agent Usage Monitor'))
    menu.Event(3, 'clicked', dbus.Int32(0, variant_level=1), 0, ignore_reply=True)
    assert process.wait(5) == 0


with tempfile.TemporaryDirectory() as home:
    os.environ.update(HOME=home, XDG_DATA_HOME=home, CLAUDE_CONFIG_DIR=home, CODEX_HOME=home,
                      CODEX_SQLITE_HOME=home, GSETTINGS_BACKEND='memory', GDK_BACKEND='x11',
                      GSK_RENDERER='cairo', GTK_A11Y='none', AUM_TEST_ROOT=str(os.getpid()))
    cache = {'modelUsage': {'sample': {'inputTokens': 250, 'outputTokens': 60}}}
    (Path(home) / 'stats-cache.json').write_text(json.dumps(cache), encoding='utf8')
    # Installed first, because the app also shows which commands exist.
    agents = (synthetic_agents.Agents(Path(sys.argv[2]).resolve(strict=True), home, home, only='claude')
              if len(sys.argv) > 2 else None)
    for enabled in (False, True):
        if enabled:
            owner = dbus.service.BusName(watcher, bus)
            host = Watcher(bus, '/StatusNotifierWatcher')
        app = subprocess.Popen([sys.argv[1]])
        try:
            if enabled:
                check_tray(app, host)
                print('Registration, compact view, menu and exit OK')
            else:
                wait(lambda: visible('Agent Usage Monitor'))
                print('Fallback without watcher OK')
                check_automatic_update(cache, Path(home) / 'stats-cache.json')
                if agents:
                    check_live_agents(agents)
        finally:
            if app.poll() is None:
                app.terminate()
                app.wait(3)
