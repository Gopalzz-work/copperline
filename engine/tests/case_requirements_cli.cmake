cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

if(NOT DEFINED CLI OR NOT DEFINED FIXTURES OR NOT DEFINED WORK)
  message(FATAL_ERROR "CLI, FIXTURES and WORK are required")
endif()
if(NOT EXISTS "${CLI}")
  message(FATAL_ERROR "copperline CLI not found: ${CLI}")
endif()

set(base "${WORK}/requirements-cli")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty")
file(MAKE_DIRECTORY "${base}/cwd")
set(fixture_dir "${FIXTURES}/requirements")
set(missing_file "${base}/missing.json")

file(READ "${fixture_dir}/requirements-ambiguous.json" ambiguous_raw)
string(REPLACE "\r" "" ambiguous_compact "${ambiguous_raw}")
string(REPLACE "\n" "" ambiguous_compact "${ambiguous_compact}")
string(LENGTH "${ambiguous_compact}" ambiguous_len)
math(EXPR boundary_pad "131072 - ${ambiguous_len}")
if(boundary_pad LESS 0)
  message(FATAL_ERROR "ambiguous fixture exceeds the 131072 byte boundary")
endif()
string(REPEAT " " ${boundary_pad} boundary_spaces)
file(WRITE "${base}/boundary-131072.json" "${ambiguous_compact}${boundary_spaces}")
file(WRITE "${base}/boundary-131073.json" "${ambiguous_compact}${boundary_spaces} ")
file(SIZE "${base}/boundary-131072.json" boundary_ok_size)
file(SIZE "${base}/boundary-131073.json" boundary_big_size)
cp_assert_eq("${boundary_ok_size}" "131072" "boundary file size 131072")
cp_assert_eq("${boundary_big_size}" "131073" "boundary file size 131073")
file(WRITE "${base}/malformed.json" "{not json")
file(WRITE "${base}/none.json"
  "{\"schema\":\"copperline.requirements/1\",\"requirements\":[]}")
file(WRITE "${base}/ambiguous-source.json" [=[
{
  "schema": "copperline.requirements/1",
  "requirements": [
    {
      "id": "PWR-01",
      "sources": [
        {"reference": "supply#load"},
        {"reference": "alpha#load_mode"},
        {"reference": "beta#load_mode"}
      ],
      "subject": "+5V",
      "measurement": "steady_state_voltage",
      "limits": {"min": {"value": 4.75, "unit": "V"}, "max": {"value": 5.25, "unit": "V"}},
      "operating_points": [
        {"point": "nominal", "conditions": [
          {"name": "load", "min": 2, "max": 2, "unit": "A"}
        ]}
      ],
      "verification": [
        {"name": "bench:dc-load", "kind": "bench", "required_at": ["schematic"]}
      ],
      "mandatory": true
    }
  ]
}
]=])

function(cp_req_run out_var err_var res_var)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res ${ARGN})
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${res}" PARENT_SCOPE)
endfunction()

# A check that ran. The counts of the report are the oracle for complete, ok and
# the exit status: 0 only if there is a requirement, each point has a result and
# nothing failed. All other results have status 3.
function(cp_req_expect_checked result json label)
  cp_json_assert_eq("${json}" "copperline.requirements.v1" "${label}: schema" schema)
  cp_json_assert_eq("${json}" "check_requirements" "${label}: operation" operation)
  cp_json_assert_off("${json}" "${label}: changed" changed)
  foreach(name IN ITEMS requirements fail not_checked cases_not_checked questions)
    string(JSON ${name} GET "${json}" counts ${name})
  endforeach()
  set(expected not_checked)
  if(requirements EQUAL 0)
    set(expected no_requirements)
  elseif(questions GREATER 15)
    set(expected question_limit)
  elseif(questions GREATER 0)
    set(expected open_questions)
  elseif(not_checked EQUAL 0 AND cases_not_checked EQUAL 0)
    set(expected "")
  endif()
  if(expected STREQUAL "")
    cp_json_assert_on("${json}" "${label}: complete" complete)
    cp_json_assert_type("${json}" "NULL" "${label}: reason" incomplete_reason)
  else()
    cp_json_assert_off("${json}" "${label}: complete" complete)
    cp_json_assert_eq("${json}" "${expected}" "${label}: reason" incomplete_reason)
  endif()
  if(expected STREQUAL "" AND fail EQUAL 0)
    cp_assert_eq("${result}" "0" "${label}: exit code")
    cp_json_assert_on("${json}" "${label}: ok" ok)
  else()
    cp_assert_eq("${result}" "3" "${label}: exit code")
    cp_json_assert_off("${json}" "${label}: ok" ok)
  endif()
endfunction()

function(cp_req_expect_empty_arrays json label)
  cp_json_length("${json}" req_len requirements)
  cp_json_length("${json}" q_len questions)
  cp_json_length("${json}" r_len resolutions)
  cp_json_length("${json}" v_len validation)
  cp_assert_eq("${req_len}" "0" "${label}: requirements empty")
  cp_assert_eq("${q_len}" "0" "${label}: questions empty")
  cp_assert_eq("${r_len}" "0" "${label}: resolutions empty")
  cp_assert_eq("${v_len}" "0" "${label}: validation empty")
endfunction()

