#!/usr/bin/env bash
# Regression property for CI failure diagnostics in .github/checks/verify.sh.
# Run the real verify.sh in disposable copies with a controlled stub checker.
set -euo pipefail

script_dir="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -P "$script_dir/../.." && pwd)"
tmp_root="$(mktemp -d)"
cleanup() { rm -rf -- "$tmp_root"; }
trap cleanup EXIT

fail() {
  printf 'FAIL: %s\n' "$*" >&2
  exit 1
}

assert_exists() { [[ -f "$1" ]] || fail "missing file: $1"; }
assert_absent() { [[ ! -e "$1" ]] || fail "unexpected file: $1"; }
assert_contains() {
  local file="$1" needle="$2" label="$3"
  grep -Fq -- "$needle" "$file" || fail "${label}: missing '${needle}' in ${file}"
}
assert_not_contains() {
  local file="$1" needle="$2" label="$3"
  if grep -Fq -- "$needle" "$file"; then
    fail "${label}: unexpected '${needle}' in ${file}"
  fi
}
file_size() { wc -c < "$1" | tr -d '[:space:]'; }

# Build a disposable snapshot from the current tracked and non-ignored files.
base="$tmp_root/base"
mkdir -p "$base"
(
  cd "$repo_root"
  # "S" is a file that reuse.mjs removed, because it is no input.
  git ls-files -z -t --cached --others --exclude-standard | sed -z '/^S /d; s/^. //' | tar --null -T - -cf -
) | tar -xf - -C "$base"
assert_exists "$base/.github/checks/verify.sh"
assert_exists "$base/.agents/skills/c-cpp-project/references/c-cpp/clang-tidy.yaml"

