"""Manage the audio thumbnailer preference and Player badges in Files."""
from functools import cache
from pathlib import Path

from gi.repository import Gio, GLib


def _local_audio_failure(marker):
    import hashlib

    # GNOME writes Thumb::URI in an uncompressed PNG text chunk. Read only
    # bounded metadata without decoding images or following paths in the cache.
    if marker.is_symlink() or not marker.is_file():
        return False
    with marker.open("rb") as stream:
        data = stream.read(16384)
    key = b"tEXtThumb::URI\0"
    start = data.find(key)
    if start < 4 or not data.startswith(b"\x89PNG\r\n\x1a\n"):
        return False
    end = start + 4 + int.from_bytes(data[start - 4:start], "big")
    uri = data[start + len(key):end]
    if end > len(data) or not uri.startswith(b"file:///"):
        return False
    if marker.stem != hashlib.md5(uri, usedforsecurity=False).hexdigest():
        return False
    return uri.lower().endswith((b".mp3", b".m4a", b".aac", b".flac", b".wav", b".aiff", b".ogg", b".opus"))


def _retry_audio_failures(stamp):
    # GNOME doesn't retry a failed URI until the original file changes. Read
    # only the tiny failure records, never the media or successful previews.
    failures = Path(GLib.get_user_cache_dir()) / "thumbnails/fail/gnome-thumbnail-factory"
    try:
        for marker in failures.glob("*.png"):
            try:
                if _local_audio_failure(marker):
                    marker.unlink(missing_ok=True)
            except OSError:
                continue
        # Leave later failures (for example a corrupt track) alone.
        stamp.parent.mkdir(parents=True, exist_ok=True)
        stamp.touch()
    except OSError:
        pass


def _audio_priority(enabled, entry=Path("/usr/share/thumbnailers/player-audio.thumbnailer")):
    # GNOME chooses the first thumbnailer it finds for a MIME type. Directory
    # order can put gst-audio-thumbnailer first, even when it has no cover to
    # return. User entries have priority over both system entries.
    link = Path(GLib.get_user_data_dir()) / "thumbnailers" / entry.name
    try:
        if enabled and entry.is_file():
            link.parent.mkdir(exist_ok=True, parents=True)
            if not link.is_symlink() and not link.exists():
                link.symlink_to(entry)
            return link.is_symlink() and link.readlink() == entry
        elif link.is_symlink() and link.readlink() == entry:
            link.unlink()
    except OSError:
        # A read-only profile still has the system thumbnailer.
        return False
    return False


def _sync_audio(enabled, *, files_started=False):
    if not _audio_priority(enabled):
        return
    # A running Files process can keep using the previous provider and cache
    # failures again. Give the freshly loaded extension one final retry.
    cache = Path(GLib.get_user_cache_dir()) / "player"
    final = cache / "audio-thumbnails-v1"
    stamp = final if files_started else cache / "audio-thumbnails-v1-pending"
    if final.exists() or stamp.exists():
        return
    if __name__ == "__main__":
        _retry_audio_failures(stamp)
    else:
        # Keep cache I/O off the Files UI thread.
        from threading import Thread
        Thread(target=_retry_audio_failures, args=(stamp,), daemon=True).start()


if __name__ == "__main__":
    # Also run on Player relaunch after an in-app upgrade. python3-nautilus
    # is optional, and a running Files process can still have the old extension.
    app = Gio.AppInfo.get_default_for_type("audio/mpeg", False)
    _sync_audio(app is not None and app.get_id() == "player.desktop")
    raise SystemExit


from gi.repository import GObject, Nautilus


def _badge_transform(x, y, width, height, size):
    # GTK reports logical pixels. Files' medium grid can be just 48 × 27
    # even when the display renders a 96 × 54 video frame.
    short, long = sorted((width, height))
    if not size or short < 24 or long < 48:
        return None
    # GTK transforms around the centre. Let two pixels overhang each edge.
    side = min(32, round(short * 2 / 3), max(18, round(long * 0.24)))
    offset = 2 - (side + size) / 2
    return x + width + offset, y + height + offset, side / size


