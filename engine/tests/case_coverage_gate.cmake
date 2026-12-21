# Exercise the reviewed coverage gate and retain failure proofs for missing
# thresholds, missing or zero measurements, empty coverage and below-threshold
# lines and branches. Synthetic reports are independent of the build.

cmake_policy(SET CMP0054 NEW)
foreach(required GATE_SCRIPT WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
if(NOT EXISTS "${GATE_SCRIPT}")
  message(FATAL_ERROR "Coverage gate script is missing: ${GATE_SCRIPT}")
endif()

set(base "${WORK}/coverage-gate")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

function(cp_coverage_file filename lines_count lines_covered lines_percent
         branches_count branches_covered branches_percent)
  set(entry "{\"filename\":\"${filename}\",\"summary\":{\"lines\":{\"count\":${lines_count},\"covered\":${lines_covered},\"percent\":${lines_percent}},\"branches\":{\"count\":${branches_count},\"covered\":${branches_covered},\"percent\":${branches_percent}}}}")
  set(CP_COVERAGE_ENTRY "${entry}" PARENT_SCOPE)
endfunction()

function(cp_write_coverage path file_entries total_line_count total_line_covered
         total_line_percent total_branch_count total_branch_covered
         total_branch_percent)
  string(JOIN "," joined ${file_entries})
  file(WRITE "${path}" "{\"data\":[{\"files\":[${joined}],\"totals\":{\"lines\":{\"count\":${total_line_count},\"covered\":${total_line_covered},\"percent\":${total_line_percent}},\"branches\":{\"count\":${total_branch_count},\"covered\":${total_branch_covered},\"percent\":${total_branch_percent}}}}]}\n")
endfunction()

set(thresholds_ok "${base}/thresholds.json")
file(WRITE "${thresholds_ok}" [=[
{
  "schema": "copperline.coverage-baseline.v1",
  "baseline": {
    "measured_with": "unit fixture",
    "total": {
      "lines_count": 20, "lines_covered": 17, "lines_percent": 85.0,
      "branches_count": 20, "branches_covered": 13, "branches_percent": 65.0
    },
    "files": {
      "engine/src/a.c": {
        "lines_count": 10, "lines_covered": 8, "lines_percent": 80.0,
        "branches_count": 10, "branches_covered": 7, "branches_percent": 70.0
      },
      "engine/src/b.c": {
        "lines_count": 10, "lines_covered": 9, "lines_percent": 90.0,
        "branches_count": 10, "branches_covered": 6, "branches_percent": 60.0
      }
    }
  },
  "thresholds": {
    "total": {"line_percent": 75.0, "branch_percent": 55.0},
    "files": {
      "engine/src/a.c": {"line_percent": 70.0, "branch_percent": 60.0},
      "engine/src/b.c": {"line_percent": 80.0, "branch_percent": 60.0}
    }
  }
}
]=])
file(READ "${thresholds_ok}" thresholds_text)

cp_coverage_file("/repo/engine/src/a.c" 10 8 80.0 10 7 70.0)
set(entry_a "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/src/b.c" 10 9 90.0 10 6 60.0)
set(entry_b "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/tests/test_a.c" 10 10 100.0 10 10 100.0)
set(entry_test "${CP_COVERAGE_ENTRY}")

set(valid "${base}/valid.json")
cp_write_coverage("${valid}" "${entry_a};${entry_b};${entry_test}"
  20 17 85.0 20 13 65.0)

set(proof_cases "")
set(proof_ok TRUE)
set(test_owned_sources "engine/src/a.c;engine/src/b.c")

function(cp_expect_gate case_name coverage_path thresholds_path expected_ok
         expected_reason)
  set(result_path "${base}/${case_name}.result.json")
  file(REMOVE "${result_path}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DCOVERAGE_JSON=${coverage_path}"
      "-DTHRESHOLDS=${thresholds_path}"
      "-DOWNED_SOURCES=${test_owned_sources}"
      "-DRESULT=${result_path}"
      -P "${GATE_SCRIPT}"
    RESULT_VARIABLE gate_exit
    OUTPUT_VARIABLE gate_out
    ERROR_VARIABLE gate_err
    TIMEOUT 30)
  set(ok "false")
  set(reason "")
  if(EXISTS "${result_path}")
    file(READ "${result_path}" result_json)
    string(JSON read_ok ERROR_VARIABLE read_err GET "${result_json}" "ok")
    if(read_err STREQUAL "" OR read_err STREQUAL "NOTFOUND")
      set(ok "${read_ok}")
    endif()
    string(JSON read_reason ERROR_VARIABLE reason_err GET "${result_json}" "reason")
    if(reason_err STREQUAL "" OR reason_err STREQUAL "NOTFOUND")
      set(reason "${read_reason}")
    endif()
  endif()
  set(case_passed FALSE)
  if(expected_ok AND gate_exit EQUAL 0 AND ok STREQUAL "ON")
    set(case_passed TRUE)
  elseif(NOT expected_ok AND NOT gate_exit EQUAL 0 AND reason STREQUAL expected_reason)
    set(case_passed TRUE)
  endif()
  if(NOT case_passed)
    set(proof_ok FALSE PARENT_SCOPE)
    message(STATUS "FAIL coverage proof ${case_name}: exit=${gate_exit} ok=${ok} reason=${reason}")
  else()
    message(STATUS "PASS coverage proof ${case_name}: exit=${gate_exit} reason=${reason}")
  endif()
  set(entry "{\"name\":\"${case_name}\",\"exit\":${gate_exit},\"reason\":\"${reason}\",\"passed\":${case_passed}}")
  if(proof_cases STREQUAL "")
    set(proof_cases "${entry}" PARENT_SCOPE)
  else()
    set(proof_cases "${proof_cases},${entry}" PARENT_SCOPE)
  endif()
endfunction()

cp_expect_gate("positive" "${valid}" "${thresholds_ok}" TRUE "")

# The recorded baseline must reconcile with the measured export. Stale total
# or per-file measurements that stay inside the thresholds still fail, and
# missing or internally inconsistent baseline counts fail as invalid input.
string(REPLACE
  "\"lines_count\": 20, \"lines_covered\": 17, \"lines_percent\": 85.0"
  "\"lines_count\": 20, \"lines_covered\": 18, \"lines_percent\": 90.0"
  stale_total_text "${thresholds_text}")
string(REPLACE
  "\"lines_count\": 10, \"lines_covered\": 8, \"lines_percent\": 80.0"
  "\"lines_count\": 10, \"lines_covered\": 9, \"lines_percent\": 90.0"
  stale_total_text "${stale_total_text}")
if(stale_total_text STREQUAL thresholds_text)
  message(FATAL_ERROR "Cannot construct stale total baseline fixture")
endif()
file(WRITE "${base}/stale-total.json" "${stale_total_text}")
cp_expect_gate("stale_baseline_total" "${valid}" "${base}/stale-total.json"
  FALSE "baseline_mismatch")

string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 70.0"
  "\"branches_count\": 10, \"branches_covered\": 8, \"branches_percent\": 80.0"
  stale_file_text "${thresholds_text}")
