---
title: On Linux, Process.terminate() never stops a child started from a dispatch queue
date: 2026-12-11
category: runtime-errors
module: PlayerCore
problem_type: runtime_error
component: tooling
symptoms:
  - "Cancelling an ffmpeg run on Linux returns only after the child exits on its own; a test expecting a fast stop waited the full 30 s"
  - "A 4-second watchdog that calls terminate() does not stop a hung helper process on Linux"
  - The same code stops the child at once on macOS
root_cause: wrong_api
resolution_type: code_fix
severity: medium
retire_when: "swift-corelibs-foundation's Process resets the child's signal mask on Linux, so a terminate() issued from any thread stops a child started on a DispatchQueue (check with a child launched from DispatchQueue.global() that runs `sleep 30`, then terminate() it)"
tags: [linux, foundation, process, sigterm, sigkill, signal-mask, dispatch, ffmpeg, cancellation]
---

# On Linux, Process.terminate() never stops a child started from a dispatch queue

## Problem

`Process.terminate()` sends SIGTERM. On Linux, a child launched with Foundation's `Process` from a libdispatch worker thread inherits that thread's blocked-signal mask, which blocks SIGTERM. So `terminate()` does nothing, and cancellation or a timeout only "works" once the child finishes by itself. The history-frame extractor hit this while being shared with Linux (PR #22, pending merge).

## Symptoms

- A cancellation test for the history frame extractor took 30 s instead of under a second: the fake ffmpeg ran `sleep 30` and ignored the stop.
- The child's `SigBlk` line in `/proc/<pid>/status` showed SIGTERM blocked, as observed while debugging.
- The same code stops the child immediately on macOS.

## What Didn't Work

- Calling `process.terminate()` from the cancellation handler or from a `DispatchWorkItem` watchdog. Both send SIGTERM, which the child never receives.

## Solution

On Linux, stop the child with SIGKILL, which cannot be blocked; keep `terminate()` on macOS. `Sources/PlayerCore/HistoryStill.swift` does this in `stop(_:)`:

```swift
private static func stop(_ process: Process) {
    guard process.isRunning else { return }
    #if os(Linux)
    // The child inherits the dispatch thread's blocked signals, so SIGTERM would never arrive.
    kill(process.processIdentifier, SIGKILL)
    #else
    process.terminate()
    #endif
}
```

`Sources/PlayerCore/IntroAnalysis.swift` already escalated to SIGKILL one second after `terminate()`, which is why intro detection stops on Linux even though its first signal is ignored.

## Why This Works

Signal masks are inherited across `fork`/`exec`. Foundation on Linux does not reset the mask when it spawns the child, and libdispatch worker threads block some signals, including SIGTERM. SIGKILL cannot be blocked or caught, so it stops the child whatever mask it inherited.

## Prevention

- Any `Process` started on a `DispatchQueue` and stopped with `terminate()` has this bug on Linux. At the time of writing, `Sources/PlayerCore/ClipExport.swift` stops its ffmpeg with `process.terminate()`, and its cancellation test (`failureAndCancellationLeaveNoPartialOutputs`) takes about 30 s on Linux because of it. Clip export is not offered on Linux yet, so nobody sees it, but it will hang when it is.
- The recommended stronger fix is one shared "stop this child" helper in `PlayerCore` that SIGKILLs on Linux, used by the frame extractor, clip export, intro analysis and subtitle extraction, plus a test that a cancelled clip export returns within a few seconds. Both change product code, so they are left for whoever ports clip export.
- When you write a cancellation test for a helper process, assert how fast it returns, not just that it returns nil. A test that only checks the result passes while the child keeps running.