function(cp_req_expect_error result json code reason message label)
  cp_assert_eq("${result}" "${code}" "${label}: exit code")
  cp_json_assert_eq("${json}" "copperline.requirements.v1" "${label}: schema" schema)
  cp_json_assert_eq("${json}" "check_requirements" "${label}: operation" operation)
  cp_json_assert_off("${json}" "${label}: ok" ok)
  cp_json_assert_off("${json}" "${label}: complete" complete)
  cp_json_assert_off("${json}" "${label}: truncated" truncated)
  cp_json_assert_off("${json}" "${label}: changed" changed)
  cp_json_assert_type("${json}" "NULL" "${label}: brief" brief)
  cp_json_assert_eq("${json}" "invalid_input" "${label}: category" error category)
  cp_json_assert_eq("${json}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_eq("${json}" "${message}" "${label}: message" error message)
  cp_json_assert_eq("${json}" "0" "${label}: requirement count" counts requirements)
  cp_json_assert_eq("${json}" "0" "${label}: validation issue count" counts validation_issues)
  cp_req_expect_empty_arrays("${json}" "${label}")
endfunction()

cp_snapshot("${fixture_dir}" fixture_before)
cp_snapshot("${base}" base_before)

# Help text is deterministic and writes no report JSON.
cp_req_run(out err res check requirements --help)
cp_assert_eq("${res}" "0" "requirements help exit")
cp_assert_eq("${err}" "" "requirements help stderr")
cp_assert_match("${out}" "Usage: copperline check requirements <file>" "requirements help usage")
cp_assert_match("${out}" "--measure" "requirements help measure")
cp_assert_match("${out}" "--resolve" "requirements help resolve")
cp_req_run(out2 err res check requirements --help)
cp_assert_eq("${out}" "${out2}" "requirements help deterministic")

# A file without a requirement checks nothing.
cp_req_run(out err res check requirements "${base}/none.json")
cp_req_expect_checked("${res}" "${out}" "no requirement")
cp_assert_eq("${res}" "3" "no requirement: exit code")
cp_json_assert_eq("${out}" "no_requirements" "no requirement" incomplete_reason)

# Ambiguous fixture asks one question and keeps the requirement not checked.
cp_req_run(out1 err res check requirements "${fixture_dir}/requirements-ambiguous.json")
cp_req_expect_checked("${res}" "${out1}" "ambiguous")
cp_assert_eq("${err}" "" "ambiguous stderr")
cp_json_assert_off("${out1}" "ambiguous complete" complete)
cp_json_assert_eq("${out1}" "open_questions" "ambiguous reason" incomplete_reason)
cp_assert_eq("${res}" "3" "ambiguous exit code")
cp_json_assert_off("${out1}" "ambiguous truncated" truncated)
cp_json_assert_eq("${out1}" "fixtures/requirements/brief.md" "ambiguous brief" brief)
cp_json_assert_eq("${out1}" "Requirements check: 1 requirement, 0 pass, 0 fail, 1 not checked, 1 question, 0 resolutions, 1 validation issue." "ambiguous summary" summary)
cp_json_assert_eq("${out1}" "1" "ambiguous count" counts requirements)
cp_json_assert_eq("${out1}" "0" "ambiguous pass" counts pass)
cp_json_assert_eq("${out1}" "0" "ambiguous fail" counts fail)
cp_json_assert_eq("${out1}" "1" "ambiguous not checked" counts not_checked)
cp_json_assert_eq("${out1}" "1" "ambiguous case not checked" counts cases_not_checked)
cp_json_assert_eq("${out1}" "1" "ambiguous questions" counts questions)
cp_json_assert_eq("${out1}" "0" "ambiguous resolutions" counts resolutions)
cp_json_assert_eq("${out1}" "1" "ambiguous validation issues" counts validation_issues)
cp_json_assert_eq("${out1}" "PWR-01" "ambiguous id" requirements 0 id)
cp_json_assert_eq("${out1}" "not_checked" "ambiguous state" requirements 0 state)
cp_json_assert_eq("${out1}" "ambiguous_load_mode" "ambiguous reason" requirements 0 reason)
cp_json_assert_eq("${out1}" "nominal" "ambiguous case point" requirements 0 cases 0 point)
cp_json_assert_eq("${out1}" "not_checked" "ambiguous case state" requirements 0 cases 0 state)
cp_json_assert_eq("${out1}" "ambiguous_load_mode" "ambiguous case reason" requirements 0 cases 0 reason)
cp_json_assert_type("${out1}" "NULL" "ambiguous case measured" requirements 0 cases 0 measured)
cp_json_assert_eq("${out1}" "brief#load" "ambiguous question source" questions 0 source_reference)
cp_json_assert_eq("${out1}" "PWR-01 (brief#load): is the 2 A load continuous or peak?" "ambiguous prompt" questions 0 prompt)
cp_json_assert_eq("${out1}" "ambiguous_load_mode" "ambiguous validation issue" validation 0 issue)
cp_json_assert_eq("${out1}" "load_mode" "ambiguous validation detail" validation 0 detail)
cp_req_run(out2 err res check requirements "${fixture_dir}/requirements-ambiguous.json")
cp_assert_eq("${res}" "3" "ambiguous repeat exit")
cp_assert_eq("${out1}" "${out2}" "ambiguous deterministic report")

# Resolved fixture evaluates independent cases and preserves FAIL precedence.
cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --measure PWR-01 nominal 5 V --measure PWR-01 worst_case 5.4 V)
cp_req_expect_checked("${res}" "${out}" "resolved mixed")
cp_json_assert_eq("${out}" "1" "resolved mixed fail count" counts fail)
cp_json_assert_eq("${out}" "1" "resolved mixed case pass count" counts cases_pass)
cp_json_assert_eq("${out}" "1" "resolved mixed case fail count" counts cases_fail)
cp_json_assert_eq("${out}" "1" "resolved mixed case missing count" counts cases_not_checked)
cp_json_assert_eq("${out}" "1" "resolved mixed resolution count" counts resolutions)
cp_json_assert_eq("${out}" "fail" "resolved mixed state" requirements 0 state)
cp_json_assert_eq("${out}" "above_max" "resolved mixed reason" requirements 0 reason)
cp_json_assert_eq("${out}" "pass" "resolved nominal case state" requirements 0 cases 0 state)
cp_json_assert_eq("${out}" "5 V" "resolved nominal measured" requirements 0 cases 0 measured)
cp_json_assert_eq("${out}" "fail" "resolved worst case state" requirements 0 cases 1 state)
cp_json_assert_eq("${out}" "above_max" "resolved worst case reason" requirements 0 cases 1 reason)
cp_json_assert_eq("${out}" "5.4 V" "resolved worst case measured" requirements 0 cases 1 measured)
cp_json_assert_eq("${out}" "not_checked" "resolved transient case state" requirements 0 cases 2 state)
cp_json_assert_eq("${out}" "missing_measurement" "resolved transient case reason" requirements 0 cases 2 reason)
cp_json_assert_type("${out}" "NULL" "resolved transient measured" requirements 0 cases 2 measured)
cp_json_assert_eq("${out}" "engineer:review-1" "resolved trace source" resolutions 0 resolution_source)
cp_json_assert_eq("${out}" "continuous" "resolved trace mode" resolutions 0 resolved_mode)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --measure PWR-01 nominal 5 V --measure PWR-01 worst_case 5 V --measure PWR-01 transient 5200 mV)
cp_req_expect_checked("${res}" "${out}" "resolved pass")
cp_assert_eq("${res}" "0" "resolved pass: exit code")
cp_json_assert_eq("${out}" "pass" "resolved pass state" requirements 0 state)
cp_json_assert_eq("${out}" "pass" "resolved pass third case state" requirements 0 cases 2 state)
cp_json_assert_eq("${out}" "5200 mV" "resolved pass third case measured" requirements 0 cases 2 measured)
cp_json_assert_eq("${out}" "1" "resolved pass requirement count" counts pass)
cp_json_assert_eq("${out}" "3" "resolved pass case count" counts cases_pass)
cp_json_assert_eq("${out}" "0" "resolved pass fail count" counts fail)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --measure PWR-01 nominal 5 V)
cp_req_expect_checked("${res}" "${out}" "resolved nominal only")
cp_json_assert_eq("${out}" "not_checked" "resolved nominal only state" requirements 0 state)
cp_json_assert_eq("${out}" "missing_measurement" "resolved nominal only reason" requirements 0 reason)
cp_json_assert_eq("${out}" "1" "resolved nominal only case pass count" counts cases_pass)
cp_json_assert_eq("${out}" "0" "resolved nominal only case fail count" counts cases_fail)
cp_json_assert_eq("${out}" "2" "resolved nominal only case missing count" counts cases_not_checked)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --measure PWR-01 nominal 5 A)
cp_req_expect_checked("${res}" "${out}" "incompatible unit")
cp_json_assert_eq("${out}" "not_checked" "incompatible state" requirements 0 cases 0 state)
cp_json_assert_eq("${out}" "incompatible_unit" "incompatible reason" requirements 0 cases 0 reason)
cp_json_assert_eq("${out}" "5 A" "incompatible measured" requirements 0 cases 0 measured)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --measure PWR-01 nominal 5 V --measure PWR-01 nominal 5 V)
cp_req_expect_checked("${res}" "${out}" "duplicate measurement")
cp_json_assert_eq("${out}" "not_checked" "duplicate state" requirements 0 cases 0 state)
cp_json_assert_eq("${out}" "duplicate_measurement" "duplicate reason" requirements 0 cases 0 reason)
cp_json_assert_type("${out}" "NULL" "duplicate measured" requirements 0 cases 0 measured)

