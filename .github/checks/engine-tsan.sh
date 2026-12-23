#!/usr/bin/env bash
# TSan gate for threaded code. Owned production sources currently use no threads,
# so the normal run records an explicit not_applicable result with evidence.
# When a thread-creation primitive appears in engine/src, this script builds and
# runs the engine tests with ThreadSanitizer instead of reporting N/A.
# Usage:
#   engine-tsan.sh [--force] [--detect-only <out.json>]
# Optional environment for tests:
#   COPPERLINE_TSAN_SOURCES=<directory>  Scan another source directory.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/tsan"
mkdir -p "$out"
log="$out/tsan.log"
: > "$log"

force=0
detect_only=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    --force)
      force=1
      shift
      ;;
    --detect-only)
      if [[ $# -lt 2 ]]; then
        echo "--detect-only requires an output path" >&2
        exit 2
      fi
      detect_only="$2"
      shift 2
      ;;
    *)
      echo "unknown argument: $1" >&2
      exit 2
      ;;
  esac
done

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  exit 1
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"

sources_dir="${COPPERLINE_TSAN_SOURCES:-engine/src}"
if [[ ! -d "$sources_dir" ]]; then
  echo "TSan source directory is missing: ${sources_dir}" | tee -a "$log" >&2
  exit 1
fi
source_files=()
while IFS= read -r source_path; do
  source_files+=("$source_path")
done < <(find "$sources_dir" -type f \( -name '*.c' -o -name '*.h' \) | sort)
if [[ ${#source_files[@]} -eq 0 ]]; then
  echo "no owned C sources found for TSan scan: ${sources_dir}" | tee -a "$log" >&2
  exit 1
fi
marker_regex='pthread_create|thrd_create|CreateThread|_beginthreadex|_beginthread|std::thread'
matches="$(grep -EnH "$marker_regex" "${source_files[@]}" || true)"
match_count=0
if [[ -n "$matches" ]]; then
  match_count="$(printf '%s\n' "$matches" | wc -l | tr -d '[:space:]')"
fi
threaded=false
if [[ "$match_count" -gt 0 ]]; then threaded=true; fi
{
  echo "sources_dir=${sources_dir}"
  echo "source_files=${#source_files[@]}"
  echo "threaded_code=${threaded}"
  echo "marker_matches=${match_count}"
} | tee -a "$log"
if [[ -n "$matches" ]]; then printf '%s\n' "$matches" | tee -a "$log"; fi

if [[ -n "$detect_only" ]]; then
  cat > "$detect_only" <<EOF
{"schema":"copperline.tsan-detection.v1","revision":"${revision}","tree":"${tree}","worktree":"clean","sources_dir":"${sources_dir}","source_files":${#source_files[@]},"threaded_code":${threaded},"marker_matches":${match_count}}
EOF
  exit 0
fi

write_result() {
  local path="$1" status="$2" threaded_value="$3" reason="$4"
  local ok="false"
  if [[ "$status" == "passed" || "$status" == "not_applicable" ]]; then ok="true"; fi
  cat > "$path" <<EOF
{"schema":"copperline.tsan-gate.v1","ok":${ok},"status":"${status}","reason":"${reason}","revision":"${revision}","tree":"${tree}","worktree":"clean","sources_scanned":${#source_files[@]},"threaded_code":${threaded_value},"forced":${force},"log":"${log}"}
EOF
}

if [[ "$threaded" == "false" && "$force" -eq 0 ]]; then
  write_result "$out/result.json" "not_applicable" "false" "no_threaded_code_in_owned_sources"
  echo "TSan not applicable: no threaded code in owned C sources" | tee -a "$log"
  exit 0
fi

# Threaded code is present, or --force asks to prove the TSan path on this host.
build="$repo_root/build/tsan"
rm -rf -- "$build"
run_logged() {
  "$@" 2>&1 | tee -a "$log"
}
if ! command -v "${CC:-clang}" >/dev/null 2>&1; then
  write_result "$out/result.json" "failed" "$threaded" "compiler_missing"
  echo "TSan compiler is not installed: ${CC:-clang}" | tee -a "$log" >&2
  exit 1
fi
run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER="${CC:-clang}" \
  -DCMAKE_C_FLAGS="-fsanitize=thread -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread" \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build "$build"
junit="$out/junit.xml"
export TSAN_OPTIONS="halt_on_error=1"
# Four tests at a time, because a hosted runner has four processors. With two, the
# tests needed 928 seconds of the 25 minutes of the hosted job.
set +e
ctest --test-dir "$build" --parallel 4 --no-tests=error --output-on-failure --output-junit "$junit" 2>&1 | tee -a "$log"
ctest_rc=${PIPESTATUS[0]}
set -e
if [[ "$ctest_rc" -ne 0 ]]; then
  write_result "$out/result.json" "failed" "$threaded" "tsan_tests_failed"
  echo "TSan tests failed (${ctest_rc}); see ${out}" >&2
  exit 1
fi
if ! run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
    "-DRESULT=$out/junit-check.json" -P .github/checks/check-junit.cmake; then
  write_result "$out/result.json" "failed" "$threaded" "mandatory_cases_failed"
  exit 1
fi
if [[ "$force" -eq 1 && "$threaded" == "false" ]]; then
  write_result "$out/forced-result.json" "passed" "false" "forced_tsan_host_check"
  echo "PASS forced TSan host check: ${out}/forced-result.json"
else
  write_result "$out/result.json" "passed" "$threaded" "tsan_tests_passed"
  echo "PASS TSan: ${out}/result.json"
fi
