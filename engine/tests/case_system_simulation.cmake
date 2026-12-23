# Ticket #21 without OpenModelica: the stub acts as omc and as the compiled
# model, and it gives the recorded values of OpenModelica.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/system-simulation")
set(omc "${OMC_STUB_EXE}")
set(timeout "")
include("${SCRIPTS}/system_helpers.cmake" NO_POLICY_SCOPE)
file(WRITE "${base}/not-a-program.txt" "text\n")

# Complete evidence. Two runs give the same bytes.
simulate("pass" 0 "${base}/in/scenario-pass.json" --output evidence)
cp_json_assert_eq("${out}" "pass" "pass" verdict)
cp_json_assert_on("${out}" "pass" complete)
cp_json_assert_on("${out}" "pass" ok)
cp_json_assert_eq("${out}" "not_verified" "pass" review)
cp_json_assert_eq("${out}" "openmodelica" "pass" solver name)
cp_json_assert_match("${out}" "^v1[.]28[.]0" "pass: version" solver version)
cp_json_assert_eq("${out}" "evidence" "pass" output)
count_state(passed pass)
cp_assert_eq("${passed}" "12" "pass: runs")
check_evidence("pass" "${base}/out/evidence")
set(input 0)
foreach(pair IN ITEMS "scenario=scenario-pass.json" "circuit=rails.circuit.json"
    "requirements=requirements-modelled.json" "model=RailSequence.mo")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 role)
  list(GET pair 1 name)
  hash_file(hash "${base}/in/${name}")
  cp_json_assert_eq("${out}" "${role}" "input ${role}" inputs ${input} role)
  cp_json_assert_eq("${out}" "${name}" "input ${role}" inputs ${input} name)
  cp_json_assert_eq("${out}" "${hash}" "input ${role}" inputs ${input} hash)
  math(EXPR input "${input} + 1")
endforeach()
hash_file(hash "${base}/out/evidence/run-1.csv")
cp_json_assert_eq("${out}" "${hash}" "hash of a series"
  tests 0 runs 0 files 0 hash)
cp_json_assert_eq("${out}" "series" "role of a series"
  tests 0 runs 0 files 0 role)
check_measured("value by hand" 1 "4.95 V")
file(RENAME "${base}/out/evidence" "${base}/again/evidence")
simulate("again" 0 "${base}/in/scenario-pass.json" --output evidence)
cp_snapshot("${base}/out/evidence" first)
cp_snapshot("${base}/again/evidence" second)
cp_assert_eq("${first}" "${second}" "the same bytes")

# An existing path is never replaced. It is refused before the search for omc.
set(omc "${base}/missing")
foreach(name IN ITEMS evidence "${base}/again/evidence" "${base}/in")
  simulate("existing output" 2 "${base}/in/scenario-pass.json" --output "${name}")
  cp_json_assert_eq("${out}" "destination_exists" "existing" error reason)
endforeach()
cp_snapshot("${base}/out/evidence" second)
cp_assert_unchanged("${first}" "${second}" "existing output")
file(REMOVE_RECURSE "${base}/out/evidence" "${base}/again/evidence")
refused("no parent" 2 invalid_destination "${base}/in/scenario-pass.json"
  --output no-directory/evidence)

# A setting of the machine.
set(omc "${base}/not-a-program.txt")
refused("not a program" 5 omc_version "${base}/in/scenario-pass.json"
  --output evidence)
set(omc "${base}/missing")
refused("wrong path" 7 invalid_simulator "${base}/in/scenario-pass.json"
  --output evidence)
set(omc "")
set(more_environment "PATH=${base}/empty")
refused("no omc" 7 missing_simulator "${base}/in/scenario-pass.json"
  --output evidence)
set(more_environment "")
set(omc "${OMC_STUB_EXE}")
set(timeout "fast")
refused("time limit" 7 invalid_timeout "${base}/in/scenario-pass.json"
  --output evidence)
set(timeout "")

# An output next to the inputs is permitted. A behaviour without a model is
# never a pass.
cp_run("${base}/in" out err result "${CMAKE_COMMAND}" -E env
  "COPPERLINE_OMC=${omc}" "COPPERLINE_OMC_RECORDED=${fixture}/recorded"
  "COPPERLINE_OMC_STUB=" "COPPERLINE_SIM_TIMEOUT_MS=" "TMPDIR=${base}/tmp"
  "${CLI}" simulate system scenario-partial.json --output evidence)
cp_assert_eq("${result}" "3" "partial: exit (${err}) ${out}")
check_evidence("partial" "${base}/in/evidence")
file(REMOVE_RECURSE "${base}/in/evidence")
cp_json_assert_eq("${out}" "incomplete" "partial" verdict)
cp_json_assert_off("${out}" "partial" complete)
cp_json_assert_on("${out}" "partial" ok)
cp_json_assert_eq("${out}" "PROT-01" "partial" tests 4 requirement)
cp_json_assert_eq("${out}" "not_checked" "partial" tests 4 state)
cp_json_assert_eq("${out}" "unsupported" "partial" tests 4 runs 0 reason)
cp_json_assert_eq("${out}" "Current limit and short circuit of U1" "partial"
  tests 4 runs 0 detail)
