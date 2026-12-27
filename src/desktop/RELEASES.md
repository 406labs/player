# Player releases

Player shows these notes in **Settings → Updates → What’s New** and **Help → What’s New in Player**. The release workflow also puts the matching section at the top of each GitHub release.

Give each version a `## X.Y.Z (YYYY-MM-DD)` heading, newest first, with the planned release date. Inside it, use `###` headings, paragraphs and single-level `-` lists with bold, code and links. Leave downloads and install steps to the GitHub release. Player also reads that page to preview an available update, skipping sections whose heading starts with Install, Upgrading or Download.

## 1.11.0 (2026-12-27)

### Find subtitles with SubDL

**Find subtitles online…** now searches SubDL instead of OpenSubtitles. You need a free SubDL account and your own API key, which you add in **Settings → SubDL**. A free key allows 50 downloads a day, and Player shows how many you have left.

Player searches by the video’s file name first and marks the results SubDL is confident about with **Release match**. For an episode, it lists only that episode, including the right file from a season pack.

Subtitles you already downloaded keep working. Player deletes your saved OpenSubtitles key and sign-in from this computer, so you’d have to enter them again if you go back to 1.10.0.

### Even out loudness between videos

Episodes from different releases can be much louder or quieter than each other. Turn on **Even out loudness between videos** in **Settings → Playback → Audio** to play each one at a similar level. Quiet and loud scenes keep their difference, and music isn’t changed. It’s off by default.

### Less memory while idle

Player loads pages, menus and History cards when you need them, and frees video memory after you go back to History. In a test with 30 series in History, it used less than half the memory while idle. Series posters stay as sharp as before and take far less memory.

### A better start

- When History is empty, a new screen shows where to drop your first file and has a large **Open file** button. It can also make Player your default for video and audio.
- The Mac menus show their keyboard shortcuts.
- The pointer hides when it rests over the picture for three seconds, also in a window.

### Playback and sound

- Seeking, pausing and opening a file no longer freeze the window for a moment.
- Switching equalizer presets or Night mode no longer clicks.
- On a Mac, the sound no longer drops out briefly when Player makes previews, exports a clip, creates subtitles or saves Finder comments.
- Sound comes back when you reconnect the headphones or display it was playing on.
- Sound no longer goes missing after a short A–B loop, or blips when you play after stepping back a frame.
- Loud surround sound no longer distorts on stereo speakers and headphones.
- When Player can’t decode an audio track, it keeps the one that was playing.
- The crossfade and the sleep timer’s fade wait for the real end of MP3 and AAC files that don’t store their length, and those files resume where you stopped.
- The audio visualizer stays in time after a gap in a recording.

### Subtitles, intros and clips

- **Create subtitles** works with damaged audio, and with recordings where one stereo channel is inverted.
- Created subtitles and the sync waveform stay in time when the sound starts late, has a gap or changes between 5.1 and stereo.
- The sync waveform appears while a slow drive is still being read, and shows parts without sound as silence.
- **Skip Intro** and **Skip Outro** work when an episode’s audio has a different language tag from the rest of the season, and stay in time when the sound starts late.
- Clips no longer hang while exporting near the end of a file, after silence or across a gap in the sound.
- Clips from TS, M2TS and MPG files start with their picture.

### Crashes and freezes

- Player no longer crashes when you change the subtitle track with the sync panel open, or while thumbnails load.
- On Linux, Player no longer freezes when it can’t reach PipeWire.

## 1.10.0 (2026-12-25)

### Create subtitles on your computer

Right-click a video and choose **Subtitles → Create subtitles…** to get subtitles in the language you want, even if the video has none. Pick the language under **Subtitles in** and what to make them from under **Made from**. Player transcribes the audio, translates a text subtitle track, or transcribes and then translates. Click **Create** and keep watching. The new track appears next to the ones you had.

When Whisper runs a question and its reply together, Player separates them, so each speaker gets their own caption or a line that starts with a dash.

