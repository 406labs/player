# Fastest CPU code for subtitle generation and translation on Windows and Linux (#239, CPU part)

## Why

Generating and translating subtitles runs on the CPU on Windows and Linux. Both engines are built without SSE4.2, AVX, AVX2, FMA, F16C and BMI2 so they start on any 64-bit processor, which leaves most of a modern processor's speed unused. The user asked for the approach that gives the best result as a player, not the easiest one.

## Goals

- On Windows x64 and Linux x64, both helpers (`player-whisper`, `player-translate`) use the fastest code the processor and the operating system support, up to AVX-512 and AMX.
- They still start and work on any 64-bit x86 processor.
- Lay the ground for the GPU part of #239: a Vulkan backend should later be one more loadable library, skipped when the driver is missing.

## Non-goals

- The GPU itself (Vulkan, CUDA). It stays open in #239.
- macOS (Metal on Apple silicon already) and Windows ARM: unchanged.

## Anti-goals

- A helper that fails to start because of a missing or mismatched library.
- One engine loading the other engine's ggml.
- Slowing down or bloating playback: only the helpers change.

## Approaches

1. **Two copies of each helper** (baseline and x86-64-v3), Player picks one. Simple and static, but caps at AVX2, gives older AVX-only processors nothing, needs our own CPU detection, and a later Vulkan backend would have to be linked into the executable.
2. **ggml's dynamic CPU backends** (`GGML_BACKEND_DL` + `GGML_CPU_ALL_VARIANTS`). ggml builds 14 x86 variants (x64, sse42, sandybridge … zen4, sapphirerapids) as libraries and loads the best one for the processor at start. **Chosen** for the better result: finer selection, maintained detection, and the GPU backend fits the same mechanism.

Spike (Linux container, whisper.cpp at the pinned revision): it builds. The variants are 1.0–1.8 MB each, about 19 MB per engine with `libggml-base` and `libggml`. On a Core Ultra 9 185H ggml loaded `libggml-cpu-alderlake.so` (AVX2, AVX-VNNI). It only searches the executable's folder unless told otherwise.

## Design

- **Build.** On non-Apple x86_64, both engines build with `BUILD_SHARED_LIBS`, `GGML_BACKEND_DL` and `GGML_CPU_ALL_VARIANTS` on, `GGML_NATIVE` off. Elsewhere the current static build stays.
- **Keeping the engines apart.** The two engines pin different ggml revisions with the same library names, so each helper gets its own folder with its own ggml libraries:
  - Linux and the AppImage: `lib/player/whisper/` and `lib/player/translate/`, found through each helper's RPATH (`$ORIGIN/../lib/player/<engine>`).
  - Windows: `whisper\player-whisper.exe` and `translate\player-translate.exe` next to `player.exe`, each with its DLLs. A Windows program finds DLLs in its own folder. `player-translate` also needs Qt Core, so its folder gets its own copy (and whatever windeployqt says it needs).
  - Each helper loads its variants explicitly from its own library folder (`ggml_backend_load_all_from_path`), not from wherever it is started.
- **Finding the helpers.** `WhisperProtocol::executable()` looks in the new places first and falls back to the old one.
- **Packages.** MSI file list, `stage-windows.sh`, AppImage (`prepare-appimage.sh`), `install()` for the Linux package, and the checks that run `--version` on the helpers all move to the new layout. Each package check also asserts that a CPU variant loads.
- **Diagnostics.** Each helper reports which CPU variant it loaded (`--version` or the job log), so a bug report says which code ran.

## Verification

- Linux container: CTest, `smoke.sh`, and a check that each helper loads a variant other than `x64` on this machine, and only `x64` when the other variants are hidden.
- Windows VM: `ci.sh` (all steps, since the MSI changes). The VM's CPU flags decide which variant it loads.
- Speed: before and after, one transcription and one translation on this machine. That needs a small model download (Whisper tiny/base, tens of MB). Ask before downloading.
- macOS and Windows ARM: CI only, and they must be unchanged.

## Left to the builder

Exact folder names, how `--version` shows the variant, and whether Windows ARM later gets ARM variants too.
