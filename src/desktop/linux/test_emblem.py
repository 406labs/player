"""Run against the installed Nautilus extension with throwaway GIO defaults."""
import os
from pathlib import Path
import sys
import tempfile

import gi

gi.require_version("Nautilus", "4.1")
from gi.repository import GLib, GObject, Nautilus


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
    os.environ.update(XDG_DATA_HOME=temp, XDG_CONFIG_HOME=temp)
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

    video, audio, other = File("video/mp4"), File("audio/mpeg"), File("video/x-matroska")
    set_defaults("player", "other")
    provider = PlayerEmblem()
    for file in video, audio, other:
        assert provider.update_file_info(file) == Nautilus.OperationResult.COMPLETE
    assert video.emblems == audio.emblems == ["player"] and not other.emblems
    set_defaults("other", "player")
    loop = GLib.MainLoop()
    GLib.timeout_add(1500, loop.quit)
    loop.run()
    assert audio.invalidated and other.invalidated and not video.invalidated
    provider.update_file_info(audio)
    provider.update_file_info(other)
    assert not audio.emblems and other.emblems == ["player"]
    del audio
    assert len(provider.files) == 2