string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 6, \"branches_percent\": 60.0"
  "\"branches_count\": 10, \"branches_covered\": 5, \"branches_percent\": 50.0"
  stale_file_text "${stale_file_text}")
if(stale_file_text STREQUAL thresholds_text)
  message(FATAL_ERROR "Cannot construct stale file baseline fixture")
endif()
file(WRITE "${base}/stale-file.json" "${stale_file_text}")
cp_expect_gate("stale_baseline_file" "${valid}" "${base}/stale-file.json"
  FALSE "baseline_mismatch")

string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 70.0"
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 71.0"
  inconsistent_text "${thresholds_text}")
file(WRITE "${base}/inconsistent-percent.json" "${inconsistent_text}")
cp_expect_gate("inconsistent_baseline_percent" "${valid}"
  "${base}/inconsistent-percent.json" FALSE "invalid_thresholds")

string(REPLACE
  "\"lines_count\": 10, \"lines_covered\": 8, \"lines_percent\": 80.0,"
  "\"lines_percent\": 80.0," missing_counts_text "${thresholds_text}")
string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 70.0"
  "\"branches_percent\": 70.0" missing_counts_text "${missing_counts_text}")
file(WRITE "${base}/missing-baseline-counts.json" "${missing_counts_text}")
cp_expect_gate("missing_baseline_counts" "${valid}"
  "${base}/missing-baseline-counts.json" FALSE "invalid_thresholds")

# Missing and malformed threshold evidence.
cp_expect_gate("missing_thresholds" "${valid}" "${base}/absent.json" FALSE "missing_thresholds")
file(WRITE "${base}/malformed-thresholds.json" "{")
cp_expect_gate("malformed_thresholds" "${valid}" "${base}/malformed-thresholds.json" FALSE "invalid_thresholds")
file(WRITE "${base}/no-baseline.json" "{\"schema\":\"copperline.coverage-baseline.v1\",\"thresholds\":{\"total\":{\"line_percent\":75.0,\"branch_percent\":55.0},\"files\":{\"engine/src/a.c\":{\"line_percent\":70.0,\"branch_percent\":60.0},\"engine/src/b.c\":{\"line_percent\":80.0,\"branch_percent\":60.0}}}}")
cp_expect_gate("missing_baseline" "${valid}" "${base}/no-baseline.json" FALSE "missing_baseline")

