#!/usr/bin/env bash
set -euo pipefail

# Hosted runners can hit shared registry limits. Try the same Docker Official
# Image on Hub, Google's cache and ECR Public before waiting for a retry.
pull_image() {
    local image=$1 source delay
    if docker image inspect "$image" >/dev/null 2>&1; then return 0; fi
    for delay in 0 30; do
        if ((delay)); then
            echo "All sources failed for $image. Retrying in ${delay}s." >&2
            sleep "$delay"
        fi
        for source in "$image" "mirror.gcr.io/library/$image" "public.ecr.aws/docker/library/$image"; do
            echo "Pulling $source"
            if docker pull "$source"; then
                if [[ $source != "$image" ]]; then docker tag "$source" "$image"; fi
                return 0
            fi
        done
    done
    echo "Failed to pull $image" >&2
    return 1
}

for image in "$@"; do
    pull_image "$image"
done
