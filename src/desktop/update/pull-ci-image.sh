#!/usr/bin/env bash
# Fetch official Docker images before the tests so registry failures never retry a failed test.
set -euo pipefail

image=${1:?expected an official image and tag}
if docker image inspect "$image" >/dev/null 2>&1; then exit 0; fi

# Hosted runners can hit shared registry limits. Try all three sources
# for the same Docker Official Image before waiting for a single retry.
for delay in 0 30; do
    if ((delay)); then
        echo "::warning::All sources failed for $image. Retrying in ${delay}s."
        sleep "$delay"
    fi
    for source in "$image" "mirror.gcr.io/library/$image" "public.ecr.aws/docker/library/$image"; do
        echo "Pulling $source"
        if docker pull "$source"; then
            if [[ $source != "$image" ]]; then docker tag "$source" "$image"; fi
            exit 0
        fi
    done
done
echo "Failed to pull $image" >&2
exit 1
