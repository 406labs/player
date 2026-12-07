#!/bin/bash
# Run the shared and Linux test suites.
set -euo pipefail
cd "$(dirname "$0")/.."
swift test "$@"
