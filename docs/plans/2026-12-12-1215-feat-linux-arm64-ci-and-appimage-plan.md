---
title: Linux ARM64 CI and AppImage Releases - Plan
type: feat
date: 2026-12-12
topic: linux-arm64-ci-and-appimage
artifact_contract: ce-unified-plan/v1
product_contract_source: ce-brainstorm
execution: code
---

# Linux ARM64 CI and AppImage Releases - Plan

## Goal Capsule

- **Objective:** Linux users on ARM64 machines can download a tested Player AppImage from each release, and Linux changes are tested on ARM64 before they merge. This plan covers issue #25 only; other Linux issues (#27) and the macOS release are not active scope.
- **Product authority:** the repository owner. Release asset names and install wording follow the existing x86_64 ones.
- **Means:** a two-architecture matrix in the Linux CI job and in the Linux release job (KTD1, KTD2).
- **Execution profile:** one pull request from a new branch created from `main`, closing #25. Configuration and docs only; no Swift or C code changes.
- **Stop conditions:** stop and ask if the ARM64 runner label is unavailable to the organization, or if an ARM64-only test failure appears that needs a code fix (that becomes its own issue).
- **Container checks:** none needed beyond YAML validation; ARM64 is verified in CI only, never by local emulation.
- **Finishes and ships:** the implementing agent opens the PR and confirms both Linux jobs pass in its CI. The owner merges and decides whether to try a pre-release before the next real release.
- **Open blockers:** none.

---

## Product Contract

Product Contract preservation: Product Contract unchanged. The two Deferred-to-Planning questions are answered by KTD1 (matrix and job names) and KTD2 (release setup works unchanged on ARM64); they were removed.

### Summary

Every pull request that touches Linux runs the same Linux build, test suite and headless graphics check on a native ARM64 runner as on x86_64. Every release publishes an aarch64 AppImage with its SHA-256 checksum next to the x86_64 one, each built and checked on its own, and the install instructions name both.

### Problem Frame

Issues #26 and #30 were found and fixed for ARM64 machines, such as Ubuntu ARM64 in a UTM VM, yet releases only ship `Player-<version>-Linux-x86_64.AppImage`. ARM64 users must build Player from source. CI runs Linux only on x86_64, so an ARM64-only failure would first appear after a release. The packaging script (`scripts/package-appimage.sh`) already names its output after `uname -m` and fetches the matching `linuxdeploy`, but nothing runs it on ARM64.

### Key Decisions

- **Full parity on pull requests.** The ARM64 job runs the same build, the full Linux suite and the headless graphics check as x86_64, not a subset. Governs R1, R2. (session-settled: user-directed — chosen over building and running only the graphics check on ARM64, or testing ARM64 only at release: catches ARM-only failures before release, and the runners are free for this public repository)
- **Architectures publish independently.** An ARM64 packaging failure leaves the release without the ARM64 AppImage and its job red for a rerun; x86_64 and macOS still publish. Governs R5. (session-settled: user-directed — chosen over all-or-nothing Linux assets: a fault on one architecture does not hold back the others)

### Requirements

**Pull request CI**

- R1. Every pull request that runs the Linux CI job also runs it on a native ARM64 runner: the Linux build, `scripts/test-linux.sh` and `scripts/test-linux-graphics.sh`, in the `swift:6.2-noble` image with the same packages.
- R2. The ARM64 job follows the same change gating as the x86_64 one (`scripts/ci-platforms.sh`): skipped when the change does not touch Linux, run otherwise.
- R3. The x86_64 Linux job is unchanged in what it runs.

**Releases**

- R4. Each release publishes `Player-<version>-Linux-aarch64.AppImage` and its `.sha256` next to the x86_64 files, built on Ubuntu 24.04 (the `swift:6.2-noble` image) on a native ARM64 runner.
- R5. Each architecture builds, checks and uploads on its own; one failing never blocks or removes the other's files.
- R6. Before upload, the ARM64 AppImage passes the same checks as x86_64: it starts with no system libmpv, ffmpeg or Chromaprint, and its bundled ffmpeg, ffprobe and fpcalc run using only bundled libraries.
- R7. The x86_64 AppImage keeps its name, contents and checks.

**Install instructions**

