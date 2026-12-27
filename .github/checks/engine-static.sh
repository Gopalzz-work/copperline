#!/usr/bin/env bash
# Run the Safety-critical clang-tidy policy and Cppcheck on owned production C11
# sources on a supported host. Diagnostic logs are retained under evidence/static.
# Then measure the stack of each function and call path (stack-use.sh).
# Usage: engine-static.sh [--part <k>/<n>]
# Without a part, all checks run. With parts, each source gets clang-tidy in one
# part. Part 1 also has the build and Cppcheck for all sources, because Cppcheck
# compares the sources with each other. The last part also has the stack check. The
# hosted jobs run one part each.
set -euo pipefail

part=1
parts_total=1
if [[ $# -ne 0 ]]; then
  if [[ $# -ne 2 || "$1" != "--part" || ! "$2" =~ ^([1-9])/([1-9])$ ]] ||
     [[ "${BASH_REMATCH[1]}" -gt "${BASH_REMATCH[2]}" ]]; then
    echo "usage: engine-static.sh [--part <k>/<n>]" >&2
    exit 2
  fi
  part="${BASH_REMATCH[1]}"
  parts_total="${BASH_REMATCH[2]}"
fi

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/static"
build="$repo_root/build/static"
rm -rf -- "$build" "$out"
mkdir -p "$out"

log="$out/static.log"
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

if ! command -v clang-tidy >/dev/null 2>&1; then
  echo "clang-tidy is not installed on this supported host" | tee -a "$log" >&2
  exit 1
fi
if ! command -v cppcheck >/dev/null 2>&1; then
  echo "cppcheck is not installed on this supported host" | tee -a "$log" >&2
  exit 1
fi

run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_C_COMPILER=clang
# A program can include each header, so all headers together must compile. Two
# types with one name fail here.
for header in engine/src/*.h; do
  printf '#include "%s"\n' "${header##*/}"
done > "$out/headers.c"
run_logged clang -std=c11 -Wall -Wextra -Werror -fsyntax-only \
  -I engine/include -I engine/src -I "$build/generated" "$out/headers.c"

sources=(
  engine/src/main.c
  engine/src/inspect.c
  engine/src/roundtrip.c
  engine/src/toolchain.c
  engine/src/kicad_adapter.c
  engine/src/sexpr.c
  engine/src/json_parse.c
  engine/src/json_scan.c
  engine/src/circuit_json.c
  engine/src/circuit_graph.c
  engine/src/circuit_values.c
  engine/src/circuit_inspect.c
  engine/src/circuit_report.c
  engine/src/report.c
  engine/src/text.c
  engine/src/requirements.c
  engine/src/requirements_units.c
  engine/src/requirements_eval.c
  engine/src/requirements_trace.c
  engine/src/requirements_json.c
  engine/src/requirements_operation.c
  engine/src/requirements_report.c
  engine/src/requirements_cli.c
  engine/src/json_tree.c
  engine/src/json_write.c
  engine/src/part_record.c
  engine/src/part_check.c
  engine/src/kicad_library.c
  engine/src/part_match.c
  engine/src/part_binding.c
  engine/src/part_search.c
  engine/src/part_resolve.c
  engine/src/part_report.c
  engine/src/part_cli.c
  engine/src/requirements_input.c
  engine/src/sink.c
  engine/src/mcp_message.c
  engine/src/mcp_path.c
  engine/src/mcp_tools.c
  engine/src/mcp_run.c
  engine/src/mcp_result.c
  engine/src/mcp_server.c
  engine/src/mcp_cli.c
  engine/src/stock_time.c
  engine/src/stock_record.c
  engine/src/stock_live.c
  engine/src/stock_check.c
  engine/src/stock_report.c
  engine/src/stock_cli.c
  engine/src/reference_math.c
  engine/src/reference_json.c
  engine/src/reference_pattern.c
  engine/src/reference_design.c
  engine/src/reference_check.c
  engine/src/reference_binding.c
  engine/src/reference_run.c
  engine/src/reference_report.c
  engine/src/reference_circuit.c
  engine/src/reference_cli.c
  engine/src/part_import_input.c
  engine/src/part_import_convert.c
  engine/src/part_import_compare.c
  engine/src/part_import.c
  engine/src/part_import_report.c
  engine/src/part_import_cli.c
  engine/src/uuid.c
  engine/src/library_guard.c
  engine/src/library_convert.c
  engine/src/rail_math.c
  engine/src/rail_model.c
  engine/src/rail_join.c
  engine/src/rail_load.c
  engine/src/rail_inputs.c
  engine/src/rail_eval.c
  engine/src/rail_figures.c
  engine/src/rail_budget.c
  engine/src/rail_requirements.c
  engine/src/rail_signal.c
  engine/src/rail_order.c
  engine/src/rail_text.c
  engine/src/rail_report.c
  engine/src/rail_cli.c
  engine/src/pcb_read.c
  engine/src/pcb_model.c
  engine/src/pcb_math.c
  engine/src/pcb_load.c
  engine/src/pcb_join.c
  engine/src/pcb_trace.c
  engine/src/pcb_width.c
  engine/src/pcb_spacing.c
  engine/src/pcb_eval.c
  engine/src/pcb_nets.c
  engine/src/pcb_rules.c
  engine/src/pcb_files.c
  engine/src/pcb_text.c
  engine/src/pcb_report.c
  engine/src/pcb_cli.c
  engine/src/stress_math.c
  engine/src/stress_read.c
  engine/src/stress_model.c
  engine/src/stress_join.c
  engine/src/stress_load.c
  engine/src/stress_eval.c
  engine/src/stress_values.c
  engine/src/stress_ambient.c
  engine/src/stress_part.c
  engine/src/stress_network.c
  engine/src/stress_guard.c
  engine/src/stress_fault.c
  engine/src/stress_expose.c
  engine/src/stress_scope.c
  engine/src/stress_text.c
  engine/src/stress_report.c
  engine/src/stress_cli.c
  engine/src/schem_text.c
  engine/src/schem_plan.c
  engine/src/schem_values.c
  engine/src/schem_model.c
  engine/src/symbol_children.c
  engine/src/schem_define.c
  engine/src/schem_source.c
  engine/src/schem_generate.c
  engine/src/schem_layout.c
  engine/src/schem_body.c
  engine/src/schem_arrange.c
  engine/src/schem_layout_plan.c
  engine/src/schem_layout_simple.c
  engine/src/schem_layout_detail.c
  engine/src/schem_layout_bank.c
  engine/src/schem_layout_sides.c
  engine/src/schem_layout_index.c
  engine/src/schem_layout_notes.c
  engine/src/schem_layout_flow.c
  engine/src/schem_layout_route.c
  engine/src/schem_layout_side.c
  engine/src/schem_layout_path.c
  engine/src/schem_layout_check.c
  engine/src/schem_layout_overview.c
  engine/src/schem_overview.c
  engine/src/schem_overview_order.c
  engine/src/schem_overview_index.c
  engine/src/schem_overview_parts.c
  engine/src/schem_overview_plan.c
  engine/src/schem_write.c
  engine/src/sheet_read.c
  engine/src/sheet_nets.c
  engine/src/schem_verify.c
  engine/src/schem_run.c
  engine/src/schem_diff.c
  engine/src/schem_previous.c
  engine/src/schem_parts.c
  engine/src/schem_files.c
  engine/src/schem_report.c
  engine/src/schem_cli.c
  engine/src/relayout_map.c
  engine/src/relayout_blocks.c
  engine/src/toolchain_cache.c
  engine/src/sheet_reuse.c
  engine/src/relayout_select.c
  engine/src/session.c
  engine/src/native_lookup.c
  engine/src/native_compare.c
  engine/src/native_preview.c
  engine/src/native_run.c
  engine/src/native_report.c
  engine/src/native_cli.c
  engine/src/relayout_groups.c
  engine/src/relayout_place.c
  engine/src/relayout_files.c
  engine/src/relayout_report.c
  engine/src/relayout_run.c
  engine/src/relayout_cli.c
  engine/src/sexpr_walk.c
  engine/src/check_cli.c
  engine/src/check_report.c
  engine/src/check_verdict.c
  engine/src/check.c
  engine/src/check_files.c
  engine/src/check_side.c
  engine/src/check_rules.c
  engine/src/sheet_pins.c
  engine/src/net_names.c
  engine/src/finding_state.c
  engine/src/net_graph.c
  engine/src/net_sheet.c
  engine/src/net_state.c
  engine/src/net_bus.c
  engine/src/label_pairs.c
  engine/src/object_inputs.c
  engine/src/project_inputs.c
  engine/src/symbol_inputs.c
  engine/src/rule_inputs.c
  engine/src/net_members.c
  engine/src/symbol_pins.c
  engine/src/kicad_run.c
  engine/src/drawings_shape.c
  engine/src/drawings_map.c
  engine/src/drawings_scan.c
  engine/src/drawings_contact.c
  engine/src/drawings_join.c
  engine/src/drawings_overlap.c
  engine/src/drawings_nets.c
  engine/src/drawings_index.c
  engine/src/drawings_facts.c
  engine/src/drawings_draw.c
  engine/src/drawings_report.c
  engine/src/drawings_html.c
  engine/src/drawings_tables.c
  engine/src/drawings_page.c
  engine/src/drawings_files.c
  engine/src/drawings_run.c
  engine/src/drawings_cli.c
  engine/src/schem_expect.c
  engine/src/expectation.c
  engine/src/sheet_marks.c
  engine/src/finding_compare.c
  engine/src/snapshot_compare.c
  engine/src/erc_report.c
  engine/src/json_pull.c
  engine/src/netlist_read.c
  engine/src/sha256.c
  engine/src/project_files.c
  engine/src/preview_binding.c
  engine/src/preview_files.c
  engine/src/command_text.c
  engine/src/eval.c
  engine/src/eval_apply.c
  engine/src/eval_class.c
  engine/src/eval_cli.c
  engine/src/eval_compare.c
  engine/src/eval_edit.c
  engine/src/eval_explain.c
  engine/src/eval_finding.c
  engine/src/eval_homes.c
  engine/src/eval_merge.c
  engine/src/eval_next.c
  engine/src/eval_parts.c
  engine/src/eval_pins.c
  engine/src/eval_report.c
  engine/src/eval_scope.c
  engine/src/eval_state.c
  engine/src/xml_read.c
  engine/src/snapshot.c
  engine/src/index_sort.c
  engine/src/sim_result.c
  engine/src/sim_report.c
  engine/src/sim_tool.c
  engine/src/sim_decimal.c
  engine/src/system_read.c
  engine/src/system_scenario.c
  engine/src/system_scenario_tests.c
  engine/src/system_bind.c
  engine/src/system_source.c
  engine/src/system_variables.c
  engine/src/system_series.c
  engine/src/system_measure.c
  engine/src/system_omc.c
  engine/src/system_report.c
  engine/src/system_inputs.c
  engine/src/system_operation.c
  engine/src/system_cli.c
  engine/src/spice_model.c
  engine/src/spice_syntax.c
  engine/src/spice_expression.c
  engine/src/spice_element.c
  engine/src/spice_source.c
  engine/src/spice_names.c
  engine/src/spice_scope.c
  engine/src/spice_raw.c
  engine/src/spice_measure.c
  engine/src/spice_bench.c
  engine/src/spice_bench_check.c
  engine/src/spice_bind.c
  engine/src/spice_notes.c
  engine/src/spice_deck.c
  engine/src/simulate.c
  engine/src/simulate_run.c
  engine/src/simulate_cli.c
  engine/src/vary_math.c
  engine/src/vary_stats.c
  engine/src/vary_samples.c
  engine/src/vary_study.c
  engine/src/vary_check.c
  engine/src/vary_run.c
  engine/src/vary_judge.c
  engine/src/vary_notes.c
  engine/src/vary_report.c
  engine/src/vary_cli.c
  engine/src/project_tx.c
  engine/src/tx_run.c
  engine/src/tx_files.c
  engine/src/tx_journal.c
  engine/src/tx_cli.c
  engine/src/sheet_merge.c
  engine/src/sheet_merge_class.c
  engine/src/sheet_merge_hash.c
  engine/src/sheet_merge_item.c
  engine/src/sheet_merge_read.c
  engine/src/sheet_merge_write.c
  engine/src/upgrade_tools.c
  engine/src/upgrade.c
  engine/src/upgrade_record.c
  engine/src/upgrade_adopt.c
  engine/src/upgrade_report.c
  engine/src/upgrade_cli.c
  engine/src/upgrade_newer.c
  engine/src/decision_record.c
  engine/src/decision_log.c
  engine/src/review.c
  engine/src/review_input.c
  engine/src/review_check.c
  engine/src/review_rows.c
  engine/src/review_items.c
  engine/src/review_find.c
  engine/src/review_affected.c
  engine/src/review_report.c
  engine/src/review_decide.c
  engine/src/review_show.c
  engine/src/review_sign.c
  engine/src/review_cli.c
  engine/src/output_stage.c
  engine/src/table_write.c
  engine/src/bom.c
  engine/src/bom_cli.c
  engine/src/handoff.c
  engine/src/handoff_check.c
  engine/src/handoff_collect.c
  engine/src/handoff_list.c
  engine/src/handoff_names.c
  engine/src/handoff_page.c
  engine/src/handoff_report.c
  engine/src/handoff_cli.c
  engine/src/authority_ssh.c
  engine/src/platform/posix.c
  engine/src/platform/stop_posix.c
  engine/src/platform/list_common.c
  engine/src/platform/interrupt.c
)
# main.c includes generated C code from engine/parts, so its headers are checked
# with the same policy.
parts_sources="$(cmake -DLIST=sources -P .github/checks/parts.cmake)"
for src in $parts_sources; do sources+=("$src"); done
if [[ ${#sources[@]} -eq 0 ]]; then
  echo "no production sources configured for static analysis" | tee -a "$log" >&2
  exit 1
fi

clang_tidy_version="$(clang-tidy --version 2>&1 | head -n 1)"
cppcheck_version="$(cppcheck --version 2>&1 | head -n 1)"
{
  echo "revision=${revision}"
  echo "tree=${tree}"
  echo "clang_tidy=${clang_tidy_version}"
  echo "cppcheck=${cppcheck_version}"
  echo "sources=${#sources[@]}"
} | tee -a "$log"

status=0
entries=""
tidy_failed=0
for src in "${sources[@]}"; do
  if [[ ! -f "$src" ]]; then
    echo "missing production source: $src" | tee -a "$log" >&2
    exit 1
  fi
done
log_of() {
  local name="${1//[^A-Za-z0-9_.-]/_}"
  printf '%s/clang-tidy-%s.log' "$out" "$name"
}
# Print the sources of one part, or of all parts. The largest source that is left
# goes to the part with the least work. Part 1 starts with the work of the build and
# of Cppcheck, and the last part with that of the stack check: 24 % and 8 % of the
# time of clang-tidy for all sources (run 51926134757).
sources_of() {
  wc -c "${sources[@]}" | awk '$2 != "total" || NF != 2 { print $1, $2 }' |
    LC_ALL=C sort -k1,1nr -k2,2 | awk -v wanted="$1" -v parts="$parts_total" '
      { size[NR] = $1; name[NR] = $2; total += $1 }
      END {
        if (parts > 1) { work[1] = total * 0.24; work[parts] += total * 0.08 }
        for (i = 1; i <= NR; i++) {
          least = 1
          for (p = 2; p <= parts; p++) if (work[p] < work[least]) least = p
          work[least] += size[i]
          if (wanted == "all" || wanted == least) print name[i]
        }
      }'
}
all_count="${#sources[@]}"
if [[ "$parts_total" -gt 1 ]]; then
  for ((k = 1; k <= parts_total; k++)); do sources_of "$k"; done | LC_ALL=C sort > "$out/parts.txt"
  if ! printf '%s\n' "${sources[@]}" | LC_ALL=C sort | cmp - "$out/parts.txt"; then
    echo "the parts do not have each source one time" | tee -a "$log" >&2
    exit 1
  fi
fi
mapfile -t tidy_sources < <(sources_of "$part")
if [[ "${#tidy_sources[@]}" -eq 0 ]]; then
  echo "part ${part}/${parts_total} has no source" | tee -a "$log" >&2
  exit 1
fi
echo "part ${part}/${parts_total}: clang-tidy for ${#tidy_sources[@]} of ${all_count} sources" | tee -a "$log"

# Cppcheck uses one processor. It runs beside the build and clang-tidy, and its result
# is read below. A missing result is a failure.
cpp_log="$out/cppcheck.log"
cpp_exit="$out/cppcheck.exit"
if [[ "$part" -eq 1 ]]; then
  {
    echo "revision=${revision}"
    echo "cppcheck=${cppcheck_version}"
  } > "$cpp_log"
  {
    rc=0
    cppcheck --std=c11 --enable=warning,performance,portability \
      --error-exitcode=1 --inline-suppr \
      -I engine/include -I engine/src -I "$build/generated" \
      "${sources[@]}" >> "$cpp_log" 2>&1 || rc=$?
    echo "$rc" > "$cpp_exit"
  } &
fi

# The configuration made the generated headers, so the other parts need no build.
if [[ "$part" -eq 1 ]]; then run_logged cmake --build "$build"; fi

# One clang-tidy for each processor. One after the other, the job needed 981
# seconds (run 51660951512). The exit status is in a file, and a source without
# this file fails below.
tidy_one() {
  local src="$1" file_log rc=0
  file_log="$(log_of "$src")"
  {
    echo "file=${src}"
    echo "revision=${revision}"
    echo "command=clang-tidy -p ${build} --config-file=.clang-tidy --header-filter=/generated/ ${src}"
  } > "$file_log"
  clang-tidy -p "$build" --config-file=.clang-tidy \
    --header-filter='/generated/' "$src" >> "$file_log" 2>&1 || rc=$?
  echo "$rc" > "${file_log%.log}.exit"
}
export out revision build
export -f log_of tidy_one
printf '%s\0' "${tidy_sources[@]}" |
  xargs -0 -n 1 -P "$(getconf _NPROCESSORS_ONLN)" bash -c 'tidy_one "$1"' tidy
for src in "${tidy_sources[@]}"; do
  file_log="$(log_of "$src")"
  if ! read -r rc < "${file_log%.log}.exit"; then
    echo "clang-tidy did not end for ${src}" | tee -a "$log" >&2
    exit 1
  fi
  findings="$(grep -cE '(^|: )(warning|error):' "$file_log" || true)"
  printf 'clang-tidy %s: exit=%s findings=%s log=%s\n' \
    "$src" "$rc" "$findings" "$file_log" | tee -a "$log"
  if [[ "$rc" -ne 0 || "$findings" -ne 0 ]]; then
    tidy_failed=1
    status=1
  fi
  if [[ -z "$entries" ]]; then
    entries="{\"file\":\"${src}\",\"exit\":${rc},\"findings\":${findings},\"log\":\"${file_log}\"}"
  else
    entries="${entries},{\"file\":\"${src}\",\"exit\":${rc},\"findings\":${findings},\"log\":\"${file_log}\"}"
  fi
done

cpp_rc=null
cpp_findings=null
if [[ "$part" -eq 1 ]]; then
  wait
  if ! read -r cpp_rc < "$cpp_exit"; then
    echo "Cppcheck did not end" | tee -a "$log" >&2
    exit 1
  fi
  cpp_findings="$(grep -cE '(\[(warning|error|portability|performance)\])|(^|: )(warning|error):' "$cpp_log" || true)"
  printf 'cppcheck: exit=%s findings=%s log=%s\n' "$cpp_rc" "$cpp_findings" "$cpp_log" | tee -a "$log"
  if [[ "$cpp_rc" -ne 0 || "$cpp_findings" -ne 0 ]]; then
    status=1
  fi
fi

stack_rc=null
if [[ "$part" -eq "$parts_total" ]]; then
  stack_rc=0
  bash "$repo_root/.github/checks/stack-use.sh" 2>&1 | tee "$out/stack-use.log" || stack_rc=$?
  if [[ "$stack_rc" -ne 0 ]]; then status=1; fi
fi

ok="false"
if [[ "$status" -eq 0 ]]; then ok="true"; fi
cat > "$out/result.json" <<EOF
{"schema":"copperline.static-analysis.v1","ok":${ok},"revision":"${revision}","tree":"${tree}","worktree":"clean","part":"${part}/${parts_total}","sources_total":${all_count},"clang_tidy":"${clang_tidy_version}","cppcheck":"${cppcheck_version}","tidy_failed":${tidy_failed},"cppcheck_exit":${cpp_rc},"cppcheck_findings":${cpp_findings},"stack_exit":${stack_rc},"logs":"${out}","files":[${entries}]}
EOF
if [[ "$status" -ne 0 ]]; then
  echo "static analysis failed; see ${out}" >&2
  exit 1
fi
echo "PASS static analysis: ${out}/result.json"
