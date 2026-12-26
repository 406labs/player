# Player guide

This guide covers the original SwiftUI and GTK apps. For the current macOS, Windows and Linux app, see the [desktop guide](../src/desktop/README.md), including [how to create subtitles offline](../src/desktop/README.md#create-subtitles-on-your-computer).

## macOS

### Opening files and the controller

Open a file with ⌘O, drag it into the window, or use Finder's **Open With**. MKV, MP4, MOV, AVI, WebM, and common audio formats are accepted; actual decoding support comes from the installed mpv/FFmpeg build.

The default 48-point Rail strip uses the Mineral dark theme and includes previous/next file buttons. Choose **Player → Settings…** or press **⌘,** for the Appearance, Playback, Subtitles, and Integrations tabs. Integrations groups Finder, OpenSubtitles, and TVmaze settings. Appearance has separate **Themes** and **Controller** sections. Settings opens over the player, including in full screen. It follows the window size, and longer pages scroll. In picture in picture and the mini player, Settings opens in its own window and the video stays where it is. Press **Esc**, **⌘W** or the close button to return to the video.

**Appearance → Controller** has a live preview that stays visible while you adjust the settings. Choose **Inline** or **Timeline above**, small/regular/large controls, controller height, button spacing, and progress height (2–16 pt). Time display supports elapsed + duration, elapsed + remaining, elapsed only, or hidden. Choose which episodes pane, navigation, skip, volume, audio, subtitle, Picture in Picture, and full-screen buttons appear. Play/pause and progress stay available. Narrow windows move the timeline above the buttons and put utility controls in a **More** menu when needed. These settings apply immediately to windowed, full-screen and Picture in Picture playback, persist across launches, and reset together with **Reset layout**.

Every theme contains light and dark palettes, each with an accent and background. **System / Light / Dark** stays available for built-in and custom themes; changing mode keeps your selected theme. Mineral uses blue, Graphite uses lavender, and Paper uses warm gold, with stronger accents in their light palettes. The running app’s Dock icon follows the active accent. Finder uses the bundled blue icon so the signed app bundle stays intact.

Select a gallery card to apply a theme immediately. **Customize…** makes a copy of a built-in; **Edit theme…** changes a saved theme. The editor previews both palettes locally, and **Save theme** applies and stores them together. **Cancel** leaves the application unchanged. Custom themes can be renamed, duplicated, or deleted. **Reset appearance** restores Mineral Dark while retaining saved themes and controller layout; **Reset layout** restores the controller settings. Existing custom skins keep their original colors and gain a generated counterpart. Pending legacy color edits are preserved as an additional custom theme. In the macOS Colors window, drag the large color swatch into an empty slot to save an individual color.

The compact Rail controls keep back/play/forward on the left, the timeline in the middle, and volume, audio, subtitles, and fullscreen on the right. Click the speaker for the volume slider and mute button; the arrow-key volume and M shortcuts also work. Scrolling the mouse wheel or touchpad over the picture raises or lowers the volume in the same steps, also in Picture in Picture and the mini player. During playback, the filename, folder, and folder position share the native window title bar. Fullscreen hides the playback chrome. When the pointer rests over the picture for 3 seconds it hides, in a window as well as in fullscreen, and comes back when you move the mouse.

### Episode sidebar

Use the sidebar button beside the playback controls or **View → Episodes** (**⌘E**) to toggle the episode list. It shows playable files in the current folder in natural filename order, highlights the current episode, and displays saved progress and watched status. Click an episode to resume it; completed episodes play again from the beginning. Clicking the current episode keeps its position.

Search by filename, use **Current episode** to return to the playing row, and refresh to pick up added or removed files. The sidebar stays open while moving between episodes and works in fullscreen. It shares the side space with Subtitle Timing; opening either sidebar closes the other. Progress loads locally in the background from playback records, including episodes no longer in recent history.

### Playback history

The home screen groups the 50 most recently opened playable files by folder, with the most recently played folder first. **Continue Watching** resumes its last-played file. Once that file is finished, the button reads **Play Next File** and opens the next media file in natural filename order. At the end of a folder, Player stays in history.

Each folder has a card showing a local video still, the show and last-played episode or filename, and its playback progress. When the file includes chapter markers, Player remembers the chapter at the saved position. **See Files** lists every playable file directly in the folder in natural filename order, including unplayed episodes and files with saved progress outside recent history. Searching shows matching history entries automatically, and **See Files** still opens the full folder. **⇧⌘H** or **View → Playback History** saves the current position, stops playback, and returns home.

History search matches displayed titles (without file extensions) and folder names using the same rules as subtitle search: all words in any order, partial words supported, with punctuation, accents, and capitalization ignored. Clear the search to restore the full list.

Click the underlined path on a card to open its folder in Finder. The card’s **trash** button removes that folder from history, even if the media has been moved to the Trash. Each file’s **…** menu lets you reveal it in Finder or remove its individual history entry. The trash button beside the History heading clears the entire recent-file list. All three history removal actions preserve media files and saved playback progress.

When a folder lives on an external drive or network share that isn’t connected, its card keeps its still and progress and names the drive, for example **Connect “Series-4TB” to continue with S3E07**. Connect the drive and the card becomes playable again on its own, even if the drive returns under another mount point or drive letter. If the folder was moved or renamed, its card says so. Choose **Locate Folder…** and select the folder’s new location to reattach its history and saved positions. **Locate Folder…** also works while a drive is away, for a folder you copied somewhere else. Player remembers only each drive’s name and identifier, never what is on it. Card stills stay in Player’s cache until you clear history.

History is stored locally in `~/Library/Application Support/Player/History.json`. It starts with files played in this version: earlier builds did not retain a file list. Playback test fixtures use isolated history and never appear in your recent files.

### TVmaze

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

### Playback preferences and navigation

**Settings → Playback → Video rendering → Rendering quality** offers **Efficient** (the default), **High Quality**, and **Automatic**. Efficient uses simpler scaling to reduce processing, with a slightly softer enlarged picture. High Quality restores the previous sharper scaling. Automatic uses High Quality on AC power and Efficient on battery, switching as the power source changes—even if plugged in with charging paused or the battery already full. While media is loaded in Automatic mode, plugging or unplugging AC briefly shows the active quality in a volume-style card, including while paused. Manual choices ignore power-source changes. Changes apply immediately, including to a paused frame, and persist across launches. Restoring playback defaults selects Efficient.

Playback settings remember volume (including mute and the last unmuted level) by default. When a file finishes, Player asks whether to load and play the next naturally ordered file in its folder. Choose **Load next** or **Back to history**, and optionally check **Remember this decision** to stop being asked. **N** and **P** still navigate to the next or previous file while this prompt is open, dismissing it without changing the remembered choice. Change the choice in **Settings → Playback → When a file finishes** (Ask every time, Always load next, Return to history, or Never load next), or in the Playback menu. Asking is the default, including when upgrading from the old autoplay setting. Back to history saves the completed file’s progress and returns to playback history. Remembering that choice returns to history whenever a file finishes, including the last file in a folder. The next file restores its saved resume point; otherwise, the last file stops without a prompt or wrapping.

Video playback keeps the display awake, including in fullscreen and picture in picture. Pausing, finishing, returning to history, or quitting releases the sleep assertion. Audio-only playback allows the display to sleep normally.

Choosing an audio or subtitle track remembers its language and type for newly opened files, including subsequent episodes. This is enabled by default and applies across folders and app launches. Matching uses language rather than track number, so changed track order or codecs do not select another language. Full subtitles, forced subtitles, SDH/CC, commentary, and audio description are kept distinct when identified by track metadata or descriptive titles. **Subtitles Off** is also remembered. Each file’s saved selection takes priority; when no matching track exists, the file uses its default without changing your preference. Audio/subtitle timing stays specific to each file and track.

Under **Settings → Playback → Audio and subtitle choices**, turn off **Remember choices for new files** or use **Clear remembered choices** to return to file defaults for new files. Neither changes existing files’ saved selections. Choosing a track without a language tag clears that remembered language because it cannot be safely matched across files. No language is inferred from a track number or external subtitle filename.

Hover over the timeline to see the time and current chapter. As you move, Player shows small previews from the selected video track and marks approximate frames with ≈. Pause the pointer to see a sharp frame at that position. Cached previews appear immediately. Turning off **Show timeline thumbnails on hover** in Playback settings keeps the time and chapter visible. Audio-only files also use this compact card.

The **Playback** menu provides **Jump to Time…** (⌘J), chapters (⌥← / ⌥→), and frame stepping (`,` / `.`). Jump accepts seconds, `mm:ss`, or `hh:mm:ss`, including fractional seconds. Frame stepping pauses playback; stepping backward may be slower on files with long keyframe intervals.

#### Episode intros and outros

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

#### Visual subtitle sync (POC)

Choose **View → Visual Subtitle Sync** (⌘S), or **Open visual timeline** in the existing subtitle timing panel. The bottom drawer can stay open alongside the original transcript, matching, and drift controls. In smaller windows, the original panel scrolls to keep its controls accessible.

The header names the selected audio track, and the waveform includes its audio delay. Buffered sections are decoded with FFmpeg and retained while scrolling; nearby ranges are cached and rapid requests are coalesced. Scroll to pan, or hold **Command while scrolling** to zoom continuously around the pointer. **Center on cursor**, **Show selected line**, and **Follow cursor** navigate without seeking. Drag the theme-colored cursor or waveform to scrub through the video; releasing restores the previous playing/paused state, and Escape restores the starting position. Double-click a subtitle to jump to its corrected start. The drawer opens and closes with the same 200 ms transition as the HUDs and respects Reduce Motion.

Drag a subtitle block to shift the entire track, or hold **Command before dragging** to shift that line and all lines with the same or a later original start time. Earlier lines keep their timing and duration, even if they overlap the grabbed line. The preview highlights affected blocks and labels the scope. Release to apply and save it; Escape cancels, and **Undo** restores the preceding correction. Existing drift correction is preserved. **Snap** aligns the grabbed line's start or end to the cursor or detected sound onsets; hold Option to bypass it. Onsets indicate sound activity, not recognized speech. Left/Right still seek 10 seconds, or 5 with Shift, while the panel is open; **[ / ]** move subtitles and **⇧[ / ⇧]** move audio by 0.1 seconds. With the timeline focused, **⌘←/→** shifts the selected and later lines by 0.1 seconds, and **⇧⌘←/→** by 0.01; with audio selected they move the audio. Both drag modes preserve earlier section corrections, work in playback and exports, and restore when reopening the media. Original subtitle files remain untouched. Track and media changes cancel outstanding drags, and missing audio still permits manual subtitle adjustment.

Subtitles that get later or earlier as the video plays were timed for a release running at a slightly different speed. Click **Fix drift…** beside **Reset**, then **Detect drift**. Player listens to the whole audio track, which takes a few seconds, and fits the speed and offset that put the subtitle lines over speech. It then lines up each line's start with the start of speech. Broadcast captures are often edited a little differently around recaps and ad breaks, so where enough lines move together, Player adds a shift from that line onward. If the result is within a fraction of a second of the current timing, nothing changes. To keep a particular line exactly where it is, drag it onto its sound and click **Pin line** before detecting. Detection works in the audio file's own time, so the audio offset is respected.

You usually don't need the drawer for this. When a video of five minutes or more opens with subtitles you haven't adjusted, Player runs the same detection quietly in the background. If the subtitles drift or are out of sync, **Fix Subtitles** appears where **Skip Intro** does; click it to apply the fix, then **Undo Fix** for a few seconds afterwards if it looks wrong. The ✕ beside it, or Undo, stops the offer for that video. Turn the offer off, or have fixes applied without asking, in **Settings → Subtitles → Subtitle timing**. Detection never runs for a video once you've adjusted its subtitle timing.

To fix drift by hand, select a line that's already in sync (drag it onto its sound first if needed) and click **Pin line**; a marker shows where it stays. Then line up a second line, as far from the pin as you can: drag it onto its sound, or pause where it's spoken, select it (search works) and click **Match to [time]**. Each match scales the timing around the pin, applies right away and can be undone; dragging previews every line before you release. With a line pinned, **⌘←/→** stretch the selected line by 0.1 seconds, and **⇧⌘←/→** by 0.01. Click the pin to bring it back into view. **Done** or Escape leaves drift mode. The button then reads **Drift [rate]×**, and its tooltip gives the change in seconds per minute. Corrections beyond 10% are refused, because they usually come from matching the wrong line. Shifts from a line onward are kept, and **Reset** clears the drift with the rest of the timing.

### Picture in picture

Click the **PiP** button beside fullscreen, choose **View → Picture in Picture**, or press **⌥⌘P**. The video moves into a resizable floating window that stays above other apps and follows Spaces. Drag any edge or corner to resize it while preserving the video's proportions; a grip in the bottom-right corner marks the resize area. Drag the middle of the video to reposition it; hover for play/pause, 10-second skips, volume, and return controls. Widen the window for previous/next file, audio tracks, and subtitles. PiP shows only the buttons chosen in **Appearance → Controller**; the episodes pane and full-screen buttons stay in the main window. Right-click the video for the same menu as in the main window; episodes, subtitle sync, audio sync and clip export stay unavailable until you return to the full window. Subtitles, track selections, and timing use the same playback session.

The main window hides when PiP opens. Resize cursors and drag targets work even while PiP is unfocused. Click **Return to player**, close the floating window, double-click its video, or press **Esc** while PiP has keyboard focus to restore the main window. **⌥⌘P** also toggles it off. Entering PiP from fullscreen first exits fullscreen; opening an audio-only file or returning to history closes PiP and restores the main window.

PiP remembers its size, display, and position across launches. If the display or video proportions change, it adjusts to fit the available screen. Release the window near a screen corner to snap to a consistent 20-point inset; other positions remain free. Hover to reveal a compact timeline with remaining time, plus mute and volume controls. Scrubbing temporarily pauses playback and restores its previous playing/paused state on release; controls stay visible throughout the drag.

PiP controls follow the selected theme and light/dark appearance, including the control surface, play button, slider tracks and thumbs, and keyboard focus outlines. Theme changes apply while PiP is open.

The same themed tracks and circular thumbs are used throughout Player: playback timelines, volume controls, controller settings, and subtitle settings. The timeline still respects its configured progress height, and stepped settings show tick marks and retain their keyboard and accessibility increments.

### Find subtitles online

The **Default language** in OpenSubtitles settings initializes every new search. Changing the language for one search does not overwrite that preference. Once configured, the API key is shown only as saved, with **Change API key…** and **Remove** actions; changing it starts with an empty field. Signed-in accounts show their account name and **Sign out** instead of login inputs. Settings opens at a taller default size, and **Esc** closes it when focused.

Choose **Find subtitles online…** from the captions menu or **File → Find Subtitles Online…**. In **Settings → Integrations → OpenSubtitles**, add your application API key from [OpenSubtitles](https://www.opensubtitles.com/consumers) and choose a preferred language. Account login is optional and uses your account’s download allowance. Keys and login tokens are saved in macOS Keychain; passwords are never saved. When OpenSubtitles rejects a saved session, Player clears that token and offers **Sign in again**, keeping your API key and username. There is no need to sign out first. You can instead choose **Continue without account** to use the anonymous allowance. Player does not automatically renew sessions or retry downloads.

Search starts from the video filename and can also use its OpenSubtitles fingerprint. Episode searches such as `Suits S03E06` or `Suits 3x06` use separate series, season, and episode filters and exclude unrelated series from the returned results. Edit the search text to narrow down a movie or episode, or turn off **Prefer file matches** to search by title alone. The preference ranks exact file matches first and also allows title matches. Results identify file matches, releases, languages, hearing-impaired subtitles, and download counts. Choose a release and click **Download & Use**. **More results** retrieves another page. Search sends the fingerprint and/or search text to OpenSubtitles, never the video itself.

Downloads are saved as SRT under `~/Library/Application Support/Player/Subtitles/` with stable provider file IDs. Existing downloads are reused without spending another download. The API’s remaining allowance appears after downloading. Subtitles load immediately and support the existing transcript, timing correction, export, and playback restoration. Changing files or closing the search sheet cancels pending work.

Enable **Save beside media** in the download panel, or **Save downloaded subtitles beside the media file** in OpenSubtitles settings, to also save and load a copy from the media folder. This choice is remembered and defaults to off. Files use names such as `Episode 1.en.opensubtitles-42.srt`; identical copies are reused, and different existing content is preserved by adding a numeric suffix. Player keeps its local download for reuse. If the media folder cannot be written to, the panel explains the failure; turn the option off and retry to use the saved local copy without another download.

### Clip export

**File → Export Clip** and the right-click menu’s **Export clip** save a moment in two clicks. Choose **Current subtitle line**, **Last 10 seconds**, **Last 20 seconds**, **Last 60 seconds** or **Between bookmarks**, then an output the file offers, such as **Video + audio · one file** or **Audio only**. The line is the one on screen or, between lines, the one that just ended (or the next one, if none has played yet within a minute), from its start to its end after the track’s timing corrections; the last seconds end at the playhead, or start at the beginning of the file if less has played. Playback carries on while the clip exports to the clips folder, which is **Movies/Player Clips** unless you choose another in **Settings → Video → Screenshots and clips**. A pill above the controls shows the progress, with **×** to cancel; click **Clip saved · Show** to open the finished clip. Each clip is named after the file and where it starts, and includes the subtitle track on screen in its own format when that track is text: ASS and SSA stay ASS with their styles, and other text tracks become SRT.

Choose **Custom…** (⌥⌘E) to toggle an inline trim panel below the video. It opens and closes with the same smooth transition as the subtitle panes. Playback pauses so you can see the cut while dragging the start/end handles on a thumbnail timeline. Click or drag the pictures to scrub, or drag the top of the highlighted range to move the entire selection. **Fit selection**, **Full video**, and zoom buttons make short clips easy to select in long episodes. Scroll over the timeline to pan, or hold ⌘ while scrolling to zoom around the pointer, just like visual subtitle sync. **Play selection** plays the chosen range and stops at its end; trimming suppresses automatic intro skips and next-episode playback.

Start/end fields show `mm:ss.mmm` (or `hh:mm:ss.mmm`) and still accept seconds. The **− / +** controls adjust one frame; the crosshair buttons set a boundary to the playhead. After selecting a handle, left/right arrow keys adjust it by one frame, or one second with Shift. You can also use **Playback → Mark Clip Start** (⌥[) and **Mark Clip End** (⌥]) before opening the panel. Closing the panel keeps the chosen range for the current file; opening another file clears it.

The panel’s **Select** buttons set the same ranges from the playhead, so you can adjust them before exporting. **Subtitle line** picks the same line as the menu and also picks the subtitle track you are watching. **Bookmarks** selects from the bookmark before the playhead to the one after it. Scrub first to choose a different line or end point.

Choose **Video + audio · one file**, **Video only**, **Audio only**, or **Video and audio · separate files**. Available choices depend on the source tracks. Audio uses the track selected in Player when opening export. Video is encoded as H.264 MP4; audio as AAC, in M4A for audio-only outputs. Audio uses source timing without playback volume changes or audio timing corrections.

The **Subtitle track** section defaults to your current supported subtitle track. Choose another embedded or external text track, or **No subtitles**, without changing playback. Subtitles are always a separate file alongside the media output, even when video and audio are joined: an **ASS** file for ASS and SSA tracks, keeping their fonts, styles, positions and effects, and an **SRT** for other text tracks. Export applies that subtitle track’s saved offset, drift, and scoped timing shifts, keeps only lines overlapping the clip, clips lines at both boundaries, and shifts timestamps to the clip’s start. From the menu, a range with no lines exports the media alone; in the panel, Player asks you to choose another range or **No subtitles**. Image-based subtitle tracks are unavailable.

Give the clip a name and choose a destination folder. Player creates a new subfolder containing the output file(s); repeated names receive a numeric suffix, leaving existing exports untouched. All outputs use the same range and only appear once every selected file is ready. Export runs locally in the background through FFmpeg. Closing the panel lets playback continue, with progress and cancellation in the same pill as one-click exports. **Show exported files** reveals the finished files. Cancelling, export failure, or quitting removes unfinished output. The source file is never modified.

### Subtitle timing

Select audio and subtitle tracks from the adjacent waveform and captions menus in the playback bar. Track labels show language metadata, descriptive titles or external filenames, with numbered fallbacks when metadata is missing. Open subtitle timing from the captions dropdown or with ⌥⌘S. Add an SRT, VTT, ASS, SSA, or SUB file from the captions menu or with ⇧⌘O.

1. Pause at the moment a line is spoken.
2. Search for words from that line in any order, then select it. All entered words must match; punctuation, accents, and capitalization are ignored. Partial words work too.
3. Click **Match to [time]**.

The correction applies immediately and saves for that media file and subtitle track. Use **−0.1s** for earlier subtitles and **+0.1s** for later ones. The original subtitle file is never edited automatically.

The latest subtitle is highlighted with **Now**, using its saved offset and drift correction. It stays highlighted through gaps until the next subtitle starts; the video still uses the original cue end times to hide subtitle text. The transcript follows playback once per subtitle change. Scrolling or selecting a line pauses following; click **Follow playback** to resume. Search results stay in place while you search. Your selected sync line stays separate from the currently playing line. Subtitle text and search results are cached so playback updates do not repeatedly rebuild them.

For gradual drift, match one line near the start, then pause at another line farther into the video, select it, and click **Match second point to fix drift**. This fits a linear timing correction through both points. It cannot fix differing cuts with missing or added scenes.

**Export synced subtitles → Synced SRT** bakes the offset and drift correction into a separate file that works in other players. **Synced ASS/SSA (preserve styling)** is available for external and embedded ASS/SSA tracks: it retains script metadata, style definitions, formatting, drawings, and dialogue text while retiming events. Drift correction also scales standard karaoke and animation timing tags. Fonts attached to a media container are not embedded in the exported text file; the receiving player needs those fonts. External SRT/VTT files support UTF-8, Unicode files with a byte-order mark, and older Windows-1252/Latin-1 text. Text extraction/export works with text subtitles; image-based subtitles can still be nudged and saved, but have no searchable transcript. ASS-to-SRT export does not preserve ASS styling.

Corrections and resume positions are stored in `com.406labs.player.playback` extended metadata on the media file and in `~/Library/Application Support/Player/Playback/`. Finder moves on the same filesystem retain this state. Copies depend on the copying tool preserving extended attributes. Files saved by older versions under `com.carlos.player.playback` still resume; Player moves them to the new name on the next save. Read-only media saves locally. External subtitle locations are remembered as paths; if moved separately, reopen them in the player.

### Finder integration

In **Settings → Integrations → Finder**, independently enable or disable the last-seen tag and watch-progress comments. Both default to on. Enabling one applies it to the currently loaded file; disabling one stops future updates and leaves existing metadata in place. Player’s own resume history and subtitle timing continue to save either way.

How it works:

- Opening a playable file moves the `last-seen` tag within its folder, preserving other tags. Choose its color (blue by default, or None for an uncolored tag) in Finder integration settings; changes apply to the current file and files opened next. When moving or recoloring the tag, Player clears a matching legacy Finder label unless another tag uses that color. Standalone labels without a `last-seen` tag are left untouched.
- Watch percentage is the first line of the file's Finder comment; other comment lines remain.
- Progress saves on pause, file changes, quit, and every 15 seconds.
- Positions below 1% don't erase prior progress; the last five seconds count as complete.
- Reopening an unfinished file resumes it. Completed files restart.

macOS asks permission for Player to control Finder when it first writes a comment. If denied, in-app resume and subtitle saves continue. Use **Open Automation Settings…** under **Integrations → Finder**, enable Player’s Finder permission, then turn progress comments off and on to retry (or restart Player). Tagging does not require Finder automation.

If Finder is too busy to save a comment, Player tries again at the next progress save and shows the problem under **Integrations → Finder**, not over the video.

Player's bundle identifier changed from `com.carlos.player` to `com.406labs.player`. On the first launch after updating:
- Player copies your settings from the old identifier and then removes the old copy.
- Player sets itself as the default app again for every file type that opened in the old Player. If that doesn't work, use Finder's **Get Info → Open with → Change All…**.
- macOS asks again for permission to control Finder.
- macOS may ask once for access to the **Player credentials** Keychain item; choose **Always Allow**. If you deny it, OpenSubtitles search works again after you allow access in Keychain Access or sign in again in **Settings → Integrations → OpenSubtitles**.
- Settings and default apps move only while the old Player isn't running; quit it first if both are open.

To remove the old Finder permission entry, run `tccutil reset AppleEvents com.carlos.player`.

### Keyboard

| Action | Shortcut |
| --- | --- |
| Open media | ⌘O |
| Settings | ⌘, |
| Keyboard shortcut sheet | ⌘/ |
| Jump to time | ⌘J |
| Mark clip start / end | ⌥[ / ⌥] |
| Open or close the clip editor | ⌥⌘E |
| Picture in picture | ⌥⌘P |
| Previous / next chapter | ⌥← / ⌥→ |
| Skip intro or outro | I |
| Loop a passage: mark its start, mark its end, clear it | L |
| Previous / next frame | , / . |
| Close window and save progress | ⌘W |
| Open subtitle file | ⇧⌘O |
| Subtitle panel | ⌥⌘S |
| Visual subtitle sync | ⌘S |
| Play / pause | Space or F8 / media play-pause key |
| Seek 10 seconds | ← / → |
| Seek 5 seconds | ⇧← / ⇧→ |
| Volume | ↑ / ↓, or the mouse wheel over the picture |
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

Hold the timeline to pause playback and drag to preview frames live. Playback stays paused while held, even when the pointer stops moving. Releasing commits the final position and resumes only if the video was playing before the drag.

To repeat a passage, press **L** where it starts and **L** again where it ends; playback then returns to the start each time it reaches the end, and a third **L** stops the loop. The timeline highlights the passage. Drag either end of it to adjust it: each pixel moves that end by a tenth of a second, and its time shows while you drag. Seeking outside the passage, opening another file or returning to the history clears the loop; seeking inside it keeps it. **Playback → Mark Loop Start** and the right-click menu do the same as **L**. Double-click the video for full screen. Double-click the title bar to fill the available desktop; double-click it again to restore the previous window size. Shortcuts leave text entry alone.

Press **⌘/** or choose **Help → Keyboard Shortcuts…** for the shortcut sheet. Press **⌘/** again, **Esc**, or **Done** to dismiss it.

The native **Window** menu provides macOS window arrangement commands. On macOS 15 or later, use **Fn-Control-F** to fill, **Fn-Control-C** to center, and **Fn-Control-arrow keys** to tile the window.

**A** cycles through audio tracks and wraps to the first. **S** cycles through subtitle tracks, then Off, then back to the first. The selected track appears briefly on screen. Each subtitle track keeps its own saved timing. **⌥⌘S** still opens the subtitle timing panel.

**[ / ]** adjust subtitles by 0.1 seconds; **Shift+[ / Shift+]** adjust audio by 0.1 seconds. Left is earlier, right is later. Audio timing and the selected audio track save per media file; switching audio tracks restores each track's own correction. The audio menu (waveform icon) shows the current audio timing and offers **Reset audio timing**. Existing progress and subtitle corrections are preserved.

Opening media builds a temporary queue of playable video and audio files in that same folder, ordered naturally by filename (Episode 2 before Episode 10). **N** opens the next file and **P** the previous one, saving progress and restoring each file's subtitle timing and resume position. The header shows your position in the folder, and changes also appear on screen in fullscreen. Navigation stops at the first or last file without wrapping. Hidden files, subtitle files, and subfolders are excluded; the currently open file stays in the queue. The folder is refreshed when navigating to pick up added or removed files.

**B** bookmarks the current playback time, and **Shift+B** removes the bookmark nearest the playhead (within three seconds), so a mistaken one is easy to take back. **⌘B** opens a time-entry dialog, prefilled with the current time, accepting seconds, `mm:ss`, or `hh:mm:ss`, including fractional seconds, plus an optional label; adding a bookmark leaves playback in place. **Shift+N** jumps to the next bookmark and **Shift+P** to the previous one, ordered by time without wrapping. Previous returns to a bookmark just behind the playhead; pressing it again within three seconds of a jump keeps going back. A new bookmark is labelled with the subtitle line on screen at that moment, or otherwise the chapter name, unless you type a label.

Bookmarks are saved with the file, alongside its progress and subtitle timing, so they survive switching files, finishing an episode, and moving or renaming the file. **Playback → Bookmarks** lists them for jumping, and offers **Remove All Bookmarks** and restoring the last removal (until another file is opened). On the timeline, hovering a marker shows its time and label, clicking it lands exactly on the bookmark, and right-clicking offers go to, edit, or remove; right-clicking elsewhere bookmarks that time. **File → Export Clip → Between Bookmarks** exports the range between the bookmarks on either side of the playhead, and the clip panel’s **Bookmarks** button selects it for trimming. In playback history, files show their bookmark count, and a file's menu opens it at any of its bookmarks. Bookmark commands are also available in the **Playback** menu.

Fullscreen hides the title bar and status messages. Moving the pointer reveals the playback controls over the bottom of the video. After three seconds of inactivity, the controls and cursor hide; hovering over controls, scrubbing, or using a popover keeps them visible. Subtitle timing remains available in fullscreen through ⌥⌘S or the subtitle menu. Its panel appears beside the video and keeps the controls and cursor visible until closed. Leaving fullscreen restores the window controls. Brief on-screen indicators show volume/mute, play/pause, seek position, audio-track changes, and subtitle timing. They disappear after 1.5 seconds, including while paused; repeated adjustments keep the latest value visible.

## Linux

The Linux app plays a file with play/pause, seeking, volume and mute, audio and subtitle track choice, and fullscreen. Open a file with the **Open** button or **Ctrl+O**, drag it onto the window, or pass its path on the command line. The screen stays awake while video plays.

### Keyboard and menus

The macOS shortcuts work with **Ctrl** in place of **⌘**. **Space** plays or pauses, **←/→** seek 10 seconds and **Shift+←/→** 5 seconds, **↑/↓** or the mouse wheel over the picture change the volume, **M** mutes, **F** or **F11** toggles fullscreen, **Esc** leaves fullscreen, **I** skips an intro or outro, **L** marks the start and then the end of a passage to loop and clears the loop on a third press (drag either end on the timeline to adjust it), and **Ctrl+Shift+H** returns to the history. **Alt+←/→** move between chapters. Press **F1** or **Ctrl+?** for the full list. The menu bar at the top of the window (File, Edit, Playback, View and Help) and a right-click on the video carry the same commands. Press **Alt** on its own to hide the menu bar or bring it back; Player remembers the choice. In full screen and Picture in Picture, **Alt** shows the bar over the video until you press it again. **F10** opens the menus from the keyboard, also in full screen or while the bar is hidden, and **Alt** with a menu’s first letter opens that menu. The media keys and the GNOME media controls (MPRIS) control playback.

### Episode sidebar

Press **Ctrl+E**, click the sidebar button at the start of the playback controls, or choose **Episodes** from the menu to show the files in the current folder in natural filename order. Each row shows its saved progress or **Watched**, and the playing episode is highlighted. Click an episode to open it at its saved position; a finished episode plays again from the beginning, and the current episode keeps its position. Search by filename, use **Current episode** to return to the playing row, and refresh to pick up added or removed files. The sidebar stays open while you move between episodes and in fullscreen.

### Playback history

The home screen groups recently played files by folder, newest first. Each folder card shows a frame from its last-played file, the show and episode, when it was last played, and its progress. **Continue Watching** resumes the last-played file; once that file is finished, the button reads **Play Next File**. **See Files** lists every playable file in the folder, including unplayed ones. Click the folder path to open it in Files.

Search matches titles and folder names with all words in any order; partial words work, and punctuation, accents and capitalization are ignored. The trash button on a card removes that folder from history, and the trash button beside the **History** heading clears the whole list. Each file's **⋯** menu opens it at a bookmark, shows it in Files, or removes it from history. Removing history never deletes media or saved progress.

Card frames come from ffmpeg, which the AppImage includes. A source build uses the system's ffmpeg when it is installed and shows a placeholder icon otherwise.

### Subtitle timing

Press **Ctrl+Alt+S**, choose **Subtitle Timing** from the menu or the right-click menu, or open the captions menu in the playback bar and choose **Subtitle Timing…** to show the subtitle timing panel on the right of the video. It replaces the episode sidebar while open, and adding a subtitle file with **Ctrl+Shift+O** opens it, as on macOS. The panel lists the selected track's lines; the latest line that has started is marked **Now** and stays marked through gaps. The list follows playback until you scroll or select a line; choose **Follow playback** to resume. Search matches all typed words in any order, ignoring punctuation, accents and capitalization.

To line subtitles up, pause when a line is spoken, select it and choose **Match to [time]**. For subtitles that drift, match a line near the start, then a line farther in, and choose **Match second point to fix drift**. **−0.1s / +0.1s** (or **[ / ]**) nudge the timing, **Reset** clears it, and the audio timing shown below can be reset too. Corrections are saved for each file and subtitle track. **Export synced subtitles…** writes a corrected SRT, or ASS/SSA with styling kept, to a file you choose; the original subtitle file is never changed. Embedded text tracks are read with ffmpeg, which the AppImage includes; image-based tracks have no transcript but can still be nudged.

### Visual subtitle sync

Press **Ctrl+S**, choose **Visual Subtitle Sync** from the menu, or click **Open visual timeline** in the subtitle timing panel to open a drawer below the video. It can stay open with the subtitle timing panel or the episode sidebar. The header names the selected audio track, and the waveform includes its audio timing; sections are decoded with ffmpeg as they come into view. Scroll to pan or hold **Ctrl while scrolling** to zoom around the pointer. **Center on cursor**, **Show selected line** and **Follow cursor** move the view without seeking. Drag the cursor or the waveform to scrub; releasing restores playing or paused, and Escape returns to where you started. Double-click a subtitle to jump to its corrected start.

Drag a subtitle block to shift the whole track, or hold **Ctrl before dragging** to shift that line and every later one; earlier lines keep their timing. **Snap** aligns the line's start or end to the cursor or to detected sound onsets; hold **Shift** while dragging to move freely (Alt would move the window on some desktops). Release to apply and save, or press Escape to cancel; **Undo** restores the previous timing. Left/Right still seek 10 seconds, or 5 with Shift, while the panel is open; **[ / ]** move subtitles and **Shift+[ / Shift+]** move audio by 0.1 seconds. With the timeline focused, **Ctrl+Left/Right** shifts the selected and later lines by 0.1 seconds, and **Ctrl+Shift+Left/Right** by 0.01; with audio selected they move the audio. Shifts keep earlier corrections and drift, apply in playback and exports, and restore when the file is reopened. Without audio, there is no waveform, but lines can still be moved.

If subtitles get later or earlier as the video plays, click **Fix drift…** and **Detect drift**: Player finds the speed and offset from the whole audio track. Pin a line you've lined up first and detection only finds the speed through it. To do it by hand, select a line that's in sync and click **Pin line**. Then drag a line far from the pin onto its sound, or pause where it's spoken, select it and click **Match to [time]**. Each match scales the timing around the pin and can be undone. **Ctrl+Left/Right** stretch the selected line while a line is pinned (Shift for finer steps), and **Done** or Escape finishes. Corrections beyond 10% are refused.

### Clip export

**Export Clip** in the File menu and the right-click menu exports the subtitle line on screen (or the one that just ended), the last 10, 20 or 60 seconds, or the range between bookmarks in the output you choose, straight to the clips folder (**Videos/Player Clips** unless changed in **Settings → Video → Screenshots and clips**), while playback continues. Press **Ctrl+Alt+E** or choose **Export Clip → Custom…** to open a trim panel below the video; playback pauses. Drag the start and end handles on the timeline of frames, drag the top of the highlighted range to move it, or drag the pictures to scrub. Scroll to pan or hold **Ctrl while scrolling** to zoom; **Fit selection**, **Full video** and the zoom buttons change the view. The start and end fields accept `mm:ss.mmm` or seconds (press Enter to apply), **− / +** move one frame and the target buttons set a boundary to the playhead. With the timeline focused, Left/Right move the last-dragged handle one frame, or one second with Shift. **Play selection** plays the range and stops at its end. **Mark Clip Start** (**Alt+[**) and **Mark Clip End** (**Alt+]**) set the range from the playhead. In the panel, **Subtitle line**, **Last 10 s**, **Last 20 s**, **Last 60 s** and **Bookmarks** select the same ranges as the menu, ready to adjust. Escape closes the panel; the range is kept for the file.

Choose the clip's name, the output (video and audio in one file, video only, audio only, or separate files) and an optional subtitle track, then **Choose folder & export…**. Each export goes into a new folder, with subtitles as a separate file that keeps their saved timing corrections: ASS for ASS and SSA tracks, with their styles, and SRT for other text tracks, as on macOS. Closing the panel during an export, or exporting from the menu, shows a pill above the controls with its progress and **×** to cancel; when it finishes, **Clip saved · Show** opens the folder. Cancelling or quitting stops ffmpeg at once and leaves no partial files. Exports use the ffmpeg the AppImage includes; a source build needs ffmpeg installed.

### Intros and outros

Player compares local audio fingerprints with nearby episodes and remembered ones, as on macOS, to find each episode's opening and ending theme. No setup is needed. While one plays, **Skip Intro** or **Skip Outro** appears over the video; click it or press **I** to jump to its end. The timeline marks detected intros and outros with dashes. If a detection is wrong, right-click the button and choose **Dismiss this intro** (or outro), or use **Dismiss Intro** / **Dismiss Outro** in the menu, which then read **Restore Intro Detection** / **Restore Outro Detection** to undo it. To skip them without pressing anything, turn on **Automatically skip intros** or **Automatically skip outros** in Settings; automatic skipping runs only during active playback and at most once per segment, so seeking back lets you watch it.

Detection needs ffmpeg, ffprobe and Chromaprint's `fpcalc`, which the AppImage includes. A source build uses the system's tools (`sudo apt install ffmpeg libchromaprint-tools` on Ubuntu); without them, playback works normally with no skip button. Fingerprints and dismissals are kept under `~/.local/share/Player/Intros`, separately from any macOS data for the same file.

### Sleep timer

Choose **Playback → Sleep Timer** in the menu bar, or **Sleep timer** in the right-click menu, to stop playback later: after 15, 30, 45, 60 or 90 minutes, **After this episode**, **After 2 episodes**, **After 3 episodes**, or **At end of folder**. The chosen option is checked and shows what is left, such as **30 min · 12 min left** or **After 2 episodes · 1 left**. Minutes count real time from when you set them, playing or paused. Episodes count only files that play to their end, starting with the current one; skipping with **N** or **P** or opening a file yourself doesn't count. Choose **Off** to cancel the timer.

While an episode or folder timer is set, each finished file loads the next one without asking. Your **When a file finishes** setting stays the same.

When the timer ends, Player fades out the sound, saves your progress and returns to **History** without loading another file. If playback is paused, Player goes straight to History. Select the file there to resume at your usual volume. Files that played to the end count as watched.

A minute before it stops, a notice over the video offers **+15 min** and **Cancel timer**. For an episode or folder timer it offers **+1 episode** instead, which plays the next file and stops at its end; it doesn't appear when there is no next file. In the mini player, the countdown takes the place of the time, with the same two buttons. Returning to History or quitting cancels the timer, and it isn't remembered for the next launch.

### Settings

Press **Ctrl+,** or choose **Settings…** from the menu. Changes apply immediately and are kept across launches.

- **Appearance:** System (follows GNOME), Light or Dark (the default), and the same themes as on macOS: Mineral (the default), Graphite, Paper and your saved themes. Selecting a theme applies it at once. **Customize…** saves a copy of a built-in theme, **Edit theme…** changes a saved one, and **Reset appearance** returns to Mineral in Dark mode, keeping saved themes.
- **Video rendering:** **Efficient** (the default), **High Quality**, or **Automatic**, which uses High Quality on AC power and Efficient on battery and switches when you plug or unplug; the on-screen indicator shows the active quality when it changes.
- **Playback behavior:** remember the volume between launches, and choose what happens when a file finishes (the same choice as in the menu).
- **Audio and subtitle choices:** remember the language and type of the tracks you pick for other files, see what is remembered, and clear it.
- **Intros and outros:** automatic skipping, the fingerprint storage limit (25 MB to 1,000 MB, or Don't save) with the space used, and **Clear stored fingerprints**, which keeps intros and outros you dismissed.
- **Even out loudness between videos** (Player 1.0, in **Settings → Playback → Audio**) plays each video at a similar level, measured in the background; music isn't changed. See the [desktop guide](../src/desktop/README.md#even-loudness-between-videos).
- **Restore playback defaults** resets everything on the Playback page; Appearance is unchanged.

Settings are stored separately from the macOS app's.

### File manager tags

On KDE Plasma, **Settings → File manager** offers the macOS Finder options for Dolphin. **Tag the last file played in each folder** moves a `last-seen` tag to the file you open and keeps your other tags. **Save watch progress in file comments** puts the watched percentage on the first line of the file's comment and keeps your other lines. Dolphin shows both in its Information panel. They are stored in the `user.xdg.tags` and `user.xdg.comment` extended attributes. Tags have no color on Linux. Both options are off by default. Turning one off leaves existing tags and comments in place. On a filesystem without extended attributes, Player skips them without a warning. GNOME Files can't show tags, so the page is hidden on other desktops.

### Storage

Progress is kept in the `user.406labs.player.playback` extended attribute of each file and under `$XDG_DATA_HOME/Player` (normally `~/.local/share/Player`), separately from any macOS progress for the same file. Picture in Picture and the online integrations are macOS-only for now.