The first time, Player lists the models it needs and their size, and asks before downloading them. After that, everything works offline and your audio and subtitles stay on your computer. **Settings → Subtitles → Offline models** shows how much space they use, and **Manage models…** deletes the ones you don’t need. Speed depends on your computer, and transcribing then translating takes longest.

### Loop a passage

Press **L** to mark where a passage starts, **L** again to mark its end and start looping, and **L** once more to stop. The timeline highlights the passage, and you can drag either end to adjust it. Seeking outside the passage clears the loop. The same commands are in the **Playback** menu and the right-click menu.

### Settings

- Click outside Settings to close it. It stays open while a theme, a typed API key or a subtitle font hasn’t been applied yet.
- The **Crossfade** slider snaps to whole seconds.
- **Preferred language** is now in **Settings → Subtitles** and sets the default for new videos, created subtitles and OpenSubtitles searches.

### Your profile moves to a new folder

The first time 1.10.0 opens, it moves your settings, History, saved progress, downloaded subtitles and OpenSubtitles sign-in to a folder named `406labs/Player`, and updates the saved paths that point into it. Nothing stays in the old folder, so going back to 1.9.0 or earlier starts with an empty profile. Back up your profile before you update if you might go back.

### Fixes

- Chinese subtitles no longer appear as empty boxes on macOS or on Linux systems without Chinese fonts.
- On Windows and Linux, going back to History from a full-screen video now leaves full screen, so the window controls and menu bar return.
- History announces an available update each time Player opens, not only the first time it finds the version.
- The prompt to load the next video keeps its wording while it closes.

## 1.9.0 (2026-12-22)

### Sleep timer

Choose **Playback → Sleep Timer** to stop after 15, 30, 45, 60 or 90 minutes, after one to three episodes, or at the end of the folder. In the last minute, you can extend the timer or cancel it.

When time runs out, Player fades out the sound, saves your progress and returns to **History**. If you’ve already paused, it goes straight to History.

### Export a clip while you watch

Right-click and choose **Export clip** to save the current subtitle line, the last 10, 20 or 60 seconds, or the part between two bookmarks. Pick a format and playback continues while Player saves the clip. Choose **Custom…** to adjust the start and end before exporting.

### History remembers disconnected drives

When you unplug a drive, History keeps the thumbnail and your progress and tells you which drive to reconnect. You can resume when it comes back, even if its drive letter changes. If you moved or renamed the folder, choose **Locate Folder…** to point Player to its new location.

## 1.8.0 (2026-12-22)

### Screenshots with subtitles

Press **Shift+C** to save the current frame with the subtitles on screen, styled as you see them. **C** still saves a clean frame. Both go to the folder set in **Settings → Video → Screenshots**.

### Update checks you can see

While Player checks for updates, History shows a small spinner and **Checking for updates…** in its toolbar. During playback the status appears in the window title instead, so it stays off the video.

### Picture in picture

- You can move and resize picture in picture while Player asks whether to load the next video.

## 1.7.0 (2026-12-22)

### Equalizer for video

Right-click a video and open **Equalizer** to see what each preset does or adjust the five bands under **Custom**. Player keeps your settings as you switch between videos and music.

In **Settings → Playback → Audio**, hover over a preset or use the left and right arrow keys to read its description without changing the sound. Click or press **Enter** to apply it.

Try **Night mode** when dialogue is hard to hear but action scenes are too loud. It combines **Vocal clarity** with gentle compression. Choose any other preset to turn compression off.

### Save a screenshot

Press **C** while a video is playing or paused to save the current frame as a PNG without subtitles or controls. Choose where to save screenshots in **Settings → Video → Screenshots**.

### Menu bar on Windows and Linux

The menus now appear at the top of the window. Press **Alt** to hide or show the bar. Player remembers your choice. **F10** opens the File menu even when the bar is hidden.

### Updates and watch progress

- History announces a new version once, then keeps an update card visible. Choose **Review** to see what’s new before downloading.
- On macOS, saving watch progress now preserves blank lines and notes that start with `last-seen:` in Finder comments.

## 1.6.0 (2026-12-21)

### Playback speed

Right-click and choose **Playback speed** to speed up or slow down a video or song. Player keeps that speed across files until you reset it or quit.

