#!/usr/bin/env bash
# Check the production engine. Usage: verify.sh [<scope>]
#   local       Run the local verifier on this project and on the pinned prototype.
#   production  Build and install the program, run all tests, and make the evidence.
#   all         Do both. This is the default.
# The workflow divides each of the two scopes, so that the parts run at one time:
#   local-other, local-real-kicad, local-real-schematic
#               Run the local verifier with one part of the tests. The jobs
#               "engineering" do this. The first one also checks the prototype.
#   production-part <part>
#               Build and install the program and run one part of the tests. The jobs
#               "acceptance" do this.
#   production-join <directory>
#               Require the evidence of all parts, and make the evidence of the
#               complete run. The job "production" does this.
set -euo pipefail
scope="${1:-all}"
part=""
local_parts=(other real-kicad real-schematic)
usage() {
  echo "Usage: verify.sh [all|local|local-other|local-real-kicad|local-real-schematic|production|production-part <part>|production-join <directory>]" >&2
  exit 2
}
case "$scope" in
  all|local|production) [[ $# -le 1 ]] || usage ;;
  local-other|local-real-kicad|local-real-schematic)
    [[ $# -eq 1 ]] || usage
    local_parts=("${scope#local-}")
    scope=local
    ;;
  production-part)
    [[ $# -eq 2 && "$2" =~ ^[1-4]$ ]] || usage
    part="$2"
    ;;
  production-join)
    [[ $# -eq 2 && -d "$2" ]] || usage
    parts_dir="$(cd -P "$2" && pwd)"
    ;;
  *) usage ;;
esac
cd "$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# Only the three runs of the local verifier use a part of the tests and the cache.
unset COPPERLINE_TEST_PART CMAKE_C_COMPILER_LAUNCHER

if ! bash .github/checks/revision-guard.sh "$PWD" "${CANDIDATE_REVISION:-}"; then
  exit 1
fi

native_pwd() { pwd -W 2>/dev/null || pwd; }
native_dir() { (cd -P "$1" && native_pwd); }
native_path() {
  local dir base
  dir=$(dirname "$1")
  base=$(basename "$1")
  printf '%s/%s\n' "$(native_dir "$dir")" "$base"
}

# Name the tests that failed, or the test that ran when the log stopped. The
# checker stops the complete CTest command after 300 seconds, and CTest then
# writes no summary. The output has at most 7000 bytes.
show_ctest_state() {
  local log="$1"
  grep -qE '^ *Start +[0-9]+: ' -- "$log" || return 0
  {
    echo "--- CTest state ---"
    awk '
      /^ *Start +[0-9]+: / {
        text = $0; sub(/^ */, "", text)
        number = text; sub(/^Start +/, "", number); sub(/:.*/, "", number)
        order[++started] = number; running[number] = text
      }
      /^ *[0-9]+\/[0-9]+ +Test +#[0-9]+: / {
        number = $0; sub(/^[^#]*#/, "", number); sub(/:.*/, "", number)
        delete running[number]; done++
        if (match($0, /[0-9.]+ sec/)) {
          seconds += substr($0, RSTART, RLENGTH - 4)
        }
        if ($0 !~ / Passed /) { failed[++bad] = $0 }
      }
      /tests? failed out of/ { summary = $0 }
      END {
        printf "completed tests: %d in %.1f seconds\n", done, seconds
        for (i = 1; i <= bad && i <= 20; i++) print "failed: " failed[i]
        if (summary != "") print summary
        else print "CTest stopped without a summary (time limit or crash)."
        for (i = 1; i <= started; i++)
          if (order[i] in running) print "running at the end: " running[order[i]]
      }' "$log" | cut -c1-200
    echo "slowest tests (seconds):"
    sed -nE 's/^ *[0-9]+\/[0-9]+ +Test +#[0-9]+: +([A-Za-z0-9_]+).* ([0-9.]+) sec.*/\2 \1/p' \
      "$log" | sort -rn | sed -n '1,8p'
    local number
    sed -nE 's/^ *[0-9]+\/[0-9]+ +Test +#([0-9]+): .*(Failed|Timeout|Exception|Not Run).*/\1/p' \
      "$log" | sed -n '1,3p' | while IFS= read -r number; do
      echo "last output of test #${number}:"
      grep -E "^${number}: " -- "$log" | tail -n 8 | cut -c1-160
    done
  } | head -c 7000 || true
}

# The arguments after the reason are more CTest logs. The results of their tests
# are in the output, because evidence/local.json is the report of one part only.
show_local_failure() {
  local reason="$1"
  shift
  local out="evidence/local-diagnostics.log"
  {
    echo "c-cpp local failure: ${reason}"
    if [[ -s evidence/local.json ]]; then
      echo "--- c-cpp local JSON report ---"
      head -c 8192 evidence/local.json || true
      echo
      if jq -e . evidence/local.json >/dev/null 2>&1; then
        echo "--- c-cpp result summary ---"
        jq -r '(.results // [])[] |
          "\(.name): \(.status) required=\(.required) detail=\(.detail) log=\(.log)"' \
          evidence/local.json || true
        local logs log_path size
        logs=$(jq -r '(.results // [])[] |
          select(.status == "FAIL") | .log // empty' \
          evidence/local.json 2>/dev/null || true)
        if [[ -z "$logs" ]]; then
          logs=$(jq -r '(.results // [])[] |
            select(.required == true) | .log // empty' \
            evidence/local.json 2>/dev/null || true)
        fi
        while IFS= read -r log_path; do
          [[ -n "$log_path" ]] || continue
          echo "--- log: ${log_path} ---"
          if [[ -f "$log_path" ]]; then
            show_ctest_state "$log_path" || true
            size=$(wc -c < "$log_path" || echo 0)
            if (( size <= 32768 )); then
              cat -- "$log_path" || true
            else
              echo "(bounded excerpt of ${size} bytes: failure lines and first/last 8192)"
              grep -n -E 'Failed|FAILED|Error|error:|expected|Failure|not found' \
                -- "$log_path" | head -n 40 | cut -c1-240 || true
              head -c 8192 -- "$log_path" || true
              echo
              echo "..."
              tail -c 8192 -- "$log_path" || true
            fi
          else
            echo "missing or unreadable log: ${log_path}"
          fi
        done <<< "$logs"
      else
        echo "evidence/local.json is not valid JSON"
      fi
    else
      echo "evidence/local.json is missing or empty"
    fi
    if [[ -s evidence/local.err ]]; then
      echo "--- c-cpp local stderr ---"
      head -c 8192 evidence/local.err || true
    fi
    local part_log
    for part_log in "$@"; do
      echo "--- test results: ${part_log} ---"
      { grep -E 'Test +#[0-9]+: ' -- "$part_log" | cut -c1-120 | head -c 16384; } || true
    done
  } > "$out" 2>&1 || true
  cat "$out" >&2 || true
}

# Positive production scope. The foundation-only rejection is gone: require the
# owned engine sources, portable adapter, fixtures and production host.
test -f CMakeLists.txt
grep -q 'project(copperline' CMakeLists.txt
test -f engine/include/copperline/copperline.h
for src in main.c inspect.c toolchain.c kicad_adapter.c sexpr.c json_parse.c \
  json_scan.c circuit_json.c circuit_graph.c circuit_values.c circuit_inspect.c \
  circuit_report.c report.c text.c roundtrip.c \
  requirements.c requirements_units.c requirements_eval.c \
  requirements_trace.c requirements_json.c requirements_operation.c \
  requirements_report.c requirements_cli.c \
  json_tree.c json_write.c part_record.c part_check.c kicad_library.c \
  part_match.c part_binding.c part_search.c part_resolve.c part_report.c \
  part_cli.c requirements_input.c sink.c mcp_message.c mcp_path.c \
  mcp_tools.c mcp_run.c mcp_result.c mcp_server.c mcp_cli.c \
  stock_time.c stock_record.c stock_live.c \
  stock_check.c stock_report.c stock_cli.c \
  reference_math.c reference_json.c reference_pattern.c reference_design.c \
  reference_check.c reference_binding.c reference_run.c reference_report.c \
  reference_circuit.c reference_cli.c \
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
  platform/list_common.c platform/interrupt.c platform/win32.c \
  platform/posix.c platform/stop_posix.c platform/stop_win32.c; do
  test -f "engine/src/$src"
done
grep -q 'copperline.circuit-json.v1' engine/src/circuit_report.c
grep -q 'inspect_circuit_json' engine/src/circuit_report.c
grep -q 'copperline.inspect.v1' engine/src/kicad_adapter.c
grep -q 'kicad-10' engine/src/kicad_adapter.c
grep -q '20260306' engine/src/kicad_adapter.c
grep -q '20251024' engine/src/kicad_adapter.c
grep -q '20260206' engine/src/kicad_adapter.c
test -f fixtures/inspect-mini/inspect-mini.kicad_pro
test -f fixtures/inspect-mini/inspect-mini.kicad_sch
test -f fixtures/inspect-mini/power.kicad_sch
test -f fixtures/toolchain-recorded.json
test -f fixtures/synthetic-kicad/share/kicad/template/sym-lib-table
test -f fixtures/synthetic-kicad/share/kicad/template/fp-lib-table
test -f fixtures/requirements/requirements-ambiguous.json
test -f fixtures/requirements/requirements-resolved.json
test -f fixtures/requirements/requirements-partial.json
test -f engine/tests/test_json_scan.c
test -f engine/tests/test_requirements.c
test -f engine/tests/test_requirements_json.c
test -f engine/tests/test_requirements_operation.c
test -f engine/tests/test_requirements_cli.c
test -f engine/tests/case_requirements_cli.cmake
test -f engine/tests/test_requirements_fixtures.cmake
test -f engine/tests/test_part_record.c
test -f engine/tests/test_part_library.c
test -f engine/tests/part_helpers.cmake
test -f engine/tests/case_part_evidence.cmake
test -f engine/tests/case_part_review.cmake
test -f engine/tests/case_real_part_evidence.cmake
test -f engine/tests/test_part_import.c
test -f engine/tests/case_part_import.cmake
test -f engine/tests/test_mcp.c
test -f engine/tests/test_mcp_server.c
test -f engine/tests/mcp_helpers.cmake
test -f engine/tests/mcp_feeder.cmake
test -f engine/tests/mcp_hanging.cmake
test -f engine/tests/case_mcp.cmake
test -f engine/tests/case_mcp_session.cmake
test -f engine/tests/test_stock.c
test -f engine/tests/case_stock.cmake
test -f fixtures/stock/request.json
test -f engine/tests/test_reference.c
test -f engine/tests/fuzz_reference.c
test -f engine/tests/reference_helpers.cmake
test -f engine/tests/case_reference.cmake
test -f engine/tests/case_reference_parts.cmake
test -f engine/tests/case_reference_review.cmake
test -f reference-circuits/adjustable-linear-regulator/circuit.json
test -f fixtures/reference-circuits/buffered-divider.json
test -f fixtures/part-evidence/records/dual-amplifier.json
test -f fixtures/part-evidence/stock/lm358-soic8.json
test -f fixtures/part-evidence/share/kicad/template/sym-lib-table
test -f engine/tests/test_requirements_operation_fixtures.cmake
test -f .github/checks/production-evidence.cmake
test -f .github/checks/production-evidence-test.cmake
test -f profiles/kicad-10-builds.json
test -f fixtures/qualification.json
test -f engine/coverage-baseline.json
test -f .github/checks/coverage-gate.cmake
test -f .github/checks/qualification-gate.cmake
test -f .github/checks/workflow-policy.cmake
test -f docs/manual-review-c11.md
grep -q 'COPPERLINE_KICAD_BUILDS_FILE' CMakeLists.txt

jq -e '.host == "." and .verification == "github-hosted" and
  (.exclude // [] | length == 0)' .c-cpp.json
cmp .clang-tidy .agents/skills/c-cpp-project/references/c-cpp/clang-tidy.yaml

revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"
expected_revision="${CANDIDATE_REVISION:-$revision}"

mkdir -p evidence/production
printf 'revision=%s\ntree=%s\nworktree=clean\n' "$revision" "$tree" > evidence/production/revision.txt
work="$(mktemp -d)"
cleanup() {
  rm -rf -- "$work"
  if [[ -n "${CMAKE_C_COMPILER_LAUNCHER:-}" ]]; then compile_cache_end > /dev/null || true; fi
}
trap cleanup EXIT

parallel_level="${CTEST_PARALLEL_LEVEL:-4}"

# The property test reads required_cases from the start of a line, so the lines in
# this condition and in the next one have no indentation.
if [[ "$scope" != production* ]]; then
# 1. Build the bundled verifier and prove .c-cpp.json uses the production host.
cmake -S .agents/skills/c-cpp-project/tools -B build/checker -G Ninja \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/checker
if [[ "${local_parts[0]}" = other ]]; then
  ctest --test-dir build/checker --no-tests=error --output-on-failure
fi
rm -f -- evidence/local.err evidence/local-diagnostics.log \
  evidence/local-other.json evidence/local-real-kicad.json \
  evidence/local-real-schematic.json
# The checker stops CTest after 300 seconds. So it runs three times, each time
# with one part of the tests, and four tests run at the same time: a hosted Linux
# runner has four processors. Each test has its own work directory.
run_local_part() {
  local part="$1" local_start=$SECONDS local_status
  set +e
  COPPERLINE_TEST_PART="$part" CTEST_PARALLEL_LEVEL="$parallel_level" ./build/checker/c-cpp local --project . --json > evidence/local.json 2> evidence/local.err
  local_status=$?
  set -e
  echo "c-cpp local, tests '${part}': $((SECONDS - local_start)) seconds with the build"
  if [[ $local_status -ne 0 ]]; then
    show_local_failure "c-cpp local exited with status ${local_status} (tests '${part}')"
    exit 1
  fi
  if ! jq -e '.ok and .pipeline == "test" and
    any(.results[]; .name == "normal" and .status == "PASS" and
      (.detail | test("^[1-9][0-9]* source entries$"))) and
    any(.results[]; .name == "TEST" and .status == "PASS") and
    any(.results[]; .name == "GITHUB-HOSTED" and .status == "SKIPPED")' \
    evidence/local.json >/dev/null; then
    show_local_failure "c-cpp local report assertions failed"
    exit 1
  fi
  normal_log=$(jq -r '.results[] | select(.name == "normal") | .log' evidence/local.json)
  test_log=$(jq -r '.results[] | select(.name == "TEST") | .log' evidence/local.json)
  if [[ ! -f "$normal_log" || ! -f "$test_log" ]]; then
    show_local_failure "c-cpp local did not produce normal or TEST logs"
    exit 1
  fi
  echo "tests '${part}': $(grep -m 1 '^Total Test time' -- "$test_log" || echo 'no test time'); the limit is 300 seconds"
  cp evidence/local.json "evidence/local-${part}.json"
}
# Each run builds the same sources with the same flags, and two tests build them again.
# The production build does not use this cache.
source .github/checks/compile-cache.sh
compile_cache_start
test_logs=()
for test_part in "${local_parts[@]}"; do
  run_local_part "$test_part"
  test_logs+=("$test_log")
done
compile_cache_end
for src in main.c inspect.c toolchain.c kicad_adapter.c sexpr.c json_parse.c \
  json_scan.c circuit_json.c circuit_graph.c circuit_values.c circuit_inspect.c \
  circuit_report.c report.c text.c roundtrip.c \
  requirements.c requirements_units.c requirements_eval.c \
  requirements_trace.c requirements_json.c requirements_operation.c \
  requirements_report.c requirements_cli.c \
  json_tree.c json_write.c part_record.c part_check.c kicad_library.c \
  part_match.c part_binding.c part_search.c part_resolve.c part_report.c \
  part_cli.c requirements_input.c sink.c mcp_message.c mcp_path.c \
  mcp_tools.c mcp_run.c mcp_result.c mcp_server.c mcp_cli.c \
  stock_time.c stock_record.c stock_live.c \
  stock_check.c stock_report.c stock_cli.c \
  reference_math.c reference_json.c reference_pattern.c reference_design.c \
  reference_check.c reference_binding.c reference_run.c reference_report.c \
  reference_circuit.c reference_cli.c \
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
  native_compare.c native_preview.c native_run.c native_report.c native_cli.c; do
  if ! grep -q "engine/src/$src" "$normal_log"; then
    show_local_failure "normal log is missing owned source entry: engine/src/$src"
    exit 1
  fi
done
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
  installed_requirements_cli unit_json_scan unit_requirements \
  unit_requirements_json unit_requirements_operation unit_requirements_cli \
  unit_requirements_fixtures unit_requirements_operation_fixtures \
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
case "$(uname -s)" in
  Linux|Darwin) required_cases+=(installed_posix_descriptors unit_posix_faults) ;;
esac
# With one part, the other jobs check the cases of the other parts. The names give
# the part. unit_test_parts proves that the parts are together the complete list. A
# case that has another part than its name must be in the wrong log, so it fails.
part_of_case() {
  case "$1" in
    installed_schematic_real_*) echo real-schematic ;;
    *_real|*_real_*) echo real-kicad ;;
    *) echo other ;;
  esac
}
checked_cases=0
for case in "${required_cases[@]}"; do
  if [[ "${#local_parts[@]}" -eq 1 && "$case" != production_* \
      && "$(part_of_case "$case")" != "${local_parts[0]}" ]]; then
    continue
  fi
  checked_cases=$((checked_cases + 1))
  pattern="Test[[:space:]]+#[0-9]+:"
  pattern="${pattern}[[:space:]]+${case}[[:space:]].*Passed"
  if ! grep -Eq "$pattern" "${test_logs[@]}"; then
    show_local_failure "TEST logs are missing passed mandatory case: ${case}" "${test_logs[@]}"
    exit 1
  fi
done

echo "c-cpp local: ${checked_cases} of ${#required_cases[@]} mandatory cases are in the parts: ${local_parts[*]}"

bash .github/checks/parts.sh not-run "$normal_log" "${test_logs[@]}"
fi

if [[ "$scope" != local && "$scope" != production-join ]]; then

# 2. Build the production target from clean output directories, then install it
#    outside the build and source trees and test the installed executable.
rm -rf build/verify
cmake -S . -B build/verify -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCOPPERLINE_REAL_KICAD_TESTS=ON \
  -DCOPPERLINE_REAL_NGSPICE_TESTS=ON
cmake --build build/verify
jq -e '[.[] | select(.file | test("/engine/src/"))] | length >= 22' \
  build/verify/compile_commands.json
for src in main.c inspect.c toolchain.c kicad_adapter.c sexpr.c json_parse.c \
  json_scan.c circuit_json.c circuit_graph.c circuit_values.c circuit_inspect.c \
  circuit_report.c report.c text.c roundtrip.c \
  requirements.c requirements_units.c requirements_eval.c \
  requirements_trace.c requirements_json.c requirements_operation.c \
  requirements_report.c requirements_cli.c \
  json_tree.c json_write.c part_record.c part_check.c kicad_library.c \
  part_match.c part_binding.c part_search.c part_resolve.c part_report.c \
  part_cli.c requirements_input.c sink.c mcp_message.c mcp_path.c \
  mcp_tools.c mcp_run.c mcp_result.c mcp_server.c mcp_cli.c \
  stock_time.c stock_record.c stock_live.c \
  stock_check.c stock_report.c stock_cli.c \
  reference_math.c reference_json.c reference_pattern.c reference_design.c \
  reference_check.c reference_binding.c reference_run.c reference_report.c \
  reference_circuit.c reference_cli.c \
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
  native_compare.c native_preview.c native_run.c native_report.c native_cli.c; do
  grep -q "engine/src/$src" build/verify/compile_commands.json
done

install_prefix="$work/install"
cmake --install build/verify --prefix "$(native_dir "$work")/install"
exe="$install_prefix/bin/copperline"
if [[ -f "$exe.exe" ]]; then
  exe="$exe.exe"
fi
if [[ ! -f "$exe" || ! -x "$exe" ]]; then
  echo "Installed production executable is missing: $exe" >&2
  exit 1
fi
"$exe" --version

# The parts have the same program, so only the first one does these checks.
if [[ -z "$part" || "$part" = 1 ]]; then
fixture_copy="$work/fixture"
clean_cwd="$work/cwd"
mkdir -p "$fixture_copy" "$clean_cwd" "$work/empty"
cp -R fixtures/inspect-mini/. "$fixture_copy/"
(
  cd "$fixture_copy"
  find . -type f -print0 | sort -z | xargs -0 sha256sum
) > "$work/fixture.sha256.before"
(
  cd "$clean_cwd"
  env -u KICAD_CLI -u KICAD_SHARE -u COPPERLINE_KICAD_TIMEOUT_MS \
    PATH="$work/empty" ProgramFiles="$work/empty" \
    "$exe" inspect "$(native_dir "$fixture_copy")" --part R1 \
    > "$work/installed-inspect.json"
)
cp "$work/installed-inspect.json" evidence/production/installed-inspect.json
jq -e '.schema == "copperline.inspect.v1" and .ok and
  .project.sheet_count == 2 and .project.parts_count == 2 and
  .selection.reference == "R1" and .selection.value == "10k" and
  .toolchain.selected.version == "10.0.9" and
  .toolchain.selected.libraries.symbols.status == "ok" and
  .toolchain.selected.libraries.footprints.status == "ok"' \
  evidence/production/installed-inspect.json
requirements_fixture="$(native_dir "$PWD/fixtures/requirements")/requirements-resolved.json"
# One failure and one point without a result: the exit status must be 3.
requirements_status=0
(
  cd "$clean_cwd"
  env -u KICAD_CLI -u KICAD_SHARE -u COPPERLINE_KICAD_TIMEOUT_MS \
    PATH="$work/empty" ProgramFiles="$work/empty" \
    "$exe" check requirements "$requirements_fixture" \
      --measure PWR-01 nominal 5 V --measure PWR-01 worst_case 5.4 V \
    > "$work/installed-requirements.json"
) || requirements_status=$?
if [[ "$requirements_status" -ne 3 ]]; then
  echo "check requirements exit status: $requirements_status, expected 3" >&2
  exit 1
fi
cp "$work/installed-requirements.json" evidence/production/installed-requirements.json
jq -e '.schema == "copperline.requirements.v1" and
  .operation == "check_requirements" and (.ok | not) and
  (.complete | not) and .incomplete_reason == "not_checked" and
  .counts.requirements == 1 and .counts.fail == 1 and
  .counts.cases_pass == 1 and .counts.cases_fail == 1 and
  .counts.cases_not_checked == 1 and
  .requirements[0].id == "PWR-01" and .requirements[0].state == "fail" and
  .requirements[0].reason == "above_max" and
  .requirements[0].cases[0].state == "pass" and
  .requirements[0].cases[1].state == "fail" and
  .requirements[0].cases[2].state == "not_checked"' \
  evidence/production/installed-requirements.json
(
  cd "$fixture_copy"
  find . -type f -print0 | sort -z | xargs -0 sha256sum
) > "$work/fixture.sha256.after"
cmp "$work/fixture.sha256.before" "$work/fixture.sha256.after"
unexpected=$(find "$fixture_copy" \( -name '*.kicad_pcb' -o -name '*.kicad_prl' \) -print -quit)
if [[ -n "$unexpected" ]]; then
  echo "Installed inspection created an unexpected file: $unexpected" >&2
  exit 1
fi
circuit_copy="$work/circuit"
mkdir -p "$circuit_copy"
cp -R fixtures/circuit-json/. "$circuit_copy/"
(
  cd "$circuit_copy"
  find . -type f -print0 | sort -z | xargs -0 sha256sum
) > "$work/circuit.sha256.before"
(
  cd "$clean_cwd"
  env -u KICAD_CLI -u KICAD_SHARE -u COPPERLINE_KICAD_TIMEOUT_MS \
    PATH="$work/empty" ProgramFiles="$work/empty" \
    "$exe" inspect --circuit-json \
      "$(native_dir "$circuit_copy")/dual-follower.json" \
    > "$work/installed-circuit.json"
)
cp "$work/installed-circuit.json" evidence/production/installed-circuit.json
jq -e '.schema == "copperline.circuit-json.v1" and .ok and
  .operation == "inspect_circuit_json" and
  .graph.component_count == 5 and .graph.pin_count == 16 and
  .graph.net_count == 6 and .graph.connected_pin_count == 16 and
  .summary == "Circuit JSON: 5 components, 16 pins, 6 nets, 16 connected pins."' \
  evidence/production/installed-circuit.json
(
  cd "$circuit_copy"
  find . -type f -print0 | sort -z | xargs -0 sha256sum
) > "$work/circuit.sha256.after"
cmp "$work/circuit.sha256.before" "$work/circuit.sha256.after"
fi
fi

# 3. Run the named production CTest cases and require the exact mandatory set.
if [[ "$scope" != local ]]; then
junit="$(native_dir "$PWD/evidence/production")/junit.xml"
binding_src="$PWD/build/verify/test-evidence/installed-executable.sha256"
rm -f -- "$binding_src"
ctest_command="ctest --test-dir build/verify --no-tests=error --output-on-failure"
if [[ "$scope" = production-part ]]; then
  part_dir="$PWD/evidence/production-parts/$part"
  mkdir -p "$part_dir"
  ctest --test-dir build/verify --show-only > "$part_dir/tests.txt"
  # production-parts.sh has the same number of parts.
  expression="$(cmake "-DTESTS=$part_dir/tests.txt" "-DPART=$part/4" -DKIND=production \
    -P .github/checks/test-parts.cmake)"
  [[ -n "$expression" ]]
  # ctest starts the longest test first.
  cmake -DCOSTS=build/verify/Testing/Temporary/CTestCostData.txt -DKIND=production \
    -P .github/checks/test-parts.cmake
  cp evidence/production/*.* build/verify/CMakeCache.txt \
    build/verify/compile_commands.json "$part_dir/"
  cp "$exe" "$part_dir/copperline"
  CTEST_PARALLEL_LEVEL="$parallel_level" $ctest_command --tests-regex "$expression" \
    --output-junit "$(native_dir "$part_dir")/junit.xml"
  cp "$binding_src" "$part_dir/executable.sha256"
  echo "PASS part $part of the production tests. The job \"production\" joins the parts."
  exit 0
elif [[ "$scope" = production-join ]]; then
  # The parts did these runs. This directory gets only the files that the checks
  # below read.
  bash .github/checks/production-parts.sh "$parts_dir" "$expected_revision" "$junit"
  mkdir -p "$(dirname "$binding_src")"
  cp "$parts_dir/1/CMakeCache.txt" "$parts_dir/1/compile_commands.json" build/verify/
  cp "$parts_dir/1/executable.sha256" "$binding_src"
  cp "$parts_dir"/1/installed-*.json evidence/production/
  # An artifact does not keep the permission to run a file.
  exe="$work/copperline"
  cp "$parts_dir/1/copperline" "$exe"
  chmod +x "$exe"
  ctest_command="$ctest_command (in parts, joined by production-parts.sh)"
else
  CTEST_PARALLEL_LEVEL="$parallel_level" $ctest_command --output-junit "$junit"
fi
# The local verifier does not build or test engine/parts. The complete run has
# their tests. Require each part source in the build and each case in the report.
bash .github/checks/parts.sh check build/verify "$junit"
if [[ ! -f "$binding_src" ]]; then
  echo "CTest did not record the tested executable binding: $binding_src" >&2
  exit 1
fi
binding_digest=$(tr -d ' \r\n' < "$binding_src")
if [[ ! "$binding_digest" =~ ^[0-9a-f]{64}$ ]]; then
  echo "CTest executable binding is not a SHA256 digest: $binding_digest" >&2
  exit 1
fi
installed_sha=$(sha256sum "$exe" | awk '{print $1}')
if [[ "$installed_sha" != "$binding_digest" ]]; then
  echo "Installed executable differs from the executable bound to the test report" >&2
  exit 1
fi
retained_dir="$PWD/evidence/production/install/bin"
mkdir -p "$retained_dir"
retained_exe="$retained_dir/$(basename "$exe")"
cp "$exe" "$retained_exe"
if [[ ! -x "$retained_exe" ]]; then
  echo "Retained production executable is missing: $retained_exe" >&2
  exit 1
fi
retained_sha=$(sha256sum "$retained_exe" | awk '{print $1}')
if [[ "$retained_sha" != "$binding_digest" ]]; then
  echo "Retained executable does not match the tested executable binding" >&2
  exit 1
fi
evidence_binding="$PWD/evidence/production/executable-binding.sha256"
cp "$binding_src" "$evidence_binding"
manifest="$(native_dir "$PWD/evidence/production")/manifest.json"
gate_result="$(native_dir "$PWD/evidence/production")/gate.json"
cmake -DMODE=record -DEXE="$(native_path "$retained_exe")" -DREPORT="$junit" \
  -DBINDING="$(native_path "$evidence_binding")" \
  -DMANIFEST="$manifest" -DREVISION="$expected_revision" \
  -DCOMMAND_TEXT="CTEST_PARALLEL_LEVEL=$parallel_level $ctest_command --output-junit evidence/production/junit.xml" \
  -P .github/checks/production-evidence.cmake
cmake -DMODE=check -DMANIFEST="$manifest" \
  -DEXPECTED_REVISION="$expected_revision" -DRESULT="$gate_result" \
  -P .github/checks/production-evidence.cmake

# 4. Demonstrate each required failure condition and retain the records.
mkdir -p evidence/production/failures
gate_script="$(native_dir "$PWD/.github/checks")/production-evidence.cmake"
proof_command="cmake -DMANIFEST=evidence/production/manifest.json -DEXPECTED_REVISION=$expected_revision -DOUT_DIR=evidence/production/failures -DOUT_JSON=evidence/production/failure-proofs.json -DGATE_SCRIPT=$gate_script -P .github/checks/production-evidence-test.cmake"
cmake -DMANIFEST="$manifest" -DEXPECTED_REVISION="$expected_revision" \
  -DOUT_DIR="$(native_dir "$PWD/evidence/production/failures")" \
  -DOUT_JSON="$(native_dir "$PWD/evidence/production")/failure-proofs.json" \
  -DGATE_SCRIPT="$gate_script" \
  -DSUMMARY_COMMAND="$proof_command" \
  -P .github/checks/production-evidence-test.cmake
jq -e '.ok and (.cases | length) == 16 and
  ([.cases[] | select(.passed != true)] | length) == 0 and
  ([.cases[] | select(.name == "missing_executable" and .reason == "missing_executable")] | length) == 1 and
  ([.cases[] | select(.name == "zero_tests" and .reason == "zero_tests")] | length) == 1 and
  ([.cases[] | select(.name == "missing_mandatory_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "missing_requirements_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "missing_part_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "missing_mcp_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "missing_stock_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "missing_reference_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "missing_import_case" and .reason == "missing_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "skipped_mandatory_case" and .reason == "skipped_mandatory_case")] | length) == 1 and
  ([.cases[] | select(.name == "failed_case" and .reason == "failed_case")] | length) == 1 and
  ([.cases[] | select(.name == "stale_evidence" and .reason == "stale_evidence")] | length) == 1 and
  ([.cases[] | select(.name == "absent_evidence" and .reason == "absent_evidence")] | length) == 1 and
  ([.cases[] | select(.name == "executable_report_mismatch" and .reason == "executable_report_mismatch")] | length) == 1 and
  ([.cases[] | select(.name == "stale_gate_result" and .passed == true)] | length) == 1' \
  evidence/production/failure-proofs.json
fi

# Keep the prototype analyzer regression gate when its pinned fixture is present.
# It is additional evidence, never a substitute for the production gate above.
if [[ "$scope" != production* && "${local_parts[0]}" = other && -d .ci-fixture/prototype ]]; then
  cp .clang-tidy .ci-fixture/prototype/.clang-tidy
  status=0
  ./build/checker/c-cpp verify --project .ci-fixture/prototype --json > evidence/verification.json || status=$?
  jq . evidence/verification.json
  run=$(jq -er '.directory' evidence/verification.json)
  cp "$run"/*.log evidence/
  test "$status" -eq 0
  jq -e '
    .command == "verify" and .ok == true and
    ([.results[] | select(.required and .status == "PASS") | .name] as $passed |
      (["normal","TEST","CLANG-TIDY","CPPCHECK","asan","ASAN + UBSAN"] - $passed | length) == 0)
  ' evidence/verification.json
  for target in importer order spacing; do
    jq -e --arg file "/prototype/$target.c" 'any(.[]; .file | endswith($file))' \
      "$run/owned/compile_commands.json"
  done
fi