# Resolution keeps traceability, applies before evaluation and reports rejection.
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" --resolve PWR-01 nominal continuous engineer:review-1)
cp_req_expect_checked("${res}" "${out}" "resolution")
cp_json_assert_eq("${out}" "1" "resolution count" counts resolutions)
cp_json_assert_eq("${out}" "0" "resolution question count" counts questions)
cp_json_assert_eq("${out}" "0" "resolution validation count" counts validation_issues)
cp_json_assert_eq("${out}" "not_checked" "resolution state" requirements 0 state)
cp_json_assert_eq("${out}" "missing_measurement" "resolution reason" requirements 0 reason)
cp_json_assert_eq("${out}" "PWR-01" "resolution trace id" resolutions 0 requirement_id)
cp_json_assert_eq("${out}" "nominal" "resolution trace point" resolutions 0 point)
cp_json_assert_eq("${out}" "load" "resolution trace condition" resolutions 0 condition_name)
cp_json_assert_eq("${out}" "brief#load" "resolution trace reference" resolutions 0 source_reference)
cp_json_assert_eq("${out}" "The supply shall deliver 2 A." "resolution trace excerpt" resolutions 0 source_excerpt)
cp_json_assert_eq("${out}" "2 A" "resolution trace min" resolutions 0 min)
cp_json_assert_eq("${out}" "2 A" "resolution trace max" resolutions 0 max)
cp_json_assert_eq("${out}" "continuous" "resolution trace mode" resolutions 0 resolved_mode)
cp_json_assert_eq("${out}" "engineer:review-1" "resolution trace source" resolutions 0 resolution_source)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" --resolve PWR-01 nominal continuous engineer:review-1 --measure PWR-01 nominal 5.4 V)
cp_req_expect_checked("${res}" "${out}" "resolution failure")
cp_json_assert_eq("${out}" "fail" "resolution failure state" requirements 0 state)
cp_json_assert_eq("${out}" "above_max" "resolution failure reason" requirements 0 reason)
cp_json_assert_eq("${out}" "fail" "resolution failure case state" requirements 0 cases 0 state)
cp_json_assert_eq("${out}" "5.4 V" "resolution failure measured" requirements 0 cases 0 measured)
cp_json_assert_eq("${out}" "1" "resolution failure fail count" counts fail)
cp_json_assert_eq("${out}" "1" "resolution failure resolution count" counts resolutions)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --resolve PWR-01 nominal peak engineer:review-1)
cp_req_expect_error("${res}" "${out}" "2" "not_ambiguous" "The load-mode resolution was rejected: not_ambiguous." "resolution not ambiguous")
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" --resolve NOPE nominal continuous engineer:review-1)
cp_req_expect_error("${res}" "${out}" "2" "unknown_requirement" "The load-mode resolution was rejected: unknown_requirement." "resolution unknown requirement")
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" --resolve PWR-01 worst_case continuous engineer:review-1)
cp_req_expect_error("${res}" "${out}" "2" "unknown_case" "The load-mode resolution was rejected: unknown_case." "resolution unknown case")

