"""Run against the installed Nautilus extension with throwaway GIO defaults."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

import gi

gi.require_version("Nautilus", "4.1")
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import GdkPixbuf, GLib, GObject, Nautilus


class File(GObject.GObject):
    def __init__(self, mime):
        super().__init__()
        self.mime = mime
        self.emblems = []
        self.invalidated = False

    def get_mime_type(self):
        return self.mime

    def get_uri_scheme(self):
        return "file"

    def add_emblem(self, name):
        self.emblems.append(name)

    def invalidate_extension_info(self):
        self.invalidated = True
        self.emblems.clear()


with tempfile.TemporaryDirectory() as temp:
    os.environ.update(XDG_DATA_HOME=temp, XDG_CONFIG_HOME=temp, XDG_CACHE_HOME=temp)
    assert GLib.get_user_cache_dir() == GLib.get_user_data_dir() == temp
    apps = Path(temp) / "applications"
    apps.mkdir()
    desktop = Path(sys.argv[1]).read_text().replace("Exec=player ", "Exec=/bin/true ")
    for name in ("player", "other"):
        (apps / (name + ".desktop")).write_text(desktop)
    sys.path.insert(0, sys.argv[2])
    from player_emblem import PlayerEmblem, _audio_priority, _badge_transform

    entry = Path(temp) / "test.thumbnailer"
    entry.touch()
    link = Path(temp) / "thumbnailers" / entry.name
    _audio_priority(True, entry)
    assert link.is_symlink() and link.readlink() == entry
    _audio_priority(False, entry)
    assert not link.is_symlink()
    link.write_text("custom")
    _audio_priority(True, entry)
    _audio_priority(False, entry)
    assert link.read_text() == "custom"

    # Bounds are relative to the emblem column, including letterboxing.
    for x, y, width, height, side in [
        (-50, 10, 48, 27, 18),  # Medium grid in Ubuntu Files
        (-40, 0, 27, 48, 18),
        (-98, 21, 96, 54, 23),
        (-170, 37, 168, 94, 32),
        (-78, 0, 54, 96, 23),
    ]:
        dx, dy, scale = _badge_transform(x, y, width, height, 16)
        assert 16 * scale == side
        assert dx + 8 + 8 * scale == x + width + 2
        assert dy + 8 + 8 * scale == y + height + 2
    assert _badge_transform(-34, 0, 32, 32, 16) is None
    assert _badge_transform(-34, 7, 32, 18, 16) is None
    assert _badge_transform(-98, 38, 96, 20, 16) is None
    assert _badge_transform(-98, 21, 96, 54, 0) is None

    # Simulate another app changing defaults. GIO can invalidate its own cache
    # without notifying the calling process's AppInfoMonitor.
    def set_defaults(audio, mkv):
        (Path(temp) / "mimeapps.list").write_text(
            "[Default Applications]\nvideo/mp4=player.desktop\n"
            f"audio/mpeg={audio}.desktop\nvideo/x-matroska={mkv}.desktop\n"
        )

    thumbnails = Path(temp) / "thumbnails"
    failures = thumbnails / "fail/gnome-thumbnail-factory"
    priority = Path(temp) / "thumbnailers/player-audio.thumbnailer"

    def png(uri, directory=failures):
        directory.mkdir(parents=True, exist_ok=True)
        path = directory / (hashlib.md5(uri.encode(), usedforsecurity=False).hexdigest() + ".png")
        image = GdkPixbuf.Pixbuf.new(GdkPixbuf.Colorspace.RGB, True, 8, 1, 1)
        image.fill(0)
        image.savev(str(path), "png", ["tEXt::Thumb::URI"], [uri])
        return path

    def launch():
        subprocess.run([sys.executable, "-IB", str(Path(sys.argv[2]) / "player_emblem.py")], check=True)

    track = "file:///Music/01%20Piano.MP3"
    failure = png(track)
    cover = png(track, thumbnails / "large")
    video_failure = png("file:///Music/02.mp4")
    remote = png("smb://host/03.mp3")
    invalid = png("file:///Music/04.mp3")
    invalid.write_bytes(b"broken")
    mismatch = png("file:///Music/05.mp3").rename(failures / "unrelated.png")
    linked = png("file:///Music/06.mp3", thumbnails / "large")
    (failures / linked.name).symlink_to(linked)
    preserved = {p: p.read_bytes() for p in (cover, video_failure, remote, invalid, mismatch, failures / linked.name)}

    set_defaults("other", "player")
    launch()
    assert failure.exists() and not priority.is_symlink()
    set_defaults("player", "other")
    launch()
    assert priority.is_symlink() and not failure.exists()
    # Files may have cached a failure again before loading the updated extension.
    png(track)
    launch()
    assert failure.exists()
    video, audio, other = File("video/mp4"), File("audio/mpeg"), File("video/x-matroska")
    provider = PlayerEmblem()
    for _ in range(100):
        if (Path(temp) / "player/audio-thumbnails-v1").exists():
            break
        time.sleep(0.02)
    assert not failure.exists()
    png(track)
    launch()
    assert failure.exists()
    assert all(p.read_bytes() == original for p, original in preserved.items())
    for file in video, audio, other:
        assert provider.update_file_info(file) == Nautilus.OperationResult.COMPLETE
    assert video.emblems == audio.emblems == ["player"] and not other.emblems
    set_defaults("other", "player")
    loop = GLib.MainLoop()
    GLib.timeout_add(1500, loop.quit)
    loop.run()
    assert not priority.is_symlink()
    assert audio.invalidated and other.invalidated and not video.invalidated
    provider.update_file_info(audio)
    provider.update_file_info(other)
    assert not audio.emblems and other.emblems == ["player"]
    del audio
    assert len(provider.files) == 2
