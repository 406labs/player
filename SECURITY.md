# Security policy

## Supported versions

Security fixes go into the next release, which Player offers through its in-app updates.

| Version | Supported |
|---|---|
| Latest stable release | Yes |
| Latest beta or release candidate | Yes, until the stable release that follows it |
| Older 1.x releases | No. Update to the latest release. |
| 0.x (the original Swift and GTK apps) | No |

## Reporting a vulnerability

Report vulnerabilities privately through [GitHub's private vulnerability reporting](https://github.com/406labs/player/security/advisories/new). Don't open a public issue, pull request or discussion.

Include:

- the Player version, from **Settings → Updates** or **About Player**,
- the operating system and CPU architecture,
- the steps or file that reproduce the problem, and what an attacker gains.

The fix and the advisory are worked out in the private report. Once a fixed release is out, the advisory is published with credit to you, unless you'd rather stay anonymous.

## Scope

In scope:

- Player on macOS, Windows and Linux, including how it opens media, subtitles and playlists.
- The in-app updater and the release packages: DMG, MSI, portable ZIP, DEB and AppImage.
- The workflows in `.github/workflows` that build and sign releases.

Player bundles Qt, mpv and FFmpeg in some packages. Report a flaw in one of them to its own project. Report it here too if Player's bundled version is affected, so a release can pick up the fix.
