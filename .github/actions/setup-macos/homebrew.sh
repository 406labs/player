#!/bin/bash
set -euo pipefail

cd "$(brew --prefix)"
archive="$RUNNER_TEMP/player-homebrew.tar"
if [[ "$CACHE_HIT" == true ]]; then
    gtar --extract --listed-incremental=/dev/null --file="$archive"
    exit 0
fi

# Record only changes to installed packages, their links, and configuration.
# The same runner image supplies the baseline when the archive is restored.
snapshot() {
    local dir
    local dirs=()
    for dir in Cellar Frameworks bin etc include lib libexec opt sbin share var/homebrew/linked; do
        if [[ -d "$dir" ]]; then dirs+=("$dir"); fi
    done
    gtar --create --listed-incremental="$RUNNER_TEMP/player-homebrew.snar" --file="$1" "${dirs[@]}"
}

if [[ "$SAVE_CACHE" == true ]]; then snapshot /dev/null; fi
brew install mpv pkgconf python ffmpeg chromaprint
if [[ "$SAVE_CACHE" == true ]]; then snapshot "$archive"; fi
