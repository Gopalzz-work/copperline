# Exercise the reviewed coverage gate and retain failure proofs for missing
# thresholds, missing or zero measurements, empty coverage, below-threshold
# lines and branches, exact reference reconciliation, provenance and stale
# baselines. Synthetic reports are independent of the build.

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
  file(WRITE "${path}" "{\"data\":[{\"files\":[${joined}],\"totals\":{\"lines\":{\"count\":${total_line_count},\"covered\":${total_line_covered},\"percent\":${total_line_percent}},\"branches\":{\"count\":${total_branch_count},\"covered\":${total_branch_covered},\"percent\":${total_branch_percent}}}}],\"type\":\"llvm.coverage.json.export\",\"version\":\"2.0.1\"}\n")
endfunction()

function(cp_source_hash path out_var)
  file(READ "${path}" content)
  string(REPLACE "\r\n" "\n" content "${content}")
  string(SHA256 hash "${content}")
  set(${out_var} "${hash}" PARENT_SCOPE)
endfunction()

# Synthetic source tree and provenance for gate proofs. The reference export
# and source manifest are bound by the baseline fixture hashes.
set(test_source_root "${base}/source-root")
file(MAKE_DIRECTORY "${test_source_root}/engine/src")
file(WRITE "${test_source_root}/engine/src/a.c" "int a_unit;\n")
file(WRITE "${test_source_root}/engine/src/b.c" "int b_unit;\n")
cp_source_hash("${test_source_root}/engine/src/a.c" sha_a)
cp_source_hash("${test_source_root}/engine/src/b.c" sha_b)

set(test_owned_sources "engine/src/a.c;engine/src/b.c")
set(cp_source_root "${test_source_root}")
set(cp_owned_sources "${test_owned_sources}")
set(reference_revision "0123456789abcdef0123456789abcdef01234567")
set(reference_tree "89abcdef0123456789abcdef0123456789abcdef")
set(reference_toolchain "Ubuntu clang version 18.1.3 (1ubuntu1)")
set(reference_profdata "Ubuntu LLVM version 18.1.3")
set(reference_cov "Ubuntu LLVM version 18.1.3")
set(reference_log_text "revision=${reference_revision}\ntree=${reference_tree}\nworktree=clean\nrevision=${reference_revision}\ntree=${reference_tree}\nclang=${reference_toolchain}\nllvm-profdata=${reference_profdata}\nllvm-cov=${reference_cov}\n-- PASS JUnit check: /tmp/junit.xml (2 tests)\nprofile files: 4\n")
file(WRITE "${base}/reference.log" "${reference_log_text}")

cp_coverage_file("/repo/engine/src/a.c" 10 8 80.0 10 7 70.0)
set(entry_a "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/src/b.c" 10 9 90.0 10 6 60.0)
set(entry_b "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/tests/test_a.c" 10 10 100.0 10 10 100.0)
set(entry_test "${CP_COVERAGE_ENTRY}")

set(valid "${base}/valid.json")
cp_write_coverage("${valid}" "${entry_a};${entry_b};${entry_test}"
  20 17 85.0 20 13 65.0)
set(reference_export "${base}/reference.json")
file(COPY_FILE "${valid}" "${reference_export}")
file(SHA256 "${reference_export}" reference_sha256)

