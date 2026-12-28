# Product

<!-- impeccable:product-schema 1 -->

## Platform

web (the landing page). The product itself is a desktop app for macOS, Windows and Linux.

## Stack

Landing page: hand-written static HTML and CSS, published to GitHub Pages at `406labs.github.io/player` by a workflow. The workflow fills in the version and download links from the latest stable release whenever one is published, so the page needs no edit per version and its downloads work without JavaScript. A push to `main` doesn't deploy the page; without a release, the workflow is run by hand on `main`. A small script only picks the visitor's platform. (Confirmed 2026-12-18, issue #125.)

## Users

People who want to watch or listen to files they already have on their computer, mostly not developers. They arrive from a link or a search, want to know in seconds what Player does, and want the right download for their computer without reading a table. Secondary: people already using Player who come back for a new version, the guide or release notes.

## Product Purpose

Player plays local video and audio on macOS, Windows and Linux. Open a file and start watching, without scanning a library or setting up a server. The landing page exists so that someone who isn't a developer can see what Player does and get the right download; today the only way in is the README. Success: a visitor understands Player from the first screen, downloads the right package, and gets past the first-launch warning.

## Positioning

A local player that knows how people watch series and listen to music from folders: it groups episodes by folder and resumes where you stopped, skips intros and outros by comparing audio across nearby episodes, lets you fix subtitle timing by dragging lines against the audio waveform, and keeps a track playing in a floating mini player. No account, no library, no server. One Qt Quick interface and mpv engine on all three systems.

## Operating Context

Visitors are on a desktop or laptop deciding whether to install, or on a phone following a link (they can read, but will download later on the computer). Downloads come from GitHub Releases. The in-app updater (Settings → Updates) has Stable and Beta channels; Beta gets early previews.

## Capabilities and Constraints

- Packages per release: macOS ARM64 DMG (and ZIP for the updater); Windows x64 and ARM64 MSI and portable ZIP; Linux x64 and ARM64 DEB (Ubuntu 26.04) and AppImage (x64: glibc 2.35+, e.g. Ubuntu 22.04, Debian 12, Fedora 36; ARM64: glibc 2.39+, e.g. Ubuntu 24.04, Debian 13, Fedora 40). Each has a `.sha256`.
- Asset names: `Player-<version>-<OS>-<arch>.<ext>`, with OS `macOS` / `Windows` / `Linux` and arch `arm64` / `x86_64`.
- Requirements: macOS 15 or later (Apple silicon only); Windows 11 (x64 or ARM64); Linux as above. No Intel Mac build.
- Packages have no publisher signature. The Mac app is ad hoc signed and unnotarized; macOS and Windows warn on first launch. The page must say how to get past it.
- Player collects nothing and needs no account for local playback. TVmaze and SubDL are optional and off until enabled. SubDL needs the user’s own free account and API key.
- The page must work on phones, in light and dark mode, and without JavaScript for the main content.
- Analytics: privacy-friendly, cookieless, disclosed on the page (confirmed). Undecided: which service; GoatCounter is the proposal.
- Beta channel: mention it (confirmed).

## Brand Commitments

- Name: Player. Organization: 406labs. License GPL-3.0-or-later.
- App icon: a rounded square tile with a rounded play triangle, black tile and white triangle by default (drawn in `src/desktop/AppIcon.cpp`). On macOS the icon can follow the active theme.
- App themes: Mono, Mineral (blue), Graphite (lavender), Paper (gold), each with light and dark palettes (`src/desktop/InterfaceStyle.qml`).
- Voice: plain, direct, second person, product language from the README ("Open a file and start watching"). No hype.

## Evidence on Hand

- `site/media/`: captures of the current Mac app (a build of `main` after #142, ahead of Player 1.4.0, in the default Mono dark theme, 2026-12-18): skip-intro, episodes, subtitle-sync, history, audio (Horizon visualizer) and mini-player. A demo library built from Blender open movies: "Open Movie Anthology" episodes with an "Intro" chapter, Tears of Steel with its English subtitles, and the Elephants Dream soundtrack.
- `docs/screenshots/`: the pre-1.0 Mac interface, kept for the README's "Earlier versions" section.
- Screenshot media credits: Big Buck Bunny and Tears of Steel, © Blender Foundation, CC BY 3.0; Elephants Dream soundtrack by Jan Morgenstern, © Blender Foundation, CC BY 2.5. Credit required.
- No testimonials, download counts, press or reviews exist. Do not invent any.

## Product Principles

1. Show the app doing the job; the interface is the proof.
2. One obvious download for the visitor's computer, every other package one click away.
3. Be honest about rough edges: unsigned packages, Apple silicon only, betas.
4. Nothing to sign up for, nothing collected without saying so.

## Accessibility & Inclusion

WCAG AA contrast in both color schemes; keyboard reachable; readable without JavaScript; respects reduced motion.
