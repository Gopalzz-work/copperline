#!/usr/bin/env bash
# Unpack the tested KiCad 10.0.8 program next to the installed 10.0.9, for an
# upgrade test with two real builds. This installs nothing.
#
#   kicad-earlier.sh <new-directory>
#
# The program is <new-directory>/usr/bin/kicad-cli. It needs
# <new-directory>/usr/lib and <new-directory>/usr/lib/x86_64-linux-gnu in
# LD_LIBRARY_PATH, and the packages that kicad-linux.sh installs.
set -euo pipefail

if [[ "$#" -ne 1 || -z "$1" || -e "$1" ]]; then
  echo "Usage: kicad-earlier.sh <new-directory>" >&2
  exit 2
fi
if [[ "$(uname -m)" != "x86_64" ]]; then
  echo "kicad-earlier.sh requires x86_64" >&2
  exit 1
fi

launchpad='https://launchpad.net/~kicad/+archive/ubuntu/kicad-10.0-releases/+files'
mirror='https://github.com/lfarrand/kicad-packages/releases/download/kicad-10.0.8-ubuntu24.04-amd64'
# name|mirror-asset|sha256
packages=(
  'kicad_10.0.8~ubuntu24.04.1_amd64.deb|kicad_10.0.8.ubuntu24.04.1_amd64.deb|38721bf8c584e9191e4f2738a4a7204f0062e4cc2c47e17c7614384d55b87e48'
  'kicad-symbols_10.0.8~ubuntu24.04.1_all.deb|kicad-symbols_10.0.8.ubuntu24.04.1_all.deb|bd106920bb08713fbef148125f6eab6bf94736a7c368ee20a4904608d802f82d'
  'kicad-footprints_10.0.8~ubuntu24.04.1_all.deb|kicad-footprints_10.0.8.ubuntu24.04.1_all.deb|54e3b24353d5b1258e4682c022f642f3efbc8eee196a481d858673c980274b95'
  'kicad-templates_10.0.8~ubuntu24.04.1_all.deb|kicad-templates_10.0.8.ubuntu24.04.1_all.deb|e1708374d71c44f8ce21a0f2ed6df67a0ba58e3b6854f403d0e17d98152bb63b'
)

work="${RUNNER_TEMP:-/tmp}/kicad-10.0.8-debs"
mkdir -p "$work" "$1"
for entry in "${packages[@]}"; do
  IFS='|' read -r file asset sha <<< "$entry"
  out="$work/$file"
  if [[ ! -f "$out" ]] || ! echo "$sha  $out" | sha256sum -c --status; then
    curl -fL --retry 3 --retry-delay 5 -o "$out" "$launchpad/$file" ||
      curl -fL --retry 3 --retry-delay 5 -o "$out" "$mirror/$asset"
    echo "$sha  $out" | sha256sum -c -
  fi
  dpkg-deb -x "$out" "$1"
done

libraries="$1/usr/lib/x86_64-linux-gnu:$1/usr/lib"
version="$(LD_LIBRARY_PATH="$libraries" "$1/usr/bin/kicad-cli" version --format plain)"
if [[ "$version" != "10.0.8" ]]; then
  echo "The unpacked KiCad has the version '$version' and not 10.0.8" >&2
  exit 1
fi
echo "$version"