- Hold **Option** on macOS or **Alt** on Windows and Linux and use **↑ / ↓** or scroll over the picture for **1×** steps.
- Add **Shift** for **0.1×** steps, for example to slow down from 2× to 1.9×.
- Press **Option+Delete (⌫)** on macOS or **Alt+Backspace** on Windows and Linux to return to 1×.

### Watch progress in Dolphin

On KDE Plasma, Player can tag the last file you played in each folder with `last-seen` and save the percentage watched in each file’s comment. Dolphin shows both in its **Information** panel. Turn on either option in **Settings → File manager**. Both are off by default.

### Subtitles after ad breaks

After an ad break in a TV recording, subtitles may appear slightly further ahead of the dialogue. **Fix Subtitles** now leaves those lines in place when they still match the speech.

## 1.5.1 (2026-12-21)

### Subtitles

- **Fix Subtitles** no longer appears for subtitles that are already in sync but show up a moment before each line is spoken. Subtitles that really are early or late are still fixed, and keep their lead-in.

### Updates

- Player checks for updates at launch and every hour while open, in place of once a day, so a new release appears in History soon after it's published.

## 1.5.0 (2026-12-21)

### Fix subtitles that drift

Subtitles made for a release that runs a little faster or slower slip further out of sync as the video plays. When a video opens with subtitles you haven't adjusted, Player now listens to its audio, and if the subtitles drift or are off, **Fix Subtitles** appears where **Skip Intro** does. One click corrects the speed and lines each line up with speech, including where a broadcast was edited differently around recaps and ad breaks. **Undo Fix** restores the old timing, and ✕ stops the offer for that video. Turn the offer off, or have fixes applied without asking, in **Settings → Subtitles → Subtitle timing**.

In the sync panel (**Ctrl+S**, **Command+S** on macOS), **Fix drift…** runs the same detection, or lets you pin a line that's in sync and line up a second one by hand.

### Sync panel

- The arrow keys seek in the sync panel, as they do everywhere else. **[ / ]** move the subtitles and **Shift+[ / Shift+]** move the audio by 0.1 seconds. **Ctrl+Left/Right** (**Command** on macOS) shifts the selected line and every line after it.
- The right-click menu has one **Subtitle and audio sync…** command in place of two.

### Skip Intro

- Intros and outros are found in episodes that play slightly faster or slower than the rest of the season, as some TV recordings do.

### Music

- **Crossfade** in **Settings → Playback → Audio** blends the end of each track into the start of the next, for up to 12 seconds. It works with **Always load next** and is off by default.

### Controls

- Scroll over the picture to change the volume.
- Space and the arrow keys keep working after a file opens, including on GNOME Wayland.
- Picture in picture shows the buttons you've turned on in **Settings → Controller** as room allows, follows the progress height setting and opens the right-click menu. On macOS, **Option+Command+P** leaves it again.

### macOS

- Saving progress to a Finder comment no longer removes your own lines that look like progress, such as `50%`.

## 1.4.0 (2026-12-19)

### Sync audio and subtitles

Press **Ctrl+S** (**Command+S** on macOS) to see the audio waveform and subtitle lines on one timeline. Pause at a clear moment, like a door closing, and drag the sound into place. Click either offset to switch tracks, or hold **Shift** as you start dragging to move both together. Player remembers the timing for each file and track.

### Picture and sound

- If a video looks stretched, press **R** to cycle through aspect ratios or choose one under **View → Aspect Ratio**. Turn on **Remember aspect ratio for each video** in **Settings → Video** to keep the correction.
- Right-click the music visualizer and choose **Equalizer → Custom…** to adjust five bands from bass to treble. You can try a preset and return to **Custom** without losing your adjustments.

### Windows and settings

- Player reopens at the last normal window size and position, even if you quit in fullscreen, maximized, picture in picture or the mini player. On Wayland, the desktop chooses the position.
- Settings opens inside the main window and stays with you in fullscreen. In picture in picture and the mini player, Settings opens separately. Switching back keeps your edits.

### History