# Partial fixture keeps a resolved failure beside remaining ambiguity.
cp_req_run(out err res check requirements "${fixture_dir}/requirements-partial.json")
cp_req_expect_checked("${res}" "${out}" "partial missing")
cp_json_assert_eq("${out}" "not_checked" "partial missing state" requirements 0 state)
cp_json_assert_eq("${out}" "missing_measurement" "partial missing reason" requirements 0 reason)
cp_json_assert_eq("${out}" "ambiguous_load_mode" "partial transient reason" requirements 0 cases 1 reason)
cp_json_assert_eq("${out}" "1" "partial question count" counts questions)
cp_json_assert_eq("${out}" "1" "partial validation count" counts validation_issues)
cp_json_assert_eq("${out}" "2" "partial case missing count" counts cases_not_checked)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-partial.json" --measure PWR-01 nominal 5.4 V)
cp_req_expect_checked("${res}" "${out}" "partial fail precedence")
cp_json_assert_eq("${out}" "fail" "partial fail state" requirements 0 state)
cp_json_assert_eq("${out}" "above_max" "partial fail reason" requirements 0 reason)
cp_json_assert_eq("${out}" "fail" "partial nominal case state" requirements 0 cases 0 state)
cp_json_assert_eq("${out}" "5.4 V" "partial nominal measured" requirements 0 cases 0 measured)
cp_json_assert_eq("${out}" "not_checked" "partial transient state" requirements 0 cases 1 state)
cp_json_assert_eq("${out}" "ambiguous_load_mode" "partial transient reason" requirements 0 cases 1 reason)
cp_json_assert_type("${out}" "NULL" "partial transient measured" requirements 0 cases 1 measured)
cp_json_assert_eq("${out}" "1" "partial fail count" counts fail)
cp_json_assert_eq("${out}" "1" "partial case fail count" counts cases_fail)
cp_json_assert_eq("${out}" "1" "partial case missing count" counts cases_not_checked)
cp_json_assert_eq("${out}" "1" "partial fail question count" counts questions)
cp_json_assert_eq("${out}" "1" "partial fail validation count" counts validation_issues)
cp_json_assert_eq("${out}" "PWR-01 (brief#load): is the 2 A load continuous or peak?" "partial prompt" questions 0 prompt)

cp_req_run(out err res check requirements "${fixture_dir}/requirements-partial.json" --resolve PWR-01 transient continuous engineer:review-1 --measure PWR-01 nominal 5.4 V)
cp_req_expect_checked("${res}" "${out}" "partial resolution")
cp_json_assert_eq("${out}" "fail" "partial resolution state" requirements 0 state)
cp_json_assert_eq("${out}" "fail" "partial resolution nominal state" requirements 0 cases 0 state)
cp_json_assert_eq("${out}" "not_checked" "partial resolution transient state" requirements 0 cases 1 state)
cp_json_assert_eq("${out}" "missing_measurement" "partial resolution transient reason" requirements 0 cases 1 reason)
cp_json_assert_eq("${out}" "1" "partial resolution fail count" counts fail)
cp_json_assert_eq("${out}" "1" "partial resolution cases missing count" counts cases_not_checked)
cp_json_assert_eq("${out}" "0" "partial resolution question count" counts questions)
cp_json_assert_eq("${out}" "1" "partial resolution count" counts resolutions)
cp_json_assert_eq("${out}" "0" "partial resolution validation count" counts validation_issues)
cp_json_assert_eq("${out}" "transient" "partial trace point" resolutions 0 point)
cp_json_assert_eq("${out}" "load" "partial trace condition" resolutions 0 condition_name)
cp_json_assert_eq("${out}" "brief#load" "partial trace reference" resolutions 0 source_reference)
cp_json_assert_eq("${out}" "continuous" "partial trace mode" resolutions 0 resolved_mode)
cp_json_assert_eq("${out}" "engineer:review-1" "partial trace source" resolutions 0 resolution_source)

# Strict option errors fail before reading the input file.
cp_req_run(out err res check requirements)
cp_req_expect_error("${res}" "${out}" "2" "usage" "A requirements file path is required." "missing file argument")
cp_req_run(out err res check requirements "${missing_file}" --bogus)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Unknown option." "unknown option")
cp_req_run(out err res check requirements "${missing_file}" extra)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Provide exactly one requirements file." "extra file argument")
cp_req_run(out err res check requirements "${missing_file}" --measure)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Missing --measure arguments." "missing measure arguments")
cp_req_run(out err res check requirements "${missing_file}" --measure PWR-01 nominal 5.1234567 V)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --measure value or unit." "measure precision error")
cp_req_run(out err res check requirements "${missing_file}" --measure PWR-01 nominal 9223372036854.775808 V)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --measure value or unit." "measure overflow error")
cp_req_run(out err res check requirements "${missing_file}" --measure PWR-01 nominal 1e3 V)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --measure value or unit." "measure exponent error")
cp_req_run(out err res check requirements "${missing_file}" --measure PWR-01 nominal 5 VV)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --measure value or unit." "measure unit error")
cp_req_run(out err res check requirements "${missing_file}" --resolve PWR-01 nominal unspecified engineer:review-1)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --resolve mode." "resolve mode error")
cp_req_run(out err res check requirements "${missing_file}" --resolve PWR-01 nominal continuous "bad source")
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --resolve source." "resolve source error")
cp_req_run(out err res check requirements "${missing_file}" --resolve PWR-01 nominal continuous engineer:review-1 --resolve PWR-01 nominal peak engineer:review-1)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Only one --resolve option is allowed." "duplicate resolve option")
cp_req_run(out err res check requirements "${missing_file}" --resolve PWR-01 nominal continuous --measure)
cp_req_expect_error("${res}" "${out}" "2" "usage" "Missing --resolve arguments." "missing resolve arguments")