count_state(passed pass)
cp_assert_eq("${passed}" "12" "partial: runs")

# Without the statement in not_modelled, the coverage is missing.
edit(scenario-partial.json
  "{\"behaviour\": \"Current limit and short circuit of U1\", \"requirement\": \"PROT-01\"}" "")
simulate("missing coverage" 3 "${base}/in/scenario-partial.json"
  --output evidence)
cp_json_assert_eq("${out}" "missing_coverage" "missing" tests 4 runs 0 reason)
file(REMOVE_RECURSE "${base}/out/evidence")
fresh()

# An open load mode has no result, and its run does not start.
edit(requirements-modelled.json "\"mode\": \"peak\"" "\"mode\": \"unspecified\"")
refused("open load mode: review" 2 review_stale
  "${base}/in/scenario-pass.json" --output evidence)
approve(scenario-pass.json requirements requirements-modelled.json)
simulate("open load mode" 3 "${base}/in/scenario-pass.json" --output evidence)
cp_json_assert_eq("${out}" "incomplete" "open load mode" verdict)
check_run("open load mode" 6 not_checked ambiguous_load_mode)
check_run("open load mode" 7 pass "")
cp_assert_absent("${base}/out/evidence/run-6.csv" "open load mode")
check_evidence("open load mode" "${base}/out/evidence")
file(REMOVE_RECURSE "${base}/out/evidence")
fresh()

# The known fault: the second rail starts too early.
simulate("fail" 3 "${base}/in/scenario-fail.json" --output evidence)
check_evidence("fail" "${base}/out/evidence")
cp_json_assert_eq("${out}" "fail" "fail" verdict)
cp_json_assert_on("${out}" "fail: each run has a result" complete)
cp_json_assert_eq("${out}" "SEQ-01" "fail" tests 3 requirement)
cp_json_assert_eq("${out}" "fail" "fail" tests 3 state)
cp_json_assert_eq("${out}" "below_min" "fail" tests 3 runs 0 reason)
cp_json_assert_match("${out}" "^-" "fail: margin" tests 3 runs 0 margin value)
cp_json_assert_eq("${out}" "pass" "fail: other test" tests 0 state)
file(REMOVE_RECURSE "${base}/out/evidence")

# One run without a result, and each other run with its result. Columns: the
# mode, the exit status, the reason, and the role of a stored series.
foreach(item IN ITEMS
    "run-hang|6|timeout|-" "run-crash|5|tool_failure|-"
    "run-flood|5|output_limit|-" "assertion|3|not_converged|-"
    "not-converged|3|not_converged|-" "nan|3|invalid_value|series"
    "truncated|3|invalid_value|series" "early-stop|3|invalid_value|series"
    "missing-column|3|invalid_value|series" "no-series|5|tool_failure|-"
    "big-series|5|output_limit|-" "ignored-parameter|5|tool_failure|-"
    "terminate|5|tool_failure|-" "no-end|5|tool_failure|-")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 status)
  list(GET item 2 reason)
  list(GET item 3 role)
  set(mode "${name}@3")
  set(timeout "")
  if(name STREQUAL "run-hang")
    set(timeout "3000")
  endif()
  simulate("${name}" "${status}" "${base}/in/scenario-pass.json"
    --output evidence)
  cp_json_assert_eq("${out}" "incomplete" "${name}" verdict)
  cp_json_assert_on("${out}" "${name}: ok" ok)
  cp_json_assert_off("${out}" "${name}: complete" complete)
  check_run("${name}" 3 not_checked "${reason}")
  check_run("${name}" 2 pass "")
  check_run("${name}" 4 pass "")
  count_state(passed pass)
  cp_assert_eq("${passed}" "11" "${name}: runs with a result")
  find_run(t r 3)
  string(JSON files LENGTH "${out}" tests ${t} runs ${r} files)
  if(role STREQUAL "series")
    cp_json_assert_eq("${out}" "series" "${name}" tests ${t} runs ${r}
      files 0 role)
  else()
    cp_assert_eq("${files}" "0" "${name}: a series without a result")
  endif()
  check_evidence("${name}" "${base}/out/evidence")
  file(REMOVE_RECURSE "${base}/out/evidence")
endforeach()

# A proven violation decides also when another run has no result.
set(mode "run-crash@1")
set(timeout "")
simulate("fail and crash" 3 "${base}/in/scenario-fail.json" --output evidence)
cp_json_assert_eq("${out}" "fail" "fail and crash" verdict)
cp_json_assert_off("${out}" "fail and crash" complete)
check_run("fail and crash" 1 not_checked tool_failure)
file(REMOVE_RECURSE "${base}/out/evidence")

