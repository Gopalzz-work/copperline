#!/usr/bin/env bash
# Exercise the actual verifier, including Apple's physical /private/tmp alias.
set -euo pipefail
checker=${1:-checker}
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
mkdir "$root/physical path"
ln -s "$root/physical path" "$root/alias"
for location in "$root/physical path" "$root/alias"; do
  TMPDIR="$location" ctest --test-dir "$checker" -R '^boundaries$' \
    --no-tests=error --output-on-failure
done
