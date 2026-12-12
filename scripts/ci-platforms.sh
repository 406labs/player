#!/bin/bash
# Print the CI jobs needed for the difference between the event base and the tested checkout.
set -euo pipefail
base="${1:-}"
paths="$(mktemp)"
trap 'rm -f "$paths"' EXIT

macos=true
linux=true
# Manual runs, new branches and unavailable bases get full coverage.
# Disabling rename detection exposes both sides of a move between platforms.
if [[ -n "$base" && ! "$base" =~ ^0+$ ]] &&
   { git cat-file -e "${base}^{commit}" 2>/dev/null || git fetch --no-tags --depth=1 origin "$base"; } &&
   git diff --no-renames --name-only -z "$base" HEAD -- > "$paths"; then
    macos=false
    linux=false
    while IFS= read -r -d '' path; do
        case "$path" in
            README.md|docs/*|.context/*) ;;
            Sources/Player/*|Support/mpv/*|Support/Info.plist|Support/CreateIcon.swift|\
            Support/CreateDocumentIcon.swift|Support/PaneLayoutChecks.swift|\
            scripts/build-app.sh|scripts/build-mpv.py|scripts/bundle-app.sh|scripts/bundle-dependencies.py|\
            scripts/package-release.sh|scripts/test.sh|scripts/test-pane-layout.sh|\
            scripts/smoke-ci.sh|scripts/smoke-test.sh|scripts/prepare-smoke-tests.sh)
                macos=true ;;
            Sources/PlayerGTK/*|Sources/CAdwaita/*|Sources/CGtk4/*|Sources/CEpoxy/*|\
            Sources/CXattr/*|Tests/PlayerGTKTests/*|Support/linux/*|scripts/build-linux.sh|\
            scripts/test-linux.sh|scripts/test-linux-graphics.sh|scripts/package-appimage.sh)
                linux=true ;;
            *) macos=true; linux=true; break ;;
        esac
    done < "$paths"
fi
printf 'macos=%s\nlinux=%s\n' "$macos" "$linux"
