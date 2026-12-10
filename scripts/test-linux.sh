#!/bin/bash
# Run the shared and Linux test suites. The media-controls tests need a session bus,
# so they get a private one when dbus-run-session is installed and are skipped otherwise.
set -euo pipefail
cd "$(dirname "$0")/.."
if command -v dbus-run-session >/dev/null; then
    exec dbus-run-session -- env PLAYER_PRIVATE_SESSION_BUS=1 swift test "$@"
fi
swift test "$@"
