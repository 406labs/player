# Player desktop

Player 1.0 uses the same Qt Quick interface and in-process libmpv engine on macOS, Windows and Linux. The [release checks](BETA.md) track the transition from Swift and GTK in [issue #33](https://github.com/406labs/player/issues/33).

Player keeps its settings, history, data and caches under `406labs/Player`. The first launch of a version with this layout moves everything from the earlier `PlayerPrototype/PlayerQt` profile, and rewrites saved paths that pointed into it. Nothing stays behind, so a version from before the move starts with an empty profile. When a file already exists in the new folder, the old one replaces it only if that file is shorter, as an interrupted move leaves it, and is removed only if both are the same size. Otherwise both stay. If the settings can't move, Player asks to try again, start without them or quit, and writes nothing to the new profile until then. On Linux the `player` package replaces the beta's `player-qt-preview` package. A new profile can [import the original app’s data](#first-launch-and-rollback). Keep the original profile for rollback.

Creating or translating subtitles, exporting a clip and downloading an update or a model each use a temporary folder, named `player-…` or `.player-…`. Player deletes it when the job ends. If Player crashes, the next start deletes it. To find it, Player notes each folder in `Jobs`, beside its own data folder, and never searches your disk. A folder stays if another copy of Player is using it, if an installer has taken it over, or if it has no note, as with version 1.11.0 and earlier.

On Windows, a file can’t be renamed or replaced while another program has it open, as a virus scanner often does with a new one. Models and copies of subtitles can’t be opened by other programs until they have their final name. For a finished clip, and for a file that gets replaced, Player tries again for up to 10 seconds. If a clip is still open then, Player saves a copy of it. `FinishedFiles` does this for all of them.

## Installing on Windows

Each Windows release has an MSI (`Player-X.Y.Z-Windows-<arch>.msi`) and a portable ZIP.

- **MSI for your account:** double-click it. It installs to `%LOCALAPPDATA%\Programs\Player` with no administrator prompt. Player then appears in the Start menu, in Open with and in **Settings → Apps**, where you can uninstall it. It never changes your default apps.
- **MSI for every user:** administrators run `msiexec /i Player-X.Y.Z-Windows-<arch>.msi ALLUSERS=1 /qn`. Player installs to `Program Files\Player`, and the administrator installs its updates.
- **Portable ZIP:** extract it anywhere and run `player.exe` in the `Player` folder. On first launch it adds itself to the Start menu and Open with for your account.

The MSI registers exactly what the portable copy does: [`msi-registration`](windows/MsiRegistration.cpp) generates the package's registry entries and shortcut from `WindowsIntegration`. An installed copy leaves registration to its package, and clears a per-user registration whose portable folder is gone.

## AppImage on Linux

Ubuntu 26.04 has a DEB. Everywhere else, use `Player-X.Y.Z-Linux-<arch>.AppImage`. The x64 AppImage needs glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36). The ARM64 one needs glibc 2.39 or newer (Ubuntu 24.04, Debian 13, Fedora 40), because Qt's ARM64 libraries do. Both need a desktop with working OpenGL. Qt, mpv, FFmpeg and `secret-tool` are inside, so there is nothing else to install.

```sh
chmod +x Player-*.AppImage
./Player-*.AppImage
```

Player runs without a sandbox, so media keys, display sleep, the system keyring and files on any drive work as they do with the DEB. Open and save dialogs come from your desktop through its portal.

- **Updates** replace the file you opened and keep its name. Rename it to `Player.AppImage` if you don't want an old version number in the name. The folder must be writable.
- **Add to menu** on History, or in **Settings → Updates**, adds Player to your app menu for your account. You can then pick it for your files, and **Make default** works as it does with the DEB. If you move the AppImage, open it once and the menu follows. **Remove from menu** in Settings undoes it. Updates keep any changes you make to the launcher, icon or extension. Removing Player from the menu deletes the launcher but keeps an icon or extension you changed. If you install the DEB later, the menu keeps opening the AppImage until you remove it there or delete the file. Player doesn't ask when the DEB, [Gear Lever](https://flathub.org/apps/it.mijorus.gearlever) or AppImageLauncher already lists it.
- **File previews** appear once Player is in the menu. When you open a track, Player adds covers and waveforms for its folder to the thumbnail cache that file managers share. GNOME doesn't let an AppImage draw previews on demand, so folders you haven't opened in Player keep their usual icons.
- **Player badges** in GNOME Files need `python3-nautilus` (`nautilus-python` on Fedora) from your distribution. Files only loads extension support installed by the system, so the AppImage can't include it. Player adds its own part with the menu entry. Restart Files to see the badges.
- **Without FUSE**, run it with `--appimage-extract-and-run`. Updates and the app menu then do the same. The AppImage runtime doesn’t clean up after itself, so each version leaves about 320 MB in `/tmp/appimage_extracted_*`. Delete it after you quit Player.

## Default video and audio player

Installing Player leaves your defaults alone. Under **Playback** in the Settings sidebar, choose **Video** or **Audio**, then **Make default**. Video covers MP4, MKV, MOV, WebM and AVI. Audio covers MP3, M4A, FLAC, OGG and WAV. The offer above History’s cards applies only to video. An empty History asks about video and audio together, and names only what isn’t set yet.

On macOS, put the release app in Applications and confirm any changes macOS requests. It can ask once for each of the ten formats. Declining one stops the questions and keeps the ones you accepted. On Windows, choose Player for the video types you want in Default apps. Only the registered copy offers this option. On Linux, the DEB and the AppImage use `xdg-mime` from `xdg-utils`.

**Not now** hides both offers for 14 days. **Don’t ask again** hides them permanently. You can still change the default in Settings.

### File previews and badges

Enable thumbnails in your file manager to see video frames and album covers. On Windows and Ubuntu, Player shows existing artwork first. For audio without a cover, or with one that is damaged or over 35 megapixels, it draws a waveform from up to the first 12 seconds. The file manager caches the preview separately. Player never embeds the waveform or changes the audio file, its tags or its icon. The file manager controls which views and icon sizes show previews.

- **Ubuntu Files** uses the desktop thumbnailers. The DEB installs Player’s audio thumbnailer and a Nautilus extension. When Player opens MP3s by default, launching Player or loading the extension gives its audio thumbnailer priority through a link under `$XDG_DATA_HOME/thumbnailers` (usually `~/.local/share/thumbnailers`). The extension removes Player’s link when you switch MP3 defaults.

  On upgrade, Player lets Files retry previously failed local audio previews without clearing successful thumbnails. An open Files window may keep using the old thumbnailer. The updated extension retries those failures once more when Files next starts. Restart Files to see the change sooner.

  The extension also displays the Player emblem on local media that opens in Player. In the Files 50 grid, a single Player badge overlaps the lower-right corner of the preview. Small previews, list view, multiple emblems and unrecognized layouts keep the native placement. Player’s startup integration uses `python3-gi`. After an in-app update or a minimal install, run `sudo apt install gst-video-thumbnailer gst-audio-thumbnailer gstreamer1.0-plugins-good gstreamer1.0-libav python3-nautilus` if those packages are missing.

- **Windows File Explorer** uses Player’s thumbnail handler for audio. If you selected Player before audio and video had separate entries, the existing association shows waveforms, covers and video frames after upgrading the registered copy. New video associations use the Windows thumbnail handler. In Folder Options → View, clear **Always show icons, never thumbnails** and enable **Display file icon on thumbnails**. Explorer adds the default app’s icon once.
- **macOS Finder** uses **View → Show View Options → Show icon preview**. Player includes a Quick Look extension for MKV, AVI, WebM, FLAC and several other formats. MP4, MOV, MP3 and M4A stay with macOS. Finder chooses the provider and can still display a generic icon. Quick Look has no separate app-logo overlay for Player to update when the default changes.

## Updates

**About Player** opens **Settings → Updates**. **Check for Updates** opens the same page and checks immediately. Both commands are in the application menu on macOS and in the **Help** menu on Linux and Windows.

**Settings → Updates → What’s New** and **Help → What’s New in Player** show the notes for every version up to the installed one. They come from [RELEASES.md](RELEASES.md), which ships inside Player, so they work offline. Player never opens them on its own.

When an update is available, the button in Settings reads **What’s New in X.Y.Z** and starts with the notes for each version the update would bring. Those come from the GitHub release list the update check already downloads, without the install steps.

Stable follows final releases. Beta includes betas and release candidates. The first launch uses the channel of the installed build. Changing channels never downgrades the app. By default, Player checks GitHub’s public releases API at launch and every hour while open. Disable automatic checks in Settings to check manually.

While Player checks for updates, the History toolbar shows **Checking for updates…**. During playback, the status appears in the window title and leaves the picture clear. It disappears when the check finishes or fails.

The History toolbar briefly announces an available update once each time you open Player. The update card stays below the toolbar while the update is available. Choose **Review** to open **Settings → Updates**. Downloads and installation each require a click.

The [update feed](Updates.cpp) accepts published `vX.Y.Z` releases and `vX.Y.Z-beta.N` or `vX.Y.Z-rc.N` prereleases with a matching OS and processor. It verifies size and SHA-256 against the GitHub release asset metadata. This trusts GitHub and the release account. A checksum alone cannot establish publisher identity.

Each release carries `Player-X.Y.Z-<platform>-<arch>` packages: a ZIP and an MSI for Windows, a DEB for Ubuntu, an AppImage for other Linux distributions, and Player.app as a ZIP and a DMG for macOS. Releases from before the rename, with `qt-v` tags and `Player-Qt-…` packages, are never offered. Copies installed from them don't see newer releases, so reinstall those from the release page. On macOS only Player.app updates itself. A locally built bundle says so in Settings → Updates. See the [transition rehearsal](BETA.md#6-transition) for the move from Swift.

Use a writable macOS application folder, an extracted Windows portable package with its version marker, a Windows MSI installed for your account, an installed Ubuntu DEB, or an AppImage in a folder you can write to. macOS checks the bundle identity, architecture, version and signature before exchanging bundles. Windows checks the portable package version and preserves the previous folder in a sibling staging directory. An MSI installed for your account downloads the release's MSI, checks its SHA-256, and installs it silently after Player quits. Windows Installer rolls back a failed upgrade, and Player reopens either way. An MSI installed for all users doesn't update itself. Settings → Updates says the administrator manages it. Signed builds also check the Mac team or Windows publisher. Ubuntu requires system approval through PolicyKit and currently supports upgrades with dependencies already installed. An AppImage downloads the next AppImage beside itself, checks its SHA-256, makes sure it starts, then replaces the old file and reopens.

See [release qualification](BETA.md#packaging-updates) for packaging. The default tests use local responses. For a read-only public feed check with temporary preferences, run `./update-tests --live` from the build directory on macOS or Linux, or `.\release-tests.exe --live` on Windows.

## Try it

The build fetches pinned [whisper.cpp](https://github.com/ggml-org/whisper.cpp) and [llama.cpp](https://github.com/ggml-org/llama.cpp) source archives and checks their SHA-256 digests. For an offline build, supply `-DFETCHCONTENT_SOURCE_DIR_WHISPERCPP=/absolute/path/to/whisper.cpp` and `-DFETCHCONTENT_SOURCE_DIR_LLAMACPP=/absolute/path/to/llama.cpp` with the revisions in [Whisper.cmake](Whisper.cmake) and [translation/CMakeLists.txt](translation/CMakeLists.txt). The two helpers build separately because the engines use different versions of ggml. The build downloads no model weights.

On x86-64 Linux and Windows both helpers also build their GPU code for Vulkan, which needs the Vulkan headers and loader, SPIRV-Headers and `glslc` from Shaderc. On Ubuntu that's `libvulkan-dev spirv-headers glslc`, and in MSYS2 `vulkan-headers vulkan-loader spirv-headers shaderc`. llama.cpp also downloads and builds its own pinned Shaderc. To build without the GPU code, pass `-DPLAYER_GGML_VULKAN=OFF`.

On Linux and Windows both helpers need OpenMP, which keeps them working while other programs are busy. Without it, CMake stops. On Ubuntu it comes with GCC, and in MSYS2 it's `llvm-openmp`.

On Linux and Windows the translation helper uses OpenSSL 3 or newer when its development files are available, to speed up SHA-256 verification of large models. Other builds use Qt for the same check.

From the repository root, with CMake, a C++17 compiler, Qt 6.4+ Quick, Network, Concurrent, OpenGL and Widgets development files, libchromaprint, libmpv (mpv 0.38 or later), and both ffmpeg and ffprobe (FFmpeg 7.0 or later) on PATH, run

```sh
cmake -S src/desktop -B .build/qt-player -DCMAKE_BUILD_TYPE=Release
cmake --build .build/qt-player --parallel
.build/qt-player/player
```

A build made from source calls itself **Player Dev** and carries a `<>` badge in the bottom right corner of its icon. Player Dev and Player can run side by side. Opening another file with either one sends it to that edition's window. Each has its own profile: Player Dev keeps its settings, history, caches and SubDL API key under `406labs/Player Dev`, so testing it never changes the copy you watch with. On its first launch Player Dev copies Player's settings, history and folders, and `--copy-release-profile` replaces them with a fresh copy (quit Player Dev first). Large files such as downloaded models are hard links where the disk allows, so the copy takes no extra space, and each edition can update or remove its models without affecting the other.

Settings live in `~/Library/Preferences/406labs/Player.ini` on macOS, under `HKEY_CURRENT_USER\Software\406labs\Player` on Windows and in `~/.config/406labs/Player.conf` on Linux, with `Player Dev` in place of `Player` for the development build. A Mac plist named after `406labs` would share its file with the original app's `com.406labs.player` preferences, so macOS uses an INI file. `player --version` still prints `PlayerQt X.Y.Z`, because installed AppImages check that text before they replace themselves with an update.

Player Dev uses the Mac bundle ID `com.406labs.player.dev`, the Windows taskbar ID `406labs.Player.Dev` and the Linux desktop entry `player-dev.desktop`. Player keeps `com.406labs.player`, `406labs.Player` and `player.desktop`. The Windows installer and Linux DEB still use the same package names and installation paths as a release. To test alongside an installed copy, run the build directly.

On Windows and Linux the CMake option `PLAYER_DEV_BUILD` decides this. It is on by default. Pass `-DPLAYER_DEV_BUILD=OFF` for a build that is Player in every respect. The [release workflow](../../.github/workflows/release.yml) does, for every Windows and Linux package it makes, pull requests included. [qualify.sh](qualify.sh) and [prepare-appimage.sh](update/prepare-appimage.sh) pass further arguments to CMake. On macOS the option changes nothing: the [local bundle](#macos-development-app) is always Player Dev, and packaging Player.app removes the name, the marker and the badged icon.

On first launch the window opens at 1120 × 740 when space allows. Player remembers its last normal size and position, even if you quit in fullscreen, maximized, PiP or the mini player. On Wayland the desktop chooses the position. If the saved display is gone or its layout changed, Player fits the window on the main display.

On **History**, the heading, search field, cards and expanded files scroll together beneath the fixed toolbar. Use Command+F on macOS or Ctrl+F elsewhere to return to search.

Before the first file, and after you remove the last one, History shows a slot that waits for a file. Drop a video or audio file anywhere in the window, or choose **Open file**. The tile sinks into the slot while you hold a file that Player can open over the window. It moves at once when the system asks for reduced motion.

When History contains both videos and audio, choose **All**, **Videos** or **Audio**. Search works within the selected view and also finds what was said in the videos of all folders in History. If the words match a name, it only looks through the videos it has read before, and a button searches the others. History groups files by folder, with separate cards for audio and video. Removing a folder’s audio keeps its videos in History, and vice versa.

A card whose folder is on a drive or share that isn’t connected keeps its still and progress and asks for the drive by name, such as **Connect “Series-4TB” to continue with S3E07**. Player remembers each History folder’s mount point, volume name and identifier (the volume UUID on macOS and Linux, the volume GUID on Windows, or the share’s address), and nothing else. While History is open or a card waits, Player checks the mounted volumes every three seconds. A card changes as soon as its drive is unplugged, and becomes playable once the drive returns, also at a new mount point or drive letter. A file that fails to open also makes Player look at its folder again. A folder that is missing from a mounted drive was moved or renamed: **Locate Folder…** reattaches it when the chosen folder holds at least one of its files, and gives copies without a playback record the position from History.

An audio card shows the last track you played. Choose **See Files** to browse the folder’s audio tracks with their individual covers or waveforms. Player draws waveforms from up to the first 12 seconds without changing your files. You can search played tracks by artist or title.

The menu bar exposes File, Edit, Playback, View and Help, with each command’s shortcut beside it. macOS shows it at the top of the screen; on Linux and Windows it sits at the top of the window and hides in full screen and Picture in Picture. Pressing **Alt** on its own hides the bar or brings it back, and Player remembers the choice; in full screen and Picture in Picture it shows the bar over the video until you press it again. **F10**, or **Alt** with a menu’s first letter, opens the menus from the keyboard, also while the bar is hidden. On macOS, the app accepts local file-open events from Finder. See [Default video and audio player](#default-video-and-audio-player) to change which app opens your files.

Desktop playback publishes Now Playing information and receives transport commands through MediaPlayer on macOS, MPRIS on Linux and System Media Transport Controls on Windows. The player requests that the display stay awake while video is playing and releases the request on pause or close. Linux requires Qt DBus at build time and a session bus at runtime. Headless tests skip registration with the desktop.

To use the Play/Pause key while Player shows History, turn on **Settings → Video → Continue the last video with the Play/Pause key**. It’s off by default. The key then does what **Continue Watching** does on your newest video’s card: it plays from where you stopped, or plays the next file if you finished that one. Audio in History isn’t affected. If History is still reading the video’s folder, the video starts as soon as that’s done, unless you open something else first or it takes longer than 30 seconds. The window comes to the front when the key starts a video, also one that was open and paused. It stays where it is when the key pauses a video or plays music. If the video is gone or its drive isn’t connected, the key does nothing, and it works again once the file is back in its folder. The key goes to the app that played last, and showing History doesn’t count as playing. So it works once you’ve watched something in Player, also while Player is behind another window, and until another app plays something.

On macOS, the key also works after you quit Player: it opens Player and continues the last video. If the video or its drive is gone, Player opens on History. A small helper called PlayerMediaKey does this. It runs while the setting is on, also while Player is closed, takes less than 10 MB of memory and needs no permission. It ends when you turn the setting off, remove Player or log out. After a restart, the key works again once you’ve watched something in Player.

On Windows and Linux, Player can’t receive the key while it’s closed. After you open it again, the key may still belong to another app.

Open a local file, drop it into the window, or pass its path on the command line. Right-click the video for navigation, settings, shortcut help and history. The Episodes sidebar lists readable media in the current folder in numeric order, skips subfolders and shows saved progress. An episode can be a link to a file in another folder. It shares that file’s progress, and the list stays in the folder with the link. Drop a subtitle file onto an open video or use the captions menu.

| Action | Shortcut |
| --- | --- |
| Open file / toggle the Episodes and Chapters sidebar | Ctrl+O / Ctrl+E (Command on macOS) |
| Previous / next file | P / N or F7 / F9 |
| Play or pause | Space or F8 |
| Slow down / speed up by 1× | Alt + Down / Up or scroll |
| Slow down / speed up by 0.1× | Alt+Shift + Down / Up or scroll |
| Reset speed to 1.000× | Alt+Backspace (⌥⌫ on macOS) |
| History / open containing folder | Ctrl+Shift+H / Ctrl+R |
| Jump to time / previous or next chapter | Ctrl+J / Alt+Left or Alt+Right |
| Frame backward / forward | Comma / period |
| Bookmark now / bookmark a typed time / remove nearest | B / Ctrl+B / Shift+B |
| Previous / next bookmark | Shift+P / Shift+N |
| Open subtitle file / find subtitles online | Ctrl+Shift+O / Ctrl+Shift+D |
| Toggle audio and subtitle sync | Ctrl+S |
| Move audio and subtitles together | Shift-drag either the waveform or a subtitle block |
| Save screenshot without subtitles | C |
| Save screenshot with visible subtitles | Shift+C |
| Mark clip start / end | Alt+[ / Alt+] |
| Open or close clip editor | Ctrl+Alt+E |
| Adjust a focused trim handle by one frame or one second | Left or Right / Shift with Left or Right |
| Shift subtitles from the selected line onward by 0.1 or 0.01 seconds | Ctrl with Left or Right / Ctrl+Shift with Left or Right (Command on macOS) |
| Skip detected intro, break or outro | I |
| Loop a passage: mark start, mark end, clear; drag either end on the timeline to adjust it | L |
| Settings / keyboard shortcuts | Ctrl+, / Ctrl+/ |
| Skip 10 seconds / 5 seconds | Left or Right / Shift with Left or Right |
| Volume up / down | Up / Down or scroll |
| Mute / unmute | M |
| Cycle audio / subtitles including Off | A / S |
| Cycle video aspect ratio | R |
| Adjust subtitle / audio timing by 0.1 seconds | [ and ] / Shift with [ and ] |
| Fullscreen / restore | F / Escape |
| Picture in picture for video / Mini player for audio | Ctrl+Alt+P (Command+Option+P on macOS) |

Hold **Option** on macOS or **Alt** on Windows and Linux while you press **↓** or **↑** or scroll over the picture to change playback speed. Add **Shift** for fine steps. Without a modifier, the arrows and scrolling adjust volume.

Right-click and choose **Playback speed** to see the current value to three decimal places or make changes with the mouse. Speed ranges from 0.250× to 4.000× and stays in effect across files until you reset it or quit Player.

Playback speed changes the whole video or audio track. If only the subtitles drift, use **Fix drift…** in the sync panel to adjust their timing.

Press **A** or choose **Audio tracks** to change the audio track. Some recordings have a track that Player can’t decode, such as AC-4 from US television. **A** passes over it. Choosing it from the list says so, and the track you were hearing plays on. When none of a video’s tracks can be decoded, the picture plays without sound and Player names the format.

If a video looks stretched or squashed, choose **View → Aspect Ratio** or right-click the video and choose **Aspect ratio**. Press **R** to cycle through Default, 16:9, 4:3, 16:10, 1.85:1, 2.35:1 and 1:1. **Default** uses the file’s own ratio. To keep a correction when you reopen a video, turn on **Settings → Video → Remember aspect ratio for each video**. It’s off by default.

The left sidebar slides in beside the video and playback controls. For files with chapters, select **Chapters** to search by title or jump to a chapter. **Current chapter** clears the filter and returns to the playing chapter. On narrow windows the panel can cover part of the video to leave room for the controls.

The search under **Episodes** finds episodes by name and lines by what was said, in all text subtitles of the folder’s videos. After you choose a line, **Back to…** over the picture returns to where you were. History and saved places stay the same until you keep watching for two minutes or close that button. Player keeps the text of folders in History, up to 50 MB, and deletes it with them.

The default rail follows the Swift controller dimensions. Below 538 logical pixels the timeline moves above the buttons. Below 398 pixels the utility controls move into **More**. In fullscreen and PiP, controls hide after three seconds without pointer activity, even when paused or hovering over the rail. Moving the pointer anywhere inside the window reveals the controls and restarts the timer. In PiP, the controls also slide away as soon as the pointer leaves the window and slide back in on entry. Scrubbing and open panels keep the controls visible.

Comma and period pause playback and show a Previous frame or Next frame card. When using VideoToolbox, the first backward step switches to software decoding for frame inspection. Resuming playback restores the original decoder setting.

Press **C** or right-click the video and choose **Save screenshot** to save the current frame without subtitles. Press **Shift+C** to include visible subtitles and their styling. If no subtitle is visible, both shortcuts save the same picture and leave your subtitle settings alone.

Both shortcuts work during playback and while paused. Each capture saves a separate PNG without controls or menus, even on the same frame.

Choose a folder in **Settings → Video → Screenshots and clips**. By default, Player looks for your system screenshot folder, then Screenshots under Pictures, Pictures itself and Downloads. **Use default** restores automatic selection.

Hover over the timeline during playback or while paused. The ≈ marks an approximate keyframe or a frame from an earlier pointer position. Let the pointer settle to get a larger, accurately sought frame. Click to seek. Play, pause, volume, seeks, track and timing changes, and previous or next file actions show brief feedback at the top left. Click outside **Episodes** to dismiss it. In PiP, drag the video to move the window or drag any edge or corner to resize it. Leaving PiP restores the previous window state.

Hold and drag the timeline to pause temporarily. Releasing it restores the prior playback state. A file left within five seconds of its end is marked watched and restarts at zero. A jump to a part that’s missing, as when a download stopped, shows the last picture before it or returns to where you were, and never marks the file watched. Removing history keeps media and playback records.

Under **Settings → Playback**, choose **Audio → When a track finishes** and **Video → When a video finishes** independently. Both start with your previous setting, or **Ask every time** for a new profile. Remembering a choice at the end of playback changes only that media type. Autoplay skips other media types and stops at the last matching file in the folder. Manual Previous and Next still navigate the whole folder.

New files start with the language and type of the audio and subtitle track you last chose, including **Subtitles Off**. Each file’s saved choice takes priority. Turn off **Remember my choice for new files** under **Audio track choices** in the Audio tab, or under **Language** in the Subtitles tab. **Clear** beside **Last choice** forgets the current one. Both switches start with the value of the single one in earlier versions.

Video, Audio and Subtitles each end with a button that restores the options on that tab. The one in Video covers skippable segments, returns the storage limit to 100 MB and keeps up to that much of the stored fingerprints. The one in Subtitles keeps the offline models. **Reset appearance** resets only how subtitles look.

**Playback → Sleep Timer**, also in the right-click menu, stops playback after 15 to 90 minutes, after one, two or three episodes, or at the end of the folder. Episodes count only files that play to their end. While an episode or folder timer is set, each finished file loads the next one without asking. The settings for **When a video finishes** and **When a track finishes** stay the same.

When the timer ends, Player fades out the sound, saves your progress and returns to History. If playback is paused, Player goes straight to History. You can resume from there at your usual volume. A minute before the timer ends, a notice offers **+15 min** or **+1 episode** when another episode is available. Choose **Cancel timer** to keep playing. Returning to History yourself also cancels the timer.

### Equalizer

Right-click a video or the music visualizer and open **Equalizer** to switch between **Flat** (the default), **Bass boost**, **Vocal clarity**, **Night mode** and **Custom**. A checkmark shows the current choice. Changes apply immediately and carry over between music and videos. **Flat** makes no adjustment.

Each preset has a short description in the submenu. In **Settings → Playback → Audio**, hover over a preset or move between presets with the left and right arrow keys to read its description. Click or press Enter to apply it.

**Vocal clarity** helps voices stand out over music. **Night mode** adds gentle compression to Vocal clarity so quiet dialogue is easier to hear and loud scenes are softer. Selecting any other preset turns off compression.

**Custom** opens your saved bands in a dialog. In the mini player or picture in picture, the dialog opens in its own window. You can also adjust the bands in **Settings → Playback → Audio** with **Custom** selected. Tune bass (60 Hz), low mids (250 Hz), mids (1 kHz), presence (3.5 kHz) and treble (10 kHz) by up to 12 dB either way. Drag a band, or focus it and use the arrow keys to move it 1 dB at a time. **Reset bands** returns every band to 0 dB.

Player remembers your choice and keeps your Custom levels when you switch presets. Player limits the loudest peaks so a boost doesn’t distort. At full volume, that can make loud passages quieter, so leave the volume a little lower for the strongest effect. With a boost on, turning the volume up can take a quarter of a second to be heard, so the sound already on its way doesn’t distort. Surround audio on fewer speakers, such as 5.1 on headphones, adds up to more than the file’s own level, so its loudest peaks are limited on **Flat** too. Real surround output keeps all its channels. The music visualizer keeps following the original sound.

### Even loudness between videos

Episodes from different releases can be much louder or quieter than each other. Turn on **Even out loudness between videos** under **Sound** in **Settings → Playback → Audio** to play each video at a similar level without touching the volume. It's off by default. It applies to videos only, including picture in picture and full screen. Music and the mini player keep their own levels, since the differences between songs on an album are usually intended.

Player measures the average loudness of a video's audio once, in the background, and gives the whole video one fixed gain, so quiet and loud scenes keep their difference. Peaks that a raised video would push too far are limited, as with the equalizer. While a video plays, Player measures it if it hasn't before, then the next video: the one it would load or offer when this one ends, or with **Return to history** and **Never load next**, the one **N** opens. That video then starts at its level from its first second. A video that wasn't measured yet starts at its normal level and moves to the corrected one over about a second once its measurement finishes. If measuring fails, Player tries that video again up to twice, half a minute apart. Measuring reads the whole file, so it takes longer on a network drive. It never delays opening or seeking. Player remembers each measurement, so reopening a file costs nothing. Turning the setting off or on during playback moves to the new level over about a second, without restarting the video.

**Night mode** in the equalizer narrows the gap between loud and quiet moments within one video. This setting evens out the difference between videos. They work together.

### Audio-only playback

Choose **View → Mini Player** or click the picture-in-picture button on the playback bar. On narrow windows, look under **More**. The mini player stays above other windows and shows the cover, title, artist and time remaining. Use Previous, Play/Pause and Next or your media keys. Drag the cover or title to move the window.

Press **Escape**, double-click the cover or click **Restore window** to switch back. Switching views keeps your position and play/pause state. The mini player stays open between audio tracks. Opening a video or returning to History restores the full window. On Wayland, the compositor controls placement and whether a window stays on top.

Open **Settings → Playback → Audio** and select a preview. **Horizon** (the default) shows a sunset reflected on water. **Mixtape** shows a cassette with moving reels and level meters. **Orbit** surrounds a spinning record with frequency bars. **Jellyfish** drifts underwater, pulsing with the bass as its tentacles sway and its bell shimmers. Your choice applies immediately and is saved for the next launch.

Choose the visualizer's colors above the previews. **Original** keeps each scene's own palette. **Album artwork** takes one or two prominent colors from the embedded cover and follows track changes. Tracks with a missing or unreadable cover use the original colors. **App theme** uses the active theme's background and accent, including in light themes. Changing colors leaves playback and the selected visualizer alone.

**Visualizer intensity** sets how strongly every visualizer reacts to the music: **Gentle** for subtler motion, **Normal** (the default) or **Intense** for a stronger response. It does not change the volume. Mixtape’s meters are off while paused, so the change shows there when playback resumes.

**Crossfade** on the same page blends the end of each track into the start of the next. Choose up to 12 seconds, or **Off** (the default). It’s under **When a track finishes** and needs **Always load next**. With another choice it’s disabled and keeps its length for later. The next track’s title appears as the blend starts, and the previous one counts as played. Pause, volume and the equalizer affect both tracks, and seeking stops the previous one. Short tracks blend for at most half their length. Above 89% volume, or while the equalizer raises a band, the sound dips slightly in the middle of a blend so that two loud tracks don’t distort. Videos never blend.

When there’s no sound output, such as after unplugging the only headset, Player says so until one returns or you dismiss the notice. A video plays on, and its sound comes back with the output. Music and other audio pauses where the sound stopped and waits for you to press play. It doesn’t start by itself, since the next output may be a room’s speakers.

Player shows the title, artist and embedded cover when available. Untagged files use the filename and a record icon. The visualizer responds to the selected track even when muted and stops when you pause. It analyzes short sections locally with FFmpeg. Video files keep their normal picture.

### Settings

Open **Settings** from History, press Command+, on macOS or Ctrl+, elsewhere, or launch with `--settings`. Appearance offers four built-in themes and two editable examples. New installs start with **Mono** in System mode, with black accents on white in Light and white accents on black in Dark. Existing profiles keep their theme. **Create new…** starts a draft with both palettes from the selected theme. Reset retains saved custom themes. The Qt preferences are independent of the Swift installation.

The app icon stays white on black (Mono) on Windows and Linux. On macOS, the icon defaults to Mono. Enable **Match the app icon to the theme** in Appearance to use the active accent and background. On a writable Mac installation, Finder and the Dock keep these colors after quit. Turning the option off or resetting Appearance restores Mono.

Controller previews the actual rail with a sample time. **Video** includes the rendering profiles. Automatic uses High Quality on AC or when power status is unknown, and Efficient on battery. When the power source switches profiles, a brief card appears over playing or paused media. Software video rendering stays on Efficient and preserves the selected profile for GPU rendering. macOS uses power notifications, with a ten-second polling fallback also used on Windows and Linux. Manual choices apply silently. The subtitle appearance controls update libmpv while playing.

Choose **Settings → Subtitles → Preferred language** to set the language for new videos, SubDL searches and subtitles you create. Player uses your previous OpenSubtitles preference if you had one. **Automatic** follows your last remembered subtitle language. Saved choices for each video and a remembered **Subtitles Off** still take priority during playback.

If your subtitle font is missing a character, Player looks for it in system fonts. On macOS, Player can also use Hiragino Sans GB when the system’s first choice for Chinese won’t load. The Ubuntu package and AppImage include Noto Sans CJK. For a Linux source build, install `fonts-noto-cjk` or an equivalent font package for Chinese, Japanese and Korean subtitles.

### Integrations

- **Finder** appears on macOS. It can move the last-seen tag within a folder and save watch progress in comments. Both options default to off. Comments require Automation permission. Turning either feature off leaves existing metadata in place. On KDE Plasma, the same page is called **File manager** and writes the `user.xdg.tags` and `user.xdg.comment` attributes that Dolphin shows. It is hidden on other Linux desktops and on Windows.
- **SubDL** finds subtitles with your own free API key. Create a SubDL account, copy the key from [your account page](https://subdl.com/panel/api) and save it in **Settings → SubDL**. Player never asks for your SubDL password. The key is kept in the macOS Keychain, Windows Credential Manager or Secret Service on Linux. Searches send the video’s file name or your search text. Downloaded subtitles are cached locally with an optional copy beside the file, named `*.subdl-<id>.srt` or with the suffix of their own format.

Choose **Save key** or press Return to check the key with SubDL. The check sends nothing about your media and uses no search or download. If it fails, edit the masked key or try again later. Cancelling or failing the check keeps your previous key.

A free key allows 2,000 searches and 50 downloads a day. Settings and the search panel show how many downloads are left today. Using a cached copy doesn’t count.

On Linux, saving the key requires a desktop keyring that provides Secret Service. APT installs the recommended `libsecret-tools` package by default on new installs. The in-app updater skips recommended packages. The AppImage includes `secret-tool`. If Player reports that it is missing, run `sudo apt install libsecret-tools` and reopen **Settings → SubDL**. Player then saves the key you entered without a restart. Without secure storage, the key lasts until you quit.

Versions up to 1.10 used OpenSubtitles. A later version deletes the key and login they saved in the credential store, shortly after its first launch. On macOS it also deletes the original Swift app’s **Player credentials** item, once, even if you already ran 1.11.0. The original GTK app saved no credentials. Player never asks for a password or permission to do this. If the store is locked, it tries again at the next launch. macOS silently keeps the item if you renamed Player.app since the item was saved. Player Dev deletes only its own.

Keychain Access lists the SubDL key as **Player SubDL**, or **Player Dev SubDL** for Player Dev. The same clean-up names a key that 1.11.0 saved, without reading or changing it.

Subtitles downloaded from OpenSubtitles, cached or saved beside the video, keep loading.

To check the real credential store on Windows or Linux, run `subtitle-store-tests` from the build folder. It uses names made up for that run and removes them afterwards. CTest leaves it out there, because it needs a desktop session. On macOS it’s part of CTest and never touches your keychain: it makes a temporary one, and a copy of itself with another signature stands in for earlier versions of Player.
- **TVmaze** features start off. Choose posters, episode details, missing episode warnings, season progress, series details, cast or episode order individually. When enabled, lookups can send a series name and episode identifiers to TVmaze. History uses a local frame when no remote image is available. **See Files** includes videos in the folder that have never been opened.

The folder’s History card shows the poster and details for the last video you played. **Choose Show…** applies to episodes of the same series in that folder when Player recognizes an episode tag such as `S01E02` or `1x02`. For a video without a recognized tag, the choice applies only to that file. You may need to choose the show again for previously matched untagged videos.

### Create subtitles on your computer

Right-click the video and choose **Subtitles → Create subtitles…**. It’s also in the subtitle picker and the **File** menu. When no track is in your preferred language, the picker names it, for example **Create Spanish subtitles…**. Player only starts when you ask.

- **Subtitles in** is the language you want. It starts with your preferred subtitle language, and changing it here doesn’t change that preference.
- **Made from** is the audio track you’re hearing or a text subtitle track. Player suggests one, and the sentence below says what it will do. Tracks that can’t be used are greyed out with the reason, such as **Image subtitles**.

If the video already has subtitles in that language, the dialog says which ones. If they’re off, **Turn them on** is all you need. **Create anyway** makes new ones, for example when the ones you have are bad. Signs, songs and forced lines don’t count, because they leave out the dialogue.

There are three ways to get there:

| You have | Player will |
| --- | --- |
| Audio in the language you want | Transcribe it |
| Text subtitles in another language | Translate them |
| Only audio in another language | Transcribe it, then translate the result. You keep both tracks. |

Click **Create** and keep watching. The progress indicator shows the current step and, once Player can tell, about how much time is left. Click it for details or **×** to cancel. If you cancel during the second step, the transcribed track stays. Changing the audio track while Player is listening to it also stops the job.

If you leave the video before the subtitles are ready, Player asks whether to keep creating them. The video pauses while it asks, but the work goes on, and the question shows how far along it is. If you keep creating them, they go on in the background, like [several videos at once](#several-videos-at-once), and the progress indicator is back when you return to the video. Player keeps creating them without asking when the next episode starts by itself or a sleep timer ends playback.

The new track appears in the picker with a name that says how it was made, such as **Japanese · Transcribed**, **English and Spanish · Transcribed** or **Spanish · Translated from Japanese**. Player switches to it unless you chose another track or turned subtitles off in the meantime. Click **Subtitles ready**, or choose **Save created subtitles…** in the picker later, to save a copy with **Save beside video** or **Choose folder…**. Player never overwrites a file, and your original subtitles don’t change. You can adjust timing in visual sync and export clips with the new subtitles.

Starting from audio adds two choices:

- **Spoken language.** **Auto · Multi-language** writes each scene in the language people speak there. It starts with the track’s language tag or, without one, samples the audio, and only asks if it can’t identify any language. Player listens a second time to a video with several languages, so it takes longer. If you wanted English and only some scenes are in Spanish, Player also makes a track with those scenes translated. When that needs a download first, the result offers **Translate the rest…** instead. Choose a language to have everything written in that one.
- **Recommended** or **Faster.** Faster needs less memory and makes more mistakes.

For subtitles without a language tag, **Written in** lets you say which language they’re in. With the [language detector](#models), Player reads them and shows what it found, for example **Auto · Spanish detected**. Choose a language yourself if that’s wrong. If Player isn’t sure, it asks you before it starts.

#### Several videos at once

Choose **File → Create Subtitles → For Files…** and select the videos. They don’t have to be open. The same dialog lists what Player found. **See videos** shows what each one’s subtitles would be made from. Click a video there to change that, or to leave it out.

**Made from** starts on **Auto detect**, which decides for each video:

| The video has | Player will |
| --- | --- |
| Subtitles in the language you want | Skip it, unless you choose something else for it |
| Audio in the language you want | Transcribe it |
| Text subtitles in another language | Translate them |
| Neither, or only image subtitles or signs and songs | Transcribe the audio, then translate it |

If you choose one language or the audio for all of them, Player names the videos that don’t have it and leaves those out.

Player works on one video at a time and gives playback priority, so you can keep watching. The label over the video and the bar at the top of History say how far it is. Click either one for the list, where you can cancel one video or choose **Stop remaining**. Closing the list doesn’t stop anything. If you ask for subtitles for the video you’re watching, that one goes next.

A video that doesn’t work doesn’t stop the others. The list says why, with **Try again**, or **Choose language…** when Player couldn’t tell which one is spoken. If the disk is too full or a model is missing, the rest wait until you choose to continue. When you quit Player, the work stops. Finished subtitles stay, and Player doesn’t start the rest by itself the next time.

The new subtitles are in each video’s subtitle picker. Player doesn’t switch the video you’re watching to them. **Save beside each video** at the end copies them next to the videos, without overwriting anything.

#### Models

The first time, Player lists the files it needs and their total size, and downloads them from Hugging Face once you agree. If another Whisper model is already on your computer, Player uses that instead. After that, everything works offline without an account.

**Settings → Subtitles → Offline models** has the rest:

- **Transcription.** **Large v3 Turbo Q5** is recommended and **Small Q5** is the faster choice. Base Q5 is the fastest, for rough captions. Large v3 Q5 needs more space, memory and time than Turbo and wasn’t more accurate in our tests, but results vary by language. For Cantonese, choose Large v3 Turbo Q5 or Large v3 Q5. Q5 models use compressed weights.
- **Extra pass for missed dialogue.** Off by default. Player listens a second time in long gaps and uses Silero v6.2.0 to check that repeated lines are really speech. It takes about twice as long and can give the same result.
- **Translation.** [Index Translate 2B Q4_K_M](https://huggingface.co/IndexTeam/Index-Translate-2B-GGUF) (1.31 GB, Apache 2.0).
- **Language detection.** A 2.5 MB file from this version’s [release on GitHub](https://github.com/406labs/player/releases). Player then finds out which language subtitles are in when they don’t say so, asks you when the tag and the text don’t match, and leaves longer scenes alone that are already in the language you want. It recognizes 46 languages. If there’s too little text, or it can’t be sure, it goes by the tag, or asks you when there is none. What you choose always counts. Without this file, Player only goes by the tags. [What’s in it and who made it](language/LICENSE.txt).

Use **Already downloaded?** to link a file you have. Player checks its contents first. For transcription, it can be the file Player downloads or a different multilingual GGML file from the same model family. Translation, Silero and language detection need the exact file. If a linked file has gone missing, Player says so before it downloads a replacement.

**Total model storage** adds up the models in Player’s own folder. **Manage models…** lists every model with its size, what it’s for and whether Player uses it. **Delete…** asks first and then deletes the file for good, including a file you linked if it’s in Player’s folder. You can also unlink that file and keep it. A linked file anywhere else can only be unlinked, and doesn’t count towards the total.

A new version of Player can recommend a different model or replace an old one. The model you have keeps working. **Update…** appears under it with the new model’s name and size. Player downloads and checks the new model first, then deletes its own copy of the old one. A file you linked stays where it is. Subtitles you already have don’t change.

#### What to expect from the results

Transcription aligns captions to speech, including after pauses, and finishes with **Separating speakers…**. Whisper sometimes writes a question and its reply as one unpunctuated line. Player listens to those passages again and restores the punctuation, so the question and the reply can have their own captions. When a caption is too short to split, each speaker gets a line that starts with a dash. The words, their order and when they’re spoken stay the same. If Player can’t tell whether the speaker changed, it adds no dash. It doesn’t name speakers or change subtitles you already have.

Player restores punctuation in Latin, Cyrillic, Korean and Hebrew text. In other languages it only looks for speaker changes where Whisper left a sentence mark or, in Chinese, Japanese and Thai, a space.

Translation keeps the timing of the original track, with your corrections applied once. Lines marked with dashes stay separate. Quality varies by language, and transcription mistakes can carry over. Player keeps the original text of a line it can’t translate and shows a warning. Image-based and burned-in subtitles have no text to translate.

### What your computer needs

Creating subtitles is heavy work that runs entirely on your computer. How long it takes depends on your processor, graphics and free memory. Older or low-memory computers may take longer than the video itself, slow down other apps or be unable to finish.

- **Transcribing only** is the lighter job, because it uses one model.
- **Transcribing and then translating** takes longer and needs a second model. The two run one after the other, so their memory use doesn’t add up.
- **Translating subtitles you already have** skips the audio.

Player uses the graphics processor when it can: Metal on Macs, and Vulkan on Windows and Linux PCs with Intel or AMD processors, when the graphics driver supports it. It prefers a graphics card to the graphics built into the processor. If the graphics processor can't do the job, runs out of memory or stops responding, Player does the job again on the main processor, which is slower, and uses only the main processor until it restarts. `player-whisper --version` and `player-translate --version` name the graphics processor they would use. On the main processor, on Intel and AMD processors Player uses the fastest instructions the processor has, such as AVX2 or AVX-512, and still runs on older ones. On an Intel Core Ultra 9 185H, that made the speech model’s main step about seven times faster than code that runs on any processor. `player-whisper --version` and `player-translate --version` list the instructions in use.

As a guide, these are results from one fast Mac, an M4 Pro with 24 GB of memory. Expect other computers to differ a lot.

| Job | Time | Memory |
| --- | --- | --- |
| Transcribe with Turbo, graphics processor | About 4 to 6 minutes per hour of video | About 1 GB |
| Transcribe with Turbo, main processor only | About 23 minutes per hour of video | About 1.5 GB |
| Translate a 46-minute episode, graphics processor | About 3 minutes | About 1.5 GB |
| The same translation, main processor only | About 6 to 8 minutes | About 2.8 GB |

If a job is too slow or runs out of memory, close other apps. To transcribe, you can also choose **Faster**, which uses Small Q5. It’s less accurate but needs less memory. On the main processor alone, it took less than half as long as Turbo. Player warns you before it starts if a model probably won’t fit in the memory that’s free. You can cancel at any time and keep watching.

### Timing, clips and episode skipping

Press **Ctrl+S** (Command+S on macOS) to open or close the sync timeline below the video. The **Audio Sync** and **Visual Subtitle Sync** menu commands open the same panel with the corresponding track selected. Right-click the video and choose **Subtitles → Subtitle and audio sync…** to open it with subtitles selected. Click either offset to switch tracks without moving the picture or losing your zoom and scroll position. While this or any other panel is open, text subtitles shrink only as much as the picture does.

- **Audio** — Pause on a moment you can hear, such as a door closing. Drag the sound in the waveform to the playhead. Playback pauses during the drag. Clicking the waveform seeks. On a slow drive or network, the waveform fills in as Player reads the file. Each file and audio track keeps its own offset. Audio Sync works without subtitles and requires a video.
- **Subtitles** — Drag a block to shift the subtitle track. Hold Ctrl as you start dragging to shift that line and all later lines. You can still adjust subtitles on a silent video. Picture-based subtitles have no editable blocks.

Left and Right still skip 10 seconds, or 5 seconds with Shift, while the timeline is open. Use [ and ] to move subtitles and Shift with [ and ] to move audio, 0.1 seconds per press. With the timeline focused, Ctrl (Command on macOS) with Left or Right shifts subtitles from the selected line onward by 0.1 seconds, or 0.01 seconds with Shift as well. With audio selected, the same keys move the audio.

Hold **Shift** when you start dragging the waveform or a subtitle block to move both tracks together. Their relative timing stays the same. One Undo restores both offsets. **Reset** clears the selected track’s timing corrections. **Undo shift** (Ctrl+Z) reverses audio and subtitle changes in the order you made them, starting with the most recent. Switching tracks clears the edits you can undo for that track. Opening another file clears the whole undo history.

Scroll to pan or hold Ctrl while scrolling to zoom around the pointer. **Center on cursor** resumes following playback. Hold Alt (Option on macOS) to bypass snapping or press Escape to cancel a drag.

Press **Ctrl+F** to find a subtitle line. Type words in any order. Search ignores accents and tolerates small typos. Press Return or Shift+Return to center the next or previous match without seeking. Escape clears the search. **Export…** saves synced SRT or preserves ASS styling for styled subtitles. Use an `.srt` filename to save a plain copy of a styled track.

Right-click video for **Export clip** to save the subtitle line on screen or the one that just ended, the last 10, 20 or 60 seconds, or the range between bookmarks straight to the clips folder set in **Settings → Video → Screenshots and clips**, in the output you pick. **Custom…** opens the editor: drag to trim or start from the same ranges, preview the selection and choose an output folder. FFmpeg writes supported video and audio together or separately and can include a cropped subtitle sidecar, ASS with its styles for ASS and SSA tracks and SRT for other text. Where a recording has a gap in its audio, the clip has silence, so the sound after it stays in sync. The clip appears in the destination after successful export. Cancelling discards staged files. MPEG-TS and MPEG-PS files (`.ts`, `.m2ts`, `.mpg`) don't list their keyframes, so for a clip with video Player first checks where FFmpeg has to start reading. With FFmpeg 9.1 or later, clip sound uses a steady quality instead of 192 kbit/s, because that encoder can get stuck on a sound that starts after silence. If FFmpeg neither reads nor writes anything for five minutes, Player stops the export and shows an error.

Player finds what can be skipped by comparing the audio of nearby episodes. What they share is an intro if it starts in the first quarter of the episode, an outro if it starts in the last one, and a break if it starts in between, like the cards some shows have around ads. An episode can have several of each. It ignores chapter names, because some releases put them on the wrong part. Language tags only choose which audio track to compare, so a mislabeled episode still matches. Only episodes of the same show count, going by the title in the file name. Files without an episode number count when they share a folder. Copies and dubs of an episode don’t count as evidence for each other, because they share whole scenes, so an episode counts once. Player recognizes them by the episode number or by sound that fits all the way through, whatever the files are called. Dashed sections on the timeline mark the segments. The cuts shrink to fit short segments within their detected times. Click **Skip Intro**, **Skip Break** or **Skip Outro** or press **I** during the segment to skip it.

Automatic skipping is off by default. Turn it on for intros, breaks and outros separately under **Settings → Video → Skippable segments**. Player skips each segment once, so you can seek back to watch it. To hide a wrong button, choose **Dismiss intro** or **Dismiss outro** in the video menu, or **Dismiss break** while the break plays. **Restore breaks** brings all of them back.

Qt uses Chromaprint to fingerprint the selected audio track, once for each file. Of a video longer than 90 minutes, it only reads the first 15 minutes and the last 10. It compares the result with the 10 nearest episodes it remembers, and with others up to 25 numbers away while the intro or outro is missing. Then it compares it with the 3 nearest in the folder. If the intro or outro is still missing or could be longer, it reads up to 3 more. An intro or outro needs two other episodes, or a near-perfect match with one. A break always needs two, because an episode can replay a long scene of another one. Two episodes can also have other sound than the rest in a part of the opening. If their match goes on for more than 15 seconds past what the others confirm, it counts as a whole when at least two of the others have a segment there with the same start and end, whatever it sounds like. A segment of 10 to 20 seconds needs at least half of the 10 nearest episodes, because shows reuse short pieces of music. It shows as soon as the episodes that are still to be read can’t change that. Remembered episodes count even when their files are on a drive that isn’t connected, so a new episode can get its buttons without any other file next to it. Reading happens in the background at a low priority and stops when you open another file. Audio that starts late or has a gap keeps its place in the video, with silence for the missing part. Uncertain matches stay unmarked.

The fingerprints alone can be a few seconds off, so Qt then looks at the picture around the start and the end of each segment. Of the cuts there, it takes the one where up to three other episodes show the same picture inside the segment and another one outside. The same cut can be a frame or two earlier or later in another episode, so the frames in between don’t count. When these episodes disagree about a cut, it only counts if at least as many of them show another picture outside as clearly show the same one on both sides. If no other episode can be compared, a single big cut in the episode itself is enough. If no cut is clear, as with most fades, the time from the fingerprints stays. The fingerprints can also miss the first or last seconds of a segment. If the picture out there is still the same as in at least two other episodes, and none of them shows another one, the segment starts or ends at the cut where that stops. The picture has to keep moving until then, because a still card with the episode’s title looks much the same every time. It can only be still when the files of at least two other episodes are over at that cut, such as after the last card of the credits, and none goes on with the same picture. An outro also goes on to the end of the file when another episode clearly shows the same picture until less than 2.5 seconds before it, and none shows another one. What is left after that has to stay the same or fade to black, so that a short scene after the credits still plays. A segment never grows into the next one that way. A segment that starts or ends less than 2.5 seconds from the start or the end of the file goes there. The marks on the timeline appear together. A segment that is already playing gets its button at once. Better times that come later never take away a button that is showing.

Qt saves these times and doesn’t compare an episode again. After an update with better rules for them, it looks once more at the starts and ends where no cut was clear, the next time the episode is opened or prepared. That reads only this episode, and needs the saved pictures of three others, or of all that share the segment if there are fewer. Until then, and without a clear cut, the saved time stays.

When an episode is done and has something to skip, Qt does the same for the one that would open next, so an intro in its first seconds is known from the start. That stops when you export a clip, create subtitles or open another file. Each episode gets one try until you quit Player, and one that was stopped counts.

The local cache holds fingerprints, small gray pictures of 16 × 9 pixels from around the segments, file paths and track metadata. It contains no playable audio or video. Set the cache budget to zero to avoid retaining fingerprints. The matcher keeps `.print` files, the fingerprints of whole episodes, `.views` files, the small pictures, and `.theme` files, what episodes share, in `signatures-v3`. With the pictures, a new episode can be compared while the others are on a drive that isn’t connected. Up to 1.11, Player kept them in `signatures-v2`. Qt copies those at launch and leaves the originals alone, so you can go back to an earlier version. When the cache is full, the old originals go first, then the pictures and after them the fingerprints used longest ago, and themes last. Qt also deletes the `signatures-v1` folder at launch, because the versions that made it ignored gaps in the audio and some of their times are wrong.

### Optional fingerprint import

Qt never reads the original Player library automatically. To reuse a private copy of the Mac library, quit Player and run this from `src/desktop`. Replace the first path with the copied `Library-v1` directory and use the cache limit from **Settings → Playback → Video**. Player converts the result the next time you open it.

```sh
python3 import-fingerprints.py "/path/to/copy/Library-v1" \
  "$HOME/Library/Caches/406labs/Player/signatures-v2" --limit-mb 100
```

The importer adds learned themes first, then individual recordings that fit. Existing entries are skipped. Keep this cache private and separate from distributed builds.

### First launch and rollback

On macOS and Linux, a new Qt profile offers **Import from Player** when it finds the original app’s data. **Start fresh** keeps the new defaults. Windows has no earlier Swift profile. Headless checks and explicit imports bypass the prompt.

Quit the original Player first. Qt copies the available data into a private temporary directory, validates it and journals the import. The source stays intact. If writing the Qt profile is interrupted, the next launch rolls back the incomplete import before loading playback settings. With an existing Qt profile, quit Player and run the executable with `--import-installed-profile` to fill missing settings and history. Use `--rollback-profile` to undo that import.

On macOS, the source is `~/Library/Application Support/Player` and `~/Library/Preferences/com.406labs.player.plist`. Linux uses `$XDG_DATA_HOME/Player` and `$XDG_CONFIG_HOME/Player.plist`, defaulting to `~/.local/share` and `~/.config`. The Linux reader supports the GTK app’s XML property list. The Mac reader accepts paired version 3 themes and earlier single-palette skins. It fills in the missing light or dark palette and keeps pending color edits in a separate custom theme.

### Trying a copy of Swift data

On macOS or Linux, quit Player and prepare a private directory containing copies of `Preferences.plist`, `History.json` and `Playback/`. Run the [temporary migration check](BETA.md#4-data-migration) before importing. Keep the originals and the copies outside the repository.

```sh
player='build/Player Dev.app/Contents/MacOS/Player Dev'
copies='/path/to/private/profile-copy'
"$player" --headless --check-migration "$copies" && "$player" --import-profile "$copies"
```

The import fills missing Qt preferences, including remembered track choices. It leaves credentials, online integrations and Finder preferences alone. Current Qt history takes priority. New recent files fill the remaining slots up to 50. All compatible Swift playback records are retained separately and looked up when files open, including after an offline drive returns. Saved Qt records take priority. Fingerprint caches have a [separate optional import](#optional-fingerprint-import).

To undo a completed or interrupted import, quit Player and run `"$player" --rollback-profile`. A journal protects the original history and preserves subsequent edits, new history entries and playback saves. A second import is blocked until rollback. The separate cache importer and older environment-variable imports have no journal.

For preferences alone, set `PLAYER_QT_IMPORT_PREFERENCES` to a copy of the Swift preferences plist. This fills absent Qt keys for appearance, custom themes, controller layout, playback and subtitle options. Unset the variable after import.

Player uses its own Qt settings under `406labs/Player`. It remembers progress, bookmarks, track choices, per-track delays and external subtitle paths. On first use, set `PLAYER_QT_IMPORT_HISTORY` to a copy of Swift's History.json to seed the recent list. Set `PLAYER_QT_IMPORT_PLAYBACK` to a copy of the Playback directory for read-only lookup when opening media. Qt records take precedence. The reader tries Mac file identity where available and then path hashes. It reads attributes only on media inside the supplied copy directory. Unset both variables to stop looking up copies. Existing Qt records remain in place.

History import uses local URLs. On macOS, Qt asks Finder to resolve saved file bookmarks without prompting or mounting volumes. Unresolved bookmarks keep their last known paths. A move across volumes or machines can change file identity. The importer does not guess matches by filename. Test with copies and a separate Qt profile before considering any upgrade.

On macOS the build dependencies are available with `brew install cmake qtdeclarative mpv ffmpeg chromaprint`. Ubuntu needs `cmake g++ qt6-declarative-dev libqt6opengl6-dev libmpv-dev libchromaprint-dev ffmpeg libavformat-dev libavcodec-dev libswscale-dev libswresample-dev qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts qml6-module-qtquick-templates qml6-module-qtqml-workerscript qml6-module-qtquick-window`. Install `qt6-wayland` for Wayland and `dbus-daemon` for the isolated Linux appearance test.

### macOS development app

For a Finder-launchable local build, use a separate build directory. The bundle is called Player Dev, so it is never mistaken for the installed Player. It has its own bundle identifier and carries its own Qt, libmpv and FFmpeg. CMake generates the Mono icon with a `<>` badge inside its bottom right corner, and the app keeps that badge in every theme. The badge stays within the icon's tile, because macOS draws an icon with any other outline shrunk on a grey plate. The bundle also holds the clean icon, which Player.app ships. The optional `PLAYER_QT_ICON` variable accepts an absolute path to an alternate ICNS file, which is used as it is.

Player supports macOS 15.0 and later, and so does every Mac bundle built from this source. Player's own code compiles for 15.0 unless `CMAKE_OSX_DEPLOYMENT_TARGET` or `MACOSX_DEPLOYMENT_TARGET` names another version, and the bundle declares that version as its minimum. A build directory configured before this default existed picks it up the next time CMake runs.

Homebrew builds its libraries for the Mac they are installed on, so each build ends by [bundling libraries](bundle-macos.py) that run on the declared minimum:

- On macOS 15, as on the release runners, it bundles Homebrew's libraries with macdeployqt.
- On a newer macOS it copies the libraries of the Player release in `/Applications/Player.app`, which come from those runners. Nothing is downloaded. To use another copy, pass `-DPLAYER_QT_MAC_LIBRARIES=/path/to/Player.app`.

The libraries stay in place between builds, so a later build only signs and checks the bundle again, which takes a few seconds. The [check](check-macos.py) fails the build if anything in the bundle needs a newer macOS than Player's minimum or loads a library from outside it. The build also starts Player and its helpers once, which fails if a library doesn't fit.

On a newer macOS, Homebrew can move ahead of the latest release. The build warns when the release has older libraries, and fails when Player can't run with them, for example after Homebrew updates Qt to a new minor version. Install a release built with the newer libraries, or build without `PLAYER_QT_MAC_BUNDLE` for a program that runs only on this Mac.

Finder custom icons add metadata that `codesign --verify --strict` rejects. Verify release builds before opening them. The staging script copies only the bundle's Contents directory so local theme metadata stays out of the signed package.

```sh
cmake -S src/desktop -B .build/qt-macos -DCMAKE_BUILD_TYPE=Release -DPLAYER_QT_MAC_BUNDLE=ON
cmake --build .build/qt-macos --parallel
open ".build/qt-macos/Player Dev.app"
```

This bundle has no Quick Look extension, so it doesn't add Finder thumbnails. macOS lists the extension of every app that has been launched in System Settings → General → Login Items & Extensions, and keeps it there after the app is deleted. The build leaves `PlayerThumbnails.appex` beside the bundle instead. For a development copy with thumbnails, stage the build into a new folder, then open the copy:

```sh
bash src/desktop/stage-macos.sh ".build/qt-macos/Player Dev.app" .build/staged
open ".build/staged/Player Dev.app"
```

The scripts that run a staged or packaged copy take it off the list again when they finish, even after a failure. They never touch apps in `/Applications` or `~/Applications`. To clean up by hand, give this script the full path of a build, which may already be deleted:

```sh
sh src/desktop/macos/unregister-thumbnails.sh "/path/to/Player Dev.app"
```

### Windows 11 ARM64 in UTM

Use an up-to-date MSYS2 CLANGARM64 shell from the repository root. The following commands build a native ARM64 executable and select the software renderer for this shell only.

```bash
pacman -S --needed mingw-w64-clang-aarch64-{clang,cmake,ninja,qt6-declarative,mpv,ffmpeg,chromaprint,mesa}
build=.build/qt-player
cmake -S src/desktop -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_PREFIX_PATH="$(cygpath -m /clangarm64)"
cmake --build "$build" --parallel 3
cp /clangarm64/bin/opengl32.dll "$build/opengl32sw.dll"
cp /clangarm64/bin/libgallium_wgl.dll "$build/"
export QT_OPENGL=software GALLIUM_DRIVER=llvmpipe QT_FORCE_STDERR_LOGGING=1
bash src/desktop/smoke.sh "$build/player.exe" "$build/windows.png"
```

Run `"$build/player.exe"` from the same shell to open a file. Keep `/clangarm64/bin` on PATH for Qt, libmpv and FFmpeg. This is a development build, named Player Dev with the badged icon in `player.exe`. It requires the MSYS2 runtime libraries and Qt modules installed above.

For a separate two-window stress test on Windows, use a short video (10–30 seconds) in a folder with no other videos. The test creates an inactive desktop, maximizes the player, clicks through seven Settings pages, closes and reopens Settings, and checks both windows through the end of playback. Run directly in MSYS2. Its external `timeout` ended a run prematurely in the ARM64 VM.

```bash
"$build/player.exe" --headless --settings C:/PlayerQt/Sample.mp4
```

For intermittent freezes, set `PLAYER_QT_STALL_LOG` to a writable local file before launch. A separate thread records startup, missed GUI heartbeats lasting at least two seconds, recovery and shutdown. The last sampled Settings page is -1 when closed, 0 for Appearance, 1 for Controller, 2 for Video, 3 for Subtitles, 4 for Finder, 5 for SubDL, 6 for TVmaze, 7 for Updates and 8 for Audio. Samples contain no filenames, typed text or credentials. A gap can also occur when the VM is suspended. The log is off by default.

## Verify

```sh
ctest --test-dir .build/qt-player --output-on-failure
src/desktop/smoke.sh .build/qt-player/player /tmp/player-mac.png
# Exercise the VM software video path even on machines with a GPU.
PLAYER_QT_SOFTWARE_VIDEO=1 src/desktop/smoke.sh .build/qt-player/player /tmp/player-software.png
# Linux with Xvfb
xvfb-run -a src/desktop/smoke.sh .build/qt-player/player /tmp/player-x11.png
# Linux with Weston and access to the GPU render node
src/desktop/smoke-wayland.sh .build/qt-player/player /tmp/player-wayland.png
```

To try the sleep timer without waiting, set `PLAYER_QT_SLEEP_MINUTE_MS` to the length of a minute in milliseconds, for example `1000`, before launching Player. To see what Player shows while a drive takes long to answer, set `PLAYER_QT_DRIVE_DELAY_MS` to how long each question about a file takes, for example `5000`. `DriveStream` reads local files for mpv, so the next file opens even while mpv still waits for the drive of the last one. Set `PLAYER_QT_MPV_READS_FILES` to any value to let mpv read them itself again, for example to find out whether a problem comes from this.

The smoke scripts create two numbered H.264 files with chapters, two silent audio tracks, an SRT sidecar, a nested file, an untagged M4A and an MP3 with tags and cover art. They pass `--headless` with temporary settings, null audio output and Qt's offscreen renderer. The suite checks decoded pixels, track menus and timing, transport, scrubbing, previews, PiP, fullscreen, navigation, settings, history and completion. It opens videos at their saved place in every way there is and looks at each picture, so that none from another place shows first. A run that fails always prints a `FAIL` line: if the check gave no reason, the line names the last one that passed. On macOS and Linux it also fails when the window’s thread asks a drive about a file, because a drive that doesn’t answer would freeze the window. Code that needs to know something about a file asks through `DriveQuestion`. CTest covers record import, persistence, track matching, clip formats, decoded audio fingerprints, questions to a drive that doesn’t answer, programs that hang before or after their exit code, reading files for mpv compared with its own reading, quitting while a drive or the file manager doesn’t answer, SubDL answers from a local server, TVmaze fixtures and, on macOS, tags on temporary files, how saved progress rewrites a Finder comment and that starting the script for it, FFmpeg or Whisper while something plays never forks Player, which would interrupt the sound. Smoke tests use mock subtitle responses, temporary credentials and no Finder automation. Headless runs and tests never read your own notes of temporary folders. `PLAYER_QT_JOB_NOTES` names another folder for them. The capture path is optional. The Wayland script runs a private compositor.

## Checking each port against macOS

For comparison with the original Mac app, run these commands in a checkout of the [v1.0.0 source snapshot](https://github.com/406labs/player/tree/v1.0.0). They identify the Swift model and smoke tests for playback feedback.

```sh
rg -n 'showIndicator\(|indicatorTimer|indicator = nil|showFeedback: false' Sources/PlayerPresentation
rg -n 'togglePause\(|model\.indicator|indicatorView\(|FloatingVideoIndicator' Sources/Player Sources/PlayerPresentation
rg -n 'Indicator|indicator\?' Sources/Player/PlayerApp.swift Sources/Player/*SmokeTest.swift
```

Trace each action from the rail, keyboard, PiP and system controls into the model. Check which automatic transitions deliberately stay silent. Compare both Swift renderers and carry the matching assertions into `Smoke.cpp`. Test replacement, dismissal, file changes and repeated input alongside the first visible result. Record unsupported paths separately.

| Swift reference | Qt checks and expected behavior |
| --- | --- |
| `PlayerModel.togglePause`, `finishPlayback` and `PlayerApp.runInteractionSmokeTest` | A user toggle shows **Paused** or **Playing** with the matching icon and no bar. Autoplay and the automatic pause at the end stay silent. Replay starts at zero. |
| `PlayerModel.showIndicator`, `open` and `ContentView.indicatorView` | One top-left card. Each action replaces the last and restarts the timeout, 1.5 seconds or 3 for a message of 15 characters or more without a progress bar, including while paused. Opening another file clears it. Volume and seeks include a bar even at zero. |
| `PictureInPicture.FloatingVideoIndicator` | A compact single-line card sits 10 points from the left and 48 from the top, without a progress bar. |
| Track, delay and file actions in `PlayerModel` and tests in `PlayerApp.swift` | Check track number and label, subtitles off, signed offsets, destination file and folder boundaries. |

The headless Qt run sends Space and arrow key events to the offscreen window and checks focus during playback and search. It clicks the transport and PiP buttons, exports a clip and exercises automatic intro skipping. It also calls the handler for the system’s Play/Pause key directly. How the system delivers that key, and physical power-source changes, remain outside this coverage.

## Earlier platform tests

The same QML scene runs on Apple silicon, Ubuntu ARM64 and Windows ARM64. On the Mac, libmpv renders into a Qt Quick OpenGL framebuffer. While no file is open, that framebuffer shrinks to one pixel, on every platform. Three seconds after you return to History, mpv also frees the textures it scaled the last video with. On Mesa virgl, llvmpipe and softpipe, libmpv renders in software and the same QML item uploads the frame to its texture. A thread of its own, `PictureTaker`, takes each picture from libmpv there. Otherwise libmpv waits up to 200 ms for the window to draw it, while the window’s thread may be waiting for libmpv. Qt and libmpv get frame updates via callbacks. FFmpeg decodes one thumbnail at a time, then picks up the latest hover position. The player caches up to 48 frames for the current file. A switch to Metal, Vulkan or Direct3D rendering would require another integration path. See [Qt's framebuffer documentation](https://doc.qt.io/qt-6/qquickframebufferobject.html).

The offscreen test checks thumbnail pixels during playback and compares a frame counter in each settled preview with the paused video after clicking, including a repeat visit within the same second. It also simulates PiP drags. While dragging, PiP snaps flush within 20 points of a usable screen edge or corner. Keep dragging past that range to move freely again. On Wayland, the compositor controls window placement and snapping. Native window-manager dragging, resizing, always-on-top behavior, pointer focus and transitions still need interactive verification. Startup time, power consumption and hardware acceleration on physical PCs remain open.

### Tested on December 12, 2026

This is the earlier 195-check baseline. See the [beta results](BETA.md) for the expanded suite.

The extended suite verifies clip export and cancellation, subtitle timing, mocked account recovery and downloads, plus authored intro detection, dismissal, automatic skipping and replay. It samples the first video frame at twelve widths during playback and while paused, and checks the Episodes title and controls down to 320 × 200. The Settings checks cover the shared destinations, the macOS-only Finder page, arrow-key navigation across available integrations, light and dark palettes, and windows from 660 × 360 down to 320 × 200. They also open Settings from fullscreen, and from picture in picture where it gets its own window. They exercise theme draft cancellation, saved palettes, rail changes, rendering profile selection, audio visualizers and subtitle settings. Wayland skips two position checks controlled by the compositor. The private Weston script also runs `--headless --settings` on its own display to exercise real buffer swaps with Settings open over the video. It verifies that playback progresses and file descriptors stay bounded while hovering the sidebar.

| Platform | Measured path | Headless result |
| --- | --- | --- |
| Apple M4 Pro, Qt 6.12.1 | OpenGL 4.1 on Metal, H.264 decoding through VideoToolbox | 195/195 |
| Same Mac, forced software video | RGB24 upload using tightly packed rows | 195/195 |
| Ubuntu 26.04.1 ARM64 in UTM, Qt 6.10.2, private Weston display | Qt OpenGL 2.1 on virgl, libmpv software video rendering | 193/193 |
| Same guest, private Xvfb display | Mesa llvmpipe, libmpv software video rendering | 194/194 |
| Windows 11 Pro ARM64 in UTM, Qt 6.12.1 | Mesa 26.3.2 llvmpipe, libmpv software video rendering | 194/194 |

All six portable CTest suites passed on all three systems. The seventh, a macOS-only Finder tag suite, passed on the Mac. A separate Mac run also exercised an ASS subtitle track with sine-wave audio. Live online requests, native credential prompts, saving real Finder comments and interactive waveform gestures remain unverified. Rendering tests verify the mpv option values. Visible differences between GPU scaling filters and actual power-source transitions were not measured. The private Wayland compositor reported missing drag-and-drop cursors. The macOS linker reported a newer deployment target for Homebrew libmpv than for the executable. Verify both with release dependencies.

On Ubuntu ARM64 in UTM with Mesa 26.2.4, virgl retained about one synchronization descriptor per frame during OpenGL video playback, even with Settings closed. At the open file limit, the render thread stalled waiting for the virtual GPU. On virgl Player keeps Qt Quick on OpenGL and uses libmpv’s CPU renderer for video. GPU scaling options do not apply to this path.

The Ubuntu VM exposed no hardware video decoder. Automatically probing hardware interop could crash the libmpv core thread on exit. Player skips that probe on the Linux renderers above. Warm Xvfb runs also exposed incomplete frames with the OpenGL video path on llvmpipe, which motivated the Linux software fallback.

Where PipeWire is installed but can’t be reached, PipeWire up to 1.6.8 can lose the request to stop a thread that is only just starting. mpv then waits forever, and Player with it ([#305](https://github.com/406labs/player/issues/305)). On Linux, Player replaces the two PipeWire functions involved and lets the thread start first. See `linux/PipeWireStop.cpp`, which can go once the supported distributions have a fixed PipeWire.

In the Windows VM, Mesa initially selected D3D12 on the Microsoft Basic Render Driver. The process exited before the first playback assertion. Selecting llvmpipe explicitly passed all 13 initial checks with the same executable. This validates functional behavior under software rendering. Playback efficiency and hardware decoding need separate tests on physical Windows machines.

## Changing models

[ModelCatalog.cpp](ModelCatalog.cpp) describes every speech, translation and language model: its download, checksum, languages, tuning and replacement. The list ships with the app, so each model is tested with the version that uses it.

To move to a new model:

1. **Compare it with the current one.** Use several languages and scenes, and scenes of a few minutes. [compare-models.py](compare-models.py) runs Player’s own transcription helper on each model and reports text differences, caption timing, speed and peak memory. A reference SRT is needed to tell which model is more accurate. For a translation model, check the results by reading them.
2. **Add an entry with a new `id`.** Never point a released `id` at a different file, because everyone who has the old file would lose it. Set `family` to what the helper reports for the file, and tune the values in `tuning` for this model. Speech models have `speakerMargin`, and translation models have their prompts and chat markers. Set `memory` to the peak you measured, for the warning before a job.
3. **Set `replacedBy` on the old entry.** It’s then only shown to people who have it, with an offer to update. If the new model takes over **Recommended** or **Faster**, change that `id` too, and always set `replacedBy` on the one it replaces. Settings save the choice and not the model, so it follows along.
4. **Add the new checksum to the list in `TranscriptionModelsTests.cpp`** and update the models named in this guide.

Weights that whisper.cpp or our llama.cpp version can already run need nothing else, as long as `identify()` in `WhisperHelper.cpp` knows the network’s shape. A different speech engine needs its own helper. It reads one JSON request from standard input, writes the events in [WhisperProtocol.h](WhisperProtocol.h) and leaves a timed `result.srt`. Word timing and speaker separation are Whisper-specific, so the new helper has to bring its own.

### The language detector

`player-languages.tar` holds two detectors, and Player only believes a language that both name. One is a small fastText classifier that [train.py](language/train.py) makes from openly licensed sentences. The other is the table file of [CLD2](https://github.com/CLD2Owners/cld2), whose code [Cld2.cmake](Cld2.cmake) builds. [LICENSE.txt](language/LICENSE.txt) names every source and its license. It’s in the file and in every package.

Neither the file nor its texts are in this repository. Every release carries the file its version needs, and the catalog has its size and checksum. Player asks for the file of its own version only, and an unexpected file fails the checksum, so an older Player never reads a newer one.

- **A build made from source** asks for the file of the version in `VERSION.txt`. When that version isn’t released yet, or its release is still a draft, Player says that it isn’t available for this version. Put a copy into the `Languages` folder with the other models and choose **Verify and use** in Settings, or link it with **Already downloaded?**.
- **To change the file**, run `train.py`, compare the result with the current one on real subtitles, then follow the steps above. Attach it to a draft release before you tag the version. [Releases](BETA.md#5-distribution) says how it gets into a release.

`PLAYER_LANGUAGE_FILE=path/to/player-languages.tar language-detector-tests` also checks the real file.

## Migration regression checks

The [macOS parity audit](PARITY.md) records differences in the original prototype. Use the archived Swift code and these checks when changing the [1.0 importer](Migration.cpp) or desktop integrations.

| Archived component | Compatibility check |
| --- | --- |
| `PlayerCore/PlaybackHistory.swift` and `RecordStore.swift` | Compare copied records from real libraries with Swift, including moved files, missing volumes, opaque references and interrupted imports. |
| `PlayerPresentation/PlayerModel.swift` and `PlaybackSettings.swift` | Compare scoped timing shifts, overlapping cues, custom controller layouts, appearance and imported preferences. |
| `PlayerCore` media services | Compare subtitle search and sync, intro detection, episode ordering, bookmarks and clip export on common fixtures. |
| `PlayerEngine` and `MPVBridge` | Compare frame delivery, hover latency, idle wakeups and decoding on physical machines against the shipping player. |
| `Player`, `PlayerGTK` and `PlatformEnvironment.swift` | Verify accessibility, keyboard focus, native PiP, media keys, file associations, credential storage, display sleep and packaging per desktop. |

For the history import, keep the original `History.json`, local `Playback` records, file attributes and preferences intact. The original Swift store prefers the local record keyed by volume and file identity, then checks file attributes including the older macOS name. A hash of the path alone cannot reproduce that behavior. Preserve unknown fields and opaque file bookmarks in the import copy. Verify a second import creates no duplicates and that the original app can reopen the source data.
