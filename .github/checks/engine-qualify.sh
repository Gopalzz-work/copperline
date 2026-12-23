#!/usr/bin/env bash
# Hosted qualification foundation run. Uses redistributable synthetic toolchain
# fixtures (stub kicad-cli and synthetic library share) to compare the current
# tested profile against a candidate patch that joins the profile by data only.
# It records exact builds, installer hashes, library fingerprints, per-operation
# results, differences, gates and evidence. Promotion is always none.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/qualify"
rm -rf -- "$repo_root/build/qualify-current" "$repo_root/build/qualify-candidate" "$out"
mkdir -p "$out"
log="$out/qualify.log"
: > "$log"

fail() {
  echo "engine qualification failure: $*" | tee -a "$log" >&2
  exit 1
}
run_logged() {
  "$@" 2>&1 | tee -a "$log"
}

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  fail "revision guard rejected the checkout"
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"
for tool in cmake ninja sha256sum; do
  command -v "$tool" >/dev/null 2>&1 || fail "required tool is missing: ${tool}"
done

official="dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3"
ubuntu="0000000000000000000000000000000000000000"
candidate=""
for suffix in 01 02 03 04 05 06 07 08; do
  try="abcdef0123456789abcdef0123456789abcdef${suffix}"
  if ! grep -Fq "\"${try}\"" "$repo_root/profiles/kicad-10-builds.json"; then
    candidate="$try"
    break
  fi
done
[[ -n "$candidate" ]] || fail "no unused candidate commit available"
manifest="$repo_root/fixtures/qualification.json"
manifest_sha="$(sha256sum "$manifest" | awk '{print $1}')"
{
  echo "tree=${tree}"
  echo "fixture_manifest_sha256=${manifest_sha}"
  echo "current_build=10.0.9+${official}"
  echo "candidate_build=10.0.9+${candidate}"
  echo "evidence_note=synthetic redistributable toolchain fixtures; not a customer project"
} | tee -a "$log"

# Current engine built from source with the reviewed default profile data.
run_logged cmake -S . -B build/qualify-current -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build build/qualify-current --target copperline copperline-kicad-stub
current_engine="$repo_root/build/qualify-current/copperline"
stub_bin="$repo_root/build/qualify-current/copperline-kicad-stub"
[[ -x "$current_engine" && -x "$stub_bin" ]] || fail "current engine or stub was not built"

# Candidate profile data differs only by one additional reviewed commit.
candidate_profile="$out/candidate-profile.json"
cat > "$candidate_profile" <<EOF
{
  "schema": "copperline.kicad-builds.v1",
  "adapter": "kicad",
  "profile_id": "kicad-10",
  "version": "10.0.9",
  "builds": [
    "${official}",
    "${ubuntu}",
    "${candidate}"
  ],
  "earlier": [
    {
      "version": "10.0.8",
      "builds": [
        "e432beac2668303194ba2040274f9e5efe773fc0",
        "${ubuntu}"
      ]
    }
  ]
}
EOF
run_logged cmake -S . -B build/qualify-candidate -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF \
  "-DCOPPERLINE_KICAD_BUILDS_FILE=${candidate_profile}"
run_logged cmake --build build/qualify-candidate --target copperline
candidate_engine="$repo_root/build/qualify-candidate/copperline"
[[ -x "$candidate_engine" ]] || fail "candidate engine was not built"

make_stub() {
  local dir="$1" version="$2" commit="$3"
  rm -rf -- "$dir"
  mkdir -p "$dir/bin" "$dir/share/kicad"
  cp "$stub_bin" "$dir/bin/kicad-cli"
  chmod +x "$dir/bin/kicad-cli"
  printf '%s\n' "$version" > "$dir/bin/stub-version.txt"
  printf '%s\n' "$commit" > "$dir/bin/stub-commit.txt"
  cp -R fixtures/synthetic-kicad/share/kicad/. "$dir/share/kicad/"
}
make_stub "$out/current-stub" "10.0.9" "$official"
make_stub "$out/candidate-stub" "10.0.9" "$candidate"
make_stub "$out/wrong-fingerprint-stub" "10.0.9" "$candidate"
printf '\n' >> "$out/wrong-fingerprint-stub/share/kicad/template/sym-lib-table"
make_stub "$out/prerelease-stub" "10.0.10" "$candidate"

cur_cli="$out/current-stub/bin/kicad-cli"
cur_share="$out/current-stub/share/kicad"
cand_cli="$out/candidate-stub/bin/kicad-cli"
cand_share="$out/candidate-stub/share/kicad"
wrong_cli="$out/wrong-fingerprint-stub/bin/kicad-cli"
wrong_share="$out/wrong-fingerprint-stub/share/kicad"
pre_cli="$out/prerelease-stub/bin/kicad-cli"
pre_share="$out/prerelease-stub/share/kicad"

run_qualify() {
  local engine="$1" candidate_engine="$2" cli="$3" share="$4" cand_cli="$5" cand_share="$6" report="$7" work="$8"
  run_logged cmake \
    "-DENGINE_CURRENT=${engine}" "-DENGINE_CANDIDATE=${candidate_engine}" \
    "-DCURRENT_CLI=${cli}" "-DCURRENT_SHARE=${share}" \
    "-DCANDIDATE_CLI=${cand_cli}" "-DCANDIDATE_SHARE=${cand_share}" \
    "-DFIXTURE_MANIFEST=${manifest}" -DFIXTURE_ID=inspect-mini \
    "-DFIXTURE_ROOT=${repo_root}/fixtures" \
    "-DWORK_ROOT=${work}" "-DOUT_JSON=${report}" \
    -P .github/checks/qualify.cmake
  [[ -s "$report" ]] || fail "qualification report was not written: ${report}"
}