# Replace the bundled verifier with a controlled stub. verify.sh still runs its
# own real scope checks, diagnostic function and failure decisions.
stub_dir="$base/.agents/skills/c-cpp-project/tools"
rm -rf -- "$stub_dir"
mkdir -p -- "$stub_dir"
cat > "$stub_dir/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.19)
project(copperline_verify_property_stub NONE)
enable_testing()
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/stub-c-cpp.sh" "${CMAKE_BINARY_DIR}/c-cpp" COPYONLY)
file(CHMOD "${CMAKE_BINARY_DIR}/c-cpp" PERMISSIONS
  OWNER_READ OWNER_WRITE OWNER_EXECUTE
  GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
add_test(NAME stub_checker_ok COMMAND "${CMAKE_COMMAND}" -E echo stub-checker-ok)
CMAKE
cat > "$stub_dir/stub-c-cpp.sh" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail

mode="${VERIFY_PROPERTY_MODE:?}"
# verify.sh runs the checker one time for each part of the tests.
part="${COPPERLINE_TEST_PART:?}"
logdir="${VERIFY_PROPERTY_LOGDIR:?}"
expected="${logdir}/expected-local.json"
normal_log="${logdir}/normal.log"
test_log="${logdir}/test-${part}.log"
test_detail="${VERIFY_PROPERTY_TEST_DETAIL:-Check tool, log or timeout: ctest}"
required_cases=(production_install production_cleanup unit_path_join \
  unit_profile_data fuzz_replay unit_coverage_gate unit_junit_check \
  unit_qualification_gate unit_workflow_policy unit_script_policy \
  unit_test_parts \
  json_scan_unit circuit_json_focused circuit_json_inspect \
  circuit_builder_contract \
  installed_qualification installed_inspect_synthetic installed_circuit_json \
  installed_tested_builds installed_input_preservation \
  installed_s6_missing_cli installed_s6_unsupported_version \
  installed_s6_missing_symbols installed_s6_missing_footprints \
  installed_s6_unreadable_libraries installed_k1_recorded_selection \
  installed_k1_recorded_missing installed_k1_ambiguous installed_invalid_input \
  installed_limits installed_image_size installed_unsupported_format installed_timeout \
  installed_external_tool_failure installed_subprocess_capture \
  installed_temp_confinement installed_settings installed_real_kicad \
  installed_roundtrip_synthetic installed_roundtrip_upgrade_synthetic \
  installed_roundtrip_real_kicad installed_roundtrip_connectivity_real_kicad \
  installed_roundtrip_shared_sheets installed_roundtrip_line_endings \
  installed_unicode_texts installed_unicode_texts_real_kicad \
  installed_roundtrip_integrity \
  unit_cmake_config unit_cmake_multi unit_cmake_roots unit_cmake_programs \
  installed_posix_descriptors unit_posix_faults \
  installed_requirements_cli unit_json_scan unit_requirements \
  unit_requirements_json unit_requirements_operation \
  unit_requirements_cli unit_requirements_fixtures \
  unit_requirements_operation_fixtures \
  unit_part_record unit_part_library installed_part_evidence \
  installed_part_review installed_real_part_evidence \
  unit_mcp unit_mcp_server installed_mcp \
  installed_mcp_session unit_stock installed_stock \
  unit_reference installed_reference installed_reference_parts \
  installed_reference_review \
  unit_part_import installed_part_import \
  unit_schematic unit_schematic_read unit_schematic_random \
  unit_schematic_layout unit_schematic_path unit_schematic_overview unit_schematic_index \
  installed_schematic installed_schematic_review \
  unit_rail installed_rail_check \
  installed_upgrade_check \
  installed_schematic_check \
  unit_sim_result unit_system_sim unit_system_omc unit_system_report \
  installed_system_simulation \
  unit_snapshot_compare unit_sheet_rules unit_net_members unit_net_property unit_rule_inputs \
  unit_expectation \
  unit_kicad_readers \
  unit_pcb installed_constraints \
  installed_schematic_real_kicad installed_schematic_real_local \
  unit_stress installed_stress_check \
  installed_schematic_real_numbers installed_schematic_real_detail installed_schematic_real_overview \
  unit_relayout installed_relayout installed_relayout_real_kicad \
  installed_schematic_real_check \
  installed_constraints_real_kicad \
  unit_spice_data unit_spice_bench \
  installed_simulate_circuit \
  installed_simulate_real \
  unit_vary_math unit_vary_study installed_simulate_variation \
  installed_variation_real \
  unit_eval installed_eval installed_eval_merge installed_eval_parts installed_eval_apply \
  unit_preview \
  unit_project_tx unit_tx_faults installed_tx \
  unit_sheet_merge \
  unit_upgrade installed_upgrade \
  unit_decision unit_decision_faults \
  unit_review installed_review \
  unit_authority unit_authority_faults \
  installed_eval_real_kicad installed_findings_real_kicad installed_states_real_kicad installed_files_real_kicad \
  installed_upgrade_real_kicad \
  installed_native installed_session installed_native_real_kicad \
  installed_schematic_real_drawings unit_drawings installed_drawings \
  unit_handoff installed_handoff)

write_report() {
  local ok="$1" test_status="$2" detail="$3" test_path="$4" normal_path="$5"
  jq -n --argjson ok "$ok" --arg status "$test_status" \
    --arg detail "$detail" --arg test_path "$test_path" \
    --arg normal_path "$normal_path" '{
      command: "local",
      pipeline: "test",
      root: ".",
      directory: "/tmp/copperline-property-stub",
      ok: $ok,
      results: [
        {name: "normal", status: "PASS", required: true,
         detail: "22 source entries", log: $normal_path},
        {name: "TEST", status: $status, required: true,
         detail: $detail, log: $test_path},
        {name: "GITHUB-HOSTED", status: "SKIPPED", required: false,
         detail: "Functional tests only. Hosted checks required before merge.", log: ""}
      ]
    }' > "$expected"
}

