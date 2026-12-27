#!/usr/bin/env bash
# Install packages on a hosted Ubuntu runner, with a limit for a slow mirror.
# Usage:
#   packages.sh [--update] [--no-recommends] <package or .deb file>...
#     --update reads the package lists again, also if this job has read them.
#     --no-recommends does not install the recommended packages.
#   source packages.sh; cp_fetch <file> <sha256> <url>...
#
# In run 51660344697, the mirror gave 97 MB of KiCad packages with 55 kB/s. The
# installation used 29.5 minutes, and the tests had no time left. A usual download
# of these packages needs less than 41 seconds (run 51660951512). So the first try
# has 180 seconds. The second try uses the other mirrors of the runner and has 420
# seconds. It keeps the packages that are complete. Then the job fails.
set -euo pipefail

read -r -a cp_limits <<< "${COPPERLINE_PACKAGE_LIMITS:-180 420}"
cp_mirrors="${COPPERLINE_PACKAGE_MIRRORS:-/etc/apt/apt-mirrors.txt}"
cp_marker="${RUNNER_TEMP:-/tmp}/copperline-package-lists"
cp_before="${RUNNER_TEMP:-/tmp}/copperline-packages-before"
cp_hooks="${COPPERLINE_APT_HOOKS:-/etc/apt/apt.conf.d}"

# The caller has sudo, or it is root.
cp_root() {
  if [[ "$(id -u)" = 0 ]]; then "$@"; else sudo "$@"; fi
}

# After each update of the lists, Ubuntu makes the databases of "command not found"
# and of the software center. In run 51890938850, "apt-get update" got its files in 2
# seconds, and it ended 10 seconds later. No check reads these databases. So a hosted
# runner, which GitHub deletes after the job, does not make them.
cp_without_databases() {
  [[ "${GITHUB_ACTIONS:-}" = true ]] || return 0
  cp_root rm -f -- "$cp_hooks/50appstream" "$cp_hooks/50command-not-found"
}

# apt-get with a time limit. A server that does not answer has 20 seconds. The
# translations of the package descriptions and the search for services that need a
# restart are not necessary.
cp_apt() {
  local seconds="$1"
  shift
  cp_root timeout --kill-after=10 "$seconds" env DEBIAN_FRONTEND=noninteractive \
    NEEDRESTART_SUSPEND=1 apt-get -o Acquire::Languages=none -o Acquire::Retries=1 \
    -o Acquire::http::Timeout=20 -o Acquire::https::Timeout=20 "$@"
}

# Read the package lists, if this job has not read them.
cp_lists() {
  [[ ! -e "$cp_marker" ]] || return 0
  cp_without_databases || return 1
  cp_apt "$1" update || return 1
  touch "$cp_marker"
}

# Read the package lists and download the packages before the deadline.
cp_download() {
  local rest="$1" start=$SECONDS
  shift
  cp_lists "$rest" || return 1
  rest=$((rest - (SECONDS - start)))
  # A limit of 0 would be no limit.
  (( rest > 0 )) || return 1
  cp_apt "$rest" install -y --download-only "$@"
}

cp_install() {
  local start=$SECONDS try=0 limit options=()
  while [[ "${1:-}" = --* ]]; do
    case "$1" in
      --update) rm -f -- "$cp_marker" ;;
      --no-recommends) options+=(--no-install-recommends) ;;
      *) echo "packages.sh: unknown option $1" >&2; return 2 ;;
    esac
    shift
  done
  if [[ $# -eq 0 ]]; then
    echo "usage: packages.sh [--update] [--no-recommends] <package>..." >&2
    return 2
  fi
  # reuse.mjs compares this list with the packages at the end of the job.
  if [[ ! -e "$cp_before" ]]; then
    dpkg-query -W -f '${Package} ${Version}\n' > "$cp_before.new"
    mv -- "$cp_before.new" "$cp_before"
  fi
  for limit in "${cp_limits[@]}"; do
    try=$((try + 1))
    if cp_download "$limit" "${options[@]}" "$@"; then
      # The packages are here, so this step does not use a mirror.
      cp_apt 600 install -y "${options[@]}" "$@" || return 1
      echo "packages: try ${try}, $((SECONDS - start)) seconds"
      return 0
    fi
    echo "::warning::Package download ${try} failed or used its ${limit} seconds." >&2
    if [[ -f "$cp_mirrors" && -n "$(sed '/azure/d;/^http/!d' "$cp_mirrors")" ]]; then
      cp_root sed -i '/azure/d' "$cp_mirrors"
      rm -f -- "$cp_marker"
    fi
  done
  echo "::error::The package mirrors did not give these packages in ${try} tries: $*. No test ran. If the names are correct, run the job again." >&2
  return 1
}

# Get one file from the first server that gives it in time with the correct hash.
# Each server has two tries of 120 seconds. Less than 200 kB/s for 20 seconds ends
# a try. The largest file, kicad-footprints, usually needs 2 seconds.
cp_fetch() {
  local out="$1" sha="$2" url try
  shift 2
  if [[ -f "$out" ]] && echo "$sha  $out" | sha256sum -c --status; then
    return 0
  fi
  for url in "$@"; do
    for try in 1 2; do
      if curl -fsSL --connect-timeout 20 --max-time "${COPPERLINE_FETCH_LIMIT:-120}" \
          --speed-limit 200000 --speed-time 20 -o "$out" "$url" &&
          echo "$sha  $out" | sha256sum -c -; then
        return 0
      fi
      echo "::warning::Try ${try} did not get ${url}." >&2
    done
  done
  rm -f -- "$out"
  echo "::error::No server gave ${out##*/} in time. No test ran. Run the job again." >&2
  return 1
}

if [[ "${BASH_SOURCE[0]}" = "$0" ]]; then
  cp_install "$@"
fi
