# Development

## Player

Use the [root CMake build](../README.md#build-from-source) for Qt on macOS, Linux and Windows. The [desktop guide](../src/desktop/README.md) lists the dependencies and platform-specific tests.

The [desktop release workflow](../.github/workflows/release.yml) tests all five OS and CPU combinations and both AppImages on pushes to main, tags and manual runs. A pull request builds Ubuntu and Windows on x64 only, without the 90-second stress test. It adds the Mac build when it changes Mac code or its packaging ([mac-pr.yml](../.github/workflows/mac-pr.yml)), and the AppImages when it changes their packaging ([appimage-pr.yml](../.github/workflows/appimage-pr.yml)). Windows still packages the installer on a pull request, but it installs, upgrades and removes it, and rehearses the portable upgrade, only when the pull request changes the Windows packaging or update code. Builds restore compiled objects with ccache from the cache the last push to main saved, and the AppImage builds restore the libraries they compile from source, except on tags. A matching `vX.Y.Z-beta.N` or `vX.Y.Z-rc.N` tag prepares a prerelease draft, and `vX.Y.Z` prepares a stable one. An ordinary push to main runs verification only. Publication is manual. A pull request that only changes `src/desktop/VERSION.txt` and `src/desktop/RELEASES.md`, plus the README or site, skips this workflow. The [release notes check](../.github/workflows/release-notes.yml) runs the release scripts instead, and the merge to main and the tag still run every platform. CodeQL scans every pull request in full, because main's ruleset blocks a merge until each CodeQL language has reported. See [release qualification](../src/desktop/BETA.md#packaging-updates).

[CodeQL](../.github/workflows/codeql.yml) scans the workflows, the Python scripts and the C++ on every pull request, on main and weekly. The C++ scan builds Player in the same `ubuntu:26.04` image as the DEB. [Dependabot](../.github/dependabot.yml) opens one grouped pull request a month for the workflow actions and one for the hash-pinned packaging tools. Workflow actions are pinned to commit SHAs, with the version in a comment after each one.

## Reproducing the original Swift apps

The [v1.0.0 source snapshot](https://github.com/406labs/player/tree/v1.0.0) preserves the SwiftUI and GTK projects, their tests and build scripts. To reproduce either app, check out that tag in a separate directory and follow its [build and test instructions](https://github.com/406labs/player/blob/v1.0.0/docs/development.md#reproducing-the-original-swift-apps). The [original 0.4.0 packages](https://github.com/406labs/player/releases/tag/v0.4.0) remain available for rollback.

The Qt build keeps the [Finder script, icon generator and Mac bundle identity](../src/desktop/macos) together. Only the icon generator uses Swift. The [upgrade rehearsal](../src/desktop/BETA.md#mac-upgrade-rehearsal) checks compatibility with the original Mac updater.
