#!/usr/bin/env bash
set -euo pipefail
# Install the exact tested KiCad 10.0.9 CLI and official libraries on Ubuntu 24.04.
# Prefer Launchpad; if its file store no longer keeps 10.0.9, use the same
# checksum-pinned mirror. The installed command is verified below.

if [[ "$(uname -m)" != "x86_64" ]]; then
  echo 'kicad-linux.sh requires x86_64' >&2
  exit 1
fi
if [[ ! -r /etc/os-release ]] || ! grep -qx 'VERSION_CODENAME=noble' /etc/os-release; then
  echo 'kicad-linux.sh requires Ubuntu 24.04 (noble)' >&2
  exit 1
fi

work="${RUNNER_TEMP:-/tmp}/kicad-10.0.9-debs"
mkdir -p "$work"
launchpad='https://launchpad.net/~kicad/+archive/ubuntu/kicad-10.0-releases/+files'
mirror='https://github.com/lfarrand/kicad-packages/releases/download/kicad-10.0.9-ubuntu24.04-amd64'

# name|mirror-asset|sha256
packages=(
  'kicad_10.0.9~ubuntu24.04.1_amd64.deb|kicad_10.0.9.ubuntu24.04.1_amd64.deb|7cc9ee35db38fdb92b33e02fa856b51450031520dd5a7c5efddb49aad2a09a8b'
  'kicad-symbols_10.0.9~ubuntu24.04.1_all.deb|kicad-symbols_10.0.9.ubuntu24.04.1_all.deb|28562774d23a252523969140ed5d064768dccc6c5c7bc3b5e630e851927f55d3'
  'kicad-footprints_10.0.9~ubuntu24.04.1_all.deb|kicad-footprints_10.0.9.ubuntu24.04.1_all.deb|062897e26fff99950e58da3b8995a1c742576b9c439d647aaca73e2d2162c2e6'
  'kicad-templates_10.0.9~ubuntu24.04.1_all.deb|kicad-templates_10.0.9.ubuntu24.04.1_all.deb|78bb28b67bb8316ed1325a3046be29dd68dcfbab8178611e4b9aaddf8ab33ef2'
)

files=()
for entry in "${packages[@]}"; do
  IFS='|' read -r file asset sha <<< "$entry"
  out="$work/$file"
  if [[ ! -f "$out" ]] || ! echo "$sha  $out" | sha256sum -c --status; then
    curl -fL --retry 3 --retry-delay 5 -o "$out" "$launchpad/$file" ||
      curl -fL --retry 3 --retry-delay 5 -o "$out" "$mirror/$asset"
    echo "$sha  $out" | sha256sum -c -
  fi
  files+=("$out")
done

if [[ "$(id -u)" = 0 ]]; then
  sudo_cmd=()
else
  sudo_cmd=(sudo)
fi
"${sudo_cmd[@]}" env DEBIAN_FRONTEND=noninteractive apt-get update
"${sudo_cmd[@]}" env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${files[@]}"

if ! plain="$(kicad-cli version --format plain)"; then
  echo 'kicad-cli version --format plain failed' >&2
  exit 1
fi
if ! commit="$(kicad-cli version --format commit)"; then
  echo "kicad-cli version --format commit failed (plain: '$plain')" >&2
  exit 1
fi
if [[ "$plain" != '10.0.9' ]]; then
  echo "Ubuntu 24.04 KiCad package version mismatch: expected '10.0.9', got '$plain' (commit '$commit')" >&2
  exit 1
fi
# The Ubuntu 24.04 KiCad PPA package does not embed a source commit.
if [[ "$commit" != '0000000000000000000000000000000000000000' ]]; then
  echo "Ubuntu 24.04 KiCad package commit mismatch: expected 40 zeros, got '$commit' (plain '$plain')" >&2
  exit 1
fi
assert_executable() {
  if [[ ! -x "$1" ]]; then
    echo "Required KiCad executable is missing or not executable: $1" >&2
    exit 1
  fi
}
assert_file() {
  if [[ ! -f "$1" ]]; then
    echo "Required KiCad file is missing: $1" >&2
    exit 1
  fi
}
assert_executable /usr/bin/kicad-cli
assert_file /usr/share/kicad/template/sym-lib-table
assert_file /usr/share/kicad/template/fp-lib-table
assert_file /usr/share/kicad/symbols/Device.kicad_sym
assert_file /usr/share/kicad/footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod
printf '%s\n' "$plain"
