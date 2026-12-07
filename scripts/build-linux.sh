#!/bin/bash
# Build Player for Linux from source against the system's libmpv, GTK 4 and libadwaita.
# Usage: scripts/build-linux.sh [debug|release]   (default: release)
set -euo pipefail
cd "$(dirname "$0")/.."
configuration="${1:-release}"

missing=()
for module in gtk4 libadwaita-1 mpv epoxy; do
    pkg-config --exists "$module" || missing+=("$module")
done
if [ ${#missing[@]} -gt 0 ]; then
    echo "Missing development packages for: ${missing[*]}" >&2
    echo "On Ubuntu or Debian: sudo apt install pkg-config libgtk-4-dev libadwaita-1-dev libmpv-dev libepoxy-dev" >&2
    exit 1
fi
command -v swift >/dev/null || { echo "Swift 6.2 or later is required: https://www.swift.org/install/linux/" >&2; exit 1; }

swift build -c "$configuration" --product Player "${@:2}"
echo "Built $(swift build -c "$configuration" --show-bin-path)/Player"
