#!/usr/bin/env bash
# Exercise the actual verifier, including Apple's physical /private/tmp alias.
set -euo pipefail
root=$(mktemp -d)
root=$(cd -P "$root" && pwd -P)
trap 'rm -rf -- "$root"' EXIT
mkdir "$root/physical path"
ln -s "$root/physical path" "$root/alias"
for location in "$root/physical path" "$root/alias"; do
  export TMPDIR="$location"
  # Separate empty trees force both compilations even though the paths alias.
  checker=$(mktemp -d "$location/checker.XXXXXX")
  cmake -S .agents/skills/c-cpp-project/tools -B "$checker" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release
  cmake --build "$checker" --target c-cpp
  ctest --test-dir "$checker" -R '^boundaries$' --no-tests=error --output-on-failure
done
