"""The thumbnail belongs to Files. Only the emblem follows the default app."""
from gi.repository import Gio, GObject, Nautilus


class PlayerEmblem(GObject.GObject, Nautilus.InfoProvider):
    def __init__(self):
        super().__init__()
        self.defaults = {}
        self.files = {}
        self.monitor = Gio.AppInfoMonitor.get()
        self.monitor.connect("changed", self.defaults_changed)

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
                file.add_emblem("player")
        return Nautilus.OperationResult.COMPLETE

    def defaults_changed(self, monitor):
        previous, self.defaults = self.defaults, {}
        changed = {mime for mime, opened in previous.items() if self.opens(mime) != opened}
        if changed:
            for ref in list(self.files.values()):
                file = ref()
                if file and file.get_mime_type() in changed:
                    file.invalidate_extension_info()
