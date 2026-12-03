#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
# Same search path as build-app.sh: mpv's .pc needs Homebrew's keg-only libarchive and luajit.
brew_prefix="$(brew --prefix)"
export PKG_CONFIG_PATH="$PWD/.build/vendor/mpv/install/lib/pkgconfig:$brew_prefix/lib/pkgconfig:$brew_prefix/opt/libarchive/lib/pkgconfig:$brew_prefix/opt/luajit/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
# Some Command Line Tools releases omit Testing's macro plugin from discovery.
testing_plugin="$(dirname "$(xcrun --find swiftc)")/../lib/swift/host/plugins/testing/libTestingMacros.dylib"
if [ -f "$testing_plugin" ]; then
    swift test --disable-xctest -Xswiftc -load-plugin-library -Xswiftc "$testing_plugin" "$@"
else
    swift test --disable-xctest "$@"
fi
