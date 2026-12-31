# Fastest CPU code for the subtitle helpers — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Windows x64 and Linux x64, `player-whisper` and `player-translate` load the fastest ggml CPU variant the processor supports, and still run on any x86-64 processor.

**Architecture:** Both engines build ggml with `GGML_BACKEND_DL` and `GGML_CPU_ALL_VARIANTS`. Their shared base libraries get engine-specific names (`whisper-ggml*`, `translate-ggml*`) so they can sit side by side. Each engine's CPU variants go in its own folder (`whisper-cpu/`, `translate-cpu/`), which the helper loads explicitly at start. macOS and ARM keep today's static build.

**Tech Stack:** CMake (FetchContent / ExternalProject), whisper.cpp at the pinned revision, llama.cpp v1.2.0, ggml backend registry API, MSYS2 (Windows), AppImage, WiX v5.

**Spec:** `docs/superpowers/specs/2026-12-28-cpu-variants-design.md`

## Global Constraints

- Cache option `PLAYER_GGML_VARIANTS`, default ON only when `NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"`. With it OFF the build stays as today (static, no variants).
- `GGML_NATIVE OFF` always. Do not set `GGML_SSE42/AVX/AVX2/BMI2/FMA/F16C` when variants are on (ggml sets them per variant); keep them OFF in the static build.
- Output names: whisper's `ggml` → `whisper-ggml`, `ggml-base` → `whisper-ggml-base`; translation's `ggml` → `translate-ggml`, `ggml-base` → `translate-ggml-base`. Variant files keep ggml's names (`ggml-cpu-<variant>`) inside `whisper-cpu/` and `translate-cpu/`.
- Helpers stay separate processes. Playback (`player`) never links ggml.
- No model downloads at build time. The speed measurement in Task 5 downloads one Whisper tiny model (about 31 MB) once, outside the repo.

## Review Focus

1. **The variants folder is missing or empty** (broken install, antivirus quarantine): the helper must say so and exit with an error, never crash or run with no CPU backend. Tested in Task 1.
2. **Only the baseline variant can load** (a processor without SSE4.2/AVX): the helper must load `x64` and work. Tested in Task 1 with a folder holding only `ggml-cpu-x64`.
3. **Both engines installed side by side** (Windows folder, AppImage, .deb): each must load its own ggml, never the other's. Tested in Task 4 by running both `--version` from the staged package.
4. **Windows signing**: every new DLL must be signed like the executables. Covered in Task 4.
5. **Upgrade over an older install**: old single-file helpers are replaced in place; nothing old shadows the new libraries. Covered by the MSI step in Task 4 (`ci.sh msi`).

---

### Task 1: Load the CPU variants in each helper and report them

**Files:**
- Create: `src/desktop/CpuBackend.h`
- Modify: `src/desktop/WhisperHelper.cpp` (`--version` at line ~290, startup before model load)
- Modify: `src/desktop/translation/TranslateHelper.cpp` (`--version` at line ~210, before `llama_backend_init()` at ~182)
- Test: `src/desktop/WhisperHelperTests.cpp`

**Interfaces:**
- Produces (in `CpuBackend.h`, header-only, no Qt in the ggml calls):
  - `namespace CpuBackend { bool load(const char *engine); std::string features(); }`
  - `load(engine)`: with `PLAYER_GGML_VARIANTS` defined, calls `ggml_backend_load_all_from_path()` on the first existing folder among `$PLAYER_GGML_CPU_DIR` (tests only), `<exe dir>/<engine>-cpu`, `<exe dir>/../lib/player/<engine>-cpu`. Returns whether a CPU device is registered afterwards (`ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU)`). Without the define it returns `true` and does nothing.
  - `features()`: the enabled feature names from the CPU backend's `ggml_backend_get_features` proc address, space-separated, e.g. `"SSE3 SSSE3 AVX AVX2 F16C FMA BMI2"`. Empty when no CPU backend.
- Helper behavior: `--version` prints `Player Whisper <ver> (CPU: <features>)` / `Player Translate <ver> (CPU: <features>)` and exits 1 with `No CPU backend in <folder>` on stderr when `load()` fails. A job that cannot load sends the existing `fail("backend")`.

