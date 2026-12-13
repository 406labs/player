# Player

A small player for local video and audio on macOS and Linux, built on mpv. Native SwiftUI on macOS, GTK 4 + libadwaita on Linux. It does one job: open a file and watch it. No library scanning, streaming or plugins.

![Player paused during an episode's opening, with the Skip Intro button and a timeline preview labeled Intro](docs/screenshots/skip-intro.webp)

## Highlights

- **Skip intros and outros without setup.** Player compares audio fingerprints across nearby episodes to find the opening and ending theme, then shows **Skip Intro** / **Skip Outro** while they play.
- **Fix out-of-sync subtitles in place.** Match a spoken line to the current time, fix drift with a second point, or drag subtitle blocks over the audio waveform. Export the result as SRT or ASS.
- **Pick up where you left off.** Recent files are grouped by folder with progress and **Continue Watching**, and the episode sidebar shows each episode's progress.
- **And more:** bookmarks, Picture in Picture, clip export, OpenSubtitles search, TVmaze posters and episode info, themes, and Finder tags and progress comments.

![Subtitle timing sidebar and the Visual Subtitle Sync waveform drawer open together](docs/screenshots/subtitle-sync.webp)

The Linux app covers playback, track choice, fullscreen, resume, the episode sidebar, the card-based history with video frames, intro and outro skipping, subtitle timing with visual subtitle sync, clip export, a Settings window, plus bookmarks, the macOS keyboard shortcuts (with Ctrl for ⌘), a main menu and a right-click menu, and the media keys and GNOME media controls (MPRIS). The other features are macOS-only for now.

The [guide](docs/guide.md) covers every feature and shortcut.

## Download

Get the latest release from [Releases](https://github.com/406labs/player/releases/latest).

**macOS:** download the `.dmg` and drag Player to Applications. Builds are for Apple silicon and bundle everything they need. Player isn't notarized, so allow the first launch in **System Settings → Privacy & Security → Open Anyway**, or run `xattr -dr com.apple.quarantine /Applications/Player.app`.

**Linux** (v0.2.0 and later): download `Player-<version>-Linux-x86_64.AppImage`, or `Player-<version>-Linux-aarch64.AppImage` on ARM64 (releases after v0.3.1), run `chmod +x Player-*.AppImage`, and open it. Needs a distribution from 2024 or later, such as Ubuntu 24.04 or Fedora 40.

On macOS, choose **Player → Check for Updates…** to download a newer release. Choose **Install and Restart** when you’re ready to close playback. **About Player** shows the installed version, build, credits and licenses. Older versions without the update menu need one manual upgrade.

## Build from source

**macOS** 14 or later, with Xcode Command Line Tools (Swift 6+) and Homebrew:

```sh
brew install mpv pkgconf python
./scripts/build-app.sh
open dist/Player.app
```

**Linux**, with [Swift 6.2+](https://www.swift.org/install/linux/). On Ubuntu 24.04 or later:

```sh
sudo apt install pkg-config libgtk-4-dev libadwaita-1-dev libmpv-dev libepoxy-dev
./scripts/build-linux.sh
.build/release/Player /path/to/video.mkv
```

Install `ffmpeg` and `libchromaprint-tools` as well to see video frames on the history cards and skip intros and outros.

See [Development](docs/development.md) for signing, packaging and tests.

## Credits

The Linux port is by [Piseis](https://github.com/Piseis). Screenshots use Blender Foundation open movies: [Tears of Steel](https://studio.blender.org/films/tears-of-steel/), [Big Buck Bunny](https://studio.blender.org/films/big-buck-bunny/), [Sintel](https://studio.blender.org/films/sintel/) (CC BY 3.0) and [Elephants Dream](https://studio.blender.org/films/elephants-dream/) (CC BY 2.5), © Blender Foundation.

## License

[GPL-3.0-or-later](LICENSE). Release builds include mpv, FFmpeg and other libraries under their own licenses.