# File errors and the exact 131072 byte read boundary.
cp_req_run(out err res check requirements "${missing_file}")
cp_req_expect_error("${res}" "${out}" "2" "missing_file" "The requirements file is missing." "missing file")
cp_req_run(out err res check requirements "${base}")
cp_req_expect_error("${res}" "${out}" "2" "unreadable_file" "The requirements file could not be read." "directory as file")
cp_req_run(out err res check requirements "${base}/boundary-131072.json")
cp_req_expect_checked("${res}" "${out}" "file size boundary")
cp_json_assert_eq("${out}" "ambiguous_load_mode" "file size boundary reason" requirements 0 reason)
cp_req_run(out err res check requirements "${base}/boundary-131073.json")
cp_req_expect_error("${res}" "${out}" "2" "limit_exceeded" "The requirements file exceeds 131072 bytes." "file size limit")

# Malformed input and path limits fail with a stable error report.
cp_req_run(out err res check requirements "${base}/malformed.json")
cp_req_expect_error("${res}" "${out}" "2" "syntax" "Requirements input rejected: syntax." "malformed requirements json")
string(REPEAT "a" 1024 overlong_path)
cp_req_run(out err res check requirements "${overlong_path}")
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid requirements file path." "path over CP_PATH_CAP")
cp_req_run(out err res check requirements "bad\"path.json")
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid requirements file path." "path with double quote")

# Maximum source length resolves; one byte over is an option error.
string(REPEAT "S" 63 max_source)
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" --resolve PWR-01 nominal continuous "${max_source}")
cp_req_expect_checked("${res}" "${out}" "resolve max source")
cp_json_assert_eq("${out}" "${max_source}" "resolve max source trace" resolutions 0 resolution_source)
string(REPEAT "S" 64 overlong_source)
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" --resolve PWR-01 nominal continuous "${overlong_source}")
cp_req_expect_error("${res}" "${out}" "2" "usage" "Invalid --resolve source." "resolve source too long")

# Resolution refuses a new default mode condition bound to two source clauses.
cp_req_run(out err res check requirements "${base}/ambiguous-source.json")
cp_req_expect_checked("${res}" "${out}" "ambiguous source check")
cp_json_assert_eq("${out}" "1" "ambiguous source question count" counts questions)
cp_json_assert_eq("${out}" "ambiguous_load_mode" "ambiguous source reason" requirements 0 reason)
cp_req_run(out err res check requirements "${base}/ambiguous-source.json" --resolve PWR-01 nominal continuous engineer:review-1)
cp_req_expect_error("${res}" "${out}" "2" "ambiguous_source" "The load-mode resolution was rejected: ambiguous_source." "ambiguous source resolution")

# Evidence binding errors and limits are reported through the operation.
cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" --measure NOPE nominal 5 V)
cp_req_expect_error("${res}" "${out}" "2" "unknown_requirement" "The measured evidence was rejected: unknown_requirement." "unknown evidence id")
set(many_args "")
foreach(index RANGE 1 9)
  list(APPEND many_args --measure PWR-01 nominal 5 V)
endforeach()
cp_req_run(out err res check requirements "${fixture_dir}/requirements-resolved.json" ${many_args})
cp_req_expect_error("${res}" "${out}" "2" "limit_exceeded" "The measured evidence was rejected: limit_exceeded." "per requirement evidence limit")
set(budget_args "")
foreach(index RANGE 1 257)
  list(APPEND budget_args --measure PWR-01 nominal 5 V)
endforeach()
cp_req_run(out err res check requirements "${missing_file}" ${budget_args})
cp_req_expect_error("${res}" "${out}" "2" "limit_exceeded" "Too many --measure options." "measure option budget before read")

# A report's single diagnostic names the requirement, its index and the issue.
# "class" separates missing information from invalid input. An optional last
# argument is the expected detail.
function(cp_req_expect_diagnostic document measure category reason issue id index class label)
  file(WRITE "${base}/reject.json" "${document}")
  cp_req_run(out err res check requirements "${base}/reject.json" ${measure})
  cp_assert_eq("${res}" "2" "${label}: exit code")
  cp_assert_eq("${err}" "" "${label}: stderr")
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_json_assert_off("${out}" "${label}: complete" complete)
  cp_json_assert_off("${out}" "${label}: truncated" truncated)
  cp_json_assert_eq("${out}" "${category}" "${label}: category" error category)
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_eq("${out}" "1" "${label}: validation issue count" counts validation_issues)
  cp_json_assert_eq("${out}" "0" "${label}: requirement count" counts requirements)
  foreach(member requirements questions resolutions)
    cp_json_length("${out}" length ${member})
    cp_assert_eq("${length}" "0" "${label}: ${member} empty")
  endforeach()
  cp_json_length("${out}" length validation)
  cp_assert_eq("${length}" "1" "${label}: one diagnostic")
  cp_json_assert_eq("${out}" "${issue}" "${label}: issue" validation 0 issue)
  cp_json_assert_eq("${out}" "${id}" "${label}: requirement ID" validation 0 requirement_id)
  cp_json_assert_eq("${out}" "${index}" "${label}: index" validation 0 index)
  cp_json_assert_eq("${out}" "${class}" "${label}: class" validation 0 class)
  if(ARGC GREATER 9)
    cp_json_assert_eq("${out}" "${ARGV9}" "${label}: detail" validation 0 detail)
  endif()
endfunction()

