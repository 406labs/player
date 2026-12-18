# Player

Player plays local video and audio on **macOS, Windows and Linux**. The same Qt Quick interface and mpv engine power all three versions. Open a file and start watching without scanning a library or setting up a server.

[Website](https://406labs.github.io/player/) · [Downloads](https://github.com/406labs/player/releases) · [Desktop guide and shortcuts](src/desktop/README.md) · [Report a bug](https://github.com/406labs/player/issues/new)

## Install Player

Download Player 1.3.0 below, or choose another build from [Releases](https://github.com/406labs/player/releases). The [latest release](https://github.com/406labs/player/releases/latest) excludes betas and release candidates. Each package has a matching `.sha256` file.

| Platform | Intel or AMD (x64) | Arm (ARM64) |
| --- | --- | --- |
| macOS 15+ | — | [DMG](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-macOS-arm64.dmg) |
| Windows | [MSI](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Windows-x86_64.msi) · [portable ZIP](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Windows-x86_64.zip) | [MSI](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Windows-arm64.msi) · [portable ZIP](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Windows-arm64.zip) |
| Ubuntu 26.04 | [DEB](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Linux-x86_64.deb) | [DEB](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Linux-arm64.deb) |
| Other Linux from 2024 or later | [AppImage](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Linux-x86_64.AppImage) | [AppImage](https://github.com/406labs/player/releases/download/v1.3.0/Player-1.3.0-Linux-arm64.AppImage) |

- **Mac** — Open the DMG, drag **Player** to **Applications**, then eject the disk image. The in-app updater uses the ZIP.
- **Windows** — Run the MSI. It installs for your account without an administrator prompt. For a portable copy, extract the entire ZIP to a folder you can write to, then run `player.exe`.
- **Ubuntu** — Run `sudo apt install ./Player-*.deb` in a folder containing only the matching DEB. Saving OpenSubtitles credentials requires a desktop with Secret Service and `libsecret-tools`. If the package is missing, run `sudo apt install libsecret-tools` once. The in-app updater skips recommended packages.
- **Other Linux** — The AppImage runs on distributions with glibc 2.39 or newer, such as Ubuntu 24.04, Debian 13 and Fedora 40. Make it executable with `chmod +x Player-*.AppImage`, then open it. Keep it in a folder you can write to so Player can update it. See [AppImage on Linux](src/desktop/README.md#appimage-on-linux).

**Signing** — The packages have no publisher signature. The Mac app is ad hoc signed and unnotarized. macOS and Windows may show a warning on first launch.

## Upgrading

Back up your profile and keep the previous app until you’ve checked your history, playback positions and preferences.

- **Player 1.1 and 1.2** — Check **Settings → Updates** or install the matching package above. If you’re upgrading from 1.1, your autoplay choice carries over to both audio and video. You can change each one separately under **Settings → Playback**.
- **Player 1.0, betas and release candidates** — Install 1.3.0 manually once. These versions look for the old `Player-Qt` package names, so **Settings → Updates** doesn't offer it. Your profile carries over, and later updates arrive in the app. On Windows, delete the old portable folder afterwards. On Ubuntu, the DEB replaces `player-qt-preview`.
- **Original Mac app** — Choose **Player → Check for Updates** for stable releases. To try a release candidate, install its ZIP manually.
- **Linux AppImage 0.4.0** — Install the DEB or the new AppImage manually. Keep the old AppImage if you want to switch back.

On a fresh Mac or Linux profile, quit the original app and choose **Import from Player** on first launch. Player copies your data and leaves the original profile intact. See [import and rollback](src/desktop/README.md#first-launch-and-rollback) for existing profiles and recovery.

## Listening to audio

- **Find a track.** Filter History by Audio, search by title or artist, and expand **See Files** to browse tracks in a folder. Tracks without cover art show a waveform. Player leaves your audio files and tags untouched.
- **Use the mini player.** Choose **View → Mini Player** while listening to keep the track and playback controls in a floating window. Press **Escape** to switch back.
- **Adjust the sound.** Right-click the visualizer and choose **Equalizer** to switch between Flat, Bass boost and Vocal clarity.
- **Choose a visualizer.** Under **Settings → Playback → Audio**, pick Horizon, Mixtape, Orbit or Jellyfish. Keep its original colors, or match the album artwork or your app theme. Set **Visualizer intensity** to Gentle, Normal or Intense to change how strongly it reacts.
- **Keep music playing.** Set audio to **Always load next** and video to **Ask every time**. Player skips videos between tracks in the same folder.

## Watching a series

- **Resume by folder.** History groups episodes together. Continue where you stopped or open **See Files** to choose another episode, including one you haven’t played yet.
- **Undo a removal.** After removing a folder card or a single file from History, select **Undo** within five seconds to restore the last removal. Your files, playback positions and bookmarks stay intact.
- **Skip intros and outros.** Player checks chapters and compares audio fingerprints across nearby episodes. Press **I** during a marked section to skip it. Automatic skipping is optional.
- **Fix subtitle timing.** Press **⌘S** on macOS or **Ctrl+S** elsewhere. Search for a line, drag it against the audio waveform and export a synced SRT or styled ASS file.
- **Keep a scene.** Bookmark a moment with **B** or mark a range and export a clip with FFmpeg.

The [desktop guide](src/desktop/README.md) also covers Picture in Picture, themes, audio tracks, OpenSubtitles, TVmaze and Finder integration. Local playback needs no account.

<details>
<summary>Earlier versions and screenshots</summary>

The [0.4.0 release](https://github.com/406labs/player/releases/tag/v0.4.0) includes the original Mac DMG and Linux AppImages. The [original guide](docs/guide.md) and these screenshots show the pre-1.0 Mac interface.

![Skip Intro and a timeline preview during playback](docs/screenshots/skip-intro.webp)
![The original subtitle timing sidebar and waveform](docs/screenshots/subtitle-sync.webp)

</details>

## Build from source

Install the [desktop dependencies](src/desktop/README.md#try-it), then run these commands from the repository root.

```sh
cmake -S . -B .build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build .build/desktop --parallel 3
ctest --test-dir .build/desktop --output-on-failure
```

With a single-configuration generator, run `.build/desktop/src/desktop/player` (`player.exe` on Windows). See [release testing and packaging](src/desktop/BETA.md#5-distribution) for platform-specific checks.

## Credits and license

The original Linux port is by [Piseis](https://github.com/Piseis). Screenshots use the Blender Foundation open movies [Tears of Steel](https://studio.blender.org/films/tears-of-steel/), [Big Buck Bunny](https://studio.blender.org/films/big-buck-bunny/), [Sintel](https://studio.blender.org/films/sintel/) and [Elephants Dream](https://studio.blender.org/films/elephants-dream/) (CC BY 3.0), © Blender Foundation.

[GPL-3.0-or-later](LICENSE). Release builds include mpv, FFmpeg and other libraries under their own licenses.
