# Player

A small player for local video and audio, on macOS and Linux. mpv playback, with native SwiftUI controls on macOS and GTK 4 + libadwaita on Linux. The macOS app adds saved subtitle timing and Finder watch progress.

This is a working first version, built for one job: open a file and watch it. The home screen keeps a small local playback history. No library scanning, streaming UI, network browser, or plugin system. Optional OpenSubtitles integration finds subtitles for the current file.

![Player paused during an episode's opening, with the Skip Intro button and a timeline preview labeled Intro](docs/screenshots/skip-intro.webp)

## Highlights

**Skip intros and outros without setup.** Player compares audio fingerprints across nearby episodes to find the opening and ending theme. Detected segments appear as dashes on the timeline, and **Skip Intro** / **Skip Outro** appear while they play. Nothing to tag or configure. See [Episode intros and outros](#episode-intros-and-outros).

**Fix out-of-sync subtitles in place.** Pause on a spoken line, find it in the transcript and match it to the current time. Fix gradual drift with a second point. The visual timeline shows the audio waveform under the subtitle blocks, so you can drag the whole track or just the later lines into place. Corrections are saved per file and can be exported as a synced SRT or ASS. See [Subtitle timing](#subtitle-timing) and [Visual subtitle sync](#visual-subtitle-sync-poc).

![Subtitle timing sidebar and the Visual Subtitle Sync waveform drawer open together](docs/screenshots/subtitle-sync.webp)

**Pick up where you left off.** The home screen groups recent files by folder with progress and a **Continue Watching** button. During playback, the episode sidebar lists the rest of the folder with each episode's watch progress.

<table>
  <tr>
    <td><img src="docs/screenshots/history.webp" alt="Playback history with folder cards, progress and Continue Watching buttons"></td>
    <td><img src="docs/screenshots/episodes.webp" alt="Episode sidebar listing the folder's episodes beside the video"></td>
  </tr>
</table>

<sub>Screenshots use Blender Foundation open movies: <a href="https://studio.blender.org/films/tears-of-steel/">Tears of Steel</a>, <a href="https://studio.blender.org/films/big-buck-bunny/">Big Buck Bunny</a>, <a href="https://studio.blender.org/films/sintel/">Sintel</a> (CC BY 3.0) and <a href="https://studio.blender.org/films/elephants-dream/">Elephants Dream</a> (CC BY 2.5), © Blender Foundation. "Open Movie Anthology" is a demo folder cut from these films, with Big Buck Bunny's opening and credits as a shared intro and outro.</sub>

## Download

Get the latest `.dmg` from [Releases](https://github.com/406labs/player/releases/latest) and drag Player to Applications. Release builds are for Apple silicon and bundle libmpv, FFmpeg and fpcalc, so Homebrew isn't needed. Each release lists its minimum macOS version.

Player isn't notarized, so macOS blocks the first launch. Open **System Settings → Privacy & Security** and click **Open Anyway**, or run `xattr -dr com.apple.quarantine /Applications/Player.app`.

### Linux

Download `Player-<version>-Linux-x86_64.AppImage` from the same release, make it executable (`chmod +x Player-*.AppImage`), and run it. It needs an x86_64 distribution from 2024 or later, such as Ubuntu 24.04 or Fedora 40. libmpv, GTK 4 and libadwaita are bundled.

The Linux app is a first, minimal version. It plays a file with play/pause, seeking, volume and mute, audio and subtitle track choice, and fullscreen. It resumes where you left off and lists recent files by folder. Open a file with the **Open** button or **Ctrl+O**, drag it onto the window, or pass its path on the command line. Other shortcuts: **Space** plays or pauses, **←/→** seek 5 seconds, **↑/↓** change the volume, **M** mutes, **F** toggles fullscreen, **Esc** leaves fullscreen, and **Alt+←** returns to recent files. The screen stays awake while video plays.

Progress is kept in the `user.406labs.player.playback` extended attribute of each file and under `$XDG_DATA_HOME/Player` (normally `~/.local/share/Player`), separately from any macOS progress for the same file. Skip intro/outro, subtitle timing, episodes, clip export, Picture in Picture, themes and the online integrations are macOS-only for now.

Releases are built by GitHub Actions when a `v*` tag is pushed (`git tag v0.2.0 && git push origin v0.2.0`). To build the same package locally, run `./scripts/package-release.sh 0.2.0`.

## Build from source

### macOS

Requires macOS 14 or later, Xcode Command Line Tools (Swift 6+), and Homebrew.

```sh
brew install mpv pkgconf python
./scripts/build-app.sh
open dist/Player.app
```

The build downloads and verifies pinned mpv 0.42.0 source, applies Player's GPU-timing patch, and bundles the resulting libmpv inside the app. The first build also installs pinned Meson/Ninja tools into an isolated virtual environment; later builds reuse the cache in `.build/vendor/mpv`. Homebrew still supplies codec dependencies and FFmpeg for subtitle text extraction, so this is not yet a standalone, notarized distribution. See [the libmpv build notes](Support/mpv/README.md) for the patch, dependency manifest and diagnostic opt-in. Homebrew's libmpv is not modified.

The build script reuses the **Player Local Development** signing identity from the login Keychain when available; `PLAYER_SIGNING_IDENTITY` can select another certificate. Otherwise it uses ad-hoc signing and warns that updates may trigger Keychain prompts. Keep the same signing identity across rebuilds. A self-signed local certificate stabilizes the code-signing requirement, but macOS still assigns it a per-build Keychain partition. Avoiding authorization prompts across updates requires an Apple-issued development or Developer ID identity with a stable Team ID. No full Xcode installation is required.

Open a file with ⌘O, drag it into the window, or use Finder's **Open With**. MKV, MP4, MOV, AVI, WebM, and common audio formats are accepted; actual decoding support comes from the installed mpv/FFmpeg build.

The default 48-point Rail strip uses the Mineral dark theme and includes previous/next file buttons. Choose **Player → Settings…** or press **⌘,** for the Appearance, Playback, Subtitles, and Integrations tabs. Integrations groups Finder, OpenSubtitles, and TVmaze settings. Appearance has separate **Themes** and **Controller** sections. Settings can be resized; longer pages scroll on smaller displays.

**Appearance → Controller** has a live preview that stays visible while you adjust the settings. Choose **Inline** or **Timeline above**, small/regular/large controls, controller height, button spacing, and progress height (2–16 pt). Time display supports elapsed + duration, elapsed + remaining, elapsed only, or hidden. Choose which episodes pane, navigation, skip, volume, audio, subtitle, Picture in Picture, and full-screen buttons appear. Play/pause and progress stay available. Narrow windows move the timeline above the buttons and put utility controls in a **More** menu when needed. These settings apply immediately to both windowed and full-screen playback, persist across launches, and reset together with **Reset layout**.

Every theme contains light and dark palettes, each with an accent and background. **System / Light / Dark** stays available for built-in and custom themes; changing mode keeps your selected theme. Mineral uses blue, Graphite uses lavender, and Paper uses warm gold, with stronger accents in their light palettes. The running app’s Dock icon follows the active accent. Finder uses the bundled blue icon so the signed app bundle stays intact.

Select a gallery card to apply a theme immediately. **Customize…** makes a copy of a built-in; **Edit theme…** changes a saved theme. The editor previews both palettes locally, and **Save theme** applies and stores them together. **Cancel** leaves the application unchanged. Custom themes can be renamed, duplicated, or deleted. **Reset appearance** restores Mineral Dark while retaining saved themes and controller layout; **Reset layout** restores the controller settings. Existing custom skins keep their original colors and gain a generated counterpart. Pending legacy color edits are preserved as an additional custom theme. In the macOS Colors window, drag the large color swatch into an empty slot to save an individual color.

The compact Rail controls keep back/play/forward on the left, the timeline in the middle, and volume, audio, subtitles, and fullscreen on the right. Click the speaker for the volume slider and mute button; the arrow-key volume and M shortcuts also work. During playback, the filename, folder, and folder position share the native window title bar. Fullscreen hides the playback chrome.

### Linux

Requires Swift 6.2 or later ([swift.org/install/linux](https://www.swift.org/install/linux/)) and the development packages for GTK 4, libadwaita, libmpv and libepoxy. On Ubuntu 24.04 or later:

```sh
sudo apt install pkg-config libgtk-4-dev libadwaita-1-dev libmpv-dev libepoxy-dev
./scripts/build-linux.sh
.build/release/Player /path/to/video.mkv   # or the path build-linux.sh prints
./scripts/test-linux.sh
```

`./scripts/package-appimage.sh <version>` builds the AppImage. It links the Swift runtime statically and bundles GTK, libadwaita and libmpv with linuxdeploy, whose GTK plugin also needs `dpkg-dev` and `librsvg2-dev`. Build it on the oldest distribution it should run on.

## Episode sidebar

Use the sidebar button beside the playback controls or **View → Episodes** (**⌘E**) to toggle the episode list. It shows playable files in the current folder in natural filename order, highlights the current episode, and displays saved progress and watched status. Click an episode to resume it; completed episodes play again from the beginning. Clicking the current episode keeps its position.

Search by filename, use **Current episode** to return to the playing row, and refresh to pick up added or removed files. The sidebar stays open while moving between episodes and works in fullscreen. It shares the side space with Subtitle Timing; opening either sidebar closes the other. Progress loads locally in the background from playback records, including episodes no longer in recent history.

## Playback history

The home screen groups the 50 most recently opened playable files by folder, with the most recently played folder first. **Continue Watching** resumes its last-played file. Once that file is finished, the button reads **Play Next File** and opens the next media file in natural filename order. At the end of a folder, Player stays in history.

Each folder has a card showing a local video still, the show and last-played episode or filename, and its playback progress. When the file includes chapter markers, Player remembers the chapter at the saved position. **See Files** lists every playable file directly in the folder in natural filename order, including unplayed episodes and files with saved progress outside recent history. Searching shows matching history entries automatically, and **See Files** still opens the full folder. **⇧⌘H** or **View → Playback History** saves the current position, stops playback, and returns home.

History search matches displayed titles (without file extensions) and folder names using the same rules as subtitle search: all words in any order, partial words supported, with punctuation, accents, and capitalization ignored. Clear the search to restore the full list.

Click the underlined path on a card to open its folder in Finder. The card’s **trash** button removes that folder from history, even if the media has been moved to the Trash. Each file’s **…** menu lets you reveal it in Finder or remove its individual history entry. The trash button beside the History heading clears the entire recent-file list. All three history removal actions preserve media files and saved playback progress.

History is stored locally in `~/Library/Application Support/Player/History.json`. It starts with files played in this version: earlier builds did not retain a file list. Playback test fixtures use isolated history and never appear in your recent files.

## TVmaze

Everything TVmaze does is off until you turn it on under **Settings → Integrations → TVmaze**. Player sends TVmaze only the show name taken from the file or folder name, plus the season and episode when the filename has them. Data and images come from [TVmaze](https://www.tvmaze.com/).

**History cards**
- **Show series posters** shows the full series cover. Player matches the show by name and uses the season and episode to tell remakes apart. If the match is ambiguous, no poster is found, or the setting is off (the default), the card shows a local video frame. **Use high-resolution posters** downloads the original image for sharper covers.
- **Show episode titles and summaries** adds the episode's title and a two-line summary.
- **Use episode stills** shows TVmaze's picture of the episode when the card has no series poster.
- **Show season progress** shows, for example, “Season 2 · 6 of 10 watched”: finished files against aired episodes.
- **Flag missing episodes** lists aired episodes that are not in the folder. Only seasons with at least one file in the folder are checked, unaired episodes and specials are ignored, and files covering several episodes (`S01E01E02`, `S01E01-E03`) count for each.

**Series details.** **Show series details** adds an info button to each card with the network, premiere year, status, rating, genres, and summary. **Include cast** adds the main cast with photos; choosing a person opens their TVmaze page.

**Wrong show?** The **⋯** menu on a card has **Choose Show on TVmaze…**, which searches TVmaze and pins your pick for every folder with that name. **Use Automatic Match** undoes it. **Settings → Storage → Reset Show Matches…** forgets all manual picks.

**Playback.** **Use TVmaze episode order for next and previous** moves by season and number instead of file name. It handles mixed naming schemes, files covering several episodes, specials (`S00E01` is the first special by air date), and files named only by episode title when the title identifies exactly one episode. It applies to **N** and **P**, the Rail buttons, media keys, auto-advance, and **Play Next File**. The episode list loads when you open a file; until it arrives, and for files TVmaze can't identify, name order is used.

**Subtitles.** **Improve OpenSubtitles searches** searches with the series' official name and IMDb number, and with alternate titles when enabled, so localized or oddly spelled file names still find subtitles. A manually edited search title is respected: the lookup applies only when the search still names the same series.

**Matching.** **Match alternate and translated titles** also recognizes a series by its other names, such as a Spanish title, at the cost of one extra lookup for shows with no exact name match.

Series matches, data, and images are cached in `~/Library/Caches/Player/TVmaze` (matches and manual picks in `~/Library/Application Support/Player/TVmaze/Matches.json`), so cards load instantly and keep working offline. Requests are paced under TVmaze's rate limit, revalidated with ETags, shared between cards, and retried after a rate-limit response. **Settings → Storage** shows the cache size and clears it; manual show picks survive **Clear Cache**.

## Playback preferences and navigation

**Settings → Playback → Video rendering → Rendering quality** offers **Efficient** (the default), **High Quality**, and **Automatic**. Efficient uses simpler scaling to reduce processing, with a slightly softer enlarged picture. High Quality restores the previous sharper scaling. Automatic uses High Quality on AC power and Efficient on battery, switching as the power source changes—even if plugged in with charging paused or the battery already full. While media is loaded in Automatic mode, plugging or unplugging AC briefly shows the active quality in a volume-style card, including while paused. Manual choices ignore power-source changes. Changes apply immediately, including to a paused frame, and persist across launches. Restoring playback defaults selects Efficient.

Playback settings remember volume (including mute and the last unmuted level) by default. When a file finishes, Player asks whether to load and play the next naturally ordered file in its folder. Choose **Load next** or **Back to history**, and optionally check **Remember this decision** to stop being asked. **N** and **P** still navigate to the next or previous file while this prompt is open, dismissing it without changing the remembered choice. Change the choice in **Settings → Playback → When a file finishes** (Ask every time, Always load next, Return to history, or Never load next), or in the Playback menu. Asking is the default, including when upgrading from the old autoplay setting. Back to history saves the completed file’s progress and returns to playback history. Remembering that choice returns to history whenever a file finishes, including the last file in a folder. The next file restores its saved resume point; otherwise, the last file stops without a prompt or wrapping.

Video playback keeps the display awake, including in fullscreen and picture in picture. Pausing, finishing, returning to history, or quitting releases the sleep assertion. Audio-only playback allows the display to sleep normally.

Choosing an audio or subtitle track remembers its language and type for newly opened files, including subsequent episodes. This is enabled by default and applies across folders and app launches. Matching uses language rather than track number, so changed track order or codecs do not select another language. Full subtitles, forced subtitles, SDH/CC, commentary, and audio description are kept distinct when identified by track metadata or descriptive titles. **Subtitles Off** is also remembered. Each file’s saved selection takes priority; when no matching track exists, the file uses its default without changing your preference. Audio/subtitle timing stays specific to each file and track.

Under **Settings → Playback → Audio and subtitle choices**, turn off **Remember choices for new files** or use **Clear remembered choices** to return to file defaults for new files. Neither changes existing files’ saved selections. Choosing a track without a language tag clears that remembered language because it cannot be safely matched across files. No language is inferred from a track number or external subtitle filename.

Hover over the timeline to see the time and current chapter. As you move, Player shows small previews from the selected video track and marks approximate frames with ≈. Pause the pointer to see a sharp frame at that position. Cached previews appear immediately. Turning off **Show timeline thumbnails on hover** in Playback settings keeps the time and chapter visible. Audio-only files also use this compact card.

The **Playback** menu provides **Jump to Time…** (⌘J), chapters (⌥← / ⌥→), and frame stepping (`,` / `.`). Jump accepts seconds, `mm:ss`, or `hh:mm:ss`, including fractional seconds. Frame stepping pauses playback; stepping backward may be slower on files with long keyframe intervals.

### Episode intros and outros

Player compares local audio fingerprints with remembered or nearby episodes, accepting one other episode for a strong match or requiring two other episodes for weaker matches. It works outward through the season when earlier candidates have no matching opening or cannot be read, stopping once a confident match is found. Detection needs Chromaprint and FFmpeg; release builds bundle both, and source builds can install Chromaprint with `brew install chromaprint`.

Outros use the same automatic matching. Chapter markers are not used for either segment, because many releases mark an opening as a single point instead of a range. Audio matching scans the last ten minutes, limited to the episode's second half, and looks for repeated endings lasting 20–300 seconds. It only extends a match to the file's end when both files' audio fingerprints confirm that boundary.

Filenames are optional hints, not a requirement. Names such as `Suits S04E01`, `Show 1x02`, `[Group] Anime Name - 03`, and `Show S3 Episodio 56` prioritize likely matches. All nearby video files and retained fingerprints remain eligible, including unrecognized names and different title/season labels. Intro scans cover the first 15 minutes and look for repeated openings lasting 20–180 seconds. Silence, short logos, incomplete matches, and ambiguous repeated segments produce no button. Changed themes or dialogue over the opening can prevent a match.

**Skip Intro** appears during an identified opening; press **I** or click it to seek to its end. **Skip Outro** uses the same **I** shortcut, stopping at the detected end rather than jumping over a following scene. Both work in fullscreen and in PiP's hover controls. There is no episode picker or timing setup. If detection is uncertain, playback continues normally. Dismiss an incorrect result through the button's context menu or **Playback → Dismiss Intro/Outro**; the corresponding menu changes to **Restore Intro/Outro Detection** so dismissal can be undone. Intro and outro dismissals are independent. In **Settings → Playback → Intros and outros**, **Automatically skip intros** and **Automatically skip outros** can be enabled separately; both default to off. Auto-skip runs only during active playback and at most once per segment per media session, so seeking back lets you watch it. Pausing, scrubbing, or dismissing a segment prevents automatic skipping.

The playback bar draws intro and outro segments as dashes, including fullscreen and PiP. The pattern remains distinct with any accent color while preserving the usual played/unplayed fill. Dashes remain visible after you pass a segment, and timeline previews identify it as **Intro** or **Outro**. Dismissing a segment removes its markings too.

Analysis runs locally on a shared background queue, processes one file at a time, and is cancelled when you switch files or audio tracks. Each segment search has a two-minute time budget. Fingerprints, results, and dismissals are cached separately for intros and outros in `~/Library/Application Support/Player/Intros`; source videos are not modified. Changed files invalidate cached data. Markers follow the selected track's audio delay.

Player also keeps a local fingerprint library in `Intros/Library-v1`. Unmatched intros and outros retain their full search windows as numerical fingerprints, not playable audio. Once independent episodes confirm a match, Player replaces those windows with one shared fingerprint of the matching section and up to 15 seconds of context on either side. Each episode keeps its own timestamps and a reference to that shared theme; repeated copies do not duplicate the fingerprint or add confirmation votes. A standalone episode in Downloads can use these observations after earlier videos have moved or their drive is disconnected. Learning happens automatically as you open episodes.

Multiple themes can coexist within a season. A new theme stays unmarked on its first appearance. A strong match with one distinct earlier or nearby episode can establish it; weaker matches still need two references; reopening, copying, or moving one episode does not add another vote. Earlier themes remain available. The two-episode path requires a match of at least 28 seconds, very close fingerprint agreement across almost the entire segment, varied audio, surrounding context, and a single matching segment in both comparison directions. Existing boundary checks still apply. For an already confirmed theme lasting at least 40 seconds, a full-sequence fallback tolerates noisier audio only when both edges and every section agree, with no competing occurrence. This does not relax the rules for establishing a new theme. Matching requires compatible audio tracks. Copies and near-identical re-encodes are excluded as independent evidence using whole-window audio similarity; dismissing a segment removes that file's observation for it. Existing library observations are compacted automatically on the analysis queue, using the same match requirements without decoding the original videos. Unresolved windows remain available for later matches. Older raw caches without episode/track metadata are not treated as confirmed offline references.

The same Settings section shows current fingerprint storage and a configurable limit: **25, 50, 100 (default), 250, 500, or 1,000 MB**, or **Don’t save**. The budget covers the retained library and disposable analysis cache. New library records use binary property lists, replacing duplicate raw fingerprints; earlier JSON records remain readable and migrate when reused. When the limit is reached or reduced, the least recently used cache entries are removed first. Reading a usable fingerprint or detection refreshes its last-use timestamp, which survives app relaunches; storage inspection does not change eviction order. Shared fingerprints and their episode associations are evicted together. Migration preserves recency, and a new theme retains its full window until independently confirmed. Missing evidence never relaxes detection requirements. **Clear stored fingerprints** removes cached fingerprints/results while preserving explicit dismissals. With **Don’t save**, matching against nearby files still works, but fingerprints are not retained for future standalone episodes.

The **Subtitles** settings tab controls font, font size, outline, background opacity, and vertical position. Changes apply immediately. ASS/SSA retains its own styling by default; enable **Override ASS/SSA file styling** to apply these controls to styled subtitles. Image subtitles cannot be restyled.

In fullscreen and PiP, subtitles rise above the playback controls while the HUD is visible and return to their saved position when it hides. Clearance follows the control height and window size; subtitles already positioned higher stay there. ASS dialogue keeps its font and styling, while explicitly positioned signs remain under the subtitle script's control.

Both HUDs fade and slide in or out over 200 ms, with subtitle clearance moving in sync. Moving the pointer back during a fade reverses it smoothly. Reduce Motion uses immediate transitions.

Both subtitle sync panes use the same interruptible transition in windowed and fullscreen playback. They reveal at their measured size and retain their contents when closed, so reopening keeps the visual timeline's zoom and cached waveform. Opening the visual pane keeps the sidebar mounted; transcript following waits until resizing finishes instead of recentering on every animation frame.

During pane transitions, the video scales without changing its aspect ratio and continues playing into a stable backing surface. Its native resolution updates when the transition finishes, avoiding repeated video-buffer resizing during the animation.

### Visual subtitle sync (POC)

Choose **View → Visual Subtitle Sync** (⌥⌘S), or **Open visual timeline** in the existing subtitle timing panel. The bottom drawer can stay open alongside the original transcript, matching, and drift controls. In smaller windows, the original panel scrolls to keep its controls accessible.

The header names the selected audio track, and the waveform includes its audio delay. Buffered sections are decoded with FFmpeg and retained while scrolling; nearby ranges are cached and rapid requests are coalesced. Scroll to pan, or hold **Command while scrolling** to zoom continuously around the pointer. **Center on cursor**, **Show selected line**, and **Follow cursor** navigate without seeking. Drag the theme-colored cursor or waveform to scrub through the video; releasing restores the previous playing/paused state, and Escape restores the starting position. Double-click a subtitle to jump to its corrected start. The drawer opens and closes with the same 200 ms transition as the HUDs and respects Reduce Motion.

Drag a subtitle block to shift the entire track, or hold **Command before dragging** to shift that line and all lines with the same or a later original start time. Earlier lines keep their timing and duration, even if they overlap the grabbed line. The preview highlights affected blocks and labels the scope. Release to apply and save it; Escape cancels, and **Undo shift** restores the preceding correction. Existing drift correction is preserved. **Snap** aligns the grabbed line's start or end to the cursor or detected sound onsets; hold Option to bypass it. Onsets indicate sound activity, not recognized speech. With the timeline focused, Left/Right shifts timing by 0.1 seconds, or 0.01 with Shift; Command limits the nudge to the selected and later lines. Both drag modes preserve earlier section corrections, work in playback and exports, and restore when reopening the media. Original subtitle files remain untouched. Visual drift gestures are deferred in the backlog; the original panel’s two-point drift controls remain available. Track and media changes cancel outstanding drags, and missing audio still permits manual subtitle adjustment.

## Picture in picture

Click the **PiP** button beside fullscreen, choose **View → Picture in Picture**, or press **⌥⌘P**. The video moves into a resizable floating window that stays above other apps and follows Spaces. Drag any edge or corner to resize it while preserving the video's proportions; a grip in the bottom-right corner marks the resize area. Drag the middle of the video to reposition it; hover for play/pause, 10-second skips, and return controls. Subtitles, track selections, and timing use the same playback session.

The main window hides when PiP opens. Resize cursors and drag targets work even while PiP is unfocused. Click **Return to player**, close the floating window, double-click its video, or press **Esc** while PiP has keyboard focus to restore the main window. **⌥⌘P** also toggles it off. Entering PiP from fullscreen first exits fullscreen; opening an audio-only file or returning to history closes PiP and restores the main window.

PiP remembers its size, display, and position across launches. If the display or video proportions change, it adjusts to fit the available screen. Release the window near a screen corner to snap to a consistent 20-point inset; other positions remain free. Hover to reveal a compact timeline with remaining time, plus mute and volume controls. Scrubbing temporarily pauses playback and restores its previous playing/paused state on release; controls stay visible throughout the drag.

PiP controls follow the selected theme and light/dark appearance, including the control surface, play button, slider tracks and thumbs, and keyboard focus outlines. Theme changes apply while PiP is open.

The same themed tracks and circular thumbs are used throughout Player: playback timelines, volume controls, controller settings, and subtitle settings. The timeline still respects its configured progress height, and stepped settings show tick marks and retain their keyboard and accessibility increments.

## Find subtitles online

The **Default language** in OpenSubtitles settings initializes every new search. Changing the language for one search does not overwrite that preference. Once configured, the API key is shown only as saved, with **Change API key…** and **Remove** actions; changing it starts with an empty field. Signed-in accounts show their account name and **Sign out** instead of login inputs. Settings opens at a taller default size, and **Esc** closes it when focused.

Choose **Find subtitles online…** from the captions menu or **File → Find Subtitles Online…**. In **Settings → Integrations → OpenSubtitles**, add your application API key from [OpenSubtitles](https://www.opensubtitles.com/consumers) and choose a preferred language. Account login is optional and uses your account’s download allowance. Keys and login tokens are saved in macOS Keychain; passwords are never saved. When OpenSubtitles rejects a saved session, Player clears that token and offers **Sign in again**, keeping your API key and username. There is no need to sign out first. You can instead choose **Continue without account** to use the anonymous allowance. Player does not automatically renew sessions or retry downloads.

Search starts from the video filename and can also use its OpenSubtitles fingerprint. Episode searches such as `Suits S03E06` or `Suits 3x06` use separate series, season, and episode filters and exclude unrelated series from the returned results. Edit the search text to narrow down a movie or episode, or turn off **Prefer file matches** to search by title alone. The preference ranks exact file matches first and also allows title matches. Results identify file matches, releases, languages, hearing-impaired subtitles, and download counts. Choose a release and click **Download & Use**. **More results** retrieves another page. Search sends the fingerprint and/or search text to OpenSubtitles, never the video itself.

Downloads are saved as SRT under `~/Library/Application Support/Player/Subtitles/` with stable provider file IDs. Existing downloads are reused without spending another download. The API’s remaining allowance appears after downloading. Subtitles load immediately and support the existing transcript, timing correction, export, and playback restoration. Changing files or closing the search sheet cancels pending work.

Enable **Save beside media** in the download panel, or **Save downloaded subtitles beside the media file** in OpenSubtitles settings, to also save and load a copy from the media folder. This choice is remembered and defaults to off. Files use names such as `Episode 1.en.opensubtitles-42.srt`; identical copies are reused, and different existing content is preserved by adding a numeric suffix. Player keeps its local download for reuse. If the media folder cannot be written to, the panel explains the failure; turn the option off and retry to use the saved local copy without another download.

## Clip export

Choose **File → Export Clip…** (⌥⌘E) to toggle an inline trim panel below the video. It opens and closes with the same smooth transition as the subtitle panes. Playback pauses so you can see the cut while dragging the start/end handles on a thumbnail timeline. Click or drag the pictures to scrub, or drag the top of the highlighted range to move the entire selection. **Fit selection**, **Full video**, and zoom buttons make short clips easy to select in long episodes. Scroll over the timeline to pan, or hold ⌘ while scrolling to zoom around the pointer, just like visual subtitle sync. **Play selection** plays the chosen range and stops at its end; trimming suppresses automatic intro skips and next-episode playback.

Start/end fields show `mm:ss.mmm` (or `hh:mm:ss.mmm`) and still accept seconds. The **− / +** controls adjust one frame; the crosshair buttons set a boundary to the playhead. After selecting a handle, left/right arrow keys adjust it by one frame, or one second with Shift. You can also use **Playback → Mark Clip Start** (⌥[) and **Mark Clip End** (⌥]) before opening the panel. Closing the panel keeps the chosen range for the current file; opening another file clears it.

Choose **Video + audio · one file**, **Video only**, **Audio only**, or **Video and audio · separate files**. Available choices depend on the source tracks. Audio uses the track selected in Player when opening export. Video is encoded as H.264 MP4; audio as AAC, in M4A for audio-only outputs. Audio uses source timing without playback volume changes or audio timing corrections.

The **Subtitle track** section defaults to your current supported subtitle track. Choose another embedded or external text track, or **No subtitles**, without changing playback. Subtitles are always a separate **SRT** alongside the media output, even when video and audio are joined. Export applies that subtitle track’s saved offset, drift, and scoped timing shifts, keeps only lines overlapping the clip, clips lines at both boundaries, and shifts timestamps to the clip’s start. A range with no lines produces an empty SRT. SRT retains text rather than ASS styling; image-based subtitle tracks are unavailable as SRT.

Give the clip a name and choose a destination folder. Player creates a new subfolder containing the output file(s); repeated names receive a numeric suffix, leaving existing exports untouched. All outputs use the same range and only appear once every selected file is ready. Export runs locally in the background through FFmpeg. Closing the panel lets playback continue, with progress and cancellation in the status bar. **Show exported files** reveals the finished files. Cancelling, export failure, or quitting removes unfinished output. The source file is never modified.

## Subtitle timing

Select audio and subtitle tracks from the adjacent waveform and captions menus in the playback bar. Track labels show language metadata, descriptive titles or external filenames, with numbered fallbacks when metadata is missing. Open subtitle timing from the captions dropdown or with ⌘S. Add an SRT, VTT, ASS, SSA, or SUB file from the captions menu or with ⇧⌘O.

1. Pause at the moment a line is spoken.
2. Search for words from that line in any order, then select it. All entered words must match; punctuation, accents, and capitalization are ignored. Partial words work too.
3. Click **Match to [time]**.

The correction applies immediately and saves for that media file and subtitle track. Use **−0.1s** for earlier subtitles and **+0.1s** for later ones. The original subtitle file is never edited automatically.

The latest subtitle is highlighted with **Now**, using its saved offset and drift correction. It stays highlighted through gaps until the next subtitle starts; the video still uses the original cue end times to hide subtitle text. The transcript follows playback once per subtitle change. Scrolling or selecting a line pauses following; click **Follow playback** to resume. Search results stay in place while you search. Your selected sync line stays separate from the currently playing line. Subtitle text and search results are cached so playback updates do not repeatedly rebuild them.

For gradual drift, match one line near the start, then pause at another line farther into the video, select it, and click **Match second point to fix drift**. This fits a linear timing correction through both points. It cannot fix differing cuts with missing or added scenes.

**Export synced subtitles → Synced SRT** bakes the offset and drift correction into a separate file that works in other players. **Synced ASS/SSA (preserve styling)** is available for external and embedded ASS/SSA tracks: it retains script metadata, style definitions, formatting, drawings, and dialogue text while retiming events. Drift correction also scales standard karaoke and animation timing tags. Fonts attached to a media container are not embedded in the exported text file; the receiving player needs those fonts. External SRT/VTT files support UTF-8, Unicode files with a byte-order mark, and older Windows-1252/Latin-1 text. Text extraction/export works with text subtitles; image-based subtitles can still be nudged and saved, but have no searchable transcript. ASS-to-SRT export does not preserve ASS styling.

Corrections and resume positions are stored in `com.406labs.player.playback` extended metadata on the media file and in `~/Library/Application Support/Player/Playback/`. Finder moves on the same filesystem retain this state. Copies depend on the copying tool preserving extended attributes. Files saved by older versions under `com.carlos.player.playback` still resume; Player moves them to the new name on the next save. Read-only media saves locally. External subtitle locations are remembered as paths; if moved separately, reopen them in the player.

## Finder integration

In **Settings → Integrations → Finder**, independently enable or disable the last-seen tag and watch-progress comments. Both default to on. Enabling one applies it to the currently loaded file; disabling one stops future updates and leaves existing metadata in place. Player’s own resume history and subtitle timing continue to save either way.

How it works:

- Opening a playable file moves the `last-seen` tag within its folder, preserving other tags. Choose its color (blue by default, or None for an uncolored tag) in Finder integration settings; changes apply to the current file and files opened next. When moving or recoloring the tag, Player clears a matching legacy Finder label unless another tag uses that color. Standalone labels without a `last-seen` tag are left untouched.
- Watch percentage is the first line of the file's Finder comment; other comment lines remain.
- Progress saves on pause, file changes, quit, and every 15 seconds.
- Positions below 1% don't erase prior progress; the last five seconds count as complete.
- Reopening an unfinished file resumes it. Completed files restart.

macOS asks permission for Player to control Finder when it first writes a comment. If denied, in-app resume and subtitle saves continue. Use **Open Automation Settings…** under **Integrations → Finder**, enable Player’s Finder permission, then turn progress comments off and on to retry (or restart Player). Tagging does not require Finder automation.

Player's bundle identifier changed from `com.carlos.player` to `com.406labs.player`. On the first launch after updating:
- Player copies your settings from the old identifier and then removes the old copy.
- Player sets itself as the default app again for every file type that opened in the old Player. If that doesn't work, use Finder's **Get Info → Open with → Change All…**.
- macOS asks again for permission to control Finder.
- macOS may ask once for access to the **Player credentials** Keychain item; choose **Always Allow**. If you deny it, OpenSubtitles search works again after you allow access in Keychain Access or sign in again in **Settings → Integrations → OpenSubtitles**.
- Settings and default apps move only while the old Player isn't running; quit it first if both are open.

To remove the old Finder permission entry, run `tccutil reset AppleEvents com.carlos.player`.

## Keyboard

| Action | Shortcut |
| --- | --- |
| Open media | ⌘O |
| Settings | ⌘, |
| Keyboard shortcut sheet | ⌘/ |
| Jump to time | ⌘J |
| Mark clip start / end | ⌥[ / ⌥] |
| Export clip | ⌥⌘E |
| Picture in picture | ⌥⌘P |
| Previous / next chapter | ⌥← / ⌥→ |
| Skip intro or outro | I |
| Previous / next frame | , / . |
| Close window and save progress | ⌘W |
| Open subtitle file | ⇧⌘O |
| Subtitle panel | ⌘S |
| Play / pause | Space or F8 / media play-pause key |
| Seek 10 seconds | ← / → |
| Seek 5 seconds | ⇧← / ⇧→ |
| Volume | ↑ / ↓ |
| Mute | M |
| Next audio track | A |
| Next subtitle track (including Off) | S |
| Next / previous file in the folder | N / P or F9 / F7 (media next / previous) |
| Toggle full screen | ⌘F, F, or ⌃⌘F |
| Exit full screen | Esc |
| Subtitles earlier / later | [ / ] |
| Audio earlier / later (0.1 seconds) | ⇧[ / ⇧] |
| Show media in Finder | ⌘R |
| Playback history | ⇧⌘H |
| Toggle episode sidebar | ⌘E |

Hold the timeline to pause playback and drag to preview frames live. Playback stays paused while held, even when the pointer stops moving. Releasing commits the final position and resumes only if the video was playing before the drag. Double-click the video for full screen. Double-click the title bar to fill the available desktop; double-click it again to restore the previous window size. Shortcuts leave text entry alone.

Press **⌘/** or choose **Help → Keyboard Shortcuts…** for the shortcut sheet. Press **⌘/** again, **Esc**, or **Done** to dismiss it.

The native **Window** menu provides macOS window arrangement commands. On macOS 15 or later, use **Fn-Control-F** to fill, **Fn-Control-C** to center, and **Fn-Control-arrow keys** to tile the window.

**A** cycles through audio tracks and wraps to the first. **S** cycles through subtitle tracks, then Off, then back to the first. The selected track appears briefly on screen. Each subtitle track keeps its own saved timing. **⌘S** still opens the subtitle timing panel.

**[ / ]** adjust subtitles by 0.1 seconds; **Shift+[ / Shift+]** adjust audio by 0.1 seconds. Left is earlier, right is later. Audio timing and the selected audio track save per media file; switching audio tracks restores each track's own correction. The audio menu (waveform icon) shows the current audio timing and offers **Reset audio timing**. Existing progress and subtitle corrections are preserved.

Opening media builds a temporary queue of playable video and audio files in that same folder, ordered naturally by filename (Episode 2 before Episode 10). **N** opens the next file and **P** the previous one, saving progress and restoring each file's subtitle timing and resume position. The header shows your position in the folder, and changes also appear on screen in fullscreen. Navigation stops at the first or last file without wrapping. Hidden files, subtitle files, and subfolders are excluded; the currently open file stays in the queue. The folder is refreshed when navigating to pick up added or removed files.

**B** bookmarks the current playback time, and **Shift+B** removes the bookmark nearest the playhead (within three seconds), so a mistaken one is easy to take back. **⌘B** opens a time-entry dialog, prefilled with the current time, accepting seconds, `mm:ss`, or `hh:mm:ss`, including fractional seconds, plus an optional label; adding a bookmark leaves playback in place. **Shift+N** jumps to the next bookmark and **Shift+P** to the previous one, ordered by time without wrapping. Previous returns to a bookmark just behind the playhead; pressing it again within three seconds of a jump keeps going back. A new bookmark is labelled with the subtitle line on screen at that moment, or otherwise the chapter name, unless you type a label.

Bookmarks are saved with the file, alongside its progress and subtitle timing, so they survive switching files, finishing an episode, and moving or renaming the file. **Playback → Bookmarks** lists them for jumping, and offers **Remove All Bookmarks** and restoring the last removal (until another file is opened). On the timeline, hovering a marker shows its time and label, clicking it lands exactly on the bookmark, and right-clicking offers go to, edit, or remove; right-clicking elsewhere bookmarks that time. **File → Export Clip Between Bookmarks…** opens clip export with the bookmarks on either side of the playhead as the clip's start and end. In playback history, files show their bookmark count, and a file's menu opens it at any of its bookmarks. Bookmark commands are also available in the **Playback** menu.

Fullscreen hides the title bar and status messages. Moving the pointer reveals the playback controls over the bottom of the video. After three seconds of inactivity, the controls and cursor hide; hovering over controls, scrubbing, or using a popover keeps them visible. Subtitle timing remains available in fullscreen through Cmd+S or the subtitle menu. Its panel appears beside the video and keeps the controls and cursor visible until closed. Leaving fullscreen restores the window controls. Brief on-screen indicators show volume/mute, play/pause, seek position, audio-track changes, and subtitle timing. They disappear after 1.5 seconds, including while paused; repeated adjustments keep the latest value visible.

## Development

```sh
./scripts/test.sh
./scripts/test-pane-layout.sh
swift run Player /absolute/path/to/video.mkv
./scripts/smoke-test.sh
./scripts/smoke-test.sh --interaction-test
./scripts/smoke-test.sh --seek-test
./scripts/smoke-test.sh --render-test --headless
./scripts/smoke-test.sh --energy-behavior-test --headless
./scripts/smoke-test.sh --bookmarks-test --headless
./scripts/smoke-test.sh --intro-test --headless
./scripts/smoke-test.sh --track-preferences-test --headless
./scripts/smoke-test.sh --clip-export-test --headless
./scripts/smoke-test.sh --completion-test
./scripts/smoke-test.sh --media-keys-test
./scripts/smoke-test.sh --sleep-test
./scripts/smoke-test.sh --features-test
./scripts/smoke-test.sh --online-subtitles-test
./scripts/smoke-test.sh --next-file-test
./scripts/smoke-test.sh --next-file-keys-test --headless
./scripts/smoke-test.sh --episode-order-test --headless
./scripts/smoke-test.sh --preview-test
./scripts/smoke-test.sh --pip-test
./scripts/smoke-test.sh --episodes-test --headless
./scripts/smoke-test.sh --folder-test
./scripts/smoke-test.sh --sync-test
./scripts/smoke-test.sh --history-test
./scripts/smoke-test.sh --transcript-test
```

`PlayerCore` contains subtitle parsing, timing transforms, SRT export, progress rules, and durable records. `Player` contains the native interface, mpv controller, video surface, and Finder integration. `MPVBridge` is a small C adapter for mpv's OpenGL render API. Playback runs in-process; no IPC server or listening socket is created. The UI accepts local file URLs only and disables mpv scripts and URL resolver integration.

Routine smoke tests run with a hidden window and no Dock activation. The OpenSubtitles smoke test also verifies that no windows become visible and uses offscreen view captures. Add `--visible` for debugging other modes; `--interaction-test`, `--next-file-test`, `--folder-test` (it checks that file switches keep native fullscreen), and screenshot captures use visible windows. Hidden playback tests still require a macOS WindowServer session and OpenGL; `scripts/test.sh` is fully headless.

The render test checks notification-driven frame cadence and paused seek, subtitle, exposure, and resize redraws without a forced drawing timer. Hidden energy workloads (`--smoke-test --headless --energy-benchmark`) also use the normal layer display cycle. Set `PLAYER_ENERGY_READY` to a readiness-file path and optionally `PLAYER_RENDER_STATS` to a JSON-file path to record frame, GL draw-call, and GPU timer-query counters. `PLAYER_ENERGY_QUALITY` selects the actual persisted-setting path (`efficient`, `highQuality`, or `automatic`) within isolated smoke preferences; metadata includes that choice and the current AC-power status. `--energy-legacy-render` selects the previous callback policy for a matched comparison; it only takes effect in smoke-test mode. These hidden workloads do not establish visible-window battery life.

For scaling experiments, `PLAYER_ENERGY_OPTIONS` accepts a JSON object of mpv property overrides (for example, `{"cscale":"bilinear"}`), `PLAYER_ENERGY_START` selects the starting time in seconds, and `PLAYER_ENERGY_LARGE_SURFACE=1` requests a 1512×949-point content area. Record the actual backing surface, active scaler options, and hardware decoder with `PLAYER_ENERGY_PASSES` (a JSON output path). `PLAYER_ENERGY_CAPTURE_DIR` instead pauses at 35, 57, and 75 seconds, saves the scaled OpenGL framebuffer as PNGs, and exits; create that directory first. Captures force an extra draw and readback, so run them separately from performance measurements. These options are read only by the smoke-test energy harness and do not change normal playback defaults.

Read [Playback performance and battery findings](docs/performance.md) before changing playback efficiency or interpreting benchmark results. It records implemented optimizations, unsuccessful hypotheses, the corrected headless measurement method, visible VLC comparisons, the isolated GPU-timing experiment, and the distinction between resource counters and battery life.

The opt-in PiP pointer test moves the actual pointer, activates Finder, compares the system cursor with its focused appearance, and drags an unfocused PiP window. It requires event-posting permission and restores the pointer afterward. The regular PiP test only checks application cursor selection; it cannot prove that macOS displays that cursor over an inactive app.

Inactive PiP cursors use the undocumented WindowServer `SetsCursorInBackground` connection property, dynamically resolved through CoreGraphics. It is enabled only over resize targets and released on exit or PiP closure. If the hook is unavailable, focused resizing still works. Revalidate this compatibility behavior on macOS upgrades and before distribution.

The smoke test creates synthetic media, uses the real playback renderer, and checks decoding, rendered pixels, playback progression, seeking, pause, subtitle discovery/extraction, and delay application. It also reopens the file to verify saved timing and resume, and checks that the app exits. It suppresses Finder tag/comment changes. Tests use disposable files, not your media collection.

Release builds bundle the codec libraries and ship their license files under `Contents/Resources/Licenses`. Before a wider release: replace the compatibility OpenGL surface with a modern rendering path if required, add Developer ID signing/notarization, and validate HDR, external displays, sleep/wake, accessibility, and large real-world subtitle collections.

Playback API reference: [mpv manual](https://mpv.io/manual/stable/) and [render API](https://github.com/mpv-player/mpv/blob/master/include/mpv/render.h).

Player stores its secrets in one versioned JSON Keychain item named **Player credentials**, cached for the running session. Existing OpenSubtitles credentials are read in place and upgraded on the next save. Credentials saved by earlier versions under the `com.carlos.player.opensubtitles` Keychain service move to `com.406labs.player.opensubtitles` the first time Player reads them. Passwords are never stored. Non-secret preferences stay in UserDefaults. Existing items may require Keychain approval after a signing change; locally self-signed builds can still prompt after each rebuild.

## License

Player is licensed under the [GNU General Public License v3.0 or later](LICENSE). Release builds include mpv, FFmpeg and other libraries under their own licenses; see `Player.app/Contents/Resources/Licenses`.