file(WRITE "${base}/baseline-template.json" [=[
{
  "schema": "copperline.coverage-baseline.v1",
  "baseline": {
    "measured_with": "unit fixture",
    "measured_utc": "2026-01-01",
@PROVENANCE@    "total": {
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
file(WRITE "${base}/provenance-block.txt" [=[
    "provenance": {
      "measured_revision": "0123456789abcdef0123456789abcdef01234567",
      "measured_tree": "89abcdef0123456789abcdef0123456789abcdef",
      "toolchain": "Ubuntu clang version 18.1.3 (1ubuntu1)",
      "llvm_profdata": "Ubuntu LLVM version 18.1.3",
      "llvm_cov": "Ubuntu LLVM version 18.1.3",
      "fixture_set": "COPPERLINE_REAL_KICAD_TESTS=OFF",
      "export_schema": "llvm.coverage.json.export",
      "export_version": "2.0.1",
      "export_sha256": "@EXPORT_SHA@",
      "profile_files": 4,
      "test_count": 2,
      "source_sha256": {
        "engine/src/a.c": "@SHA_A@",
        "engine/src/b.c": "@SHA_B@"
      }
    },
]=])
file(READ "${base}/baseline-template.json" baseline_template)
file(READ "${base}/provenance-block.txt" provenance_block)
string(REPLACE "@EXPORT_SHA@" "${reference_sha256}" provenance_block "${provenance_block}")
string(REPLACE "@SHA_A@" "${sha_a}" provenance_block "${provenance_block}")
string(REPLACE "@SHA_B@" "${sha_b}" provenance_block "${provenance_block}")
string(REPLACE "@PROVENANCE@" "${provenance_block}" baseline_template "${baseline_template}")
set(thresholds_ok "${base}/thresholds.json")
file(WRITE "${thresholds_ok}" "${baseline_template}")
file(READ "${thresholds_ok}" thresholds_text)

set(proof_cases "")
set(proof_ok TRUE)

function(cp_expect_gate case_name coverage_path thresholds_path expected_ok
         expected_reason)
  set(result_path "${base}/${case_name}.result.json")
  file(REMOVE "${result_path}")
  set(extra_args ${ARGN})
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DCOVERAGE_JSON=${coverage_path}"
      "-DTHRESHOLDS=${thresholds_path}"
      "-DSOURCE_ROOT=${cp_source_root}"
      "-DOWNED_SOURCES=${cp_owned_sources}"
      "-DRESULT=${result_path}"
      ${extra_args}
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
  set(passed_text "false")
  if(case_passed)
    set(passed_text "true")
  endif()
  if(NOT case_passed)
    set(proof_ok FALSE PARENT_SCOPE)
    message(STATUS "FAIL coverage proof ${case_name}: exit=${gate_exit} ok=${ok} reason=${reason} expected_reason=${expected_reason}")
  else()
    message(STATUS "PASS coverage proof ${case_name}: exit=${gate_exit} reason=${reason}")
  endif()
  set(entry "{\"name\":\"${case_name}\",\"exit\":${gate_exit},\"reason\":\"${reason}\",\"passed\":${passed_text}}")
  if(proof_cases STREQUAL "")
    set(proof_cases "${entry}" PARENT_SCOPE)
  else()
    set(proof_cases "${proof_cases},${entry}" PARENT_SCOPE)
  endif()
endfunction()

cp_expect_gate("positive" "${valid}" "${thresholds_ok}" TRUE "")

# Fresh measurements from another toolchain or revision need not equal the
# historical snapshot. They must still meet thresholds, manifest and integrity
# checks.
cp_coverage_file("/repo/engine/src/a.c" 10 9 90.0 10 8 80.0)
set(entry_a_high "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/src/b.c" 10 9 90.0 10 6 60.0)
set(entry_b_high "${CP_COVERAGE_ENTRY}")
set(different_measurement "${base}/different-measurement.json")
cp_write_coverage("${different_measurement}" "${entry_a_high};${entry_b_high}"
  20 18 90.0 20 14 70.0)
cp_expect_gate("fresh_measurement_differs_from_baseline"
  "${different_measurement}" "${thresholds_ok}" TRUE "")

# Exact baseline reconciliation applies to the bound reference export and its
# provenance log. Stale total or per-file baseline counts fail even when they
# remain above the thresholds and pass internal consistency checks.
cp_expect_gate("reference_positive" "${valid}" "${thresholds_ok}" TRUE ""
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference.log")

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
  FALSE "baseline_mismatch"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference.log")

string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 70.0"
  "\"branches_count\": 10, \"branches_covered\": 8, \"branches_percent\": 80.0"
  stale_file_text "${thresholds_text}")
string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 6, \"branches_percent\": 60.0"
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 70.0"
  stale_file_text "${stale_file_text}")
string(REPLACE
  "\"branches_count\": 20, \"branches_covered\": 13, \"branches_percent\": 65.0"
  "\"branches_count\": 20, \"branches_covered\": 15, \"branches_percent\": 75.0"
  stale_file_text "${stale_file_text}")
if(stale_file_text STREQUAL thresholds_text)
  message(FATAL_ERROR "Cannot construct stale file baseline fixture")
endif()
file(WRITE "${base}/stale-file.json" "${stale_file_text}")
cp_expect_gate("stale_baseline_file" "${valid}" "${base}/stale-file.json"
  FALSE "baseline_mismatch"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference.log")

# Prior e0320b1 stale-count example: the merged baseline recorded 5 extra
# covered branches and 70.69, 66.57 and 61.96 for kicad_adapter, sexpr and
# json_parse against measured 70.20, 66.28 and 61.66. Reconcile it against a
# reference export with the measured values.
set(e0320_source_root "${base}/e0320b1-source-root")
file(MAKE_DIRECTORY "${e0320_source_root}/engine/src")
file(WRITE "${e0320_source_root}/engine/src/kicad_adapter.c" "int adapter_unit;\n")
file(WRITE "${e0320_source_root}/engine/src/sexpr.c" "int sexpr_unit;\n")
file(WRITE "${e0320_source_root}/engine/src/json_parse.c" "int parse_unit;\n")
cp_source_hash("${e0320_source_root}/engine/src/kicad_adapter.c" e0320_sha_kicad)
cp_source_hash("${e0320_source_root}/engine/src/sexpr.c" e0320_sha_sexpr)
cp_source_hash("${e0320_source_root}/engine/src/json_parse.c" e0320_sha_parse)
set(e0320_owned "engine/src/kicad_adapter.c;engine/src/sexpr.c;engine/src/json_parse.c")
cp_coverage_file("/repo/engine/src/kicad_adapter.c" 100 80 80.0 406 285 70.20)
set(e0320_entry_kicad "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/src/sexpr.c" 100 80 80.0 688 456 66.28)
set(e0320_entry_sexpr "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/src/json_parse.c" 100 80 80.0 326 201 61.66)
set(e0320_entry_parse "${CP_COVERAGE_ENTRY}")
set(e0320_reference "${base}/e0320b1-reference.json")
cp_write_coverage("${e0320_reference}"
  "${e0320_entry_kicad};${e0320_entry_sexpr};${e0320_entry_parse}"
  300 240 80.0 1420 942 66.34)
file(SHA256 "${e0320_reference}" e0320_reference_sha)
set(e0320_log_text "revision=${reference_revision}\ntree=${reference_tree}\nworktree=clean\nclang=${reference_toolchain}\nllvm-profdata=${reference_profdata}\nllvm-cov=${reference_cov}\n-- PASS JUnit check: /tmp/junit.xml (3 tests)\nprofile files: 5\n")
file(WRITE "${base}/e0320b1-reference.log" "${e0320_log_text}")
file(WRITE "${base}/e0320b1-baseline.json" "{
  \"schema\": \"copperline.coverage-baseline.v1\",
  \"baseline\": {
    \"measured_with\": \"e0320b1 stale baseline fixture\",
    \"measured_utc\": \"2026-01-01\",
    \"provenance\": {
      \"measured_revision\": \"${reference_revision}\",
      \"measured_tree\": \"${reference_tree}\",
      \"toolchain\": \"${reference_toolchain}\",
      \"llvm_profdata\": \"${reference_profdata}\",
      \"llvm_cov\": \"${reference_cov}\",
      \"fixture_set\": \"COPPERLINE_REAL_KICAD_TESTS=OFF\",
      \"export_schema\": \"llvm.coverage.json.export\",
      \"export_version\": \"2.0.1\",
      \"export_sha256\": \"${e0320_reference_sha}\",
      \"profile_files\": 5,
      \"test_count\": 3,
      \"source_sha256\": {
        \"engine/src/kicad_adapter.c\": \"${e0320_sha_kicad}\",
        \"engine/src/sexpr.c\": \"${e0320_sha_sexpr}\",
        \"engine/src/json_parse.c\": \"${e0320_sha_parse}\"
      }
    },
    \"total\": {
      \"lines_count\": 300, \"lines_covered\": 240, \"lines_percent\": 80.0,
      \"branches_count\": 1420, \"branches_covered\": 947, \"branches_percent\": 66.69
    },
    \"files\": {
      \"engine/src/kicad_adapter.c\": {\"lines_count\": 100, \"lines_covered\": 80, \"lines_percent\": 80.0, \"branches_count\": 406, \"branches_covered\": 287, \"branches_percent\": 70.69},
      \"engine/src/sexpr.c\": {\"lines_count\": 100, \"lines_covered\": 80, \"lines_percent\": 80.0, \"branches_count\": 688, \"branches_covered\": 458, \"branches_percent\": 66.57},
      \"engine/src/json_parse.c\": {\"lines_count\": 100, \"lines_covered\": 80, \"lines_percent\": 80.0, \"branches_count\": 326, \"branches_covered\": 202, \"branches_percent\": 61.96}
    }
  },
  \"thresholds\": {
    \"total\": {\"line_percent\": 70.0, \"branch_percent\": 50.0},
    \"files\": {
      \"engine/src/kicad_adapter.c\": {\"line_percent\": 70.0, \"branch_percent\": 50.0},
      \"engine/src/sexpr.c\": {\"line_percent\": 70.0, \"branch_percent\": 50.0},
      \"engine/src/json_parse.c\": {\"line_percent\": 70.0, \"branch_percent\": 50.0}
    }
  }
}
")
set(saved_source_root "${cp_source_root}")
set(saved_owned_sources "${cp_owned_sources}")
set(cp_source_root "${e0320_source_root}")
set(cp_owned_sources "${e0320_owned}")
cp_expect_gate("stale_e0320b1_counts" "${e0320_reference}"
  "${base}/e0320b1-baseline.json" FALSE "baseline_mismatch"
  "-DREFERENCE_EXPORT=${e0320_reference}"
  "-DREFERENCE_LOG=${base}/e0320b1-reference.log")
