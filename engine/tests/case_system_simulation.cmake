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
check_tests("pass" scenario-pass.json)
file(READ "${base}/in/scenario-pass.json" scenario_text)
cp_json_assert_eq("${out}" "pass" "pass" verdict)
cp_json_assert_on("${out}" "pass" complete)
cp_json_assert_on("${out}" "pass" ok)
string(JSON scenario_name GET "${scenario_text}" name)
cp_assert_match("${out}" "\"The name of the scenario is ${scenario_name}[.]\""
  "name of the scenario")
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
# The evidence has the exact bytes that the model wrote. Record 0 is the run with
# 24 V and 1 A.
cp_assert_file_equal("${base}/out/evidence/run-1.csv"
  "${fixture}/recorded/run-0.csv" "series of run 1")
cp_json_assert_eq("${out}" "1" "revision of the model" inputs 3 revision)
check_solver("pass")
cp_json_assert_eq("${out}" "series" "role of a series"
  tests 0 runs 0 files 0 role)
check_measured("value by hand" 1 "4.95 V")
cp_json_assert_eq("${out}" "range of rail_5v from 5 ms to 14 ms"
  "what was measured" tests 0 measured_as)
cp_json_assert_eq("${out}" "delay from rail_5v rises_to 4.5 V to rail_3v3 rises_to 3 V"
  "what was measured" tests 3 measured_as)
cp_json_assert_eq("${out}" "Samples in the window: 91." "samples"
  tests 0 runs 0 detail)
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
# Without the variable, the program comes from PATH.
file(MAKE_DIRECTORY "${base}/programs")
file(COPY_FILE "${OMC_STUB_EXE}" "${base}/programs/omc${EXE_SUFFIX}")
set(more_environment "PATH=${base}/programs")
simulate("omc in PATH" 0 "${base}/in/scenario-pass.json" --output evidence)
cp_json_assert_eq("${out}" "pass" "omc in PATH" verdict)
set(omc "${base}/programs/omc${EXE_SUFFIX}")
check_solver("omc in PATH")
file(REMOVE_RECURSE "${base}/out/evidence")
set(more_environment "")
set(omc "${OMC_STUB_EXE}")

# This command does not use KiCad, but it must not write into the libraries of an
# installed one (#140): not the private directory of OpenModelica, and not the
# output.
cp_old_kicads("${base}")
set(old "${base}/old-kicad-9")
set(share "${old}/share/kicad")
set(host_path "$ENV{PATH}")
cp_snapshot("${old}" old_before)
set(ENV{PATH} "${old}/bin")
foreach(folder IN ITEMS "" /symbols /template)
  set(place "${share}${folder}")
  set(more_environment "TMPDIR=${place}" "TMP=${place}" "TEMP=${place}")
  refused("private directory in ${place}" 2 invalid_destination
    "${base}/in/scenario-pass.json" --output evidence)
  cp_json_assert_match("${out}" "^Set TMPDIR, TMP and TEMP " "private directory"
    error recovery)
  set(more_environment "")
  refused("output in ${place}" 2 invalid_destination
    "${base}/in/scenario-pass.json" --output "${place}/evidence")
endforeach()
# KICAD_CLI names an installation too. A value that is not valid stops nothing.
set(ENV{PATH} "${base}/empty")
set(more_environment "KICAD_CLI=${old}/bin/kicad-cli${EXE_SUFFIX}")
refused("installation of KICAD_CLI" 2 invalid_destination
  "${base}/in/scenario-pass.json" --output "${share}/evidence")
set(more_environment "KICAD_CLI=relative" "KICAD_SHARE=relative"
  "COPPERLINE_KICAD_TIMEOUT_MS=none")
simulate("settings of KiCad" 0 "${base}/in/scenario-pass.json" --output evidence)
file(REMOVE_RECURSE "${base}/out/evidence")
# The start of the search finds this installation, and that is sufficient.
cp_unread_searches("${base}" "${old}/bin")
set(more_environment "")
foreach(name IN ITEMS entry_1 installation_first)
  set(ENV{PATH} "${UNREAD_${name}}")
  refused("search ${name}" 2 invalid_destination "${base}/in/scenario-pass.json"
    --output "${share}/evidence")
