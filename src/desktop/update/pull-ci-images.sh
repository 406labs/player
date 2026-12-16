#!/usr/bin/env bash
set -euo pipefail

# Match docker run's cache behavior. Docker also publishes its official images
# on ECR Public, so a Docker Hub outage needn't block the Linux checks.
for image in "$@"; do
    if docker image inspect "$image" >/dev/null 2>&1 || docker pull "$image"; then
        continue
    fi
    mirror="public.ecr.aws/docker/library/$image"
    echo "Docker Hub pull failed. Trying $mirror" >&2
    docker pull "$mirror"
    docker tag "$mirror" "$image"
done
