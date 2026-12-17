#!/usr/bin/env bash
# Fetch official Docker images before the tests so registry failures never retry a failed test.
set -euo pipefail

image=${1:?expected an official image and tag}
if ! docker pull "$image"; then
    mirror="mirror.gcr.io/library/$image"
    echo "::warning::Docker Hub could not serve $image. Trying $mirror."
    docker pull "$mirror"
    docker tag "$mirror" "$image"
fi