- [ ] **Step 1: Write the failing tests** in `WhisperHelperTests.cpp`:
  - `version names the CPU features`: `--version` exits 0 and stdout matches `^Player Whisper .+ \(CPU: [A-Z0-9_ ]+\)$`.
  - Only when the build defines `PLAYER_GGML_VARIANTS`: `a missing variants folder fails clearly`: `PLAYER_GGML_CPU_DIR=<empty temp dir>` → exit code 1, stderr contains `No CPU backend`.
  - Same condition: `the baseline variant alone works`: temp dir with only `ggml-cpu-x64` copied from `whisper-cpu/` → exit 0, `(CPU: ` present, and no `AVX2` in the features.
- [ ] **Step 2: Run** `ctest --test-dir /build -R whisper-helper --output-on-failure` in the container. Expected: FAIL on the first test (no `(CPU:` yet).
- [ ] **Step 3: Implement `CpuBackend.h`** and call `CpuBackend::load("whisper")` / `load("translate")` first thing in each helper's `main`, before `--version` handling. Translation includes it as `../CpuBackend.h`.
- [ ] **Step 4: Run the tests again.** Expected: PASS (the variant-only tests are skipped until Task 2 defines `PLAYER_GGML_VARIANTS`).
- [ ] **Step 5: Commit** `Report which CPU features the subtitle helpers use (#239)`.

### Task 2: Build whisper with its CPU variants

**Files:**
- Modify: `src/desktop/Whisper.cmake`
- Test: `WhisperHelperTests.cpp` (the variant tests from Task 1 now run)

**Interfaces:**
- Consumes: `CpuBackend::load("whisper")` from Task 1.
- Produces: in the build directory, next to `player-whisper`: `[lib]whisper.{so,dll}`, `[lib]whisper-ggml.{so,dll}`, `[lib]whisper-ggml-base.{so,dll}`, and `whisper-cpu/[lib]ggml-cpu-*.{so,dll}` (14 variants). The cache option `PLAYER_GGML_VARIANTS` (defined in `Whisper.cmake`), and `target_compile_definitions(player-whisper PRIVATE PLAYER_GGML_VARIANTS)` when ON.

- [ ] **Step 1:** Define the option, then in `player_whisper()`, when it is ON: `BUILD_SHARED_LIBS ON`, `GGML_BACKEND_DL ON`, `GGML_CPU_ALL_VARIANTS ON`, skip the instruction OFF loop. Set `CMAKE_LIBRARY_OUTPUT_DIRECTORY` to `${CMAKE_CURRENT_BINARY_DIR}/whisper-cpu` and `CMAKE_RUNTIME_OUTPUT_DIRECTORY` to `${CMAKE_CURRENT_BINARY_DIR}` before `FetchContent_MakeAvailable`. Afterwards set `OUTPUT_NAME` on `ggml` and `ggml-base`, and `LIBRARY_OUTPUT_DIRECTORY` back to the binary dir for `whisper`, `ggml`, `ggml-base` (only the `MODULE` variants stay in `whisper-cpu/`).
- [ ] **Step 2:** `player-whisper` gets `BUILD_RPATH`/`INSTALL_RPATH` `$ORIGIN;$ORIGIN/../lib/player` on Linux.
- [ ] **Step 3: Add the test** `the best variant loads` to `WhisperHelperTests.cpp`: on Linux, when `/proc/cpuinfo` lists `avx2`, the features include `AVX2` (the static build has AVX2 off, so this proves a variant loaded). Run in the container: build, then `ctest -R whisper-helper`. Expected: PASS, including the variant tests.
- [ ] **Step 4:** Confirm the static path still works: configure a second build directory with `-DPLAYER_GGML_VARIANTS=OFF`, build `player-whisper`, run `ctest -R whisper-helper`. Expected: PASS, variant-only tests skipped, no `whisper-cpu/` folder.
- [ ] **Step 5: Commit** `Build the speech engine with every CPU variant on x86-64 (#239)`.

### Task 3: Build the translation engine with its CPU variants

**Files:**
- Modify: `src/desktop/translation/CMakeLists.txt`, `src/desktop/Translation.cmake`
- Test: `src/desktop/LocalTranslationTests.cpp` (one check on `--version` of the helper it already receives as an argument)

**Interfaces:**
- Consumes: `CpuBackend::load("translate")`; `PLAYER_GGML_VARIANTS` passed to the ExternalProject as `-DPLAYER_GGML_VARIANTS=${PLAYER_GGML_VARIANTS}`.
- Produces: next to `player-translate`: `[lib]llama.{so,dll}`, `[lib]translate-ggml.{so,dll}`, `[lib]translate-ggml-base.{so,dll}`, `translate-cpu/[lib]ggml-cpu-*`. `Translation.cmake` exposes them as `translation_libraries` (list of paths) and `translation_variants_dir` for packaging, and adds them to `BUILD_BYPRODUCTS`.

