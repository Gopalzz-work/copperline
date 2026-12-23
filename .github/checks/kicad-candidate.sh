#!/usr/bin/env bash
# Let the newest KiCad release candidate save the board fixtures, and read the
# result with Copperline. A new item or a new format number is then known before
# the stable release. This changes nothing in the repository.
# Usage: kicad-candidate.sh <copperline-executable>
#
# Without the optional variable, the script installs the packages of the KiCad
# project for the next major version. Use this only on a hosted Ubuntu computer:
#   COPPERLINE_CANDIDATE_CLI=<kicad-cli>  An installed release candidate.
# The result is in evidence/kicad-candidate/result.json:
#   passed          Copperline reads each saved board without an unknown item.
#   no_candidate    There are no packages for the next major version. Nothing was
#                   checked.
#   stable          The next major version is stable, so the work to support it
#                   can start. The script fails to report this.
#   failed          The other cases. The log has the reason.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
engine="$(realpath -- "${1:?Usage: kicad-candidate.sh <copperline-executable>}")"
out="$repo_root/evidence/kicad-candidate"
rm -rf -- "$out"
mkdir -p "$out"
log="$out/kicad-candidate.log"
: > "$log"
work="$(mktemp -d)"
version=''
boards=0

finish() {
  jq -n --arg result "$1" --arg kicad "$version" --argjson boards "$boards" \
    '{schema: "copperline.kicad-candidate.v1", result: $result, kicad: $kicad,
      boards: $boards}' > "$out/result.json"
}
# A command that stops the script also gets a result.
leave() {
  local status=$?
  rm -rf -- "$work"
  if [[ ! -s "$out/result.json" ]]; then
    printf '{"schema": "copperline.kicad-candidate.v1", "result": "failed"}\n' > "$out/result.json"
    echo "KiCad candidate failure: a command stopped the script" | tee -a "$log" >&2
    [[ "$status" -ne 0 ]] || status=1
  fi
  exit "$status"
}
trap leave EXIT
fail() {
  finish failed
  echo "KiCad candidate failure: $*" | tee -a "$log" >&2
  exit 1
}
for tool in jq timeout cmp; do
  command -v "$tool" >/dev/null 2>&1 || fail "required tool is missing: ${tool}"
done
[[ -x "$engine" ]] || fail "the engine is not executable: ${engine}"

# The major version after the one that Copperline supports.
tested="$(jq -er '.version' "$repo_root/profiles/kicad-10-builds.json")"
next="$(( ${tested%%.*} + 1 ))"

if [[ -n "${COPPERLINE_CANDIDATE_CLI:-}" ]]; then
  cli="$(realpath -- "$COPPERLINE_CANDIDATE_CLI")"
  about="$("$cli" version --format about 2>> "$log")" || fail "the version of ${cli} is not known"
  version="$(sed -n '/^Version: /{s/^Version: \([^ ,]*\).*/\1/p;q;}' <<< "$about")"
else
  ppa="kicad-${next}.0-releases"
  code="$(curl -sS --retry 3 --retry-delay 5 -o "$work/archive" -w '%{http_code}' \
    "https://api.launchpad.net/1.0/~kicad/+archive/ubuntu/${ppa}" 2>> "$log")" \
    || fail "the server of the KiCad packages does not answer"
  if [[ "$code" = 404 ]]; then
    finish no_candidate
    echo "NOT CHECKED: there are no packages for KiCad ${next}" | tee -a "$log"
    [[ -z "${GITHUB_ACTIONS:-}" ]] \
      || echo "::warning title=KiCad candidate::Not checked: there are no packages for KiCad ${next}."
    exit 0
  fi
  [[ "$code" = 200 ]] || fail "the package server answers ${code} for ${ppa}"
  {
    sudo add-apt-repository -y "ppa:kicad/${ppa}"
    sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      kicad kicad-symbols kicad-footprints
  } >> "$log" 2>&1 || fail "KiCad ${next} cannot be installed; see ${log}"
  cli="$(command -v kicad-cli)"
  version="$(dpkg-query -W -f '${Version}' kicad)"
fi
[[ "$version" =~ ^${next}\. ]] || fail "expected KiCad ${next}, found '${version}'"
echo "KiCad ${version}" | tee -a "$log"
case "$version" in
  *rc*) ;;
  *)
    finish stable
    echo "KiCad ${version} is stable, and Copperline supports KiCad ${tested}. See docs/upgrade.md, 'A new major version'." \
      | tee -a "$log" >&2
    exit 1
    ;;
esac

mkdir -p "$work/home"
save() {
  HOME="$work/home" XDG_CONFIG_HOME="$work/home" KICAD_CONFIG_HOME="$work/home" \
    timeout 120 "$cli" pcb upgrade --force "$1" >> "$log" 2>&1
}
mapfile -d '' -t fixtures < <(find "$repo_root/fixtures/boards" -type f \
  -name '*.kicad_pcb' -print0 | sort -z)
[[ "${#fixtures[@]}" -ge 6 ]] || fail "only ${#fixtures[@]} board fixtures were found"
problems=0
for board in "${fixtures[@]}"; do
  name="${board#"$repo_root/fixtures/boards/"}"
  saved="$work/board.kicad_pcb"
  report="$out/${name//\//-}.json"
  rm -f -- "$work"/board*.kicad_pcb
  # The version of the candidate in the saved file proves that it wrote the file.
  sed 's/(generator_version "[^"]*")/(generator_version "0.0")/' "$board" > "$saved"
  if ! save "$saved" || ! grep -Fq "(generator_version \"${next}." "$saved"; then
    echo "KiCad did not save ${name}" | tee -a "$log" >&2
    problems=$((problems + 1))
    continue
  fi
  if ! timeout 60 "$engine" inspect "$saved" > "$report" \
      || ! jq -e '.ok and .skipped_items.total == 0' "$report" >/dev/null; then
    echo "Copperline does not know everything in ${name}:" | tee -a "$log" >&2
    jq -c '{error: .error, unknown: .unknown_items, skipped: .skipped_items}' \
      "$report" 2>/dev/null | tee -a "$log" >&2 || true
    problems=$((problems + 1))
    continue
  fi
  if ! timeout 60 "$engine" roundtrip "$saved" --copy "$work/board-copy.kicad_pcb" \
      > "$work/copy.json" || ! cmp -- "$saved" "$work/board-copy.kicad_pcb"; then
    echo "Copperline cannot copy ${name}" | tee -a "$log" >&2
    problems=$((problems + 1))
    continue
  fi
  boards=$((boards + 1))
  echo "${name}: format $(jq -r '.board.format' "$report")" | tee -a "$log"
done
[[ "$problems" -eq 0 ]] || fail "${problems} of ${#fixtures[@]} boards have a problem"
finish passed
echo "PASS KiCad candidate ${version}: ${boards} boards"