- R8. The release notes and the README name both AppImages and state each one's requirement: a 2024-or-later x86_64 or aarch64 distribution (Ubuntu 24.04, Fedora 40 or newer).

### Acceptance Examples

- AE1. **Covers R1, R2.** A pull request that edits `Sources/PlayerGTK` shows both "Build and test (Linux)" and its ARM64 counterpart; one that edits only `Sources/Player` (macOS) skips both.
- AE2. **Covers R4, R6.** Releasing `v0.4.0` adds `Player-0.4.0-Linux-aarch64.AppImage` and `Player-0.4.0-Linux-aarch64.AppImage.sha256`, and the AppImage prints its version on an ARM64 machine with no libmpv installed.
- AE3. **Covers R5.** If the ARM64 release job fails, the release still has the macOS and x86_64 files, and rerunning the ARM64 job adds its files without touching the others.

### Scope Boundaries

- Testing the release workflow with a pre-release tag before a real release: the owner decides at release time; no separate dry-run mode is built here.
- Emulated ARM64 builds or tests on the developer's machine: verification is in CI only.
- 32-bit ARM, other architectures, Flatpak or other package formats.
- macOS release jobs and assets are unchanged.
- The virtual-GPU fence hang (#27) and other ARM64 runtime faults.

### Dependencies / Assumptions

- GitHub's `ubuntu-24.04-arm` hosted runners are available to the `406labs` organization for this public repository.
- The `swift:6.2-noble` image, the CI apt packages, `linuxdeploy` (continuous build) and the pinned `linuxdeploy-plugin-gtk` all exist for aarch64. The script already fetches `linuxdeploy-$(uname -m)`.

### Sources / Research

- Issue #25: acceptance criteria and the earlier local ARM64 validation (221 headless tests on an ARM64 VM).
- `.github/workflows/ci.yml`: the `build_linux` job (container `swift:6.2-noble`, apt list, build, `test-linux.sh`, `test-linux-graphics.sh`).
- `.github/workflows/release.yml`: the `linux-appimage` job, its startup check without system libraries, the upload, and the install notes naming only x86_64.
- `scripts/package-appimage.sh`: output name and `linuxdeploy` download use `uname -m`; the header comment still says x86_64.
- `scripts/ci-platforms.sh`: Linux change gating.
- `README.md`: Linux install line names only the x86_64 AppImage.
- `docs/solutions/developer-experience/reproducing-linux-rendering-faults-headlessly.md`: the headless graphics check's environment, which now also runs on ARM64.

---

## Planning Contract

### Key Technical Decisions

- KTD1. **A matrix inside the existing `build_linux` job, keeping its x86_64 name.** The job gains `strategy.matrix.include` entries for `ubuntu-24.04` and `ubuntu-24.04-arm`, with `fail-fast: false` and a `name` expression that keeps "Build and test (Linux)" for x86_64 and reads "Build and test (Linux, ARM64)" for ARM64. The existing `needs: changes` and `if:` gate apply to both entries, so R2 holds without touching `scripts/ci-platforms.sh`. The `main` ruleset has no required status checks (checked: deletion, non-fast-forward, pull request review, linear history only), so a new job name cannot block merges. Instantiates R1, R2, R3.
- KTD2. **The same matrix in `release.yml`'s `linux-appimage` job, with no other setup changes.** `swift:6.2-noble` is multi-architecture, so `container:` pulls the arm64 image on the ARM64 runner. The GitHub CLI apt line already uses `dpkg --print-architecture`. `scripts/package-appimage.sh` already names its output and fetches `linuxdeploy` from `uname -m`, so `aarch64` follows. The per-entry upload uses `gh release upload --clobber` on that entry's own files, and `fail-fast: false` keeps entries independent. Instantiates R4, R5, R6, R7.
- KTD3. **Install wording names both files once, in each place.** The release notes heredoc in `release.yml` and the Linux line in `README.md` list `Player-<version>-Linux-x86_64.AppImage` and `Player-<version>-Linux-aarch64.AppImage` with one shared requirement sentence. The notes are written by the macOS `release` job before either Linux job runs, and R5 allows one architecture to be missing, so the notes say each AppImage is attached once its build finishes rather than promising both. The header comment of `scripts/package-appimage.sh` drops "x86_64". Instantiates R8.

### Assumptions

- JavaScript actions (`actions/checkout@v4`) run inside a glibc container on GitHub's ARM64 runners, as they do on x86_64.
- The full Linux suite and graphics check pass on ARM64 as they did in the earlier VM validation (221 tests) and on x86_64 now. A failure that needs a code fix is a stop condition, not part of this plan.

### Risks

| Risk | Mitigation |
|---|---|
| The release changes run only at release time | Both entries share every step with the PR-tested CI job except packaging and upload. The owner can run the existing `workflow_dispatch` rebuild on a pre-release tag before a real release. |
| `linuxdeploy` continuous or the pinned GTK plugin misbehaves on aarch64 | The release entry's startup and bundled-tool checks fail before upload, and R5 keeps x86_64 unaffected. |
| ARM64 runner queueing delays PR checks | The jobs run in parallel. A long queue is visible in the PR and does not affect x86_64 results. |

---

## Implementation Units

### U1. Run the Linux CI job on ARM64 too

**Goal:** every Linux-touching pull request runs the full Linux job on x86_64 and ARM64.

**Requirements:** R1, R2, R3; KTD1. Full parity follows the Key Decision that governs R1 and R2.

**Dependencies:** none.

**Files:**
- `.github/workflows/ci.yml`

**Approach:**
1. Add `strategy: { fail-fast: false, matrix: { include: [...] } }` to `build_linux` with a runner and a display name per architecture.
2. Set `runs-on` and `name` from the matrix entry, keeping "Build and test (Linux)" for x86_64.
3. Leave `container`, the apt list and the three steps unchanged.

**Patterns to follow:** the existing `build_linux` job and the `changes` gate.

**Test expectation:** none -- CI configuration. Replacement verification: YAML parses locally, and this PR's own CI shows both Linux jobs, since a change under `.github/` makes `scripts/ci-platforms.sh` enable every platform.

**Verification:** both "Build and test (Linux)" and "Build and test (Linux, ARM64)" pass on this PR.

### U2. Publish an aarch64 AppImage with each release

**Goal:** each release adds a checked aarch64 AppImage and checksum, independently of x86_64, and the install text names both.

**Requirements:** R4, R5, R6, R7, R8; KTD2, KTD3. Independent publishing follows the Key Decision that governs R5.

**Dependencies:** U1 (so the ARM64 container path is proven in CI first).

**Files:**
- `.github/workflows/release.yml` (matrix on `linux-appimage`; release notes)
- `README.md` (Linux install line)
- `scripts/package-appimage.sh` (header comment only)

**Approach:**
1. Add the same two-entry matrix to `linux-appimage`, with `fail-fast: false`, `runs-on` from the entry and a name per architecture.
2. Keep the build, check and upload steps unchanged; they already work per architecture.
3. Rewrite the Linux paragraph of the notes heredoc and the README line per KTD3.

**Patterns to follow:** the existing `linux-appimage` job; the README's current Linux sentence.

**Test expectation:** none -- release configuration and docs. Replacement verification: YAML parses locally. The packaging path itself is exercised at release time, or earlier by the owner through a pre-release tag (see Risks).

**Verification:** YAML parses; a review of the matrix confirms each entry uploads only its own `dist/*.AppImage` files; README and notes name both files.

---

## Verification Contract

| Check | Command or action | Proves |
|---|---|---|
| YAML validity | Parse both workflow files with a YAML parser | U1, U2 syntax |
| PR CI | Both Linux jobs green on this PR; macOS jobs green | R1, R2 (both run when Linux is touched), R3 |
| Gating | Covered by the existing `changes` job: the ARM64 entry shares `needs` and `if` with x86_64 | R2, AE1 |
| Release (owner, optional) | `workflow_dispatch` rebuild of a pre-release tag | R4–R7, AE2, AE3 |

---

## Definition of Done

- R1–R8 are met in configuration and docs; AE1 holds on this PR's checks.
- Both Linux jobs and the macOS jobs pass on the PR.
- The owner knows the release path is first exercised at the next release or a pre-release tag.
- No experimental or abandoned code from approaches that did not pan out remains in the diff.