write_pass_logs() {
  : > "$normal_log"
  local src
  for src in main.c inspect.c toolchain.c kicad_adapter.c sexpr.c \
    json_parse.c json_scan.c circuit_json.c circuit_graph.c circuit_values.c \
    circuit_inspect.c circuit_report.c report.c text.c roundtrip.c \
    requirements.c requirements_units.c requirements_eval.c \
    requirements_trace.c requirements_json.c requirements_operation.c \
    requirements_report.c requirements_cli.c \
    json_tree.c json_write.c part_record.c part_check.c kicad_library.c \
    part_match.c part_binding.c part_search.c part_resolve.c \
    part_report.c part_cli.c requirements_input.c sink.c \
    mcp_message.c mcp_path.c mcp_tools.c mcp_run.c mcp_result.c \
    mcp_server.c mcp_cli.c stock_time.c stock_record.c stock_live.c \
    stock_check.c stock_report.c stock_cli.c \
    reference_math.c reference_json.c reference_pattern.c \
    reference_design.c reference_check.c reference_binding.c \
    reference_run.c reference_report.c reference_circuit.c \
    reference_cli.c \
    part_import_input.c part_import_convert.c part_import_compare.c \
    part_import.c part_import_report.c part_import_cli.c \
    rail_math.c rail_model.c rail_join.c rail_load.c rail_inputs.c rail_eval.c rail_figures.c \
    rail_budget.c rail_requirements.c rail_signal.c rail_order.c rail_text.c rail_report.c rail_cli.c \
    sha256.c project_files.c preview_binding.c \
    preview_files.c command_text.c eval.c eval_apply.c eval_class.c eval_cli.c eval_compare.c eval_edit.c \
    eval_explain.c eval_finding.c eval_homes.c eval_merge.c eval_next.c eval_parts.c eval_pins.c eval_report.c eval_scope.c eval_state.c \
    xml_read.c json_pull.c index_sort.c snapshot.c snapshot_compare.c finding_compare.c netlist_read.c erc_report.c \
    expectation.c schem_expect.c sheet_marks.c kicad_run.c check.c check_side.c check_rules.c sheet_pins.c net_names.c net_members.c finding_state.c net_graph.c net_bus.c label_pairs.c object_inputs.c project_inputs.c rule_inputs.c symbol_inputs.c net_sheet.c net_state.c symbol_pins.c check_files.c check_verdict.c check_report.c check_cli.c \
    pcb_read.c pcb_model.c pcb_math.c pcb_load.c pcb_join.c pcb_trace.c pcb_width.c pcb_spacing.c \
    pcb_eval.c pcb_nets.c pcb_rules.c pcb_files.c pcb_text.c pcb_report.c pcb_cli.c \
    sim_result.c sim_report.c sim_tool.c spice_model.c spice_raw.c spice_measure.c spice_bench.c \
    sim_decimal.c system_read.c system_scenario.c system_scenario_tests.c \
    system_bind.c system_source.c system_variables.c system_series.c system_measure.c \
    system_omc.c system_report.c system_inputs.c system_operation.c system_cli.c \
    spice_syntax.c spice_expression.c spice_element.c spice_source.c spice_names.c spice_scope.c \
    spice_bench_check.c spice_bind.c spice_notes.c spice_deck.c simulate.c simulate_run.c simulate_cli.c \
    vary_math.c vary_stats.c vary_samples.c vary_study.c vary_check.c vary_run.c vary_judge.c vary_notes.c vary_report.c vary_cli.c \
    stress_math.c stress_read.c stress_model.c stress_join.c stress_load.c \
    stress_eval.c stress_values.c stress_ambient.c stress_part.c stress_network.c \
    stress_guard.c stress_fault.c stress_expose.c stress_scope.c stress_text.c \
    stress_report.c stress_cli.c \
    project_tx.c tx_run.c tx_files.c tx_journal.c tx_cli.c \
    upgrade_tools.c upgrade.c upgrade_record.c upgrade_adopt.c upgrade_report.c upgrade_cli.c upgrade_newer.c \
    decision_record.c decision_log.c \
    review.c review_input.c review_check.c review_rows.c review_items.c review_find.c review_affected.c review_report.c review_decide.c review_show.c review_sign.c review_cli.c \
    output_stage.c table_write.c bom.c bom_cli.c handoff.c handoff_check.c handoff_collect.c handoff_list.c handoff_names.c handoff_page.c handoff_report.c handoff_cli.c \
    authority_ssh.c \
    drawings_shape.c drawings_map.c drawings_scan.c drawings_contact.c drawings_join.c drawings_overlap.c drawings_nets.c drawings_index.c drawings_facts.c \
    drawings_draw.c drawings_report.c drawings_html.c drawings_tables.c drawings_page.c drawings_files.c drawings_run.c drawings_cli.c \
    uuid.c library_guard.c library_convert.c schem_text.c schem_plan.c schem_values.c schem_model.c symbol_children.c schem_define.c schem_source.c \
    schem_generate.c schem_body.c schem_arrange.c schem_layout.c schem_layout_plan.c schem_layout_simple.c schem_layout_detail.c schem_layout_bank.c schem_layout_flow.c schem_layout_route.c schem_layout_side.c schem_layout_path.c schem_layout_sides.c schem_layout_index.c schem_layout_notes.c schem_layout_check.c schem_layout_overview.c schem_overview.c schem_overview_order.c schem_overview_index.c schem_overview_parts.c schem_overview_plan.c schem_write.c sheet_read.c sheet_nets.c \
    schem_verify.c schem_run.c schem_diff.c schem_previous.c schem_parts.c schem_files.c schem_report.c \
    sheet_merge.c sheet_merge_class.c sheet_merge_hash.c sheet_merge_item.c sheet_merge_read.c sheet_merge_write.c \
    schem_cli.c sexpr_walk.c \
    relayout_map.c relayout_blocks.c relayout_groups.c relayout_place.c relayout_files.c relayout_report.c relayout_run.c relayout_cli.c \
    toolchain_cache.c sheet_reuse.c relayout_select.c session.c native_lookup.c \
    native_compare.c native_preview.c native_run.c native_report.c native_cli.c \
    platform/interrupt.c \
    platform/list_common.c platform/win32.c platform/posix.c \
    platform/stop_posix.c platform/stop_win32.c \
    extra_01.c extra_02.c extra_03.c extra_04.c extra_05.c extra_06.c \
    extra_07.c; do
    printf 'engine/src/%s\n' "$src" >> "$normal_log"
  done
  printf -- '-- Board parts NOT BUILT and NOT TESTED: %d sources, %d tests, %d fuzz modes (x)\n' \
    "$(cmake -DLIST=sources -P .github/checks/parts.cmake | wc -l)" \
    "$(cmake -DLIST=cases -P .github/checks/parts.cmake | wc -l)" \
    "$(cmake -DLIST=fuzz-modes -P .github/checks/parts.cmake | wc -l)" >> "$normal_log"
  : > "$test_log"
  local i=1 name
  for name in "${required_cases[@]}"; do
    # Each part has its own cases. The fixture cases are in each part.
    case "$name" in
      production_install|production_cleanup) ;;
      installed_schematic_real_*) [[ "$part" == real-schematic ]] || continue ;;
      *_real|*_real_*) [[ "$part" == real-kicad ]] || continue ;;
      *) [[ "$part" == other ]] || continue ;;
    esac
    [[ "$name" != "${VERIFY_PROPERTY_LOST_CASE:-}" ]] || continue
    printf 'Test #%d: %s ..........................   Passed 0.01 sec\n' \
      "$i" "$name" >> "$test_log"
    i=$((i + 1))
  done
}