# Evidence for an operating case that the requirement does not declare is
# rejected. It must not vanish beside a passing nominal case.
set(resolve_nominal --resolve PWR-01 nominal continuous engineer:review-1)
set(measure_nominal --measure PWR-01 nominal 5 V)
foreach(point worst_case transient)
  foreach(value 5 9)
    set(measure_other --measure PWR-01 ${point} ${value} V)
    foreach(variant alone before after)
      if(variant STREQUAL "alone")
        set(arguments ${measure_other})
      elseif(variant STREQUAL "before")
        set(arguments ${measure_other} ${measure_nominal})
      else()
        set(arguments ${measure_nominal} ${measure_other})
      endif()
      foreach(resolve "" "${resolve_nominal}")
        cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" ${resolve} ${arguments})
        cp_req_expect_error("${res}" "${out}" "2" "unknown_case" "The measured evidence was rejected: unknown_case." "undeclared ${point} ${value} V ${variant}")
      endforeach()
    endforeach()
  endforeach()
endforeach()
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" ${resolve_nominal} ${measure_nominal})
cp_req_expect_checked("${res}" "${out}" "declared nominal evidence")
cp_json_assert_eq("${out}" "pass" "declared nominal evidence state" requirements 0 state)

# Append a second requirement to the resolved fixture, so a correct index is 1.
file(READ "${fixture_dir}/requirements-resolved.json" resolved_raw)
string(JSON first_requirement GET "${resolved_raw}" requirements 0)
string(JSON second_requirement SET "${first_requirement}" id "\"SEC-02\"")
# Omit each required member. The fixture has quantity objects in "limits" and
# an enclosing unit in each quantity condition.
foreach(row
    "id|missing_id|id"
    "sources|missing_source|sources"
    "sources 0 reference|missing_source_reference|source.reference"
    "subject|missing_subject|subject"
    "measurement|missing_measurement|measurement"
    "limits|missing_limit|limits"
    "limits min value|missing_value|limits.min.value"
    "limits min unit|missing_unit|limits.min.unit"
    "limits max value|missing_value|limits.max.value"
    "limits max unit|missing_unit|limits.max.unit"
    "operating_points|missing_case|cases"
    "operating_points 0 point|missing_operating_point|case.point"
    "operating_points 0 conditions|missing_condition|conditions"
    "operating_points 0 conditions 0 name|missing_condition_name|condition.name"
    "operating_points 0 conditions 0 min|missing_bound|condition.min"
    "operating_points 0 conditions 0 max|missing_bound|condition.max"
    "operating_points 0 conditions 0 unit|missing_unit|condition.unit"
    "operating_points 0 conditions 3 kind|missing_condition_kind|condition.kind"
    "operating_points 0 conditions 3 mode|missing_load_mode|condition.mode"
    "verification|missing_verification|verifications"
    "verification 0 name|missing_verification_name|verification.name"
    "verification 0 kind|missing_verification_kind|verification.kind"
    "verification 0 required_at|missing_approval_stage|verification.stages"
    "mandatory|missing_mandatory|mandatory")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 member)
  list(GET row 1 issue)
  list(GET row 2 detail)
  set(id "SEC-02")
  if(member STREQUAL "id")
    set(id "")
  endif()
  string(REPLACE " " ";" path "${member}")
  string(JSON partial REMOVE "${second_requirement}" ${path})
  string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
  cp_req_expect_diagnostic("${document}" "${measure_nominal}" missing_information missing_information ${issue} "${id}" 1 missing "omitted ${member}" "${detail}")
endforeach()
string(JSON partial SET "${second_requirement}" limits "{\"min\":1,\"max\":2}")
string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
cp_req_expect_diagnostic("${document}" "" missing_information missing_information missing_unit SEC-02 1 missing "scalar limits without unit" limits.unit)

# Omit each required member of the document and of a stored trace.
foreach(member schema requirements)
  string(JSON document REMOVE "${resolved_raw}" ${member})
  cp_req_expect_diagnostic("${document}" "" missing_information missing_information missing_${member} "" 0 missing "omitted ${member}" document.${member})
endforeach()
foreach(row
    "requirement_id|missing_id" "source_reference|missing_source_reference"
    "source_excerpt|missing_source_excerpt" "subject|missing_subject"
    "point|missing_operating_point" "condition_name|missing_condition_name"
    "min|missing_bound" "max|missing_bound"
    "resolved_mode|missing_load_mode"
    "resolution_source|missing_resolution_source")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 member)
  list(GET row 1 issue)
  set(id "PWR-01")
  if(member STREQUAL "requirement_id")
    set(id "")
  endif()
  string(JSON document REMOVE "${resolved_raw}" resolutions 0 ${member})
  cp_req_expect_diagnostic("${document}" "" missing_information missing_information ${issue} "${id}" 0 missing "omitted trace ${member}" resolution.${member})
endforeach()

# A wrong value stays invalid input. Optional members can be omitted.
foreach(row
    "limits min unit|\"furlong\"" "operating_points 0 point|\"peak\""
    "operating_points 0 conditions 3 mode|\"magic\""
    "verification 0 kind|7" "sources 0 reference|null")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 member)
  list(GET row 1 value)
  string(REPLACE " " ";" path "${member}")
  string(JSON partial SET "${second_requirement}" ${path} "${value}")
  string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
  file(WRITE "${base}/reject.json" "${document}")
  cp_req_run(out err res check requirements "${base}/reject.json")
  cp_req_expect_error("${res}" "${out}" "2" "invalid_value" "Requirements input rejected: invalid_value." "wrong ${member}")
endforeach()
foreach(member "sources 0 excerpt" "limits min" "limits max")
  string(REPLACE " " ";" path "${member}")
  string(JSON partial REMOVE "${second_requirement}" ${path})
  string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
  file(WRITE "${base}/reject.json" "${document}")
  cp_req_run(out err res check requirements "${base}/reject.json")
  cp_req_expect_checked("${res}" "${out}" "optional ${member}")
