#!/bin/sh
# Point this clone at the versioned pre-commit hook.
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"

chmod +x tools/hooks/pre-commit
git config core.hooksPath tools/hooks
echo "pre-commit hook installed (core.hooksPath=tools/hooks)"
