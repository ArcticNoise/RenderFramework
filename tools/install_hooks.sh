#!/bin/sh
# Point this clone at the versioned pre-commit hook.
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"

chmod +x tools/githooks/pre-commit
git config core.hooksPath tools/githooks
echo "pre-commit hook installed (core.hooksPath=tools/githooks)"