# The compile. The evidence has what the compiler said.
foreach(item IN ITEMS "compile-error|5|compile_error" "no-compiler|5|tool_failure"
    "no-output|5|tool_failure" "compile-hang|6|timeout"
    "compile-crash|5|tool_failure" "compile-flood|5|output_limit")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 mode)
  list(GET item 1 status)
  list(GET item 2 reason)
  set(timeout "")
  if(mode STREQUAL "compile-hang")
    set(timeout "1000")
  endif()
  simulate("${mode}" "${status}" "${base}/in/scenario-partial.json"
    --output evidence)
  cp_json_assert_eq("${out}" "incomplete" "${mode}" verdict)
  check_run("${mode}" 1 not_checked "${reason}")
  check_run("${mode}" 12 not_checked "${reason}")
  check_run("${mode}" 13 not_checked unsupported)
  if(mode STREQUAL "compile-error")
    cp_json_assert_match("${out}" "Error: Variable" "${mode}" messages)
  endif()
  check_evidence("${mode}" "${base}/out/evidence")
  file(REMOVE_RECURSE "${base}/out/evidence")
endforeach()

# The compiled model does not agree with the scenario, or omc has no version.
set(timeout "")
foreach(item IN ITEMS "missing-variable|2|unknown_variable"
    "wrong-unit|2|incompatible_unit" "fixed-parameter|2|unsupported_variable"
    "no-version|5|omc_version" "version-hang|6|omc_timeout")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 mode)
  list(GET item 1 status)
  list(GET item 2 reason)
  if(mode STREQUAL "version-hang")
    set(timeout "1000")
  endif()
  refused("${mode}" "${status}" "${reason}" "${base}/in/scenario-pass.json"
    --output evidence)
endforeach()
set(mode "")
set(timeout "")

# The output appears during the simulation. It is not replaced.
file(WRITE "${base}/appear.cmake" "
foreach(i RANGE 600)
  file(GLOB stage \"${base}/out/copperline-simulation-*\")
  if(stage)
    file(WRITE \"${base}/out/evidence/mine.txt\" \"mine\\n\")
    return()
  endif()
  execute_process(COMMAND \"${CMAKE_COMMAND}\" -E sleep 0.02)
endforeach()
")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${base}/appear.cmake"
  COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp" "TMP=${base}/tmp"
    "TEMP=${base}/tmp" "COPPERLINE_OMC=${omc}"
    "COPPERLINE_OMC_RECORDED=${fixture}/recorded"
    "COPPERLINE_OMC_STUB=run-hang@1" "COPPERLINE_SIM_TIMEOUT_MS=5000"
    "${CLI}" simulate system "${base}/in/scenario-pass.json" --output evidence
  WORKING_DIRECTORY "${base}/out" RESULTS_VARIABLE results OUTPUT_VARIABLE out
  TIMEOUT 60)
list(GET results 1 result)
cp_assert_eq("${result}" "1" "late output: exit ${out}")
cp_json_assert_eq("${out}" "publish_failed" "late output" error reason)
cp_json_assert_type("${out}" "NULL" "late output" output)
if(out MATCHES "run-[0-9]+[.]csv")
  cp_fail("late output: the report names a file that does not exist")
endif()
file(GLOB left RELATIVE "${base}/out" "${base}/out/*" "${base}/out/evidence/*")
cp_assert_eq("${left}" "evidence;evidence/mine.txt" "late output: files")
file(REMOVE_RECURSE "${base}/out/evidence")

# A file that cannot be closed gives no evidence.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  set(program "${FAULT_CLI}")
  foreach(step IN ITEMS destination:report.json:1 destination:run-1.csv:1
      destination:run-12.csv:1 destination:model.mo:1)
    set(more_environment "COPPERLINE_TEST_FAIL_CLOSE=${step}")
    simulate("${step}" 1 "${base}/in/scenario-pass.json" --output evidence)
    cp_json_assert_off("${out}" "${step}" ok)
    cp_json_assert_type("${out}" "NULL" "${step}: output" output)
    cp_assert_absent("${base}/out/evidence" "${step}")
  endforeach()
  set(more_environment "COPPERLINE_TEST_FAIL_CLOSE=source:RailSequence.mo:1")
  refused("close of the model" 1 close_failed "${base}/in/scenario-pass.json"
    --output evidence)
  set(more_environment "")
  set(program "${CLI}")
endif()

# A stopped command leaves no evidence with the final name. Its private
# directories can stay.
find_program(terminate timeout NO_CACHE)
if(UNIX AND terminate)
  cp_run("${base}/out" out err result "${terminate}" -s TERM 2
    "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp" "COPPERLINE_OMC=${omc}"
    "COPPERLINE_OMC_RECORDED=${fixture}/recorded"
    "COPPERLINE_OMC_STUB=run-hang@2" "COPPERLINE_SIM_TIMEOUT_MS=20000"
    "${CLI}" simulate system "${base}/in/scenario-pass.json" --output evidence)
  cp_assert_eq("${result}" "124" "stopped command")
  cp_assert_eq("${out}" "" "stopped command: report")
  cp_assert_absent("${base}/out/evidence" "stopped command")
  cp_make_empty("${base}/out")
  cp_make_empty("${base}/tmp")
endif()

include("${SCRIPTS}/system_refusals.cmake" NO_POLICY_SCOPE)
message(STATUS "PASS installed_system_simulation")