endforeach()
cp_snapshot("${old}" old_after)
cp_assert_unchanged("${old_before}" "${old_after}" "libraries of KiCad")
# The other limit: the search does not find these libraries. A long PATH stops no
# simulation, also not here.
foreach(name IN LISTS UNREAD_NAMES)
  set(ENV{PATH} "${UNREAD_${name}}")
  simulate("search ${name}" 0 "${base}/in/scenario-pass.json" --output evidence)
  cp_json_assert_eq("${out}" "pass" "search ${name}" verdict)
  file(REMOVE_RECURSE "${base}/out/evidence")
endforeach()
set(ENV{PATH} "${UNREAD_entry_1025}")
set(more_environment "TMPDIR=${share}" "TMP=${share}" "TEMP=${share}")
simulate("libraries that are not found" 0 "${base}/in/scenario-pass.json"
  --output evidence)
file(REMOVE_RECURSE "${base}/out/evidence")
set(ENV{PATH} "${host_path}")
set(more_environment "")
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
set(uncovered "This check does not cover PROT-01. Its other methods: bench:short-circuit. Not modelled: Current limit and short circuit of U1")
string(FIND "${out}" "${uncovered}" place)
if(place EQUAL -1)
  cp_fail("partial: the note does not state the open requirement: ${out}")
endif()