case "$mode" in
  fail)
    log="${VERIFY_PROPERTY_LOG:?}"
    write_report false "FAIL" "$test_detail" "$log" ""
    printf 'stub c-cpp failure: %s\n' "${VERIFY_PROPERTY_CAUSE:-injected}" >&2
    cat "$expected"
    exit 1
    ;;
  pass)
    write_pass_logs
    write_report true "PASS" "39 tests" "$test_log" "$normal_log"
    cat "$expected"
    exit 0
    ;;
  empty-pass)
    : > "$expected"
    exit 0
    ;;
  *)
    printf 'unknown property stub mode: %s\n' "$mode" >&2
    exit 2
    ;;
esac
STUB
chmod +x "$stub_dir/stub-c-cpp.sh"

# The stub mandatory-case list must not drift from verify.sh. Derive both sets
# from their sources so a new mandatory case fails this property test.
verify_cases="$tmp_root/verify-required-cases.txt"
stub_cases="$tmp_root/stub-required-cases.txt"
sed -n '/^required_cases=(/,/^done/p' "$base/.github/checks/verify.sh" \
  | tr ' ()\t' '\n\n\n\n' \
  | grep -E '^(production|installed|unit|circuit|json|fuzz)_[a-z0-9_]+$' | sort -u > "$verify_cases" || true
sed -n '/^required_cases=(/,/^)/p' "$stub_dir/stub-c-cpp.sh" \
  | tr ' ()\t' '\n\n\n\n' \
  | grep -E '^(production|installed|unit|circuit|json|fuzz)_[a-z0-9_]+$' | sort -u > "$stub_cases" || true
if ! cmp -s "$verify_cases" "$stub_cases"; then
  diff -u "$verify_cases" "$stub_cases" >&2 || true
  fail "verify diagnostics stub required cases drifted from verify.sh"
fi
for case in installed_roundtrip_synthetic \
  installed_roundtrip_upgrade_synthetic installed_roundtrip_real_kicad \
  installed_roundtrip_connectivity_real_kicad \
  installed_roundtrip_shared_sheets installed_roundtrip_line_endings \
  installed_unicode_texts installed_unicode_texts_real_kicad \
  installed_roundtrip_integrity \
  json_scan_unit circuit_json_focused circuit_json_inspect \
  circuit_builder_contract installed_circuit_json; do
  grep -qx -- "$case" "$stub_cases" \
    || fail "verify diagnostics stub is missing mandatory case: $case"
done

# Initialize a private repository so the revision check in verify.sh can run.
git -C "$base" init -q
git -C "$base" add -A
git -C "$base" -c user.name="Copperline Property" \
  -c user.email="copperline-property@example.invalid" \
  -c commit.gpgsign=false commit -qm "property fixture"

