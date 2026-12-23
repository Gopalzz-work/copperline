#!/usr/bin/env bash
# Run the complete schematic workflow of fixtures/panel with the installed KiCad,
# ngspice and OpenModelica, and without a network where the host permits it. The
# package of the example is in evidence/handoff/package.
#
#   engine-handoff.sh [--earlier <directory of kicad-earlier.sh>]
#
# With --earlier, and always in GitHub Actions, the upgrade from the earlier
# KiCad must run too. In GitHub Actions, a run with a network is an error.
set -euo pipefail

earlier=""
if [[ "$#" -eq 2 && "$1" == "--earlier" && -x "$2/usr/bin/kicad-cli" ]]; then
  earlier="$(cd -P "$2" && pwd -P)"
elif [[ "$#" -ne 0 ]]; then
  echo "Usage: engine-handoff.sh [--earlier <directory>]" >&2
  exit 2
fi
hosted="${GITHUB_ACTIONS:-false}"
if [[ "$hosted" == "true" && -z "$earlier" ]]; then
  echo "A hosted run needs --earlier" >&2
  exit 2
fi

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/handoff"
build="$repo_root/build/handoff"
rm -rf -- "$build" "$out"
mkdir -p "$out"
log="$out/handoff.log"
: > "$log"
bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
  "${CANDIDATE_REVISION:-}" "$log"
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"

options=(-DCMAKE_BUILD_TYPE=Release -DCOPPERLINE_REAL_KICAD_TESTS=ON
  -DCOPPERLINE_REAL_NGSPICE_TESTS=ON -DCOPPERLINE_REAL_OMC_TESTS=ON
  -DCOPPERLINE_HANDOFF_TESTS=ON)
required=(real_handoff_complete real_handoff_blocked real_handoff_edited)
environment=(env)
if [[ -n "$earlier" ]]; then
  options+=("-DCOPPERLINE_KICAD_EARLIER_CLI=$earlier/usr/bin/kicad-cli")
  required+=(real_handoff_upgrade)
  environment+=("LD_LIBRARY_PATH=$earlier/usr/lib/x86_64-linux-gnu:$earlier/usr/lib")
fi
{
  cmake -S . -B "$build" -G Ninja "${options[@]}"
  cmake --build "$build"
} 2>&1 | tee -a "$log"

# A new network namespace has only a loopback device that is down.
isolate=()
if [[ "$(id -u)" -eq 0 ]] && unshare -n true 2>/dev/null; then
  isolate=(unshare -n --)
elif sudo -n unshare -n true 2>/dev/null; then
  isolate=(sudo -n unshare -n -- setpriv "--reuid=$(id -u)"
    "--regid=$(id -g)" --clear-groups env "PATH=$PATH" "HOME=$HOME")
fi
offline=false
if [[ "${#isolate[@]}" -gt 0 ]]; then
  devices="$("${isolate[@]}" cat /proc/net/dev | tail -n +3 |
    cut -d: -f1 | tr -d ' ' | tr '\n' ' ')"
  if [[ "$devices" == "lo " ]]; then
    offline=true
  fi
fi
echo "offline=$offline" | tee -a "$log"
if [[ "$hosted" == "true" && "$offline" != "true" ]]; then
  echo "This run has a network, so it is no evidence for offline use" |
    tee -a "$log" >&2
  exit 1
fi

junit="$out/junit.xml"
${isolate[@]+"${isolate[@]}"} "${environment[@]}" ctest --test-dir "$build" \
  -L handoff -j 3 --no-tests=error --output-on-failure -V \
  --output-junit "$junit" 2>&1 | tee -a "$log"
# ctest gives 0 for a skipped test.
for name in "${required[@]}"; do
  if ! grep -Eq "<testcase name=\"${name}\" [^>]*status=\"run\"" "$junit"; then
    echo "The required test ${name} did not run" | tee -a "$log" >&2
    exit 1
  fi
done
cp -R -- "$build/test-evidence/handoff" "$out/package"
cat > "$out/result.json" <<EOF
{"schema":"copperline.engine-handoff.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","tests":${#required[@]},"earlier_kicad":$([[ -n "$earlier" ]] && echo true || echo false),"offline":${offline}}
EOF
echo "PASS ${#required[@]} handoff tests, offline=${offline}: ${out}/result.json"
