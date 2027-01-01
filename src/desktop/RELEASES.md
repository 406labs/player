# Player releases

Player shows these notes in **Settings → Updates → What’s New** and **Help → What’s New in Player**. The release workflow also puts the matching section at the top of each GitHub release.

Give each version a `## X.Y.Z (YYYY-MM-DD)` heading, newest first, with the planned release date. Inside it, write a short single-level `-` list with the biggest changes first. Start each item with a bold name of a few words, then say in a sentence or two what people notice. Keep steps they must take, such as a new key or a moved profile. End with how many other fixes there are, if any, and a **See every change** link that compares the two tags. The app shows bold, code, links, paragraphs and `###` headings. Leave downloads and install steps to the GitHub release. Player also reads that page to preview an available update, skipping sections whose heading starts with Install, Upgrading or Download.

## 1.14.0-beta.3 (2027-01-01)

This beta is mainly for trying subtitles on the graphics card on real Windows and Linux PCs. [Tell us how it went](https://github.com/406labs/player/issues), with your graphics card and system.

- **Subtitles on the graphics card.** On Windows and Linux PCs with an Intel or AMD processor, Player now uses the graphics card to create and translate subtitles. On one Linux PC with Intel graphics, 5 minutes of a film took 43 seconds instead of 320. The first time can take longer. If the graphics card can't do it, Player uses the processor.
- **Videos open faster without a graphics card.** In virtual machines, in some remote sessions and on computers without a graphics driver, a video often opens about half a second sooner.
- **Finished work no longer gets lost on Windows.** In rare cases, a video in the subtitle queue couldn't be read or "Preparing audio…" never ended, although the work was already done.
- **Loops and jumps at the end of a file.** Play always goes back to a loop's start when only its start is set, and jumping back just as a file ends no longer leaves it paused.
- **Jumps and track changes.** Changing the sound or subtitles right before or after a jump no longer shows a picture from another place for a moment.
- **Subtitles next to open panels.** When you open the sync panel, the clip editor or Episodes, text subtitles shrink only as much as the picture does.
- **Play/Pause key.** If you press it to continue your last video while History is still reading its folder, the video starts as soon as the folder has been read.

**Known problem:** on the graphics card, the same subtitle line can repeat many times in scenes without dialogue. Turning on **Extra pass for missed dialogue** under **Settings → Subtitles → Offline models** should remove most of these lines. [More about it](https://github.com/406labs/player/issues/550)

**Plus 1 other fix.** [See every change](https://github.com/406labs/player/compare/v1.14.0-beta.2...v1.14.0-beta.3)

## 1.14.0-beta.2 (2026-12-31)

The faster subtitles from beta.1 still need a try on real Windows and Linux PCs. New since beta.1:

- **Find a line of dialogue.** Type a few words you remember into the search in the episode list or in History. Player shows the episode and the time, opens it right there and can take you back to where you were.
- **Several languages in one video.** Player now writes subtitles in the language people speak in each part of a video, and the track says which ones are in it, for example **English and Spanish · Transcribed**. A video with other languages takes longer, even if they're only in songs. To keep the old speed, choose the language under **Spoken language**.
- **Next video.** It now plays right away, even when the drive of the last one has stopped answering.
- **Paused means paused.** Paused songs and videos stay at their end until you press play, and a video you moved to its end no longer starts over when you do. A video also stays paused when you jump right after stepping through single frames.
- **Quit from anywhere.** On Windows and Linux, Ctrl+Q now quits Player even while Settings, a question or a menu is open.
- **Even out loudness.** If measuring a video fails, Player tries again, so the video no longer keeps its uneven volume.
- **History buttons.** **Locate Folder…** and **Remove from History** now look the same everywhere.

[See every change](https://github.com/406labs/player/compare/v1.14.0-beta.1...v1.14.0-beta.2)

## 1.14.0-beta.1 (2026-12-31)

This beta is mainly for trying the faster subtitles on real Windows and Linux PCs.

- **Faster subtitles on Windows and Linux.** Creating and translating subtitles now uses the fastest code your Intel or AMD processor can run. Older processors still work.
- **Keep creating subtitles.** When you leave a video while Player is creating its subtitles, it asks whether to keep going and shows the progress.
- **No more freezes with slow drives.** When a drive stops answering, you can keep using Player, open something else or quit. If a file takes more than a second to open, Player shows its name.
- **More exact Skip buttons.** Skip Outro goes to the end of the last card, or to the end of the file when the credits do. Skip Intro and Skip Break find the right frame in more episodes. Episodes Player already knows get the better times too.
- **Copies and dubs.** The Skip buttons no longer mistake a copy or a dub for another episode.
- **Unfinished downloads.** Jumping to a part that's missing no longer marks the file as watched.
- **Continuing a video.** It no longer shows a picture from the beginning first.

[See every change](https://github.com/406labs/player/compare/v1.13.0...v1.14.0-beta.1)

## 1.13.0 (2026-12-29)

- **Play/Pause key.** Continue your last video with the Play/Pause key while Player shows History. On a Mac, the key also works after you quit Player. Turn it on in **Settings → Video → Continue the last video with the Play/Pause key**.
- **Saved places.** Videos no longer open paused at their end instead of where you stopped.
- **Subtitles on network drives.** After you change the subtitle track, lines no longer go missing in parts you've already watched.
- **Unfinished downloads.** A file that ends too early keeps your place. It no longer counts as watched or starts the next episode.
- **Earlier Skip Intro.** The button no longer appears up to half a minute late when an opening varies between episodes.
- **More exact outros.** Skip buttons follow the picture further where the sound alone misses the edge.
- **Clicks on the timeline.** The time no longer stands still for three seconds in videos with very few pictures per second.
- **Slow drives.** A file that takes long to read no longer keeps the next one from getting its even loudness or its picture in the media controls.

**Plus 3 other fixes.** [See every change](https://github.com/406labs/player/compare/v1.12.0...v1.13.0)

## 1.12.0 (2026-12-28)

- **Skip every segment.** Player now also finds the short breaks some shows have in the middle, and episodes with several intros or outros. Each one has its own mark on the timeline and its own button. Choose what Player skips on its own in **Settings → Video → Skippable segments**.
- **Exact skips.** Where the picture has a clear cut, the button appears with the first frame of a segment and the skip ends right after the last.
- **Subtitles for a whole season.** Choose **File → Create Subtitles → For Files…** and select the episodes. Player works through them one at a time while you watch. [How it works](https://github.com/406labs/player/blob/main/src/desktop/README.md#several-videos-at-once)
- **Language detection.** Player can find out which language a subtitle track is in, even if its label is missing or wrong. It needs a 2.5 MB download in **Settings → Subtitles → Offline models**.
- **Clearer subtitle form.** **Create subtitles** says what each choice is for, and tells you when the video already has the subtitles you want.
- **Tidier Settings.** The **General** options are now in the **Video**, **Audio** and **Subtitles** tabs. Player can remember your audio track and your subtitles separately.
- **More outros found.** Player recognizes outros it used to miss, and no longer trusts chapter names, which can be on the wrong scene.
- **Cleaner sound.** Turning up the volume no longer distorts Bass boost, and playing on after a seek no longer lets out a moment of the old sound.
- **Damaged audio tracks.** A song with a damaged audio track keeps playing with one that works.
- **No leftovers.** If Player crashes during a job, the next start deletes its temporary files, including unfinished model downloads.
- **Readable notices.** Short messages stay on screen long enough to read.
- **One way to close.** Dialogs now close with an X in the top right corner.

**Plus 7 other fixes.** [See every change](https://github.com/406labs/player/compare/v1.11.0...v1.12.0)

## 1.11.0 (2026-12-27)

- **SubDL subtitles.** Find subtitles online with SubDL and your own [free API key](https://subdl.com/panel/api). It replaces OpenSubtitles. Subtitles you already downloaded keep working, but Player deletes your saved OpenSubtitles key and sign-in.
- **Even loudness.** Play every video at a similar level. Turn it on in **Settings → Playback → Audio**.
- **Less memory.** Idle Player uses less than half the memory it did, in a test with 30 series in History.
- **New empty History.** Drop your first file into the slot, or make Player your default for video and audio.
- **Smoother seeking.** Seeking, pausing and opening files no longer freeze the window for a moment.
- **Cleaner sound.** No more clicks when you switch equalizer presets, brief dropouts on a Mac, or distorted surround on stereo speakers.
- **Better sync.** Created subtitles, the sync waveform and Skip Intro stay in time when the sound starts late or has gaps.
- **Skip Intro starts fresh.** Player deletes its saved intro and outro data, because some times were wrong, and learns them again as you watch.
- **More reliable clips.** Exports no longer get stuck near the end of a file or after silence.
- **Mac menu shortcuts.** The menus now show their keyboard shortcuts.
- **Hidden pointer.** The pointer disappears after three seconds over the picture, also in a window.
- **Fewer crashes.** Changing the subtitle track with the sync panel open and loading thumbnails no longer crash Player.

**Plus more than 20 other fixes.** [See every change](https://github.com/406labs/player/compare/v1.10.0...v1.11.0)

## 1.10.0 (2026-12-25)

- **Create subtitles.** Get subtitles in the language you want, even if the video has none. Right-click a video and choose **Subtitles → Create subtitles…**. After the models download, it all works offline. [How it works](https://github.com/406labs/player/blob/main/src/desktop/README.md#create-subtitles-on-your-computer)
- **Loop a passage.** Press **L** to mark the start, **L** again to mark the end and loop, and **L** once more to stop.
- **Quicker settings.** Click outside Settings to close it. **Preferred language** is now in **Settings → Subtitles** and covers new videos, created subtitles and online searches.
- **Chinese subtitles.** They no longer appear as empty boxes on macOS or on Linux without Chinese fonts.
- **Full screen on Windows and Linux.** Going back to History now leaves full screen, so the window controls and menu bar return.
- **Update reminders.** History announces an available update each time Player opens.
- **Your profile moves.** The first launch moves your settings, History and progress to a folder named `406labs/Player`. Earlier versions start empty after that, so back up your profile first if you might go back.

[See every change](https://github.com/406labs/player/compare/v1.9.0...v1.10.0)

## 1.9.0 (2026-12-22)

- **Sleep timer.** Stop after 15 to 90 minutes, after up to three episodes or at the end of the folder. Player fades out the sound and saves your place. Find it under **Playback → Sleep Timer**.
- **Export clips while you watch.** Right-click and choose **Export clip** to save the current line, the last 10, 20 or 60 seconds, or the part between two bookmarks.
- **Disconnected drives.** History keeps your progress and thumbnails, and tells you which drive to reconnect. If you moved the folder, choose **Locate Folder…**.

[See every change](https://github.com/406labs/player/compare/v1.8.0...v1.9.0)

## 1.8.0 (2026-12-22)

- **Screenshots with subtitles.** Press **Shift+C** to save the frame with its subtitles, or **C** for a clean one.
- **Visible update checks.** History shows a small spinner while Player checks for updates. During playback, the window title shows it instead.
- **Picture in picture.** You can move and resize it while Player asks whether to load the next video.

[See every change](https://github.com/406labs/player/compare/v1.7.0...v1.8.0)

## 1.7.0 (2026-12-22)

- **Equalizer for video.** Right-click a video and open **Equalizer** to pick a preset or set five bands yourself.
- **Night mode.** Lifts quiet dialogue and softens loud action scenes.
- **Screenshots.** Press **C** to save the current frame as a PNG. Choose the folder in **Settings → Video → Screenshots**.
- **Menu bar on Windows and Linux.** Press **Alt** to hide or show it, or **F10** to open the File menu.
- **Update card.** History keeps new versions in view. Choose **Review** to see what’s new before you download.
- **Finder comments.** Saving progress on macOS keeps your blank lines and your own notes.

[See every change](https://github.com/406labs/player/compare/v1.6.0...v1.7.0)

## 1.6.0 (2026-12-21)

- **Playback speed.** Right-click and choose **Playback speed**. Player keeps it across files until you reset it or quit.
- **Speed shortcuts.** Hold **Option** on macOS or **Alt** on Windows and Linux with **↑ / ↓** or the scroll wheel. Add **Shift** for **0.1×** steps.
- **Progress in Dolphin.** On KDE Plasma, Player can tag the last file you played and save how much you’ve watched. Turn it on in **Settings → File manager**.
- **Subtitles after ad breaks.** **Fix Subtitles** leaves lines in place when they still match the speech.

[See every change](https://github.com/406labs/player/compare/v1.5.1...v1.6.0)

## 1.5.1 (2026-12-21)

- **Fewer false alarms.** **Fix Subtitles** no longer appears for subtitles that are in sync but show up a moment before each line.
- **Hourly update checks.** Player checks at launch and every hour while open, in place of once a day.

[See every change](https://github.com/406labs/player/compare/v1.5.0...v1.5.1)

## 1.5.0 (2026-12-21)

- **Fix Subtitles.** When subtitles are off or drift, one click lines them up with the speech. **Undo Fix** brings the old timing back.
- **Fix drift by hand.** In the sync panel, **Fix drift…** lets you pin a line that’s in sync and line up a second one.
- **Sync panel keys.** The arrow keys seek. **[ / ]** move the subtitles and **Shift+[ / Shift+]** move the audio.
- **Crossfade.** Blend each track into the next for up to 12 seconds. Turn it on in **Settings → Playback → Audio**.
- **Better Skip Intro.** It finds intros and outros in episodes that play slightly faster or slower than the rest of the season.
- **Scroll for volume.** Scroll over the picture to change it.
- **Picture in picture.** It shows the buttons you’ve turned on and opens the right-click menu. On macOS, **Option+Command+P** leaves it.
- **Keyboard and Finder fixes.** Space and the arrow keys keep working after a file opens, and Finder comments keep your own lines.

[See every change](https://github.com/406labs/player/compare/v1.4.0...v1.5.0)

## 1.4.0 (2026-12-19)

- **Sync audio and subtitles.** Press **Ctrl+S** (**Command+S** on macOS) to see both on one timeline and drag them into place.
- **Aspect ratio.** Press **R** to fix a stretched video. Player can remember it for each one.
- **Custom equalizer.** Set five bands for music, from bass to treble.
- **Window position.** Player reopens where you left it. On Wayland, the desktop chooses the position.
- **Settings in the window.** Settings opens over the player and stays with you in full screen.
- **Undo in History.** Removed something by mistake? Choose **Undo** within five seconds.
- **Faster History.** Player starts faster with many folders, and posters load sooner for shows that share a name. You may need to choose a show again once.
- **Finder comments.** A slow save no longer interrupts the video with an error.
- **Older Linux systems.** The x64 AppImage now runs on Ubuntu 22.04 and others with glibc 2.35 or newer. ARM64 still needs 2.39.

[See every change](https://github.com/406labs/player/compare/v1.3.0...v1.4.0)

## 1.3.1-beta.4 (2026-12-18)

- **One sync timeline.** Audio and subtitles now share it. Press **Ctrl+S** (**Command+S** on macOS), and hold **Shift** as you start dragging to move both.
- **Custom equalizer.** Set five bands between −12 and +12 dB.
- **Aspect ratio.** Press **R** to fix a stretched video. Player can remember it for each one.
- **Undo in History.** Bring back a removed card or file within five seconds.
- **TVmaze choices.** Choosing a show for a video without an episode number affects only that video. You may need to choose some shows again.
- **Older Linux systems.** The x64 AppImage runs with glibc 2.35 or newer. ARM64 still needs 2.39.

[See every change](https://github.com/406labs/player/compare/v1.3.1-beta.3...v1.3.1-beta.4)

## 1.3.1-beta.3 (2026-12-17)

- **Settings in the window.** Settings opens over the player, also in full screen, and keeps unsaved changes when it moves.
- **Faster posters.** Shows that share a name load their poster and episode details right away.

[See every change](https://github.com/406labs/player/compare/v1.3.1-beta.2...v1.3.1-beta.3)

## 1.3.1-beta.2 (2026-12-17)

- **Audio Sync.** Fix early or late sound by eye: drag the waveform to the moment you can hear. Press **Ctrl+Shift+S** (**Command+Shift+S** on macOS).
- **Finder comments.** A busy Finder no longer puts an error over the video.

[See every change](https://github.com/406labs/player/compare/v1.3.1-beta.1...v1.3.1-beta.2)

## 1.3.1-beta.1 (2026-12-17)

- **Faster History.** Player opens faster with videos from many folders, and you can resume one while slower folders are still loading.

[See every change](https://github.com/406labs/player/compare/v1.3.0...v1.3.1-beta.1)

## 1.3.0 (2026-12-16)

- **Mini player.** Keep the cover and controls in a small floating window. Choose **View → Mini Player**, and press **Escape** to go back.
- **Equalizer for music.** Right-click the visualizer to try **Bass boost** or **Vocal clarity**.
- **Visualizer colors.** Match them to the album artwork or your theme, and choose how much the visualizer moves.
- **AppImage for Linux.** For x64 and ARM64 with glibc 2.39 or newer. It updates from within Player.
- **What’s New.** Read past release notes under **Help → What’s New in Player**.

[See every change](https://github.com/406labs/player/compare/v1.2.0...v1.3.0)

## 1.2.0 (2026-12-16)

- **Visualizers.** Choose Horizon, Mixtape, Orbit or Jellyfish in **Settings → Playback → Audio**.
- **Music in History.** Filter by **Audio**, search by title or artist, and browse covers and waveforms.
- **Separate autoplay.** Let music play on while videos still ask first.
- **Default app.** Make Player the default for audio, video or both.
- **Waveform previews.** Windows Explorer and Ubuntu Files show one when a track has no cover. Your files and tags stay untouched.
- **Linux and Mac touches.** Player follows the system color scheme on Linux, and the Mac disk image shows where to drag Player.

[See every change](https://github.com/406labs/player/compare/v1.1.0...v1.2.0)

## 1.1.0 (2026-12-15)

- **Windows installer.** The MSI needs no administrator, and the portable ZIP is still available. ([#64](https://github.com/406labs/player/issues/64), [#65](https://github.com/406labs/player/issues/65))
- **Open with on Windows.** Player appears there for video and audio files. ([#52](https://github.com/406labs/player/issues/52))
- **Windows media controls.** They show Player’s name, icon and artwork. ([#50](https://github.com/406labs/player/issues/50), [#63](https://github.com/406labs/player/issues/63))
- **One window.** On Windows and Linux, opening another file uses the Player window that’s already open. ([#49](https://github.com/406labs/player/issues/49))
- **Media keys on macOS.** Pressing one, such as F8, no longer crashes Player. ([#58](https://github.com/406labs/player/issues/58))
- **Clearer errors.** When a file can’t be played, Player names it and explains the likely cause.

[See every change](https://github.com/406labs/player/compare/v1.0.1...v1.1.0)

## 1.0.1 (2026-12-14)

- **Mono icon.** Windows and Linux now show Player’s own icon, and it’s the default on macOS. ([#51](https://github.com/406labs/player/issues/51))
- **Icon to match your theme.** On macOS, turn it on in **Settings → Appearance**.
- **More outros.** Player recognizes more of them when a short scene follows, and skipping the credits leaves that scene intact.
- **Known issue on macOS.** The F8 media key can [crash Player](https://github.com/406labs/player/issues/58). Use **Space** or the pause button instead. Fixed in 1.1.0.

[See every change](https://github.com/406labs/player/compare/v1.0.0...v1.0.1)

## 1.0.0 (2026-12-14)

- **One Player everywhere.** The same app and mpv playback engine on macOS, Windows and Linux.
- **Resume by folder.** Pick up a series where you stopped.
- **Skip Intro.** Jump past detected intros and outros.
- **Subtitle sync.** Line up subtitles with the audio waveform.
- **Fixed since RC1.** An occasional crash while resizing with software rendering.