- Player starts faster when History contains many folders.
- Removed a card or file by mistake? Choose **Undo** within five seconds to restore it with its progress and bookmarks.
- TVmaze posters and episode details load sooner for shows that share a name. Choosing a show for a video without an episode number now affects only that video. You may need to repeat an earlier choice once.

### macOS and Linux

- A slow Finder comment save no longer interrupts the video with an error. You can check the save status in **Settings → Finder**.
- The x64 AppImage now runs on Ubuntu 22.04 and other distributions with glibc 2.35 or newer. The ARM64 AppImage still requires glibc 2.39 or newer.

## 1.3.1-beta.4 (2026-12-18)

### Sync audio and subtitles together

**Audio Sync** and **Visual Subtitle Sync** now open one timeline that shows the waveform and subtitle blocks together. Press **Ctrl+S** (**Command+S** on macOS) to open or close it, in place of the earlier audio shortcut. Click either offset to switch tracks without losing the picture, zoom or scroll position. Hold **Shift** as you start dragging either track to move both by the same amount, and a single Undo restores both.

### Equalizer

Choose **Custom** in **Settings → Playback → Audio → Equalizer** to tune five bands, from bass to treble, between −12 and +12 dB. Changes apply to the playing track right away, and Custom keeps its levels while you try a preset. **Equalizer → Custom…** in the visualizer’s context menu opens the same bands over the player.

### Aspect ratio

If a video looks stretched or squashed, choose a ratio from **View → Aspect Ratio** or the video’s context menu, or press **R** to cycle through them. **Default** uses the file’s own ratio. Turn on **Settings → Video → Remember aspect ratio for each video** to keep a correction when you reopen a video.

### History

- After removing a History card or a single file, choose **Undo** within five seconds to bring it back with its progress and bookmarks.
- Choosing a TVmaze show for a video without an episode number no longer changes the poster and details of other videos in the same folder. A show you chose that way before may need to be chosen again.

### Linux

The x64 AppImage now runs on distributions with glibc 2.35 or newer, including Ubuntu 22.04, Debian 12 and Fedora 36. The ARM64 AppImage still needs glibc 2.39 or newer.

## 1.3.1-beta.3 (2026-12-17)

### Settings

Settings now opens over the player instead of in a separate window, so it stays in the same space when the player is full screen on macOS. In small windows it fills the player. From picture in picture or the Mini Player, Settings opens in its own window and moves into the player if you then go full screen. Unsaved changes, such as a theme you are editing or credentials you are typing, stay in place when Settings moves. Keyboard shortcuts go to whichever window has focus.

### History

History cards for shows that share a name with other TVmaze shows load their poster and episode details right away. Player remembers which shows lack the episode you are watching and checks again after a day.

## 1.3.1-beta.2 (2026-12-17)

### Audio sync

Fix early or late sound by eye. Open **Audio Sync** from the audio menu, the View menu or with **Ctrl+Shift+S** (**Command+Shift+S** on macOS) to see the track's waveform below the video. Pause on a moment you can hear, then drag its sound to the position line. Player saves the offset for that file and track and leaves subtitle timing unchanged.

### Finder comments on macOS

A busy Finder no longer puts an error over the video when Player saves watch progress in comments. Player waits longer for Finder, and shows a failed save in **Settings → Finder** until the next one succeeds.

## 1.3.1-beta.1 (2026-12-17)

Player opens faster when History contains videos from many folders. As Player checks those folders, it updates the list in batches so you can resume a video while slower folders are still loading.

## 1.3.0 (2026-12-16)

### Listening to music

- Choose **View → Mini Player** to keep the cover, track details and playback controls in a small floating window. It stays open between tracks. Press **Escape** to return to the full window without losing your place.
- Right-click the visualizer and choose **Equalizer** to try **Bass boost** or **Vocal clarity**. Select **Flat** to turn off the effect. Player remembers your choice for audio files and leaves video playback unchanged.
- In **Settings → Playback → Audio**, match the visualizer colors to the album artwork or app theme, or keep the original palette. Choose **Gentle**, **Normal** or **Intense** to change how much the visualizer moves with the music.

