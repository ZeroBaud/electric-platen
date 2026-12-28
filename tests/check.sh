#!/bin/sh
# Sanitized builds and sample checks share six workers. --new-sums replaces saved.txt and looks.txt.
set -eu
cd "$(dirname "$0")/.."
exec python3 tests/check.py "$@"
