#!/usr/bin/env bash
set -euo pipefail

if apt-get update --error-on=any; then exit 0; fi

# A mirror can serve a signed Release file before its package indexes have synced.
# Switch only the main archive in disposable Docker containers. Keep Ubuntu's
# signing keys and the security and ports repositories unchanged.
# Ubuntu 22.04 lists its sources in sources.list, later releases in ubuntu.sources.
sources=/etc/apt/sources.list.d/ubuntu.sources
[[ -f $sources ]] || sources=/etc/apt/sources.list
if [[ -f /.dockerenv && -f $sources ]] && grep -Fq '://archive.ubuntu.com/' "$sources"; then
    echo "::warning::Ubuntu index refresh failed. Retrying with the Azure mirror."
    sed -i 's|://archive\.ubuntu\.com/|://azure.archive.ubuntu.com/|g' "$sources"
else
    echo "::warning::Ubuntu index refresh failed. Retrying in 15 seconds."
    sleep 15
fi
apt-get update --error-on=any
