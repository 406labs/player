"""Check an installed or packaged Player against a private session bus and display.

Run inside dbus-run-session and xvfb-run, with gnome-keyring and python3-gi installed:
  python3 test_desktop.py path/to/player path/to/secret-tool path/to/video
"""

import os
import signal
import subprocess
import sys
import time

from gi.repository import Gio, GLib

PLAYER, SECRET_TOOL, VIDEO = sys.argv[1:]
MPRIS = "org.mpris.MediaPlayer2"
SLEEP = """<node><interface name="org.freedesktop.ScreenSaver">
<method name="Inhibit"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="u" direction="out"/></method>
<method name="UnInhibit"><arg type="u" direction="in"/></method></interface></node>"""

bus = Gio.bus_get_sync(Gio.BusType.SESSION)
inhibitors = set()


def sleep_call(connection, sender, path, interface, method, parameters, invocation):
    if method == "Inhibit":
        assert parameters.unpack()[0] == "Player", parameters
        inhibitors.add(42)
        invocation.return_value(GLib.Variant("(u)", (42,)))
    else:
        inhibitors.discard(*parameters.unpack())
        invocation.return_value(None)


def call(name, path, interface, method, parameters=None):
    return bus.call_sync(name, path, interface, method, parameters, None, 0, 3000).unpack()


def wait(what, ready, seconds=30):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        GLib.MainContext.default().iteration(False)
        if ready():
            print("ok", what, flush=True)
            return
        time.sleep(0.05)
    raise SystemExit(f"Timed out waiting for {what}")


def secrets():
    subprocess.run(["gnome-keyring-daemon", "--unlock", "--components=secrets"], input=b"test", check=True,
                   stdout=subprocess.DEVNULL)
    item = ["application", "player-package-test"]
    subprocess.run([SECRET_TOOL, "store", "--label=Player test", *item], input=b"credential", check=True)
    found = subprocess.run([SECRET_TOOL, "lookup", *item], check=True, capture_output=True).stdout
    assert found.strip() == b"credential", found
    subprocess.run([SECRET_TOOL, "clear", *item], check=True)
    assert subprocess.run([SECRET_TOOL, "lookup", *item], capture_output=True).returncode
    print("ok Secret Service", flush=True)


def media():
    info = Gio.DBusNodeInfo.new_for_xml(SLEEP).interfaces[0]
    bus.register_object("/org/freedesktop/ScreenSaver", info, sleep_call)
    Gio.bus_own_name_on_connection(bus, "org.freedesktop.ScreenSaver", 0)
    player = subprocess.Popen([PLAYER, VIDEO])
    try:
        names = lambda: [n for n in call("org.freedesktop.DBus", "/", "org.freedesktop.DBus", "ListNames")[0]
                         if n.startswith(MPRIS + ".Player.")]
        wait("MPRIS registration", names)
        name, = names()
        get = lambda key: call(name, "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties", "Get",
                               GLib.Variant("(ss)", (MPRIS + ".Player", key)))[0]
        send = lambda method: call(name, "/org/mpris/MediaPlayer2", MPRIS + ".Player", method)
        wait("playback", lambda: get("PlaybackStatus") == "Playing" and get("Position") > 0)
        wait("sleep inhibition", lambda: inhibitors)
        send("Pause")
        wait("pause from MPRIS", lambda: get("PlaybackStatus") == "Paused")
        wait("sleep allowed while paused", lambda: not inhibitors)
        send("PlayPause")
        wait("resume from MPRIS", lambda: get("PlaybackStatus") == "Playing" and inhibitors)
        call(name, "/org/mpris/MediaPlayer2", MPRIS, "Quit")
        assert player.wait(15) == 0, player.returncode
        wait("sleep allowed after quitting", lambda: not inhibitors)
    finally:
        if player.poll() is None:
            player.send_signal(signal.SIGTERM)
            player.wait(10)


secrets()
media()
