#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
check_dir="$(mktemp -d /tmp/player-pane-layout.XXXXXX)"
trap 'rm -rf "$check_dir"' EXIT
# The shared HUD clock compiles here without its package, so give swiftc a package name
# for its `package` declarations and the scheduler protocol it refers to.
swiftc -package-name player Sources/PlayerCore/MainScheduler.swift Sources/PlayerPresentation/HUDVisibility.swift \
    Sources/Player/SubtitlePanePresentation.swift Support/PaneLayoutChecks.swift -o "$check_dir/checks"
"$check_dir/checks"