endforeach()
string(JSON document SET "${resolved_raw}" requirements 1 "${first_requirement}")
cp_req_expect_diagnostic("${document}" "${measure_nominal}" invalid_input invalid_requirement duplicate_id PWR-01 1 invalid "duplicate ID")
string(JSON partial SET "${second_requirement}" limits "{\"min\":1,\"max\":2,\"unit\":\"A\"}")
string(JSON partial REMOVE "${partial}" limits max)
string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
cp_req_expect_diagnostic("${document}" "" invalid_input invalid_requirement incompatible_unit SEC-02 1 invalid "incompatible unit")
string(JSON partial SET "${second_requirement}" limits "{\"min\":5.5,\"max\":5.25,\"unit\":\"V\"}")
string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
cp_req_expect_diagnostic("${document}" "" invalid_input invalid_requirement contradictory_range SEC-02 1 invalid "contradictory range")
string(JSON partial SET "${second_requirement}" measurement "\"resistance\"")
string(JSON partial SET "${partial}" limits "{\"max\":10,\"unit\":\"Mohm\"}")
string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
cp_req_expect_diagnostic("${document}" "" invalid_input invalid_requirement value_overflow SEC-02 1 invalid "10 Mohm limit")
string(JSON partial SET "${partial}" limits "{\"max\":9223,\"unit\":\"kohm\"}")
string(JSON document SET "${resolved_raw}" requirements 1 "${partial}")
file(WRITE "${base}/reject.json" "${document}")
cp_req_run(out err res check requirements "${base}/reject.json")
cp_req_expect_checked("${res}" "${out}" "maximum resistance limit")
cp_json_assert_eq("${out}" "2" "maximum resistance requirement count" counts requirements)

# More than 32 ambiguous cases is a stated limit, not invalid input.
string(JSON ambiguous_requirement GET "${ambiguous_raw}" requirements 0)
string(JSON ambiguous_case GET "${ambiguous_requirement}" operating_points 0)
string(JSON transient_case SET "${ambiguous_case}" point "\"transient\"")
string(JSON ambiguous_requirement SET "${ambiguous_requirement}" operating_points 1 "${transient_case}")
foreach(count 16 17)
  set(items "")
  foreach(number RANGE 1 ${count})
    string(JSON item SET "${ambiguous_requirement}" id "\"AMB-${number}\"")
    string(APPEND items "${item},")
  endforeach()
  string(REGEX REPLACE ",$" "" items "${items}")
  string(JSON document SET "${ambiguous_raw}" requirements "[${items}]")
  file(WRITE "${base}/reject.json" "${document}")
  cp_req_run(out${count} err res${count} check requirements "${base}/reject.json")
endforeach()
cp_req_expect_checked("${res16}" "${out16}" "32 ambiguous cases")
cp_json_assert_eq("${out16}" "32" "32 ambiguous cases diagnostics" counts validation_issues)
cp_assert_eq("${res17}" "2" "34 ambiguous cases exit")
cp_json_assert_off("${out17}" "34 ambiguous cases ok" ok)
cp_json_assert_on("${out17}" "34 ambiguous cases truncated" truncated)
cp_json_assert_eq("${out17}" "limit_exceeded" "34 ambiguous cases category" error category)
cp_json_assert_eq("${out17}" "limit_exceeded" "34 ambiguous cases reason" error reason)
cp_json_assert_eq("${out17}" "32" "34 ambiguous cases diagnostics" counts validation_issues)
cp_json_assert_eq("${out17}" "AMB-16" "34 ambiguous cases last stored ID" validation 31 requirement_id)
cp_json_assert_eq("${out17}" "15" "34 ambiguous cases last stored index" validation 31 index)

# An item after the stored diagnostics still sets the category.
string(JSON late_invalid SET "${first_requirement}" id "\"BAD 1\"")
string(JSON late_missing REMOVE "${first_requirement}" limits)
foreach(kind invalid missing)
  string(JSON document SET "${ambiguous_raw}" requirements "[${items},${late_${kind}}]")
  file(WRITE "${base}/reject.json" "${document}")
  cp_req_run(out err res check requirements "${base}/reject.json")
  cp_assert_eq("${res}" "2" "late ${kind} item exit")
  cp_json_assert_on("${out}" "late ${kind} item truncated" truncated)
  cp_json_assert_eq("${out}" "ambiguous_load_mode" "late ${kind} item is not stored" validation 31 issue)
  if(kind STREQUAL "invalid")
    cp_json_assert_eq("${out}" "invalid_input" "late invalid item category" error category)
    cp_json_assert_eq("${out}" "invalid_requirement" "late invalid item reason" error reason)
  else()
    cp_json_assert_eq("${out}" "missing_information" "late missing item category" error category)
  endif()
endforeach()

# A stored trace must agree with the requirement that it describes.
foreach(row
    "requirement_id|\"NOPE\"|unknown_requirement|NOPE"
    "point|\"worst_case\"|conflicting_resolution|PWR-01"
    "resolved_mode|\"peak\"|conflicting_resolution|PWR-01"
    "source_reference|\"brief#output\"|conflicting_resolution|PWR-01"
    "source_excerpt|\"other\"|conflicting_resolution|PWR-01"
    "subject|\"+3V3\"|conflicting_resolution|PWR-01"
    "condition_name|\"input\"|conflicting_resolution|PWR-01"
    "max|{\"value\":3,\"unit\":\"A\"}|conflicting_resolution|PWR-01")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 member)
  list(GET row 1 value)
  list(GET row 2 issue)
  list(GET row 3 id)
  string(JSON document SET "${resolved_raw}" resolutions 0 ${member} "${value}")
  cp_req_expect_diagnostic("${document}" "" invalid_input invalid_resolution ${issue} ${id} 0 invalid "stored trace ${member}")