new_copy() {
  cp -a -- "$base" "$1"
}

run_verify() {
  local copy="$1" logdir="$2" status copy_revision
  shift 2
  mkdir -p "$logdir"
  copy_revision="$(git -C "$copy" rev-parse HEAD)"
  set +e
  (
    cd "$copy"
    env VERIFY_PROPERTY_LOGDIR="$logdir" \
      CANDIDATE_REVISION="$copy_revision" "$@" \
      bash .github/checks/verify.sh "${verify_scope:-all}"
  ) >"$logdir/verify.stdout" 2>"$logdir/verify.stderr"
  status=$?
  set -e
  printf '%s\n' "$status" > "$logdir/verify.exit"
}

scenario_small() {
  local copy="$tmp_root/small" logdir="$tmp_root/small-logs"
  local log="$logdir/test.log" diag="$copy/evidence/local-diagnostics.log"
  local status size diag_size
  new_copy "$copy"
  mkdir -p "$logdir"
  {
    printf 'Test project /tmp/copperline-property-stub\n'
    printf 'Start 1: injected_small_case\n'
    printf 'Failed CI3-SMALL-CAUSAL-MARKER expected exit 0 got 1\n'
    printf '1/1 Test #1: injected_small_case ... Failed\n'
  } > "$log"
  size="$(file_size "$log")"
  [[ "$size" -le 32768 ]] || fail "small: fixture log is not small: $size"

  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=fail \
    VERIFY_PROPERTY_LOG="$log" VERIFY_PROPERTY_CAUSE="injected-small"
  status="$(cat "$logdir/verify.exit")"
  [[ "$status" -eq 1 ]] || fail "small: expected exit 1, got $status"

  assert_exists "$copy/evidence/local.json"
  cmp -s "$logdir/expected-local.json" "$copy/evidence/local.json" ||
    fail "small: evidence/local.json was not retained unchanged"
  assert_exists "$diag"
  diag_size="$(file_size "$diag")"
  [[ "$diag_size" -gt 0 && "$diag_size" -le 32768 ]] ||
    fail "small: diagnostics size is not bounded: $diag_size"
  assert_contains "$diag" "c-cpp local failure: c-cpp local exited with status 1" "small diagnostics"
  assert_contains "$diag" "TEST: FAIL" "small diagnostics"
  assert_contains "$diag" "Check tool, log or timeout: ctest" "small diagnostics"
  assert_contains "$diag" "CI3-SMALL-CAUSAL-MARKER" "small diagnostics"
  assert_not_contains "$diag" "(bounded excerpt of" "small diagnostics"
  assert_contains "$logdir/verify.stderr" \
    "c-cpp local failure: c-cpp local exited with status 1" "small stderr"
  assert_contains "$logdir/verify.stderr" "CI3-SMALL-CAUSAL-MARKER" "small stderr"
  printf 'PASS verify diagnostics: small failing log (%s byte log, %s byte diagnostics)\n' \
    "$size" "$diag_size"
}

