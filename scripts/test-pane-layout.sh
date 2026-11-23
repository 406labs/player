#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
check_dir="$(mktemp -d /tmp/player-pane-layout.XXXXXX)"
trap 'rm -rf "$check_dir"' EXIT
swiftc Sources/Player/HUDVisibility.swift Sources/Player/SubtitlePanePresentation.swift \
    Support/PaneLayoutChecks.swift -o "$check_dir/checks"
"$check_dir/checks"
