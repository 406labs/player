# Development

## Player 1.0

Use the [root CMake build](../README.md#build-from-source) for Qt on macOS, Linux and Windows. The [desktop guide](../src/desktop/README.md) lists the dependencies and platform-specific tests.

The [desktop release workflow](../.github/workflows/release.yml) tests all five OS and CPU combinations. A matching `qt-vX.Y.Z-beta.N` or `vX.Y.Z-rc.N` tag prepares a prerelease draft. Release candidates and final `vX.Y.Z` builds include the additional Player.app ZIP for Mac upgrades. An ordinary push to main runs verification only. Publication is manual. See [release qualification](../src/desktop/BETA.md#packaging-updates).

## Reproducing the original Swift apps

The [v1.0.0 source snapshot](https://github.com/406labs/player/tree/v1.0.0) preserves the SwiftUI and GTK projects, their tests and build scripts. To reproduce either app, check out that tag in a separate directory and follow its [build and test instructions](https://github.com/406labs/player/blob/v1.0.0/docs/development.md#reproducing-the-original-swift-apps). The [original 0.4.0 packages](https://github.com/406labs/player/releases/tag/v0.4.0) remain available for rollback.

The Qt build keeps the [Finder script, icon generator and Mac bundle identity](../src/desktop/macos) together. Only the icon generator uses Swift. The [upgrade rehearsal](../src/desktop/BETA.md#mac-upgrade-rehearsal) checks compatibility with the original Mac updater.