scenario_large() {
  local copy="$tmp_root/large" logdir="$tmp_root/large-logs"
  local log="$logdir/test.log" diag="$copy/evidence/local-diagnostics.log"
  local status size diag_size
  new_copy "$copy"
  mkdir -p "$logdir"
  {
    printf 'head marker CI3-LARGE-HEAD\n'
    awk 'BEGIN {
      s = "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789"
      for (i = 1; i <= 400; i++) printf "filler line %04d %s\n", i, s
    }'
    printf 'Failed CI3-LARGE-CAUSAL-MARKER expected exit 0 got 1\n'
    printf 'CI3-LARGE-INTERIOR-OMITTED\n'
    awk 'BEGIN {
      s = "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789"
      for (i = 401; i <= 800; i++) printf "filler line %04d %s\n", i, s
    }'
    printf 'tail marker CI3-LARGE-TAIL\n'
  } > "$log"
  size="$(file_size "$log")"
  [[ "$size" -gt 32768 ]] || fail "large: fixture log is not above 32768 bytes: $size"

  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=fail \
    VERIFY_PROPERTY_LOG="$log" VERIFY_PROPERTY_CAUSE="injected-large"
  status="$(cat "$logdir/verify.exit")"
  [[ "$status" -eq 1 ]] || fail "large: expected exit 1, got $status"

  assert_exists "$copy/evidence/local.json"
  cmp -s "$logdir/expected-local.json" "$copy/evidence/local.json" ||
    fail "large: evidence/local.json was not retained unchanged"
  assert_exists "$diag"
  diag_size="$(file_size "$diag")"
  [[ "$diag_size" -gt 0 && "$diag_size" -le 32768 && "$diag_size" -lt "$size" ]] ||
    fail "large: diagnostics size is not bounded: $diag_size (log $size)"
  assert_contains "$diag" "c-cpp local failure: c-cpp local exited with status 1" "large diagnostics"
  assert_contains "$diag" "TEST: FAIL" "large diagnostics"
  assert_contains "$diag" "Check tool, log or timeout: ctest" "large diagnostics"
  assert_contains "$diag" "bounded excerpt of ${size} bytes" "large diagnostics"
  assert_contains "$diag" "failure lines and first/last 8192" "large diagnostics"
  assert_contains "$diag" "CI3-LARGE-CAUSAL-MARKER" "large diagnostics"
  assert_contains "$diag" "CI3-LARGE-HEAD" "large diagnostics"
  assert_contains "$diag" "CI3-LARGE-TAIL" "large diagnostics"
  assert_not_contains "$diag" "CI3-LARGE-INTERIOR-OMITTED" "large diagnostics"
  assert_contains "$logdir/verify.stderr" "bounded excerpt of ${size} bytes" "large stderr"
  assert_contains "$logdir/verify.stderr" "CI3-LARGE-CAUSAL-MARKER" "large stderr"
  printf 'PASS verify diagnostics: large failing log (%s byte log, %s byte diagnostics)\n' \
    "$size" "$diag_size"
}

# A large CTest log. The failure is far from both ends of the log, or the
# checker stopped CTest during one test or during several tests that ran at the
# same time. The diagnostics must name each of them.
scenario_ctest() {
  local kind="$1" copy="$tmp_root/ctest-$1" logdir="$tmp_root/ctest-$1-logs"
  local log="$logdir/test.log" diag="$copy/evidence/local-diagnostics.log"
  local diag_size
  new_copy "$copy"
  mkdir -p "$logdir"
  awk -v kind="$kind" 'BEGIN {
    s = "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789"
    for (i = 1; i <= 9; i++) {
      printf "test %d\n      Start  %d: injected_case_%d\n\n", i, i, i
      for (k = 1; k <= 60; k++) printf "%d: line %02d %s\n", i, k, s
      if (kind == "stopped" && i == 9) exit
      if (kind == "parallel" && (i == 3 || i == 7)) continue
      if (kind == "parallel" && i == 9) exit
      if (kind == "failed" && i == 5) {
        printf "5: CI6-CAUSE-MARKER got 1\n"
        printf "5/9 Test  #5: injected_case_5 ....***Failed   41.50 sec\n"
      } else {
        printf "%d/9 Test  #%d: injected_case_%d ....   Passed    %d.25 sec\n", \
          i, i, i, i
      }
    }
    printf "\n89%% tests passed, 1 tests failed out of 9\n"
  }' > "$log"
  [[ "$(file_size "$log")" -gt 32768 ]] || fail "ctest $kind: log is small"
  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=fail \
    VERIFY_PROPERTY_LOG="$log" VERIFY_PROPERTY_CAUSE="injected-$kind"
  [[ "$(cat "$logdir/verify.exit")" -eq 1 ]] || fail "ctest $kind: exit status"
  assert_exists "$diag"
  diag_size="$(file_size "$diag")"
  [[ "$diag_size" -le 32768 ]] || fail "ctest $kind: not bounded: $diag_size"
  if [[ "$kind" == stopped ]]; then
    assert_contains "$logdir/verify.stderr" \
      "completed tests: 8 in 38.0 seconds" "ctest stopped"
    assert_contains "$logdir/verify.stderr" \
      "CTest stopped without a summary" "ctest stopped"
    assert_contains "$logdir/verify.stderr" \
      "running at the end: Start  9: injected_case_9" "ctest stopped"
    assert_contains "$logdir/verify.stderr" "8.25 injected_case_8" "ctest stopped"
  elif [[ "$kind" == parallel ]]; then
    local number
    assert_contains "$logdir/verify.stderr" "completed tests: 6 in" "ctest parallel"
    for number in 3 7 9; do
      assert_contains "$logdir/verify.stderr" \
        "running at the end: Start  $number: injected_case_$number" \
        "ctest parallel"
    done
    assert_not_contains "$logdir/verify.stderr" \
      "running at the end: Start  8: injected_case_8" "ctest parallel"
  else
    assert_contains "$logdir/verify.stderr" \
      "failed: 5/9 Test  #5: injected_case_5" "ctest failed"
    assert_contains "$logdir/verify.stderr" "5: CI6-CAUSE-MARKER got 1" "ctest failed"
    assert_contains "$logdir/verify.stderr" "1 tests failed out of 9" "ctest failed"
    assert_not_contains "$logdir/verify.stderr" "running at the end" "ctest failed"
    assert_not_contains "$logdir/verify.stderr" "without a summary" "ctest failed"
  fi
  printf 'PASS verify diagnostics: ctest %s (%s byte diagnostics)\n' \
    "$kind" "$diag_size"
}

