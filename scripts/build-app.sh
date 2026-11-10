#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export PKG_CONFIG_PATH="$(brew --prefix)/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
swift build -c release
bin_dir="$(swift build -c release --show-bin-path)"
app="$PWD/dist/Player.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$bin_dir/Player" "$app/Contents/MacOS/Player"
cp Support/Info.plist "$app/Contents/Info.plist"
cp -R "$bin_dir/Player_Player.bundle" "$app/Contents/Resources/"
cp Sources/Player/Resources/FinderProgress.applescript "$app/Contents/Resources/"
cat Sources/Player/AppIcon.swift Support/CreateIcon.swift > .build/CreateIcon.swift
swift .build/CreateIcon.swift .build/Player.iconset
iconutil -c icns .build/Player.iconset -o "$app/Contents/Resources/Player.icns"
cat Sources/Player/AppIcon.swift Support/CreateDocumentIcon.swift > .build/CreateDocumentIcon.swift
swift .build/CreateDocumentIcon.swift .build/PlayerDocument.iconset
iconutil -c icns .build/PlayerDocument.iconset -o "$app/Contents/Resources/PlayerDocument.icns"
codesign --force --sign - "$app"
printf 'Built %s\n' "$app"