# Missing, empty or malformed coverage evidence.
cp_expect_gate("missing_coverage" "${base}/absent-coverage.json" "${thresholds_ok}" FALSE "missing_coverage")
file(WRITE "${base}/empty-coverage.json" "")
cp_expect_gate("empty_coverage" "${base}/empty-coverage.json" "${thresholds_ok}" FALSE "empty_coverage")
file(WRITE "${base}/malformed-coverage.json" "{")
cp_expect_gate("malformed_coverage" "${base}/malformed-coverage.json" "${thresholds_ok}" FALSE "invalid_coverage")
file(WRITE "${base}/no-files.json" "{\"data\":[{\"files\":[],\"totals\":{\"lines\":{\"count\":1,\"covered\":1,\"percent\":100.0},\"branches\":{\"count\":1,\"covered\":1,\"percent\":100.0}}}]}")
cp_expect_gate("empty_coverage_files" "${base}/no-files.json" "${thresholds_ok}" FALSE "empty_coverage")

# Missing and zero measurements.
set(only_a "${base}/only-a.json")
cp_write_coverage("${only_a}" "${entry_a}" 10 8 80.0 10 7 70.0)
cp_expect_gate("missing_measurement" "${only_a}" "${thresholds_ok}" FALSE "missing_measurement")
cp_coverage_file("/repo/engine/src/a.c" 0 0 0.0 10 7 70.0)
set(entry_a_zero "${CP_COVERAGE_ENTRY}")
set(zero_a "${base}/zero-a.json")
cp_write_coverage("${zero_a}" "${entry_a_zero};${entry_b}" 10 9 90.0 20 13 65.0)
cp_expect_gate("zero_measurement" "${zero_a}" "${thresholds_ok}" FALSE "zero_measurement")

# Reviewed line and branch thresholds.
cp_coverage_file("/repo/engine/src/a.c" 10 6 69.9 10 7 70.0)
set(entry_a_low_line "${CP_COVERAGE_ENTRY}")
set(low_line "${base}/low-line.json")
cp_write_coverage("${low_line}" "${entry_a_low_line};${entry_b}" 20 15 75.0 20 13 65.0)
cp_expect_gate("line_below_threshold" "${low_line}" "${thresholds_ok}" FALSE "line_below_threshold")
cp_coverage_file("/repo/engine/src/b.c" 10 9 90.0 10 5 59.9)
set(entry_b_low_branch "${CP_COVERAGE_ENTRY}")
set(low_branch "${base}/low-branch.json")
cp_write_coverage("${low_branch}" "${entry_a};${entry_b_low_branch}" 20 17 85.0 20 12 60.0)
cp_expect_gate("branch_below_threshold" "${low_branch}" "${thresholds_ok}" FALSE "branch_below_threshold")
cp_write_coverage("${base}/low-total-line.json" "${entry_a};${entry_b}" 20 14 74.9 20 13 65.0)
cp_expect_gate("total_line_below_threshold" "${base}/low-total-line.json" "${thresholds_ok}" FALSE "total_line_below_threshold")
cp_write_coverage("${base}/low-total-branch.json" "${entry_a};${entry_b}" 20 17 85.0 20 10 54.9)
cp_expect_gate("total_branch_below_threshold" "${base}/low-total-branch.json" "${thresholds_ok}" FALSE "total_branch_below_threshold")

# A newly measured production source requires a reviewed threshold.
cp_coverage_file("/repo/engine/src/c.c" 10 10 100.0 10 10 100.0)
set(entry_c "${CP_COVERAGE_ENTRY}")
set(extra_source "${base}/extra-source.json")
cp_write_coverage("${extra_source}" "${entry_a};${entry_b};${entry_c}" 30 27 90.0 30 23 76.66)
cp_expect_gate("missing_threshold" "${extra_source}" "${thresholds_ok}" FALSE "missing_threshold")

# Malformed measurement field types must not pass.
file(WRITE "${base}/bad-type.json" "{\"data\":[{\"files\":[{\"filename\":\"/repo/engine/src/a.c\",\"summary\":{\"lines\":{\"count\":10,\"covered\":8,\"percent\":\"80\"},\"branches\":{\"count\":10,\"covered\":7,\"percent\":70.0}}}],\"totals\":{\"lines\":{\"count\":10,\"covered\":8,\"percent\":80.0},\"branches\":{\"count\":10,\"covered\":7,\"percent\":70.0}}}]}")
cp_expect_gate("invalid_coverage_type" "${base}/bad-type.json" "${thresholds_ok}" FALSE "invalid_coverage")

if(NOT proof_ok)
  message(FATAL_ERROR "Coverage gate failure proofs failed; see ${base}")
endif()
file(WRITE "${base}/proofs.json" "{\"ok\":true,\"cases\":[${proof_cases}]}" )
message(STATUS "PASS unit_coverage_gate: ${base}/proofs.json")
