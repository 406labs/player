#!/bin/bash
# Run every documented smoke-test variant and report all failures at the end,
# so one broken check doesn't hide the rest. Used by CI on the macOS runner.
set -uo pipefail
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

failed=()
for variant in "${variants[@]}"; do
    label="${variant:-default}"
    echo "::group::smoke ${label}"
    # shellcheck disable=SC2086
    if ./scripts/smoke-test.sh $variant; then
        echo "::endgroup::"
    else
        echo "::endgroup::"
        echo "::error::smoke ${label} failed"
        failed+=("$label")
    fi
done

if [ ${#failed[@]} -gt 0 ]; then
    printf 'Failed smoke variants:\n'
    printf '  %s\n' "${failed[@]}"
    exit 1
fi
echo "All ${#variants[@]} smoke variants passed."