- [ ] **Step 1: Write the failing test** in `LocalTranslationTests.cpp`: `the translation helper uses the best variant` — `<helper> --version` stdout matches `^Player Translate .+ \(CPU: [A-Z0-9_ ]+\)$`, and on Linux, when `/proc/cpuinfo` lists `avx2`, the features include `AVX2`.
- [ ] **Step 2: Run** `ctest -R local-translation`. Expected: FAIL on `AVX2` (the translation engine is still the static build without it).
- [ ] **Step 3: Implement** the same switches as Task 2 inside the translation project, guarded by `PLAYER_GGML_VARIANTS`, with `translate-` names and `translate-cpu/`. Linux RPATH `$ORIGIN;$ORIGIN/../lib/player`.
- [ ] **Step 4: Run** the full CTest in the container. Expected: all pass. `player-whisper --version` and `player-translate --version` both run from the same build directory, each naming its features.
- [ ] **Step 5: Commit** `Build the translation engine with every CPU variant on x86-64 (#239)`.

### Task 4: Package the libraries and variants

**Files:**
- Modify: `src/desktop/CMakeLists.txt:349-350` (`install()`), `src/desktop/update/prepare-appimage.sh:260`, `src/desktop/stage-windows.sh:12,59-66`, `src/desktop/update/prepare-msi.ps1:23-26`, `src/desktop/qualify.sh:51-52`, `.github/workflows/build-player.yml:131-143`

**Interfaces:**
- Consumes: Task 2 and 3 outputs and `translation_libraries` / `translation_variants_dir`.
- Produces, per package:
  - Linux .deb (`install()`): helpers in `bin/`, base libraries in `lib/player/`, variants in `lib/player/whisper-cpu/` and `lib/player/translate-cpu/`.
  - AppImage: the same under `usr/`.
  - Windows folder and MSI: base DLLs next to `player.exe`, variants in `whisper-cpu\` and `translate-cpu\`.

- [ ] **Step 1:** `install()` the shared libraries and both variant folders (only when variants are on). Extend the removal check in `build-player.yml:142-143` to `lib/player`.
- [ ] **Step 2:** AppImage: copy the libraries to `usr/lib/player/` and the two folders under it.
- [ ] **Step 3:** `stage-windows.sh`: copy the DLLs and folders before the import-resolution loop; sign every `*.exe` and `*.dll` we built (helpers, `whisper*.dll`, `llama.dll`, `*-ggml*.dll`, all variants) in the signing loop. `prepare-msi.ps1`: require `whisper-cpu\` and `translate-cpu\` to hold at least one `ggml-cpu-*.dll`.
- [ ] **Step 4:** Every `--version` check in `stage-windows.sh`, `qualify.sh`, `build-player.yml` and `prepare-dmg.sh`/`stage-macos.sh` must also require `(CPU: ` in the output, so a package that cannot load a variant fails its check.
- [ ] **Step 5: Verify** Linux: CTest + `smoke.sh` in `player-qt-ci:26.04`, then build the .deb with `cpack` (or the workflow's command) and run both installed helpers' `--version`. Windows VM: `ci.sh` with all three steps (qualify, rehearse, msi). Expected: all green; the staged folder's helpers print features.
- [ ] **Step 6: Commit** `Ship the CPU variants with the Windows and Linux packages (#239)`.

### Task 5: Measure and document

**Files:**
- Modify: `src/desktop/README.md` (hardware guidance for subtitle generation)

- [ ] **Step 1:** Download `ggml-tiny-q5_1.bin` once to `~/.cache/player-bench/` (outside the repo).
- [ ] **Step 2:** In the container, run `whisper-bench -m <model> -t 4` from the spike build twice: with only `ggml-cpu-x64` available, and with all variants. Record encoder ms for each.
- [ ] **Step 3:** Add one short paragraph to the README's subtitle generation section: Windows and Linux use the fastest instructions the processor supports, the measured speedup on this machine, and that the GPU is still Mac-only (#239).
- [ ] **Step 4: Commit** `Say how much faster subtitles are generated on modern processors (#239)`.
