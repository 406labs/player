# Player versus VLC under lighter background load

Measured November 23, 2026. Three valid visible runs per app, approximately 40.2 seconds each. This supersedes the earlier loaded-system comparison as the latest matched result; it is not a controlled before/after optimization experiment.

| Metric | Player Efficient | VLC |
|---|---:|---:|
| Mean CPU, percent of one core | 10.31% | 9.14% |
| CPU range | 10.15–10.57% | 8.81–9.36% |
| Mean GPU execution / wall time | 3.09% | 2.08% |
| GPU range | 3.03–3.21% | 2.03–2.11% |

Player used **12.8% more process CPU** (1.17 percentage points of one core) and **48.7% more process GPU execution time** (1.01 percentage points). Both observed ranges were above VLC's. With only three trials this supports a consistent gap in this workload, not universal performance across media, displays, codecs, or quality modes. GPU time is not GPU capacity utilization, watts, or a battery-life percentage.

## Conditions and validity

- Normal installed apps, same 180.846-second local H.264/AAC/SubRip excerpt at 720×404 and 24000/1001 fps. Same native fullscreen display: 1512×949 points / 3024×1898 backing pixels. Muted, AC power, subtitles enabled, same segment sought to 30 seconds with at least five seconds settling. Small GUI/tool latency means Player's sample can start a few seconds later than VLC's RC-controlled seek.
- Player's saved Automatic preference was temporarily changed to Efficient for comparison. Automatic on AC ordinarily selects High Quality; these results do not describe that mode.
- Newly restarted installed Player includes the Automatic-mode card and the bundled optional-GPU-timer patch. Actual loaded-image maps, manifest hashes, and absence of timing/diagnostic environment switches were checked. No build, screenshot capture, stack sampling, forced draw timer, or smoke-test playback was used during resource windows.
- Order: Player 1, VLC 1, VLC 2, Player 2, Player 3, VLC 3. All 54 checkpoints across accepted runs passed foreground, onscreen fullscreen geometry, AC power, CPU validity, and absence of another playing Player. CPU/GPU counters were monotonic; Player's playback assertion was active at every checkpoint. VLC reported 971, 973, and 973 additional displayed frames and **zero additional lost frames**. Its stats span slightly more than the resource sample. Normal Player does not expose a live frame-drop counter, so no zero-drop claim is made for Player.
- One attempted Player 2 start failed the active/onscreen preflight, before resource collection. The app was activated with Launch Services, sought again, and rerun. This was a visibility rejection, not exclusion based on performance; the tool error is in the chat. No completed resource trial was discarded.
- Before/after process snapshots retain background load. OrbStack's after-run snapshots were 1.6–3.0% of a core; no Vite/Vitest-heavy work appeared among the saved leading processes. This is a lighter-load session, not an isolated or thermally controlled machine. Startup checks had 80–91% aggregate CPU idle, but those values were not sampled continuously during playback.
- WindowServer after-run snapshots were 44.5–48.5% with Player and 18.2–21.9% with VLC. This is an additional lead for a future matched compositor measurement. Snapshot CPU percentages are not interval process counters, and WindowServer serves the whole desktop; do not attribute that entire difference to Player or add it to these process totals. Other background work and desktop activity varied.
- CPU uses process user+system Mach ticks with the measured 125/3 timebase. GPU uses the measured PID's accumulated IORegistry execution time. Separate decoder services, WindowServer, display power, and unrelated processes are excluded. Whole-device IOReport counters are retained in raw output but cannot be assigned to either app. No controlled battery-discharge or total per-app watt measurement was performed.

## Interpretation versus prior results

The earlier loaded-system run found 9.62% versus 9.04% CPU (6.4% relative gap, overlapping ranges) and 2.97% versus 2.03% GPU time (46.5% gap). This lighter session finds a clearer CPU difference and a similar GPU gap. It does not establish that Player regressed: system scheduling, clock frequency, scene timing and background activity differed. The UI card adds event-driven feedback on AC transitions; no such transition occurred during these measurements.

## Restoration and evidence

Restored Automatic, volume/unmuted volume 70%, and the user's paused Suits S05E10 episode at approximately 21:29 in fullscreen; VLC was closed. The initial pause state was restored after a brief preparatory toggle. `restoration.json` records verification. `provenance.json` records binary/library/media hashes and ffprobe output. `summary.json`, `results.json`, six per-trial JSONL streams, per-trial metadata/loaded-image maps, and VLC playback logs retain evidence. Existing measurement and analysis scripts were copied here for reproducibility. Temporary fixture/helper paths still need recreation if removed.
