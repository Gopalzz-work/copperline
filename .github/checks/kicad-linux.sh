#!/usr/bin/env bash
set -euo pipefail
# Install the exact tested KiCad 10.0.8 CLI and official libraries on Ubuntu 24.04.
# Prefer Launchpad; if its file store no longer keeps 10.0.8, use the same
# checksum-pinned mirror. The installed command is verified below.

if [[ "$(uname -m)" != "x86_64" ]]; then
  echo 'kicad-linux.sh requires x86_64' >&2
  exit 1
fi
if [[ ! -r /etc/os-release ]] || ! grep -qx 'VERSION_CODENAME=noble' /etc/os-release; then
  echo 'kicad-linux.sh requires Ubuntu 24.04 (noble)' >&2
  exit 1
fi

work="${RUNNER_TEMP:-/tmp}/kicad-10.0.8-debs"
mkdir -p "$work"
launchpad='https://launchpad.net/~kicad/+archive/ubuntu/kicad-10.0-releases/+files'
mirror='https://github.com/lfarrand/kicad-packages/releases/download/kicad-10.0.8-ubuntu24.04-amd64'

# name|mirror-asset|sha256
packages=(
  'kicad_10.0.8~ubuntu24.04.1_amd64.deb|kicad_10.0.8.ubuntu24.04.1_amd64.deb|38721bf8c584e9191e4f2738a4a7204f0062e4cc2c47e17c7614384d55b87e48'
  'kicad-symbols_10.0.8~ubuntu24.04.1_all.deb|kicad-symbols_10.0.8.ubuntu24.04.1_all.deb|bd106920bb08713fbef148125f6eab6bf94736a7c368ee20a4904608d802f82d'
  'kicad-footprints_10.0.8~ubuntu24.04.1_all.deb|kicad-footprints_10.0.8.ubuntu24.04.1_all.deb|54e3b24353d5b1258e4682c022f642f3efbc8eee196a481d858673c980274b95'
  'kicad-templates_10.0.8~ubuntu24.04.1_all.deb|kicad-templates_10.0.8.ubuntu24.04.1_all.deb|e1708374d71c44f8ce21a0f2ed6df67a0ba58e3b6854f403d0e17d98152bb63b'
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
if [[ "$plain" != '10.0.8' ]]; then
  echo "Ubuntu 24.04 KiCad package version mismatch: expected '10.0.8', got '$plain' (commit '$commit')" >&2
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
