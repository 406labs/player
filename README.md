<p align="center">
  <img src="site/media/icon.svg" width="88" height="88" alt="">
</p>

<h1 align="center">Player</h1>

<p align="center">
  <strong>Plays the series, films and music already on your computer.</strong><br>
  Free and open source for macOS, Windows and Linux.
</p>

<p align="center">
  <a href="https://406labs.github.io/player/"><strong>Download</strong></a> ·
  <a href="src/desktop/README.md">Guide and shortcuts</a> ·
  <a href="https://github.com/406labs/player/releases/latest">Release notes</a> ·
  <a href="https://github.com/406labs/player/issues/new/choose">Report a bug</a>
</p>

<p align="center">
  <a href="https://github.com/406labs/player/releases/latest"><img src="https://img.shields.io/github/v/release/406labs/player?label=latest&color=dc5721" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/406labs/player?color=2b495c" alt="License: GPL-3.0-or-later"></a>
  <a href="https://406labs.github.io/player/"><img src="https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2F406labs-player.goatcounter.com%2Fcounter%2FTOTAL.json&query=%24.count&label=website%20visits&color=8a8a6a&cacheSeconds=3600" alt="Website visits, counted by GoatCounter"></a>
</p>

![Player paused during an episode's intro, with the timeline preview labelled Intro and a Skip Intro button](site/media/skip-intro.webp)

Open a file and start watching. There's no library to scan, no server to set up and no account to create. Player remembers where you stopped in every folder, skips opening titles, and lets you drag subtitles back into time. The same Qt Quick interface and mpv engine run on all three systems.

## Download

**[406labs.github.io/player](https://406labs.github.io/player/)** offers the right package for your computer. Every package is also on the [latest release](https://github.com/406labs/player/releases/latest), with a matching `.sha256` file.

| System | Package | Needs |
| --- | --- | --- |
| Mac | DMG | macOS 15 or later on Apple silicon. Intel Macs aren't supported. |
| Windows | MSI installer or portable ZIP, x64 or ARM64 | Windows 11 |
| Ubuntu | DEB, x64 or ARM64 | Ubuntu 26.04 |
| Other Linux | AppImage, x64 or ARM64 | glibc 2.35 or newer on x64 (starting with Player 1.4.0), 2.39 or newer on ARM64 |

Player updates itself from **Settings → Updates**. To get previews before they're released, switch the update channel there to **Beta**. Betas can have bugs.

### The first time you open it

Player's packages aren't signed by a registered publisher, so macOS and Windows warn you the first time you open it.

- **Mac** — Drag **Player** from the DMG to **Applications** and open it. When macOS says it can't verify Player, choose **Done**. Then open **System Settings → Privacy & Security**, click **Open Anyway** next to Player and confirm.
- **Windows** — Run the MSI. It installs for your account without an administrator prompt. If **Windows protected your PC** appears, click **More info**, then **Run anyway**. For a portable copy, extract the whole ZIP to a folder you can write to and run `player.exe`.
- **Ubuntu** — Run `sudo apt install ./Player-*.deb` in a folder that holds only that DEB. To save OpenSubtitles credentials you need a desktop with Secret Service and `libsecret-tools` (`sudo apt install libsecret-tools`).
- **Other Linux** — Make the AppImage executable with `chmod +x Player-*.AppImage`, then open it. Keep it in a folder you can write to so Player can update it. See [AppImage on Linux](src/desktop/README.md#appimage-on-linux).

## Watching a series

- **Pick up where you stopped.** History groups episodes by folder. **Continue Watching** opens the last one at the second you left it, and **See Files** lists every episode, including the ones you haven't played yet. Removed a card by mistake? Select **Undo** within five seconds.
- **Skip the intro.** Player reads chapter markers and compares the audio of nearby episodes to find opening and closing titles. Press **I** to skip one, or let Player skip them on its own.
- **Fix late subtitles.** Player compares subtitles with the audio when a video opens. If they're out of sync or drifting, choose **Fix Subtitles**. You can undo it.
- **Drag subtitles into time.** To align them by hand, press **⌘S** on a Mac or **Ctrl+S** on Windows and Linux. Find a line, drag it against the audio waveform until the words land on the voice, then export a synced SRT or styled ASS file. If the sound is out of step with the picture, drag the audio on the same timeline.
- **Keep your languages.** Player remembers the audio and subtitle languages you choose for the next episode. Change the subtitle font, size, outline and position in **Settings → Subtitles**.
- **Keep a scene.** Bookmark a moment with **B**. To save a clip, right-click and choose **Export clip** for the current subtitle line, the last 10, 20 or 60 seconds, or a range you trim.
- **Fall asleep to it.** **Playback → Sleep Timer** stops after a set time, up to three episodes or the whole folder, and saves your place.

![The sync timeline: subtitle lines placed on the audio waveform below a scene from Tears of Steel, with Audio and Subtitles offsets](site/media/subtitle-sync.webp)

## Generate subtitles on your computer

[Player Dev](#build-from-source) transcribes the selected audio track in its original language. Player 1.9.0 and earlier don't have this command.

1. In **Settings → Subtitles → Local transcription**, set up [one Whisper model](src/desktop/README.md#generate-subtitles-on-your-computer). Choose **Download…** to get the default model from Hugging Face. If you have a compatible multilingual GGML file (`.bin`), select the matching model and click **Already downloaded?** to link it.
2. Open a local video. If it has several audio tracks, press **A** until you hear the one you want.
3. Right-click the video and choose **Subtitles → Generate subtitles…**. Leave **Spoken language** on **Auto** or pick the language yourself. Select **Standard**, then **Generate**.

When Player hears two people within one caption, it gives each a line that starts with a dash.

You need an internet connection to download a model. After setup, generation works offline. Your audio and subtitles stay on your computer. You can play local files without a model.

Speed [depends on your computer](src/desktop/README.md#what-your-computer-needs). Some computers may be too slow or run out of memory, especially if you also translate the subtitles.

## Translate subtitles on your computer

In [Player Dev](#build-from-source), select a text subtitle track and choose **Translate subtitles to…** in the subtitle picker. You can use an embedded track, an external file or subtitles generated by Whisper. Set the default in **Settings → Subtitles → Preferred language**, or pick a language for this translation. Click **Translate**. The first time, download the [Index translation model](src/desktop/README.md#translate-subtitles-on-your-computer) or link a copy you already have.

Translation works offline after setup. Player keeps the original track and adds a separate SRT with the same timing corrections. You can switch between them while watching.

To find an existing track in another language, **Find subtitles online…** searches [OpenSubtitles](src/desktop/README.md#integrations). Set it up in **Settings → OpenSubtitles** first.

## Listening to music

<p>
  <img src="site/media/audio.webp" width="62%" alt="Typewriter Dance by Jan Morgenstern playing with the Horizon visualizer">
  <img src="site/media/mini-player.webp" width="36%" alt="The mini player with the track, playback controls and the time left">
</p>

- **Find a track.** Filter History by **Audio** and search by title or artist. Tracks without cover art show their waveform. Player never changes your files or their tags.
- **Use the mini player.** Choose **View → Mini Player** to keep the track and its controls in a small floating window. Press **Escape** to switch back.
- **Pick a visualizer.** Horizon, Mixtape, Orbit or Jellyfish, in their own colors or matched to the album artwork or your theme, under **Settings → Playback → Audio**.
- **Shape the sound.** Right-click a video or the visualizer and choose **Equalizer** for Flat, Bass boost, Vocal clarity, Night mode or Custom, where you set five bands yourself.
- **Keep the music going.** Set audio to **Always load next** and video to **Ask every time**. Player skips videos between tracks in the same folder.

The [guide](src/desktop/README.md) covers the rest: Picture in Picture, themes, the control bar, audio tracks, Audio Sync, OpenSubtitles, TVmaze, Finder and Dolphin integration and every keyboard shortcut.

## Upgrading

Back up your profile and keep the previous app until you've checked your history, playback positions and preferences.

<details>
<summary>From an earlier version of Player</summary>

- **Player 1.1 and later** — **Settings → Updates** offers each new release. If you're coming from 1.1, your autoplay choice carries over to both audio and video; change each under **Settings → Playback**.
- **Player 1.0 and earlier Qt previews** — Install the [latest release](https://github.com/406labs/player/releases/latest) manually once. These versions look for the old `Player-Qt` package names, so **Settings → Updates** doesn't offer it. Your profile carries over, and later updates arrive in the app. On Windows, delete the old portable folder afterwards. On Ubuntu, the DEB replaces `player-qt-preview`.
- **The original Mac app** — Choose **Player → Check for Updates** for stable releases. To try a release candidate, install its ZIP manually.
- **Linux AppImage 0.4.0** — Install the DEB or the new AppImage manually. Keep the old AppImage if you want to switch back.

On a fresh Mac or Linux profile, quit the original app and choose **Import from Player** on first launch. Player copies your data and leaves the original profile intact. See [import and rollback](src/desktop/README.md#first-launch-and-rollback) for existing profiles and recovery.

The [0.4.0 release](https://github.com/406labs/player/releases/tag/v0.4.0) has the original Mac DMG and Linux AppImages. The [original guide](docs/guide.md) and [screenshots](docs/screenshots/) show the pre-1.0 Mac interface.

</details>

## Build from source

Install the [desktop dependencies](src/desktop/README.md#try-it), then run these commands from the repository root:

```sh
cmake -S . -B .build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build .build/desktop --parallel 3
ctest --test-dir .build/desktop --output-on-failure
```

With a single-configuration generator, run `.build/desktop/src/desktop/player` (`player.exe` on Windows). A build from source is named **Player Dev**. [Development](docs/development.md) explains the release workflow, and [release testing and packaging](src/desktop/BETA.md#5-distribution) covers the checks for each platform.

## Contributing

Bug reports, ideas and pull requests are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) first, use the [issue forms](https://github.com/406labs/player/issues/new/choose) for bugs and requests, and start a [discussion](https://github.com/406labs/player/discussions) for questions. Report security problems privately, as the [security policy](SECURITY.md) describes.

The website lives in [`site/`](site/) and redeploys on its own when a stable release is published.

## Credits and license

The original Linux port is by [Piseis](https://github.com/Piseis). The screenshots show [Big Buck Bunny](https://studio.blender.org/films/big-buck-bunny/) and [Tears of Steel](https://studio.blender.org/films/tears-of-steel/), © Blender Foundation, CC BY 3.0, and the [Elephants Dream](https://studio.blender.org/films/elephants-dream/) soundtrack by Jan Morgenstern, © Blender Foundation, CC BY 2.5.

Player is licensed under [GPL-3.0-or-later](LICENSE). Release builds include mpv, FFmpeg and other libraries under their own licenses.