def _place_badge(badge, image, style):
    box = badge.get_parent()
    if not box or not badge.get_mapped() or not image:
        return
    valid, bounds = image.compute_bounds(box)
    transform = valid and _badge_transform(
        bounds.get_x(), bounds.get_y(), bounds.get_width(), bounds.get_height(), badge.get_width()
    )
    if not transform or badge.get_prev_sibling() or badge.get_next_sibling():
        style.load_from_data(b"")
        return

    x, y, scale = transform
    style.load_from_data(
        b"box { opacity: 1; } "
        + f"image {{ transform: translate({x}px, {y}px) scale({scale}); }}".encode()
    )


def _on_map(badge):
    # Files 50 puts emblems in a column beside the preview. Only adjust a
    # solitary Player emblem in the known grid layout. Leave other views alone.
    if not isinstance(badge, Gtk.Image):
        return True
    icon = badge.get_gicon()
    if not isinstance(icon, Gio.ThemedIcon) or "emblem-player" not in icon.get_names():
        return True
    box = badge.get_parent()
    cell = box and box.get_parent()
    if not cell or cell.__gtype__.name != "NautilusGridCell" or not isinstance(box, Gtk.Box):
        return True
    image = cell.get_first_child()
    if image.__gtype__.name != "NautilusImage" or badge.get_prev_sibling() or badge.get_next_sibling():
        return True

    # The provider is local to these widgets, never the desktop or icon theme.
    style = Gtk.CssProvider()
    for widget in (box, badge):
        widget.get_style_context().add_provider(style, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)

    # Wait for allocation, and repeat when zoom or an incoming thumbnail
    # changes the image size. Never poll the grid or keep a file alive.
    def after_layout(clock):
        clock.disconnect(handler)
        _place_badge(badge, image, style)

    handler = badge.get_frame_clock().connect("after-paint", after_layout)
    watch = Gtk.WidgetPaintable.new(image)
    ref = badge.weak_ref()

    def resized(watch):
        widget = ref()
        if widget:
            GLib.idle_add(_place_badge, widget, watch.get_widget(), style)

    watch.connect("invalidate-size", resized)

    def unmap(widget):
        widget.disconnect(unmap_id)
        watch.set_widget(None)
        for target in (widget, box):
            target.get_style_context().remove_provider(style)

    unmap_id = badge.connect("unmap", unmap)
    return True


@cache
def _enable_grid_badges():
    # Nautilus exposes only the icon name. Observe GTK mapping once per
    # process, and only after encountering a file that opens in Player.
    global Gtk
    app = Gio.Application.get_default()
    if not app or app.get_application_id() != "org.gnome.Nautilus":
        return
    try:
        import gi
        gi.require_version("Gtk", "4.0")
        from gi.repository import Gtk
    except (ImportError, ValueError):
        return
    GObject.add_emission_hook(Gtk.Widget, "map", _on_map)


class PlayerEmblem(GObject.GObject, Nautilus.InfoProvider):
    def __init__(self):
        super().__init__()
        self.defaults = {}
        self.files = {}
        self.monitor = Gio.AppInfoMonitor.get()
        self.monitor.connect("changed", self.defaults_changed)
        _sync_audio(self.opens("audio/mpeg"), files_started=True)

    def opens(self, mime):
        if mime not in self.defaults:
            app = Gio.AppInfo.get_default_for_type(mime, False)
            self.defaults[mime] = app is not None and app.get_id() == "player.desktop"
        return self.defaults[mime]

    def update_file_info(self, file):
        mime = file.get_mime_type()
        if mime and mime.startswith(("video/", "audio/")) and file.get_uri_scheme() == "file":
            # Keep track of unbadged items too, without keeping their folders alive.
            key = hash(file)
            if key not in self.files:
                self.files[key] = file.weak_ref(self.files.__delitem__, key)
            if self.opens(mime):
                _enable_grid_badges()
                file.add_emblem("player")
        return Nautilus.OperationResult.COMPLETE

    def defaults_changed(self, monitor):
        previous, self.defaults = self.defaults, {}
        changed = {mime for mime, opened in previous.items() if self.opens(mime) != opened}
        if "audio/mpeg" in changed:
            _sync_audio(self.opens("audio/mpeg"))
        if changed:
            for ref in list(self.files.values()):
                file = ref()
                if file and file.get_mime_type() in changed:
                    file.invalidate_extension_info()