scenario_empty() {
  local copy="$tmp_root/empty" logdir="$tmp_root/empty-logs"
  local diag="$copy/evidence/local-diagnostics.log" status
  new_copy "$copy"
  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=empty-pass
  status="$(cat "$logdir/verify.exit")"
  [[ "$status" -eq 1 ]] || fail "empty: expected exit 1, got $status"
  assert_exists "$copy/evidence/local.json"
  [[ ! -s "$copy/evidence/local.json" ]] ||
    fail "empty: evidence/local.json is not empty"
  assert_exists "$diag"
  assert_contains "$diag" \
    "c-cpp local failure: c-cpp local report assertions failed" "empty diagnostics"
  assert_contains "$diag" "evidence/local.json is missing or empty" "empty diagnostics"
  assert_contains "$logdir/verify.stderr" \
    "evidence/local.json is missing or empty" "empty stderr"
  printf 'PASS verify diagnostics: empty report cannot pass\n'
}

scenario_stale() {
  local copy="$tmp_root/stale" logdir="$tmp_root/stale-logs"
  local status
  new_copy "$copy"
  mkdir -p "$copy/evidence"
  printf 'CI3-STALE-DIAGNOSTIC-MARKER\n' > "$copy/evidence/local-diagnostics.log"
  printf 'CI3-STALE-ERR-MARKER\n' > "$copy/evidence/local.err"
  # The check of engine/parts still finds the shared lists below the stop.
  cat - "$base/CMakeLists.txt" > "$copy/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.19)
project(copperline)
# COPPERLINE_KICAD_BUILDS_FILE
message(FATAL_ERROR "expected property-test stop before production build")
CMAKE
  # Commit the disposable change so the clean-revision guard accepts the copy
  # and the test reaches the intended production configure stop.
  git -C "$copy" add CMakeLists.txt
  git -C "$copy" -c user.name="Copperline Property" \
    -c user.email="copperline-property@example.invalid" \
    -c commit.gpgsign=false commit -qm "expected property-test stop"

  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=pass
  status="$(cat "$logdir/verify.exit")"
  [[ "$status" -ne 0 ]] ||
    fail "stale: expected verify.sh to stop before production build, got 0"
  cat "$logdir/verify.stdout" "$logdir/verify.stderr" > "$logdir/verify.combined"
  assert_contains "$logdir/verify.combined" \
    "expected property-test stop before production build" "stale output"
  assert_not_contains "$logdir/verify.combined" "c-cpp local failure:" "stale output"
  assert_not_contains "$logdir/verify.combined" "CI3-STALE-DIAGNOSTIC-MARKER" "stale output"
  assert_exists "$copy/evidence/local.json"
  cmp -s "$logdir/expected-local.json" "$copy/evidence/local.json" ||
    fail "stale: evidence/local.json was not retained unchanged"
  assert_absent "$copy/evidence/local-diagnostics.log"
  if [[ -e "$copy/evidence/local.err" ]]; then
    assert_not_contains "$copy/evidence/local.err" "CI3-STALE-ERR-MARKER" "stale local.err"
  fi
  printf 'PASS verify diagnostics: stale diagnostics removed on local success\n'
}

