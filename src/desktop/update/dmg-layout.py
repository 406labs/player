"""Write or check the mounted Player image's Finder settings without launching Finder."""

import argparse
from pathlib import Path
import sys

from ds_store import DSStore
from mac_alias import Alias, Bookmark
from mac_alias.bookmark import kBookmarkTOCPath, kBookmarkVolumeBookmark, kBookmarkUserName, kBookmarkUID

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("volume", type=Path)
parser.add_argument("--verify", action="store_true")
args = parser.parse_args()

# Finder stores both a legacy alias and a bookmark. The bookmark identifies
# this volume by UUID even when another Player disk is already mounted.
volume = args.volume.resolve()
picture = str(volume / ".background/install.tiff")
background = Alias.for_file(picture)
background.volume.posix_path = "/Volumes/Player"
window = {
    # Reserve 60 points for Finder's title and path bars above and below the artwork.
    "WindowBounds": "{{180, 160}, {540, 300}}",
    "ShowToolbar": False,
    "ShowSidebar": False,
    "SidebarWidth": 180,
    "ContainerShowSidebar": False,
    "ShowStatusBar": False,
    "ShowTabView": False,
    "ShowPathbar": False,
    "PreviewPaneVisibility": False,
}
icons = {
    "viewOptionsVersion": 1,
    # Finder discards the whole icon view (including the image and icon
    # size) if the grid or fallback color is missing, even in picture mode.
    "gridOffsetX": 0.0,
    "gridOffsetY": 0.0,
    "gridSpacing": 54.0,
    "backgroundColorRed": 1.0,
    "backgroundColorGreen": 1.0,
    "backgroundColorBlue": 1.0,
    "arrangeBy": "none",
    "iconSize": 128.0,
    "textSize": 14.0,
    "labelOnBottom": True,
    "showItemInfo": False,
    "showIconPreview": True,
    "scrollPositionX": 0.0,
    "scrollPositionY": 0.0,
    "backgroundType": 2,
    "backgroundImageAlias": background.to_bytes(),
}
layout = {
    ".": {
        "vSrn": (b"long", 1),
        "icvl": (b"type", b"icnv"),
        "vstl": (b"type", b"icnv"),
        "bwsp": window,
        "icvp": icons,
    },
    "Player.app": {"Iloc": (130, 102)},
    "Applications": {"Iloc": (410, 102)},
}
with DSStore.open(str(volume / ".DS_Store"), "r" if args.verify else "w+") as store:
    for item, settings in layout.items():
        for key, value in settings.items():
            if args.verify:
                if store[item][key] != value:
                    raise SystemExit(f"Unexpected Finder setting for {item}: {key}")
            else:
                store[item][key] = value
    if args.verify:
        # Let macOS resolve the stored bookmark on the read-only image.
        sys.stdout.buffer.write(store["."]["pBBk"].to_bytes())
    else:
        # Keep Foundation's file and volume identifiers. Its additional tables
        # describe the build Mac and the temporary DMG, which won't travel with it.
        native = Bookmark.from_bytes(sys.stdin.buffer.read())
        table_id, target = native.tocs[0]
        for key in (kBookmarkTOCPath, kBookmarkVolumeBookmark, kBookmarkUserName, kBookmarkUID):
            target.pop(key, None)
        store["."]["pBBk"] = Bookmark([(table_id, target)])