set(cp_source_root "${saved_source_root}")
set(cp_owned_sources "${saved_owned_sources}")

# Provenance checks bind the snapshot to the actual reference export, revision,
# tree, toolchain, profile count and test count.
file(READ "${reference_export}" reference_text)
file(WRITE "${base}/reference-mutated.json" "${reference_text}\n")
cp_expect_gate("reference_hash_mismatch" "${valid}" "${thresholds_ok}" FALSE
  "baseline_provenance_mismatch"
  "-DREFERENCE_EXPORT=${base}/reference-mutated.json"
  "-DREFERENCE_LOG=${base}/reference.log")

string(REPLACE "revision=${reference_revision}"
  "revision=1111111111111111111111111111111111111111"
  log_revision "${reference_log_text}")
file(WRITE "${base}/reference-revision.log" "${log_revision}")
cp_expect_gate("reference_log_revision_mismatch" "${valid}" "${thresholds_ok}"
  FALSE "baseline_provenance_mismatch"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference-revision.log")

string(REPLACE "clang=${reference_toolchain}"
  "clang=Ubuntu clang version 21.1.8 (6ubuntu1)"
  log_toolchain "${reference_log_text}")
file(WRITE "${base}/reference-toolchain.log" "${log_toolchain}")
cp_expect_gate("reference_log_toolchain_mismatch" "${valid}" "${thresholds_ok}"
  FALSE "baseline_provenance_mismatch"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference-toolchain.log")

string(REPLACE "worktree=clean" "worktree=dirty"
  log_dirty "${reference_log_text}")
file(WRITE "${base}/reference-dirty.log" "${log_dirty}")
cp_expect_gate("reference_log_worktree_mismatch" "${valid}" "${thresholds_ok}"
  FALSE "baseline_provenance_mismatch"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference-dirty.log")

string(REPLACE "profile files: 4" "profile files: 5"
  log_profiles "${reference_log_text}")
file(WRITE "${base}/reference-profiles.log" "${log_profiles}")
cp_expect_gate("reference_log_profile_count_mismatch" "${valid}"
  "${thresholds_ok}" FALSE "baseline_provenance_mismatch"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/reference-profiles.log")

cp_expect_gate("reference_log_missing" "${valid}" "${thresholds_ok}" FALSE
  "missing_reference_provenance"
  "-DREFERENCE_EXPORT=${reference_export}"
  "-DREFERENCE_LOG=${base}/absent-reference.log")

cp_expect_gate("reference_log_without_export" "${valid}" "${thresholds_ok}"
  FALSE "missing_reference_export"
  "-DREFERENCE_LOG=${base}/reference.log")

# Baseline provenance and source manifest failures fail closed.
string(REPLACE "${provenance_block}" "" no_provenance_template
  "${baseline_template}")
file(WRITE "${base}/no-provenance.json" "${no_provenance_template}")
cp_expect_gate("missing_baseline_provenance" "${valid}"
  "${base}/no-provenance.json" FALSE "invalid_thresholds")

string(REPLACE "${reference_revision}" "not-a-40-hex-revision"
  malformed_revision "${thresholds_text}")
file(WRITE "${base}/malformed-revision.json" "${malformed_revision}")
cp_expect_gate("malformed_baseline_revision" "${valid}"
  "${base}/malformed-revision.json" FALSE "invalid_thresholds")

string(REPLACE "\"engine/src/b.c\": \"${sha_b}\""
  "\"engine/src/b.c\": \"abc\""
  malformed_manifest "${thresholds_text}")
file(WRITE "${base}/malformed-manifest.json" "${malformed_manifest}")
cp_expect_gate("malformed_baseline_manifest" "${valid}"
  "${base}/malformed-manifest.json" FALSE "invalid_thresholds")

set(stale_source_root "${base}/stale-source-root")
file(MAKE_DIRECTORY "${stale_source_root}/engine/src")
file(WRITE "${stale_source_root}/engine/src/a.c" "int a_unit;\nint a_extra;\n")
file(WRITE "${stale_source_root}/engine/src/b.c" "int b_unit;\n")
set(cp_source_root "${stale_source_root}")
cp_expect_gate("stale_baseline_manifest" "${valid}" "${thresholds_ok}" FALSE
  "stale_baseline_manifest")

set(newline_source_root "${base}/newline-source-root")
file(MAKE_DIRECTORY "${newline_source_root}/engine/src")
file(WRITE "${newline_source_root}/engine/src/a.c" "int a_unit;\n")
file(WRITE "${newline_source_root}/engine/src/b.c" "int b_unit;\n")
set(cp_source_root "${newline_source_root}")
cp_expect_gate("platform_newline_manifest_matches" "${valid}"
  "${thresholds_ok}" TRUE "")

set(cp_source_root "")
cp_expect_gate("missing_source_root" "${valid}" "${thresholds_ok}" FALSE
  "missing_source_root")
set(cp_source_root "${test_source_root}")

# Missing and malformed threshold evidence.
cp_expect_gate("missing_thresholds" "${valid}" "${base}/absent.json" FALSE "missing_thresholds")
file(WRITE "${base}/malformed-thresholds.json" "{")
cp_expect_gate("malformed_thresholds" "${valid}" "${base}/malformed-thresholds.json" FALSE "invalid_thresholds")
file(WRITE "${base}/no-baseline.json" "{\"schema\":\"copperline.coverage-baseline.v1\",\"thresholds\":{\"total\":{\"line_percent\":75.0,\"branch_percent\":55.0},\"files\":{\"engine/src/a.c\":{\"line_percent\":70.0,\"branch_percent\":60.0},\"engine/src/b.c\":{\"line_percent\":80.0,\"branch_percent\":60.0}}}}")
cp_expect_gate("missing_baseline" "${valid}" "${base}/no-baseline.json" FALSE "missing_baseline")

# A row of a source must be an object. A string with the same JSON text, also with
# text after it, null, an array and a missing row are not a row.
file(READ "${thresholds_ok}" ok_text)
foreach(part IN ITEMS thresholds baseline)
  set(expected "missing_threshold")
  if(part STREQUAL "baseline")
    set(expected "invalid_thresholds")
  endif()
  string(JSON row GET "${ok_text}" ${part} files "engine/src/a.c")
  string(REGEX REPLACE "[\r\n]+" " " row "${row}")
  string(REPLACE "\"" "\\\"" row "${row}")
  set(row_string "\"${row}\"")
  set(row_string_more "\"${row} more\"")
  set(row_null "null")
  set(row_array "[1, 2]")
  foreach(form IN ITEMS string string_more null array)
    string(JSON text SET "${ok_text}" ${part} files "engine/src/a.c"
      "${row_${form}}")
    file(WRITE "${base}/row-${part}-${form}.json" "${text}")
    cp_expect_gate("${part}_row_${form}" "${valid}"
      "${base}/row-${part}-${form}.json" FALSE "${expected}")
  endforeach()
  string(REPLACE "a.c" "a_c" text "${ok_text}")
  string(JSON other GET "${text}" ${part} files)
  string(JSON text SET "${ok_text}" ${part} files "${other}")
  file(WRITE "${base}/row-${part}-missing.json" "${text}")
  cp_expect_gate("${part}_row_missing" "${valid}"
    "${base}/row-${part}-missing.json" FALSE "${expected}")
endforeach()

# Baseline counts and percentages must be internally consistent and above the
# reviewed floors.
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

string(REPLACE
  "\"lines_count\": 10, \"lines_covered\": 8, \"lines_percent\": 80.0"
  "\"lines_count\": 10, \"lines_covered\": 6, \"lines_percent\": 60.0"
  low_baseline_text "${thresholds_text}")
string(REPLACE
  "\"lines_count\": 20, \"lines_covered\": 17, \"lines_percent\": 85.0"
  "\"lines_count\": 20, \"lines_covered\": 15, \"lines_percent\": 75.0"
  low_baseline_text "${low_baseline_text}")
file(WRITE "${base}/low-baseline.json" "${low_baseline_text}")
cp_expect_gate("baseline_below_threshold" "${valid}"
  "${base}/low-baseline.json" FALSE "invalid_thresholds")

# Missing, empty, malformed or inconsistent coverage evidence.
cp_expect_gate("missing_coverage" "${base}/absent-coverage.json" "${thresholds_ok}" FALSE "missing_coverage")
file(WRITE "${base}/empty-coverage.json" "")
cp_expect_gate("empty_coverage" "${base}/empty-coverage.json" "${thresholds_ok}" FALSE "empty_coverage")
file(WRITE "${base}/malformed-coverage.json" "{")
cp_expect_gate("malformed_coverage" "${base}/malformed-coverage.json" "${thresholds_ok}" FALSE "invalid_coverage")
file(WRITE "${base}/no-files.json" "{\"data\":[{\"files\":[],\"totals\":{\"lines\":{\"count\":1,\"covered\":1,\"percent\":100.0},\"branches\":{\"count\":1,\"covered\":1,\"percent\":100.0}}}]}")
cp_expect_gate("empty_coverage_files" "${base}/no-files.json" "${thresholds_ok}" FALSE "empty_coverage")

set(only_a "${base}/only-a.json")
cp_write_coverage("${only_a}" "${entry_a}" 10 8 80.0 10 7 70.0)
cp_expect_gate("missing_measurement" "${only_a}" "${thresholds_ok}" FALSE "missing_measurement")
cp_coverage_file("/repo/engine/src/a.c" 0 0 0.0 10 7 70.0)
set(entry_a_zero "${CP_COVERAGE_ENTRY}")
set(zero_a "${base}/zero-a.json")
cp_write_coverage("${zero_a}" "${entry_a_zero};${entry_b}" 10 9 90.0 20 13 65.0)
cp_expect_gate("zero_measurement" "${zero_a}" "${thresholds_ok}" FALSE "zero_measurement")

# llvm-cov lists a header that only gives the text of a macro, without a line of
# code. Such a header is no measurement. A header with code needs a threshold.
cp_coverage_file("/repo/engine/src/macro.h" 0 0 0.0 0 0 0.0)
set(entry_macro "${CP_COVERAGE_ENTRY}")
cp_write_coverage("${base}/macro.json" "${entry_a};${entry_macro};${entry_b}"
  20 17 85.0 20 13 65.0)
cp_expect_gate("header_without_code" "${base}/macro.json" "${thresholds_ok}" TRUE "")
cp_coverage_file("/repo/engine/src/macro.h" 5 5 100.0 2 2 100.0)
set(entry_macro "${CP_COVERAGE_ENTRY}")
cp_write_coverage("${base}/macro-code.json" "${entry_a};${entry_macro};${entry_b}"
  25 22 88.0 22 15 68.18)
cp_expect_gate("header_with_code" "${base}/macro-code.json" "${thresholds_ok}" FALSE "missing_threshold")
cp_coverage_file("/repo/engine/src/c.c" 0 0 0.0 0 0 0.0)
set(entry_c "${CP_COVERAGE_ENTRY}")
cp_write_coverage("${base}/zero-c.json" "${entry_a};${entry_c};${entry_b}"
  20 17 85.0 20 13 65.0)
cp_expect_gate("source_without_code" "${base}/zero-c.json" "${thresholds_ok}" FALSE "zero_measurement")

# Reviewed line and branch thresholds.
cp_coverage_file("/repo/engine/src/a.c" 10 6 60.0 10 7 70.0)
set(entry_a_low_line "${CP_COVERAGE_ENTRY}")
set(low_line "${base}/low-line.json")
cp_write_coverage("${low_line}" "${entry_a_low_line};${entry_b}" 20 15 75.0 20 13 65.0)
cp_expect_gate("line_below_threshold" "${low_line}" "${thresholds_ok}" FALSE "line_below_threshold")
cp_coverage_file("/repo/engine/src/b.c" 10 9 90.0 10 5 50.0)
set(entry_b_low_branch "${CP_COVERAGE_ENTRY}")
set(low_branch "${base}/low-branch.json")
cp_write_coverage("${low_branch}" "${entry_a};${entry_b_low_branch}" 20 17 85.0 20 12 60.0)
cp_expect_gate("branch_below_threshold" "${low_branch}" "${thresholds_ok}" FALSE "branch_below_threshold")

string(REPLACE
  "\"total\": {\"line_percent\": 75.0, \"branch_percent\": 55.0}"
  "\"total\": {\"line_percent\": 76.0, \"branch_percent\": 55.0}"
  high_total_line_text "${thresholds_text}")
file(WRITE "${base}/thresholds-total-line.json" "${high_total_line_text}")
cp_coverage_file("/repo/engine/src/a.c" 10 7 70.0 10 7 70.0)
set(entry_a_total_line "${CP_COVERAGE_ENTRY}")
cp_coverage_file("/repo/engine/src/b.c" 10 8 80.0 10 6 60.0)
set(entry_b_total_line "${CP_COVERAGE_ENTRY}")
set(low_total_line "${base}/low-total-line.json")
cp_write_coverage("${low_total_line}" "${entry_a_total_line};${entry_b_total_line}" 20 15 75.0 20 13 65.0)
cp_expect_gate("total_line_below_threshold" "${low_total_line}"
  "${base}/thresholds-total-line.json" FALSE "total_line_below_threshold")

string(REPLACE
  "\"branches_count\": 10, \"branches_covered\": 7, \"branches_percent\": 70.0"
  "\"branches_count\": 10, \"branches_covered\": 8, \"branches_percent\": 80.0"
  high_total_branch_text "${thresholds_text}")
string(REPLACE
  "\"branches_count\": 20, \"branches_covered\": 13, \"branches_percent\": 65.0"
  "\"branches_count\": 20, \"branches_covered\": 14, \"branches_percent\": 70.0"
  high_total_branch_text "${high_total_branch_text}")
string(REPLACE
  "\"total\": {\"line_percent\": 75.0, \"branch_percent\": 55.0}"
  "\"total\": {\"line_percent\": 75.0, \"branch_percent\": 66.0}"
  high_total_branch_text "${high_total_branch_text}")
file(WRITE "${base}/thresholds-total-branch.json" "${high_total_branch_text}")
set(low_total_branch "${base}/low-total-branch.json")
cp_write_coverage("${low_total_branch}" "${entry_a};${entry_b}" 20 17 85.0 20 13 65.0)
cp_expect_gate("total_branch_below_threshold" "${low_total_branch}"
  "${base}/thresholds-total-branch.json" FALSE "total_branch_below_threshold")

# A newly measured production source requires a reviewed threshold.
cp_coverage_file("/repo/engine/src/c.c" 10 10 100.0 10 10 100.0)
set(entry_c "${CP_COVERAGE_ENTRY}")
set(extra_source "${base}/extra-source.json")
cp_write_coverage("${extra_source}" "${entry_a};${entry_b};${entry_c}" 30 27 90.0 30 23 76.67)
cp_expect_gate("missing_threshold" "${extra_source}" "${thresholds_ok}" FALSE "missing_threshold")

# Malformed measurement field types and fake totals must not pass.
file(WRITE "${base}/bad-type.json" "{\"data\":[{\"files\":[{\"filename\":\"/repo/engine/src/a.c\",\"summary\":{\"lines\":{\"count\":10,\"covered\":8,\"percent\":\"80\"},\"branches\":{\"count\":10,\"covered\":7,\"percent\":70.0}}}],\"totals\":{\"lines\":{\"count\":10,\"covered\":8,\"percent\":80.0},\"branches\":{\"count\":10,\"covered\":7,\"percent\":70.0}}}]}")
cp_expect_gate("invalid_coverage_type" "${base}/bad-type.json" "${thresholds_ok}" FALSE "invalid_coverage")

cp_coverage_file("/repo/engine/src/a.c" 10 8 81.0 10 7 70.0)
set(entry_a_bad_percent "${CP_COVERAGE_ENTRY}")
set(bad_percent "${base}/bad-percent.json")
cp_write_coverage("${bad_percent}" "${entry_a_bad_percent};${entry_b}" 20 17 85.0 20 13 65.0)
cp_expect_gate("inconsistent_measured_percent" "${bad_percent}" "${thresholds_ok}" FALSE "invalid_coverage")

cp_write_coverage("${base}/fake-totals.json" "${entry_a};${entry_b}" 20 17 85.0 20 14 70.0)
cp_expect_gate("fake_totals" "${base}/fake-totals.json" "${thresholds_ok}" FALSE "invalid_coverage")

# Check the committed baseline against the real owned sources. The gate checks
# the baseline structure and source manifest before the measurement, so a valid
# baseline without a measurement must stop only at missing_coverage. The gate
# hashes LF-normalized text, so Windows line endings do not change the result.
get_filename_component(repo_root "${GATE_SCRIPT}/../../.." ABSOLUTE)
set(committed_result "${base}/committed-baseline.result.json")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DTHRESHOLDS=${repo_root}/engine/coverage-baseline.json"
    "-DSOURCE_ROOT=${repo_root}"
    "-DRESULT=${committed_result}"
    -P "${GATE_SCRIPT}"
  RESULT_VARIABLE committed_exit
  OUTPUT_VARIABLE committed_out
  ERROR_VARIABLE committed_err
  TIMEOUT 30)
set(committed_reason "")
if(EXISTS "${committed_result}")
  file(READ "${committed_result}" committed_json)
  string(JSON committed_reason ERROR_VARIABLE committed_json_error
    GET "${committed_json}" "reason")
endif()
if(committed_exit EQUAL 0 OR NOT committed_reason STREQUAL "missing_coverage")
  message(FATAL_ERROR
    "Committed coverage baseline is invalid or stale (${committed_reason}): ${committed_err}")
endif()

# The coverage job gets the profiles of two jobs. It must refuse a part that is
# missing, is there two times, is from another revision or tree, or changed. Each
# test of the build must be in one report, one time.
get_filename_component(checks "${GATE_SCRIPT}" DIRECTORY)
include("${checks}/sanitizer-parts.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/required_cases.cmake")
set(parts_script "${checks}/coverage-parts.cmake")
set(all_tests ${CP_MANDATORY_CASES_POSIX_SYNTHETIC} ${CP_SANITIZER_BOTH}
  unit_new_test installed_new_test)
list(REMOVE_DUPLICATES all_tests)
set(tests_1 ${all_tests})
list(FILTER tests_1 INCLUDE REGEX "${CP_SANITIZER_PART_1}")
set(tests_2 ${all_tests})
list(REMOVE_ITEM tests_2 ${tests_1})
list(APPEND tests_1 ${CP_SANITIZER_BOTH})
function(cp_test_list path)
  list(JOIN ARGN "\n  Test #7: " text)
  file(WRITE "${path}" "Test project /build\n  Test #7: ${text}\n\nTotal Tests: 9\n")
endfunction()
# Write a complete part, as engine-coverage.sh does. The test installed_new_test can
# have another status than "run".
set(new_test_status run)
function(cp_part directory part revision tree tools)
  set(cases "")
  foreach(name IN LISTS ARGN)
    set(status run)
    if(name STREQUAL "installed_new_test")
      set(status "${new_test_status}")
    endif()
    string(APPEND cases "<testcase name=\"${name}\" status=\"${status}\"/>")
  endforeach()
  list(LENGTH ARGN count)
  file(WRITE "${directory}/profile-files.txt" "one.profraw\ntwo.profraw\n")
  file(WRITE "${directory}/junit.xml" "<testsuite tests=\"${count}\">${cases}</testsuite>\n")
  file(WRITE "${directory}/coverage.profdata" "profile ${part}\n")
  cp_test_list("${directory}/all-tests.txt" ${all_tests})
  execute_process(COMMAND "${CMAKE_COMMAND}" -DMODE=write "-DPART=${part}"
      "-DDIRECTORY=${directory}" "-DREVISION=${revision}" "-DTREE=${tree}"
      "-DTOOLS=${tools}" -P "${parts_script}"
    RESULT_VARIABLE code ERROR_VARIABLE text)
  if(NOT code EQUAL 0)
    message(FATAL_ERROR "A part is not written: ${text}")
  endif()
endfunction()
# Two correct parts. The proof then changes them.
macro(cp_two_parts)
  set(parts "${base}/parts")
  file(REMOVE_RECURSE "${parts}")
  cp_part("${parts}/a" 1 r1 t1 "clang 18" ${tests_1})
  cp_part("${parts}/b" 2 r1 t1 "clang 18" ${tests_2})
endmacro()
# The optional argument is a part of the output.
function(cp_parts_proof label reason)
  set(result "${base}/parts.json")
  file(REMOVE "${result}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DMODE=check "-DDIRECTORY=${parts}"
      -DREVISION=r1 -DTREE=t1 "-DTOOLS=clang 18" "-DTESTS=${base}/tests.txt"
      "-DRESULT=${result}" -P "${parts_script}"
    RESULT_VARIABLE code OUTPUT_VARIABLE text ERROR_VARIABLE text)
  file(READ "${result}" json)
  string(JSON found GET "${json}" reason)
  string(JSON ok GET "${json}" ok)
  if(NOT found STREQUAL reason OR (reason STREQUAL "" AND NOT code EQUAL 0)
      OR (NOT reason STREQUAL "" AND (code EQUAL 0 OR ok)))
    message(FATAL_ERROR "The proof '${label}' of the coverage parts gives '${found}', exit ${code}: ${text}")
  endif()
  if(ARGN AND NOT text MATCHES "${ARGN}")
    message(FATAL_ERROR "The proof '${label}' of the coverage parts does not say '${ARGN}': ${text}")
  endif()
  message(STATUS "PASS coverage parts proof ${label}: exit=${code} reason=${found}")
endfunction()

cp_test_list("${base}/tests.txt" ${all_tests})
cp_two_parts()
# These two lines are those of a complete run. The gate reads them in a reference log.
list(LENGTH all_tests test_count)
cp_parts_proof("two parts" "" "PASS JUnit check:[^\n]* [(]${test_count} tests[)]\n")
cp_parts_proof("two parts, profiles" "" "(^|\n)profile files: 4\n")
file(REMOVE_RECURSE "${parts}/b")
cp_parts_proof("no part 2" missing_part)
cp_part("${parts}/b" 1 r1 t1 "clang 18" ${tests_1})
cp_parts_proof("part 1 two times" doubled_part)
cp_two_parts()
cp_part("${parts}/c" 2 r1 t1 "clang 18" ${tests_2})
cp_parts_proof("both parts and part 2 again" doubled_part)
file(REMOVE_RECURSE "${parts}")
file(MAKE_DIRECTORY "${parts}")
cp_parts_proof("no parts" missing_part)
foreach(proof IN ITEMS "r2|t1|clang 18|other_revision" "r1|t2|clang 18|other_revision"
    "r1|t1|clang 19|other_tools")
  string(REPLACE "|" ";" proof "${proof}")
  list(GET proof 0 revision)
  list(GET proof 1 tree)
  list(GET proof 2 tools)
  list(GET proof 3 reason)
  cp_two_parts()
  cp_part("${parts}/b" 2 "${revision}" "${tree}" "${tools}" ${tests_2})
  cp_parts_proof("part 2 from ${revision}, ${tree}, ${tools}" ${reason})
endforeach()
foreach(name IN ITEMS coverage.profdata junit.xml all-tests.txt profile-files.txt)
  cp_two_parts()
  file(APPEND "${parts}/b/${name}" "x\n")
  cp_parts_proof("changed ${name}" changed_evidence)
  file(REMOVE "${parts}/b/${name}")
  cp_parts_proof("no ${name}" absent_evidence)
endforeach()
cp_two_parts()
file(REMOVE "${parts}/b/part.json")
cp_parts_proof("a part that did not end" absent_evidence)
file(WRITE "${parts}/b/part.json" "{\"part\":\"2\"}")
cp_parts_proof("part.json is not complete" invalid_evidence)
# The reports: a test is missing, is there two times, is in the other part, or did
# not run.
set(tests_fewer ${tests_2})
list(REMOVE_ITEM tests_fewer installed_new_test)
cp_two_parts()
cp_part("${parts}/b" 2 r1 t1 "clang 18" ${tests_fewer})
cp_parts_proof("a test in no part" invalid_report)
cp_part("${parts}/b" 2 r1 t1 "clang 18" ${tests_2} installed_new_test)
cp_parts_proof("a test two times in one part" invalid_report)
cp_part("${parts}/b" 2 r1 t1 "clang 18" ${tests_2} unit_new_test)
cp_parts_proof("a test in both parts" invalid_report)
cp_part("${parts}/b" 2 r1 t1 "clang 18" ${tests_1})
cp_parts_proof("the tests of part 1 as part 2" invalid_report)
foreach(new_test_status IN ITEMS notrun fail)
  cp_part("${parts}/b" 2 r1 t1 "clang 18" ${tests_2})
  cp_parts_proof("a test with the status ${new_test_status}" invalid_report
    "installed_new_test:${new_test_status}")
endforeach()
set(new_test_status run)
# The build of the last job has a test that the parts do not have.
cp_two_parts()
cp_test_list("${base}/tests.txt" ${all_tests} unit_other_test)
cp_parts_proof("another list of tests" other_tests)
file(REMOVE "${base}/tests.txt")
cp_parts_proof("no list of tests" absent_evidence)

if(NOT proof_ok)
  message(FATAL_ERROR "Coverage gate failure proofs failed; see ${base}")
endif()
file(WRITE "${base}/proofs.json" "{\"ok\":true,\"cases\":[${proof_cases}]}" )
message(STATUS "PASS unit_coverage_gate: ${base}/proofs.json")
