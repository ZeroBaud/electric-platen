#!/bin/sh
# Sanitized builds and sample checks share six workers. --new-sums replaces saved.txt.
set -eu
cd "$(dirname "$0")/.."
exec python3 tests/check.py "$@"