run_gate_expect() {
  local report="$1" result="$2" success="$3"
  rm -f -- "$result"
  set +e
  cmake "-DREPORT=${report}" "-DRESULT=${result}" \
    "-DEXPECTED_FIXTURE_MANIFEST_SHA256=${manifest_sha}" \
    -DEXPECTED_FIXTURE_ID=inspect-mini \
    -P .github/checks/qualification-gate.cmake 2>&1 | tee -a "$log"
  local gate_rc=${PIPESTATUS[0]}
  set -e
  [[ -s "$result" ]] || fail "qualification gate wrote no result: ${result}"
  if [[ "$success" == "yes" ]]; then
    [[ "$gate_rc" -eq 0 ]] || fail "compatible candidate gate failed; see ${result}"
    grep -Fq '"ok":true' "$result" || fail "compatible candidate gate result is not ok: ${result}"
  else
    [[ "$gate_rc" -ne 0 ]] || fail "incompatible candidate was accepted: ${result}"
    grep -Fq '"reason":"candidate_rejected"' "$result" ||
      fail "incompatible candidate gate reason is not candidate_rejected: ${result}"
  fi
}

# 1. Compatible patch in a data-only profile joins the tested list and passes.
run_qualify "$current_engine" "$candidate_engine" "$cur_cli" "$cur_share" \
  "$cand_cli" "$cand_share" "$out/compatible-report.json" "$out/work-compatible"
run_gate_expect "$out/compatible-report.json" "$out/compatible-gate.json" yes
grep -Fq '"qualification":"qualified_for_data_only_proposal"' "$out/compatible-report.json" ||
  fail "compatible report did not qualify for a data-only proposal"
grep -Fq '"promotion":"none"' "$out/compatible-report.json" ||
  fail "compatible report must record promotion none"
grep -Fq '"exact_build":"10.0.9+'"${candidate}"'"' "$out/compatible-report.json" ||
  fail "compatible report did not record the candidate exact build"

# 2. Wrong library fingerprint is rejected and differences are recorded.
run_qualify "$current_engine" "$candidate_engine" "$cur_cli" "$cur_share" \
  "$wrong_cli" "$wrong_share" "$out/wrong-fingerprint-report.json" "$out/work-wrong-fingerprint"
grep -Fq '"qualification":"rejected"' "$out/wrong-fingerprint-report.json" ||
  fail "wrong fingerprint report did not record rejection"
grep -Fq 'library_fingerprint_mismatch' "$out/wrong-fingerprint-report.json" ||
  fail "wrong fingerprint report did not record library_fingerprint_mismatch"
grep -Fq 'QUAL-DIFF-SYMBOL-RESOLUTION' "$out/wrong-fingerprint-report.json" ||
  fail "wrong fingerprint report did not record a finding ID difference"
run_gate_expect "$out/wrong-fingerprint-report.json" "$out/wrong-fingerprint-gate.json" no

# 3. Failing prerelease is rejected; the supported CLI path still works.
run_qualify "$current_engine" "$current_engine" "$cur_cli" "$cur_share" \
  "$pre_cli" "$pre_share" "$out/failing-prerelease-report.json" "$out/work-failing-prerelease"
grep -Fq '"qualification":"rejected"' "$out/failing-prerelease-report.json" ||
  fail "failing prerelease report did not record rejection"
run_gate_expect "$out/failing-prerelease-report.json" "$out/failing-prerelease-gate.json" no
empty_cwd="$out/empty-cwd"
mkdir -p "$empty_cwd"
(
  cd "$empty_cwd"
  env PATH="$empty_cwd" ProgramFiles="$empty_cwd" \
    KICAD_CLI="$cur_cli" KICAD_SHARE="$cur_share" \
    COPPERLINE_KICAD_TIMEOUT_MS= \
    "$current_engine" inspect "$repo_root/fixtures/inspect-mini" --part R1 \
    > "$out/current-cli-after-prerelease.json"
)
grep -Fq '"ok":true' "$out/current-cli-after-prerelease.json" ||
  fail "supported current CLI stopped working after prerelease rejection"

cat > "$out/result.json" <<EOF
{"schema":"copperline.qualify-job.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","fixture_manifest_sha256":"${manifest_sha}","fixture_evidence":"synthetic redistributable toolchain fixtures","cases":[{"name":"compatible","report":"${out}/compatible-report.json","gate":"${out}/compatible-gate.json","qualification":"qualified_for_data_only_proposal","promotion":"none"},{"name":"wrong_fingerprint","report":"${out}/wrong-fingerprint-report.json","gate":"${out}/wrong-fingerprint-gate.json","qualification":"rejected"},{"name":"failing_prerelease","report":"${out}/failing-prerelease-report.json","gate":"${out}/failing-prerelease-gate.json","qualification":"rejected"}],"supported_cli_after_prerelease":"${out}/current-cli-after-prerelease.json","promotion":"none"}
EOF
[[ -s "$out/result.json" ]] || fail "qualification result was not written"
grep -Fq '"ok":true' "$out/result.json" || fail "qualification result is not ok"
echo "PASS engine qualification: ${out}/result.json"
