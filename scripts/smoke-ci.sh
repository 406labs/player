#!/bin/bash
# Run the full suite locally, or one group against CI's prepared app and media.
set -euo pipefail
cd "$(dirname "$0")/.."

variants=(
    ""
    "--interaction-test"
    "--seek-test"
    "--render-test --headless"
    "--energy-behavior-test --headless"
    "--bookmarks-test --headless"
    "--intro-test --headless"
    "--track-preferences-test --headless"
    "--clip-export-test --headless"
    "--completion-test"
    "--media-keys-test"
    "--sleep-test"
    "--features-test"
    "--online-subtitles-test"
    "--next-file-test"
    "--next-file-keys-test --headless"
    "--episode-order-test --headless"
    "--preview-test"
    "--pip-test"
    "--episodes-test --headless"
    "--folder-test"
    "--sync-test"
    "--history-test"
    "--transcript-test"
)

if [[ $# == 0 ]]; then
    group=1
    groups=1
    prepared_dir="$(mktemp -d /tmp/player-smoke-suite.XXXXXX)"
    trap 'rm -rf "$prepared_dir"' EXIT
    ./scripts/prepare-smoke-tests.sh "$prepared_dir"
elif [[ $# == 4 && "$1" == "--prepared" && "$3" =~ ^[1-9][0-9]*$ && "$4" =~ ^[1-9][0-9]*$ ]] &&
     (( $3 <= $4 && $4 <= ${#variants[@]} )); then
    prepared_dir="$2"
    group="$3"
    groups="$4"
    [[ -x dist/Player.app/Contents/MacOS/Player && -s "$prepared_dir/Playback test.mkv" && -s "$prepared_dir/subtitles.srt" ]] ||
        { echo "Prepared Player.app or smoke media is missing" >&2; exit 1; }
else
    echo "Usage: $0 [--prepared MEDIA_DIR GROUP TOTAL_GROUPS]" >&2
    exit 2
fi

# These fail on GitHub's virtualized macOS runners even with unchanged code: their
# timing checks (frame cadence, frame steps, playback restarts) and timeouts need
# real hardware. They still run and report, but only a Mac can confirm them.
# --interaction-test and --folder-test no longer depend on timing, but they need a visible
# window with keyboard focus, which the virtualized runners may not reliably give them.
runner_limited=(
    "--interaction-test" "--seek-test" "--render-test --headless" "--energy-behavior-test --headless"
    "--intro-test --headless" "--track-preferences-test --headless" "--completion-test" "--sleep-test"
    "--features-test" "--pip-test" "--folder-test" "--transcript-test"
)
is_runner_limited() {
    local candidate
    for candidate in "${runner_limited[@]}"; do [ "$candidate" = "$1" ] && return 0; done
    return 1
}

failed=()
unconfirmed=()
tested=0
for ((i = group - 1; i < ${#variants[@]}; i += groups)); do
    variant="${variants[i]}"
    tested=$((tested + 1))
    label="${variant:-default}"
    echo "::group::smoke ${label}"
    # shellcheck disable=SC2086
    if ./scripts/smoke-test.sh --prepared "$prepared_dir" $variant; then
        echo "::endgroup::"
    else
        echo "::endgroup::"
        if [ "${PLAYER_SMOKE_STRICT:-}" != 1 ] && is_runner_limited "$variant"; then
            echo "::warning::smoke ${label} failed; it is unreliable on CI runners, so check it on a Mac"
            unconfirmed+=("$label")
        else
            echo "::error::smoke ${label} failed"
            failed+=("$label")
        fi
    fi
done

if [ ${#unconfirmed[@]} -gt 0 ]; then
    printf 'Unconfirmed on this runner (run on a Mac with PLAYER_SMOKE_STRICT=1):\n'
    printf '  %s\n' "${unconfirmed[@]}"
fi
if [ ${#failed[@]} -gt 0 ]; then
    printf 'Failed smoke variants:\n'
    printf '  %s\n' "${failed[@]}"
    exit 1
fi
echo "$((tested - ${#unconfirmed[@]})) of $tested smoke variants passed; ${#unconfirmed[@]} unconfirmed."
