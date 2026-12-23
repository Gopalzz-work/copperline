#!/usr/bin/env bash
# Build the engine and run its tests with the installed OpenModelica. The tests
# run without a network where the host permits it. The result file says which
# isolation the run had: offline is true only after a check in the isolated run.
#
#   engine-simulate-system.sh [--require-offline]
#
# With this option, and always in GitHub Actions, a host that permits no network
# namespace is an error.
set -euo pipefail

require_offline=false
if [[ "${GITHUB_ACTIONS:-}" == "true" ]]; then
  require_offline=true
fi
if [[ "$#" -eq 1 && "$1" == "--require-offline" ]]; then
  require_offline=true
elif [[ "$#" -ne 0 ]]; then
  echo "Usage: engine-simulate-system.sh [--require-offline]" >&2
  exit 2
fi

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/simulate-system"
build="$repo_root/build/simulate-system"
rm -rf -- "$build" "$out"
mkdir -p "$out"
log="$out/simulate-system.log"
: > "$log"
run_logged() {
  "$@" 2>&1 | tee -a "$log"
}

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  exit 1
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"

if ! omc_path="$(command -v omc)"; then
  echo "OpenModelica (omc) is not installed on this host" | tee -a "$log" >&2
  exit 1
fi
omc_home="$(mktemp -d)"
trap 'rm -rf -- "$omc_home"' EXIT
omc_version="$(HOME="$omc_home" "$omc_path" --version | head -n 1)"
if [[ ! "$omc_version" =~ ^[A-Za-z0-9.+~\ _-]+$ ]]; then
  echo "OpenModelica gave no usable version" | tee -a "$log" >&2
  exit 1
fi
echo "omc=${omc_path} version=${omc_version}" | tee -a "$log"

run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=ON \
  "-DCOPPERLINE_OMC_CLI=$omc_path"
run_logged cmake --build "$build"

# A new network namespace has only a loopback device that is down. sudo can be
# necessary to make it. The tests then run as the user of this script.
isolate=()
isolation="none"
if [[ "$(uname -s)" == "Linux" ]] && command -v unshare >/dev/null 2>&1; then
  drop=(setpriv "--reuid=$(id -u)" "--regid=$(id -g)" --clear-groups)
  if [[ "$(id -u)" -eq 0 ]] && unshare -n true 2>/dev/null; then
    isolate=(unshare -n --)
    isolation="unshare"
  elif sudo -n unshare -n -- "${drop[@]}" true 2>/dev/null; then
    isolate=(sudo -n unshare -n -- "${drop[@]}"
      env "PATH=$PATH" "HOME=$HOME")
    isolation="sudo-unshare"
  fi
fi

offline=false
if [[ "$isolation" != "none" ]]; then
  # The list has two lines of titles and one line for each device.
  devices="$("${isolate[@]}" cat /proc/net/dev | tail -n +3 |
    cut -d: -f1 | tr -d ' ' | tr '\n' ' ')"
  echo "isolation=${isolation} devices=${devices}" | tee -a "$log"
  if [[ "$devices" != "lo " ]]; then
    echo "The isolated run has a network device: ${devices}" |
      tee -a "$log" >&2
    exit 1
  fi
  offline=true
elif [[ "$require_offline" == "true" ]]; then
  echo "This host permits no network namespace, and this run must prove offline use." |
    tee -a "$log" >&2
  exit 1
else
  echo "WARNING: this host permits no network namespace. The tests run with a network, so this run is no evidence for offline use." |
    tee -a "$log" >&2
fi

junit="$out/junit.xml"
run_logged ${isolate[@]+"${isolate[@]}"} ctest --test-dir "$build" \
  -L openmodelica --no-tests=error --output-on-failure -V \
  --output-junit "$junit"

# ctest gives 0 for a skipped test. Count the tests that ran.
tests="$(grep -c '<testcase ' "$junit" || true)"
passed="$(grep -c '<testcase .*status="run"' "$junit" || true)"
if [[ "$tests" -eq 0 || "$passed" -ne "$tests" ]]; then
  echo "OpenModelica tests: ${passed} of ${tests} ran" | tee -a "$log" >&2
  exit 1
fi
for name in real_openmodelica real_openmodelica_record \
    real_system_simulation; do
  if ! grep -Eq "<testcase name=\"${name}\" [^>]*status=\"run\"" "$junit"; then
    echo "The required test ${name} did not run" | tee -a "$log" >&2
    exit 1
  fi
done

cat > "$out/result.json" <<EOF
{"schema":"copperline.simulate-system.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","omc":"${omc_path}","omc_version":"${omc_version}","tests":${tests},"passed":${passed},"isolation":"${isolation}","offline":${offline}}
EOF
echo "PASS OpenModelica tests: ${passed} of ${tests}, offline=${offline}: ${out}/result.json"
