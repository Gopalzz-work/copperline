# Ticket #21 with the installed OpenModelica and the installed command.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/system-simulation-real")
set(omc "${REAL_OMC}")
set(timeout "")
# A compile with a real C compiler and 12 runs are slow on a busy host.
set(cp_run_seconds 180)
include("${SCRIPTS}/system_helpers.cmake" NO_POLICY_SCOPE)

foreach(item IN ITEMS "pass|0|pass|12|0" "partial|3|incomplete|12|0"
    "fail|3|fail|9|3")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 status)
  list(GET item 2 verdict)
  list(GET item 3 good)
  list(GET item 4 bad)
  simulate("${name}" "${status}" "${base}/in/scenario-${name}.json"
    --output "${name}")
  cp_json_assert_eq("${out}" "${verdict}" "${name}" verdict)
  cp_json_assert_on("${out}" "${name}" ok)
  count_state(passed pass)
  count_state(failed fail)
  cp_assert_eq("${passed};${failed}" "${good};${bad}" "${name}: runs")
  check_evidence("${name}" "${base}/out/${name}")
  check_solver("${name}")
  cp_json_assert_match("${out}" "[0-9]+[.][0-9]+[.][0-9]+" "${name}"
    solver version)
  # Values by hand: see the README of the fixture.
  check_measured("${name}: 5 V rail" 1 "4.95 V")
  check_measured("${name}: load step" 6 "4.65 V")
  check_measured("${name}: 3.3 V rail" 7 "3.25 V")
endforeach()
cp_json_assert_eq("${out}" "below_min" "fault" tests 3 runs 0 reason)

# Replace the end of the model, and optionally one more text from ARGV1 to
# ARGV2, and give the scenario its new digest.
function(change_model text)
  file(COPY_FILE "${fixture}/RailSequence.mo" "${base}/in/RailSequence.mo")
  if(ARGC EQUAL 3)
    edit(RailSequence.mo "${ARGV1}" "${ARGV2}")
  endif()
  edit(RailSequence.mo "end RailSequence;" "${text}\nend RailSequence;")
  hash_file(hash "${base}/in/RailSequence.mo")
  file(READ "${base}/in/scenario-pass.json" scenario)
  string(JSON old GET "${scenario}" reviewed model)
  edit(scenario-pass.json "${old}" "${hash}")
endfunction()

# The compiler of OpenModelica finds an unknown name.
change_model("equation\n  v33 = missing;")
simulate("compile error" 5 "${base}/in/scenario-pass.json" --output broken)
check_run("compile error" 1 not_checked compile_error)
cp_json_assert_match("${out}" "missing" "compile error" messages)
check_evidence("compile error" "${base}/out/broken")

# A start value that omc assumed is never silent.
change_model("public\n  Real drift;\nequation\n  der(drift) = 1;")
simulate("assumed start" 5 "${base}/in/scenario-pass.json" --output assumed)
check_run("assumed start" 1 not_checked compile_error)
cp_json_assert_match("${out}" "Warning: .*drift" "assumed start" messages)
check_evidence("assumed start" "${base}/out/assumed")

# An initial equation calculates this parameter, so OpenModelica would ignore the
# value of the requirement. The result with the value of the model would pass.
change_model("initial equation\n  iLoad33 = 0.5;"
  "iLoad33(unit=\"A\") = 0.5" "iLoad33(unit=\"A\", fixed=false)")
simulate("calculated parameter" 2 "${base}/in/scenario-pass.json"
  --output calculated)
cp_json_assert_eq("${out}" "unsupported_variable" "calculated parameter"
  error reason)
cp_assert_absent("${base}/out/calculated" "calculated parameter")
cp_json_assert_match("${out}" "iLoad33" "calculated parameter" error message)

# An assertion stops only the runs with a large load. They keep the values
# before the stop, and these values are not a result.
change_model("equation\n  assert(time < 0.016 or iLoad5 < 1.5, \"The load is too large.\");")
simulate("assertion" 3 "${base}/in/scenario-pass.json" --output stopped)
cp_json_assert_eq("${out}" "incomplete" "assertion" verdict)
check_run("assertion" 3 pass "")
check_run("assertion" 4 not_checked not_converged)
cp_json_assert_eq("${out}" "partial_series" "assertion"
  tests 0 runs 3 files 0 role)
cp_json_assert_match("${out}" "The load is too large" "assertion" messages)
check_evidence("assertion" "${base}/out/stopped")
message(STATUS "PASS real_system_simulation")