endforeach()
string(JSON trace GET "${resolved_raw}" resolutions 0)
string(JSON document SET "${resolved_raw}" resolutions 1 "${trace}")
cp_req_expect_diagnostic("${document}" "" invalid_input invalid_resolution duplicate_resolution PWR-01 1 invalid "duplicate stored trace")
string(JSON document SET "${ambiguous_raw}" resolutions "[${trace}]")
string(JSON document SET "${document}" resolutions 0 point "\"transient\"")
cp_req_expect_diagnostic("${document}" "" invalid_input invalid_resolution unknown_case PWR-01 0 invalid "stored trace for an undeclared case")

# Convert a reported resolution to a document trace, as docs/requirements.md
# describes: "2 A" becomes {"value":2,"unit":"A"} and a null bound is removed.
function(cp_req_trace_to_input out_var trace)
  foreach(bound min max)
    string(JSON type TYPE "${trace}" ${bound})
    if(type STREQUAL "NULL")
      string(JSON trace REMOVE "${trace}" ${bound})
      continue()
    endif()
    string(JSON text GET "${trace}" ${bound})
    if(NOT text MATCHES "^(-?[0-9.]+) ([A-Za-z]+)$")
      message(FATAL_ERROR "round trip bound is not a quantity: ${text}")
    endif()
    string(JSON trace SET "${trace}" ${bound} "{\"value\":${CMAKE_MATCH_1},\"unit\":\"${CMAKE_MATCH_2}\"}")
  endforeach()
  set(${out_var} "${trace}" PARENT_SCOPE)
endfunction()

# Store a reported resolution back. The trace loads, the question stays open
# until the case has a load mode, and --resolve cannot contradict the trace.
cp_req_run(out err res check requirements "${fixture_dir}/requirements-ambiguous.json" ${resolve_nominal})
cp_req_expect_checked("${res}" "${out}" "round trip source")
string(JSON reported GET "${out}" resolutions 0)
string(JSON document SET "${ambiguous_raw}" resolutions "[${reported}]")
file(WRITE "${base}/round-trip.json" "${document}")
cp_req_run(out err res check requirements "${base}/round-trip.json")
cp_req_expect_error("${res}" "${out}" "2" "invalid_value" "Requirements input rejected: invalid_value." "reported bounds need the documented conversion")
cp_req_trace_to_input(reported "${reported}")
string(JSON document SET "${ambiguous_raw}" resolutions "[${reported}]")
file(WRITE "${base}/round-trip.json" "${document}")
cp_req_run(out err res check requirements "${base}/round-trip.json")
cp_req_expect_checked("${res}" "${out}" "round trip stored trace")
cp_json_assert_eq("${out}" "1" "round trip trace count" counts resolutions)
cp_json_assert_eq("${out}" "1" "round trip question stays open" counts questions)
cp_req_run(out err res check requirements "${base}/round-trip.json" ${resolve_nominal} ${measure_nominal})
cp_req_expect_checked("${res}" "${out}" "round trip repeated resolution")
cp_json_assert_eq("${out}" "1" "round trip repeated trace count" counts resolutions)
cp_json_assert_eq("${out}" "pass" "round trip repeated state" requirements 0 state)
foreach(arguments "peak;engineer:review-1" "continuous;engineer:other")
  cp_req_run(out err res check requirements "${base}/round-trip.json" --resolve PWR-01 nominal ${arguments})
  cp_req_expect_error("${res}" "${out}" "2" "conflicting_resolution" "The load-mode resolution was rejected: conflicting_resolution." "resolution against a stored trace")
endforeach()
string(JSON document SET "${document}" requirements 0 operating_points 0 conditions 3 "{\"name\":\"load_mode\",\"kind\":\"load_mode\",\"mode\":\"continuous\"}")
file(WRITE "${base}/round-trip.json" "${document}")
cp_req_run(out err res check requirements "${base}/round-trip.json" ${measure_nominal})
cp_req_expect_checked("${res}" "${out}" "round trip resolved document")
cp_json_assert_eq("${out}" "0" "round trip resolved questions" counts questions)
cp_json_assert_eq("${out}" "pass" "round trip resolved state" requirements 0 state)

# The same conversion works for a case without a load current and for a
# fractional bound.
foreach(conditions
    "{\"name\":\"mode\",\"kind\":\"load_mode\",\"mode\":\"unspecified\"}"
    "{\"name\":\"load\",\"min\":-0.5,\"max\":2.5,\"unit\":\"mA\"}")
  string(JSON document SET "${ambiguous_raw}" requirements 0 operating_points 0 conditions "[${conditions}]")
  file(WRITE "${base}/round-trip.json" "${document}")
  cp_req_run(out err res check requirements "${base}/round-trip.json" ${resolve_nominal})
  cp_req_expect_checked("${res}" "${out}" "round trip variant source")
  string(JSON expected GET "${out}" resolutions 0)
  cp_req_trace_to_input(reported "${expected}")
  string(JSON document SET "${document}" resolutions "[${reported}]")
  file(WRITE "${base}/round-trip.json" "${document}")
  cp_req_run(out err res check requirements "${base}/round-trip.json")
  cp_req_expect_checked("${res}" "${out}" "round trip variant")
  string(JSON stored GET "${out}" resolutions 0)
  cp_assert_eq("${stored}" "${expected}" "round trip variant gives the same trace")
endforeach()
file(REMOVE "${base}/reject.json" "${base}/round-trip.json")

# No source file or working directory change was left by any command.
cp_snapshot("${fixture_dir}" fixture_after)
cp_snapshot("${base}" base_after)
cp_assert_unchanged("${fixture_before}" "${fixture_after}" "requirements fixture preservation")
cp_assert_unchanged("${base_before}" "${base_after}" "requirements side effect check")

message(STATUS "PASS requirements cli")