### Linux

Player now comes as an AppImage for x64 and ARM64 distributions with glibc 2.39 or newer, including Ubuntu 24.04, Debian 13 and Fedora 40. You can add Player to your app menu and update the AppImage from within Player.

### Release notes

Open **Help → What’s New in Player** to read past release notes. **Settings → Updates** also shows what’s changing before you install an available update.

## 1.2.0 (2026-12-16)

Player 1.2.0 adds a dedicated audio view in History, four visualizers and separate autoplay settings for music and video.

### Listening and playback

- Choose Horizon, Mixtape, Orbit or Jellyfish in **Settings → Playback → Audio**.
- Filter History by **All**, **Videos** or **Audio**. Search by title or artist and expand **See Files** to browse covers and waveforms. Tracks and videos in the same folder get separate groups.
- Let music play continuously while videos still ask before advancing. Autoplay skips other media types in the folder. Both settings start with your previous choice.
- Choose Player as the default for audio and video independently. Installing the update keeps your existing defaults.

### File previews

Windows Explorer and Ubuntu Files can show a waveform when a track has no cover. Player reads existing artwork and leaves your files and tags untouched. On Ubuntu, if Player opens MP3s by default, launching the update lets Files retry previously failed previews. Restart Files if it still shows the old icons.

Player History shows waveforms on macOS too. Finder may still show Apple’s music-note icon for MP3s without artwork.

### Other improvements

- The macOS disk image now shows where to drag Player to install it.
- Player follows the system color scheme on Linux and ignores accessory batteries when checking power.
- Player checks OpenSubtitles API keys before replacing saved credentials.

## 1.1.0 (2026-12-15)

### Windows

- Player now has an installer. The MSI installs for your account without an administrator prompt, and adds Player to the Start menu and **Settings → Apps**. The portable ZIP is still available. ([#64](https://github.com/406labs/player/issues/64), [#65](https://github.com/406labs/player/issues/65))
- Player appears in **Open with** for video and audio files. It doesn't change your default apps. ([#52](https://github.com/406labs/player/issues/52))
- Windows media controls show Player's name, icon and artwork, and apps that support it can show the timeline and seek. ([#50](https://github.com/406labs/player/issues/50), [#63](https://github.com/406labs/player/issues/63))
- Opening Player no longer opens a terminal window.

### Windows and Linux

- Opening another file uses the Player window that's already open instead of starting a second one. On Wayland, that window now comes to the front. ([#49](https://github.com/406labs/player/issues/49))

### macOS

- Pressing a media key such as F8 no longer crashes Player. This was the known issue in 1.0.1. ([#58](https://github.com/406labs/player/issues/58))

### Everywhere

- When a file can't be played, Player names the file and explains the likely cause, such as an unfinished download.
- "Qt" is gone from the app's file and package names. ([#68](https://github.com/406labs/player/issues/68))

## 1.0.1 (2026-12-14)

- Windows and Linux now use Player’s white-on-black **Mono** icon in the launcher and while the app is running. This fixes [#51](https://github.com/406labs/player/issues/51).
- On macOS, Mono is the default. Turn on **Settings → Appearance → Match the app icon to the theme** to keep your theme colors in Finder and the Dock after quitting. This requires a writable copy of Player.
- Player can now recognize more outros followed by a short scene or logo. Skipping the credits leaves that extra footage intact.

### Known issue on macOS

Pressing the F8 media key to pause caused a [crash in 1.0.0](https://github.com/406labs/player/issues/58). The same media-key code is in 1.0.1. Use **Space** with Player focused or click the pause button to avoid that code path.

## 1.0.0 (2026-12-14)

Player 1.0 brings the same Qt Quick interface and mpv playback engine to macOS, Windows and Linux. Open a local file, resume a series by folder, skip detected intros and outros, or line up subtitles with the audio waveform.

### Changes since RC1

Player clips subtitles to the frame during software rendering to address an intermittent resize crash. Release checks now exercise upgrade and rollback from both beta.4 and RC1, plus the original Mac app.