# A requirement without a method for this command does not stop a pass, because
# another method verifies it. The note says that this check does not cover it.
edit(requirements.json "{\"name\": \"openmodelica:short-circuit\", \"kind\": \"simulation\", \"required_at\": [\"schematic\"]},
        " "")
refused("another method: review" 2 review_stale
  "${base}/in/scenario-partial.json" --output evidence)
approve(scenario-partial.json requirements requirements.json)
simulate("another method" 0 "${base}/in/scenario-partial.json"
  --output evidence)
cp_json_assert_eq("${out}" "pass" "another method" verdict)
string(JSON tests LENGTH "${out}" tests)
cp_assert_eq("${tests}" "4" "another method: tests")
string(FIND "${out}" "${uncovered}" place)
if(place EQUAL -1)
  cp_fail("another method: the note does not state the open requirement: ${out}")
endif()
file(REMOVE_RECURSE "${base}/out/evidence")
fresh()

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

# If no run can start, the model is not compiled: the stub would give an error.
file(READ "${base}/in/requirements-modelled.json" text)
string(REGEX REPLACE "\"mode\": \"(peak|continuous)\""
  "\"mode\": \"unspecified\"" text "${text}")
file(WRITE "${base}/in/requirements-modelled.json" "${text}")
set(mode "compile-error")
refused("no open run: review" 2 review_stale "${base}/in/scenario-pass.json"
  --output evidence)
approve(scenario-pass.json requirements requirements-modelled.json)
simulate("no open run" 3 "${base}/in/scenario-pass.json" --output evidence)
count_state(open not_checked)
cp_assert_eq("${open}" "12" "no open run: runs")
check_run("no open run" 1 not_checked ambiguous_load_mode)
cp_json_assert_type("${out}" "NULL" "no open run: compile" messages)
cp_assert_match("${out}" "\"not_compiled\",\"message\":\"No run can start"
  "no open run")
check_evidence("no open run" "${base}/out/evidence")
file(REMOVE_RECURSE "${base}/out/evidence")
set(mode "")
fresh()

# One method with two tests: a steady load, and the load step. Each test has its
# operating point, and only both together are complete.
set(nominal "\"point\": \"nominal\",
          \"conditions\": [
            {\"name\": \"load\", \"min\": 1, \"max\": 1, \"unit\": \"A\"},
            {\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"continuous\"}
          ]
        },
        {
          ")
edit(requirements-modelled.json "\"point\": \"transient\""
  "${nominal}\"point\": \"transient\"")
refused("one of two tests: review" 2 review_stale
  "${base}/in/scenario-pass.json" --output evidence)
approve(scenario-pass.json requirements requirements-modelled.json)
simulate("one of two tests" 3 "${base}/in/scenario-pass.json"
  --output evidence)
cp_json_assert_eq("${out}" "incomplete" "one of two tests" verdict)
check_run("one of two tests" 13 not_checked missing_coverage)
cp_json_assert_eq("${out}" "PWR-02" "one of two tests" tests 4 requirement)
file(REMOVE_RECURSE "${base}/out/evidence")
set(steady "{
      \"requirement\": \"PWR-02\",
      \"method\": \"openmodelica:load-step\",
      \"parameters\": [{\"name\": \"iLoad5\", \"condition\": \"load\"}],
      \"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"continuous\"},
      \"measure\": {\"kind\": \"minimum\", \"port\": \"rail_5v\", \"after\": {\"value\": 14, \"unit\": \"ms\"}}
    },
    {
      ")
edit(scenario-pass.json "{
      \"requirement\": \"PWR-02\"" "${steady}\"requirement\": \"PWR-02\"")
simulate("two tests" 0 "${base}/in/scenario-pass.json" --output evidence)
check_tests("two tests" scenario-pass.json)
cp_json_assert_on("${out}" "two tests" complete)
count_state(passed pass)
cp_assert_eq("${passed}" "13" "two tests: runs")
foreach(item IN ITEMS "1|test-2|nominal" "2|test-3|transient")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 t)
  list(GET item 1 id)
  list(GET item 2 point)
  cp_json_assert_eq("${out}" "PWR-02" "two tests" tests ${t} requirement)
  cp_json_assert_eq("${out}" "${id}" "two tests" tests ${t} id)
  cp_json_assert_eq("${out}" "${point}" "two tests" tests ${t} runs 0
    operating_point)
endforeach()
check_measured("two tests: steady load" 6 "4.95 V")
check_measured("two tests: load step" 7 "4.65 V")
check_evidence("two tests" "${base}/out/evidence")
file(REMOVE_RECURSE "${base}/out/evidence")
edit(scenario-pass.json "{\"name\": \"iLoad5\", \"condition\": \"load\"}],
      \"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"continuous\"}"
  "{\"name\": \"iLoad5\", \"condition\": \"load\"}, {\"name\": \"iStep\", \"condition\": \"load_step\"}],
      \"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"peak\"}")
refused("two tests of one point" 2 duplicate_test
  "${base}/in/scenario-pass.json" --output evidence)
fresh()

# A test without an operating point is not in the report, so its measure would
# go away without a message. It is refused, also if another test has the point.
# Columns: the reason, and the parameters of the added test. The second test
# has each condition, and a load mode that the point does not have.
foreach(item IN ITEMS
    "unbound_condition|{\"name\": \"iLoad5\", \"condition\": \"load\"}"
    "no_operating_point|{\"name\": \"iLoad5\", \"condition\": \"load\"}, {\"name\": \"iStep\", \"condition\": \"load_step\"}")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 reason)
  list(GET item 1 parameters)
  set(load_mode "")
  if(reason STREQUAL "no_operating_point")
    set(load_mode "\"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"continuous\"},")
  endif()
  edit(scenario-pass.json "{
      \"requirement\": \"PWR-02\"" "{
      \"requirement\": \"PWR-02\",
      \"method\": \"openmodelica:load-step\",
      \"parameters\": [${parameters}],
      ${load_mode}
      \"measure\": {\"kind\": \"range\", \"port\": \"rail_5v\"}
    },
    {
      \"requirement\": \"PWR-02\"")
  refused("a test without a point: ${reason}" 2 "${reason}"
    "${base}/in/scenario-pass.json" --output evidence)
  cp_json_assert_match("${out}" "PWR-02" "a test without a point" error message)
  fresh()
endforeach()

# A load mode that no point of the test states is refused. Without the mode, the
# same two tests have a result.
edit(requirements-modelled.json "\"point\": \"transient\""
  "\"point\": \"nominal\",
          \"conditions\": [{\"name\": \"input\", \"min\": 24, \"max\": 24, \"unit\": \"V\"}]
        },
        {
          \"point\": \"transient\"")
refused("ignored load mode: review" 2 review_stale
  "${base}/in/scenario-pass.json" --output evidence)
approve(scenario-pass.json requirements requirements-modelled.json)
edit(scenario-pass.json "{
      \"requirement\": \"PWR-02\"" "${steady}\"requirement\": \"PWR-02\"")
edit(scenario-pass.json
  "\"parameters\": [{\"name\": \"iLoad5\", \"condition\": \"load\"}],"
  "\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}],")
set(input_only "\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}],")
set(steady_mode "${input_only}
      \"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"continuous\"},")
refused("ignored load mode" 2 no_operating_point
  "${base}/in/scenario-pass.json" --output evidence)
edit(scenario-pass.json "${steady_mode}
      \"measure\": {\"kind\": \"minimum\""
  "${input_only}
      \"measure\": {\"kind\": \"minimum\"")
simulate("no load mode" 0 "${base}/in/scenario-pass.json" --output evidence)
check_tests("no load mode" scenario-pass.json)
file(REMOVE_RECURSE "${base}/out/evidence")
fresh()

# One sample shows no steady state, also if the requirement has only a minimum.
edit(requirements-modelled.json
  "\"min\": {\"value\": 4.75, \"unit\": \"V\"}, \"max\": {\"value\": 5.25, \"unit\": \"V\"}"
  "\"min\": {\"value\": 4.75, \"unit\": \"V\"}")
refused("one sample: review" 2 review_stale
  "${base}/in/scenario-pass.json" --output evidence)
approve(scenario-pass.json requirements requirements-modelled.json)
edit(scenario-pass.json
  "\"range\", \"port\": \"rail_5v\", \"after\": {\"value\": 5, \"unit\": \"ms\"}, \"before\": {\"value\": 14, \"unit\": \"ms\"}"
  "\"minimum\", \"port\": \"rail_5v\", \"after\": {\"value\": 5, \"unit\": \"ms\"}, \"before\": {\"value\": 5.05, \"unit\": \"ms\"}")
simulate("one sample" 3 "${base}/in/scenario-pass.json" --output evidence)
check_run("one sample" 1 not_checked insufficient_resolution)
check_run("one sample" 6 pass "")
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

# Run a series that ends at a time limit, with the next limit until this many runs
# have a result. The time starts before these runs, so on a slow computer it can
# end earlier. The report must then be correct too: each run without a result has
# the reason timeout.
function(repeat_until_passed label variable expected)
  foreach(limit IN LISTS ARGN)
    file(REMOVE_RECURSE "${base}/out/evidence")
    set(more_environment "${variable}=${limit}")
    simulate("${label}" 6 "${base}/in/scenario-pass.json" --output evidence)
    string(JSON kind TYPE "${out}" error)
    if(NOT kind STREQUAL "NULL")
      cp_json_assert_eq("${out}" "omc_timeout" "${label}: reason" error reason)
      continue()
    endif()
    count_state(passed pass)
    count_state(open not_checked)
    math(EXPR all "${passed} + ${open}")
    cp_assert_eq("${all}" "12" "${label}: runs")
    foreach(number RANGE 1 12)
      find_run(t r ${number})
      string(JSON state GET "${out}" tests ${t} runs ${r} state)
      if(state STREQUAL "not_checked")
        check_run("${label}" ${number} not_checked timeout)
      endif()
    endforeach()
    if(passed EQUAL expected)
      set(out "${out}" PARENT_SCOPE)
      return()
    endif()
    message(STATUS "${label}: ${passed} runs passed in ${limit} ms")
  endforeach()
  cp_fail("${label}: ${expected} runs did not pass before the limit: ${out}")
endfunction()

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
    # The limit is also for the compile and for the other runs.
    repeat_until_passed("${name}" COPPERLINE_SIM_TIMEOUT_MS 11 5000 10000 20000)
  else()
    simulate("${name}" "${status}" "${base}/in/scenario-pass.json"
      --output evidence)
  endif()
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
foreach(item IN ITEMS "compile-error|5|compile_error"
    "compile-warning|5|compile_error" "no-compiler|5|tool_failure"
    "no-output|5|tool_failure" "compile-hang|6|timeout"
    "compile-crash|5|tool_failure" "compile-flood|5|output_limit")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 mode)
  list(GET item 1 status)
  list(GET item 2 reason)
  set(timeout "")
  if(mode STREQUAL "compile-hang")
    set(timeout "3000")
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
  if(mode STREQUAL "compile-warning")
    cp_json_assert_match("${out}" "Warning: Assuming fixed start.*iSlow:"
      "${mode}" messages)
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
    set(timeout "3000")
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
  # The limit of all series. The runs before the limit keep their results. The
  # series of run 1 and run 2 are larger than the limit of this test.
  file(SIZE "${fixture}/recorded/run-0.csv" size)
  set(more_environment "COPPERLINE_TEST_EVIDENCE_BYTES=${size}")
  simulate("evidence limit" 5 "${base}/in/scenario-pass.json" --output evidence)
  cp_json_assert_eq("${out}" "incomplete" "evidence limit" verdict)
  check_run("evidence limit" 1 pass "")
  check_run("evidence limit" 2 pass "")
  foreach(number RANGE 3 12)
    check_run("evidence limit" ${number} not_checked output_limit)
  endforeach()
  check_evidence("evidence limit" "${base}/out/evidence")
  file(REMOVE_RECURSE "${base}/out/evidence")
  # The time of all programs together. Run 1 has a result, run 2 uses the rest
  # of the time, and no later program starts. The limit of one program is 60 s,
  # so without a limit of all programs cp_run stops the command.
  # The first limit is always too short, so each computer repeats the series.
  set(mode "run-hang@2")
  set(timeout "60000")
  repeat_until_passed("total time" COPPERLINE_TEST_SIM_TOTAL_MS 1 1 8000 16000
    24000)
  cp_json_assert_eq("${out}" "incomplete" "total time" verdict)
  check_run("total time" 1 pass "")
  foreach(number RANGE 2 12)
    check_run("total time" ${number} not_checked timeout)
  endforeach()
  check_evidence("total time" "${base}/out/evidence")
  file(REMOVE_RECURSE "${base}/out/evidence")
  set(mode "")
  set(more_environment "COPPERLINE_TEST_SIM_TOTAL_MS=1")
  refused("no time" 6 omc_timeout "${base}/in/scenario-pass.json"
    --output evidence)
  set(timeout "")

  # The installed command does not read the variables of a test.
  set(program "${CLI}")
  set(more_environment "COPPERLINE_TEST_SIM_TOTAL_MS=1"
    "COPPERLINE_TEST_EVIDENCE_BYTES=0")
  simulate("no test variables" 0 "${base}/in/scenario-pass.json"
    --output evidence)
  file(REMOVE_RECURSE "${base}/out/evidence")
  set(more_environment "")
endif()

# A stopped command leaves no evidence with the final name. The signal comes when
# run 2 has its private directory and its values, so the case is not satisfied
# by a command that stopped earlier. The private directories can stay.
if(UNIX)
  file(WRITE "${base}/stop.sh" [=[
"$1" simulate system "$2" --output evidence > stopped.json &
child=$!
count=0
while [ "$count" -lt 600 ]; do
  for file in "$TMPDIR"/copperline-simulation-*/run-2.txt; do
    if [ -f "$file" ]; then
      kill -TERM "$child"
      wait "$child"
      exit "$?"
    fi
  done
  count=$((count + 1))
  sleep 0.05
done
kill -KILL "$child"
exit 99
]=])
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp"
    "COPPERLINE_OMC=${omc}" "COPPERLINE_OMC_RECORDED=${fixture}/recorded"
    "COPPERLINE_OMC_STUB=run-hang@2" "COPPERLINE_SIM_TIMEOUT_MS=60000"
    sh "${base}/stop.sh" "${CLI}" "${base}/in/scenario-pass.json"
    WORKING_DIRECTORY "${base}/out" RESULT_VARIABLE result TIMEOUT 100)
  cp_assert_eq("${result}" "143" "stopped command: SIGTERM")
  file(READ "${base}/out/stopped.json" out)
  cp_assert_eq("${out}" "" "stopped command: report")
  cp_assert_absent("${base}/out/evidence" "stopped command")
  file(GLOB runs "${base}/tmp/copperline-simulation-*/run-1.csv"
    "${base}/out/copperline-simulation-*/run-1.csv")
  list(LENGTH runs count)
  cp_assert_eq("${count}" "2" "stopped command: values of run 1")
  cp_make_empty("${base}/out")
  cp_make_empty("${base}/tmp")
else()
  message(STATUS "SKIP stopped command: this host has no POSIX signals")
endif()

include("${SCRIPTS}/system_refusals.cmake" NO_POLICY_SCOPE)
message(STATUS "PASS installed_system_simulation")