# Each part has a passed run, but a mandatory case is in none.
scenario_lost() {
  local case="$1" copy="$tmp_root/lost-$1" logdir="$tmp_root/lost-$1-logs"
  new_copy "$copy"
  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=pass \
    VERIFY_PROPERTY_LOST_CASE="$case"
  [[ "$(cat "$logdir/verify.exit")" -eq 1 ]] || fail "lost $case: exit status"
  assert_contains "$logdir/verify.stderr" \
    "TEST logs are missing passed mandatory case: $case" "lost $case"
  # The output has the results of all parts, not only of the last one.
  assert_contains "$logdir/verify.stderr" \
    "--- test results: $logdir/test-other.log ---" "lost $case"
  assert_contains "$logdir/verify.stderr" ": unit_json_scan ." "lost $case"
  assert_contains "$logdir/verify.stderr" \
    "--- test results: $logdir/test-real-kicad.log ---" "lost $case"
  assert_contains "$logdir/verify.stderr" \
    ": installed_roundtrip_real_kicad ." "lost $case"
  assert_contains "$logdir/verify.stderr" \
    "--- test results: $logdir/test-real-schematic.log ---" "lost $case"
  assert_contains "$logdir/verify.stderr" \
    ": installed_schematic_real_check ." "lost $case"
  assert_exists "$copy/evidence/local-other.json"
  assert_exists "$copy/evidence/local-real-kicad.json"
  assert_exists "$copy/evidence/local-real-schematic.json"
  printf 'PASS verify diagnostics: %s is in no part\n' "$case"
}

# The two jobs of the workflow each run one scope. "local" passes without a
# production build, and still fails for a lost case. "production" does not run the
# local verifier, and it fails if the production build fails.
scenario_scopes() {
  local copy="$tmp_root/scopes" logdir="$tmp_root/scopes-logs" expected verify_scope
  new_copy "$copy"
  printf 'cmake_minimum_required(VERSION 3.19)\nproject(copperline)\n%s\n%s\n' \
    '# COPPERLINE_KICAD_BUILDS_FILE' 'message(FATAL_ERROR "production build reached")' |
    cat - "$base/CMakeLists.txt" > "$copy/CMakeLists.txt"
  git -C "$copy" add CMakeLists.txt
  git -C "$copy" -c user.name="Copperline Property" \
    -c user.email="copperline-property@example.invalid" \
    -c commit.gpgsign=false commit -qm "expected property-test stop"
  for verify_scope in local production other; do
    rm -rf -- "$copy/evidence" "$copy/build"
    run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=pass
    case "$verify_scope" in
      local) expected=0 ;;
      production) expected=1 ;;
      *) expected=2 ;;
    esac
    [[ "$(cat "$logdir/verify.exit")" -eq "$expected" ]] ||
      fail "scope $verify_scope: exit status $(cat "$logdir/verify.exit")"
    if [[ "$verify_scope" = local ]]; then
      assert_exists "$copy/evidence/local-real-schematic.json"
    else
      assert_absent "$copy/evidence/local.json"
    fi
    if [[ "$verify_scope" = production ]]; then
      assert_contains "$logdir/verify.stderr" "production build reached" "scope"
    else
      assert_not_contains "$logdir/verify.stderr" "production build reached" "scope"
    fi
  done
  verify_scope=local
  run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=pass \
    VERIFY_PROPERTY_LOST_CASE=unit_path_join
  [[ "$(cat "$logdir/verify.exit")" -eq 1 ]] || fail "scope local: a lost case passes"
  # Each job of the workflow runs one part. Together the jobs require each case.
  local lost total=0 count
  for lost in other:unit_path_join real-kicad:installed_real_kicad \
      real-schematic:installed_schematic_real_kicad; do
    verify_scope="local-${lost%%:*}"
    rm -rf -- "$copy/evidence" "$copy/build"
    run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=pass
    [[ "$(cat "$logdir/verify.exit")" -eq 0 ]] || fail "scope $verify_scope: exit status"
    [[ "$(cd "$copy/evidence" && echo local-*.json)" = "$verify_scope.json" ]] ||
      fail "scope $verify_scope: other parts"
    count="$(sed -nE 's/^c-cpp local: ([0-9]+) of [0-9]+ mandatory.*/\1/p' "$logdir/verify.stdout")"
    total=$((total + count - 2))
    run_verify "$copy" "$logdir" VERIFY_PROPERTY_MODE=pass \
      VERIFY_PROPERTY_LOST_CASE="${lost#*:}"
    [[ "$(cat "$logdir/verify.exit")" -eq 1 ]] || fail "scope $verify_scope: a lost case passes"
  done
  # The two fixture cases are in each part.
  [[ "$((total + 2))" -eq "$(wc -l < "$verify_cases")" ]] ||
    fail "the parts check $((total + 2)) mandatory cases"
  printf 'PASS verify diagnostics: scopes local and production\n'
}

scenario_small
scenario_large
scenario_scopes
scenario_lost unit_path_join
scenario_lost installed_real_kicad
scenario_lost installed_schematic_real_kicad
scenario_ctest stopped
scenario_ctest parallel
scenario_ctest failed
scenario_empty
scenario_stale
