#!/usr/bin/env bash
# Property test of packages.sh with stubs of sudo, apt-get and curl. A slow or
# failed mirror ends early with a second try and then a clear message.
set -euo pipefail

checks="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
root="$(mktemp -d)"
trap 'rm -rf -- "$root"' EXIT
mkdir -p "$root/bin"
export STUB_ROOT="$root" RUNNER_TEMP="$root/temp" PATH="$root/bin:$PATH"
export COPPERLINE_PACKAGE_LIMITS="2 3" COPPERLINE_PACKAGE_MIRRORS="$root/mirrors.txt"
export COPPERLINE_FETCH_LIMIT=2 COPPERLINE_APT_HOOKS="$root/hooks"

fail() {
  echo "packages property failure: $*" >&2
  cat "$root/out" >&2 || true
  exit 1
}

cat > "$root/bin/sudo" <<'STUB'
#!/usr/bin/env bash
exec "$@"
STUB
# STUB_PLAN has one word for each download: good, slow, or bad. An update is good,
# or slow with STUB_UPDATE=slow. The stub writes each call to a file.
cat > "$root/bin/apt-get" <<'STUB'
#!/usr/bin/env bash
echo "$*" >> "$STUB_ROOT/calls"
case " $* " in
  *" update "*)
    [[ "${STUB_UPDATE:-good}" = good ]] || exec sleep 60 ;;
  *" --download-only "*)
    count=$(grep -c -- --download-only "$STUB_ROOT/calls")
    read -r -a plan <<< "$STUB_PLAN"
    case "${plan[count - 1]:-bad}" in
      good) ;;
      slow) exec sleep 60 ;;
      *) exit 100 ;;
    esac ;;
  *)
    exit "${STUB_INSTALL:-0}" ;;
esac
STUB
cat > "$root/bin/curl" <<'STUB'
#!/usr/bin/env bash
echo "$*" >> "$STUB_ROOT/calls"
out="" limit="" url="${!#}"
while [[ $# -gt 0 ]]; do
  case "$1" in
    -o) out="$2"; shift ;;
    --max-time) limit="$2"; shift ;;
  esac
  shift
done
[[ -n "$limit" ]] || exit 99
case "$url" in
  good) echo right > "$out" ;;
  wrong) echo wrong > "$out" ;;
  slow) sleep "$limit"; exit 28 ;;
  *) exit 22 ;;
esac
STUB
chmod +x "$root/bin/"*

# Usage: run <label> <expected status> <most seconds> <command>...
run() {
  local label="$1" expected="$2" most="$3" start=$SECONDS status=0
  shift 3
  rm -rf -- "$root/temp" "$root/calls"
  mkdir -p "$root/temp"
  printf '%s\n' 'http://azure.example/ubuntu/ priority:1' \
    'http://archive.example/ubuntu/ priority:2' > "$root/mirrors.txt"
  "$@" > "$root/out" 2>&1 || status=$?
  [[ "$status" -eq "$expected" ]] || fail "$label: exit $status, expected $expected"
  (( SECONDS - start <= most )) || fail "$label: $((SECONDS - start)) seconds"
}
calls() { grep -c -- "$1" "$root/calls" || true; }
has() { grep -q -- "$1" "$root/out" || fail "$label has no text '$1'"; }

# Most seconds is much less than the 60 seconds of a stub that is slow, and has
# time for a slow computer.
packages=(bash "$checks/packages.sh")
label="good"
STUB_PLAN="good" run "$label" 0 20 "${packages[@]}" one two
[[ "$(calls update)" -eq 1 && "$(calls ' one two')" -eq 2 ]] || fail "$label: calls"
grep -q azure "$root/mirrors.txt" || fail "$label: a good mirror was removed"
echo "PASS packages: $label"
for plan in "slow good" "bad good"; do
  label="$plan"
  STUB_PLAN="$plan" run "$label" 0 20 "${packages[@]}" one
  has "::warning::Package download 1"
  # The second try uses another mirror, so it reads the lists again.
  [[ "$(calls update)" -eq 2 && "$(calls --download-only)" -eq 2 ]] || fail "$label: calls"
  [[ "$(cat "$root/mirrors.txt")" == 'http://archive.example/ubuntu/ priority:2' ]] ||
    fail "$label: mirrors"
  echo "PASS packages: $label"
done
for plan in "slow slow" "bad bad"; do
  label="$plan"
  STUB_PLAN="$plan" run "$label" 1 25 "${packages[@]}" one
  has "::error::The package mirrors did not give these packages in 2 tries: one"
  [[ "$(calls ' install ')" -eq "$(calls --download-only)" ]] ||
    fail "$label: an installation without the packages"
  echo "PASS packages: $label"
done
label="slow lists"
STUB_UPDATE=slow STUB_PLAN="good good" run "$label" 1 25 "${packages[@]}" one
[[ "$(calls --download-only)" -eq 0 ]] || fail "$label: calls"
has "::error::"
echo "PASS packages: $label"
label="failed installation"
STUB_INSTALL=100 STUB_PLAN="good good" run "$label" 1 20 "${packages[@]}" one
echo "PASS packages: $label"
# Only a hosted runner loses the two hooks for databases. Each other file stays.
for hosted in true ""; do
  label="hooks, hosted '$hosted'"
  mkdir -p "$root/hooks"
  touch "$root/hooks/"{50appstream,50command-not-found,70debconf}
  GITHUB_ACTIONS="$hosted" STUB_PLAN="good" run "$label" 0 20 "${packages[@]}" one
  left="$(cd "$root/hooks" && echo *)"
  [[ "$left" = "$([[ -n "$hosted" ]] || echo '50appstream 50command-not-found ')70debconf" ]] ||
    fail "$label: $left"
  echo "PASS packages: $label"
done
label="options"
STUB_PLAN="good good good" run "$label" 0 20 bash -c \
  '"$0" "$1" one && "$0" "$1" two && "$0" "$1" --update --no-recommends three' \
  bash "$checks/packages.sh"
[[ "$(calls update)" -eq 2 && "$(calls '--no-install-recommends .*three')" -eq 2 \
  && "$(calls --no-install-recommends)" -eq 2 ]] || fail "$label: calls"
run "no package" 2 20 "${packages[@]}" --update
run "unknown option" 2 20 "${packages[@]}" --other one
echo "PASS packages: $label"

sha="$(echo right | sha256sum | cut -d ' ' -f 1)"
fetch() {
  # shellcheck disable=SC2016
  run "$label" "$1" 25 bash -euo pipefail -c \
    'source "$1"; sha="$2"; shift 2; cp_fetch "$STUB_ROOT/temp/file" "$sha" "$@"' \
    fetch "$checks/packages.sh" "$sha" "${@:2}"
}
for servers in "good" "slow good" "missing good" "wrong good"; do
  label="fetch $servers"
  read -r -a list <<< "$servers"
  fetch 0 "${list[@]}"
  [[ "$(cat "$root/temp/file")" == right ]] || fail "$label: file"
  echo "PASS packages: $label"
done
for servers in "slow missing" "wrong wrong"; do
  label="fetch $servers"
  read -r -a list <<< "$servers"
  fetch 1 "${list[@]}"
  has "::error::No server gave file in time"
  [[ ! -e "$root/temp/file" ]] || fail "$label: a file without the correct hash"
  echo "PASS packages: $label"
done
