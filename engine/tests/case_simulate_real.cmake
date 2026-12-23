# Ticket #20 with the pinned KiCad 10 and a real ngspice.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
foreach(required CLI REAL_KICAD_CLI REAL_KICAD_SHARE REAL_NGSPICE)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/simulate-real")
include("${SCRIPTS}/simulate_helpers.cmake" NO_POLICY_SCOPE)
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/tmp" "${base}/home"
  "${base}/spice")
file(COPY "${FIXTURES}/schematic-check/project" DESTINATION "${base}")
set(program_env "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
  "COPPERLINE_KICAD_TIMEOUT_MS=" "HOME=${base}/home"
  "COPPERLINE_NGSPICE=${REAL_NGSPICE}" "COPPERLINE_SIM_TIMEOUT_MS=30000")

# Start files of the user with a command. No run can use them.
set(mark "${base}/command-was-run")
foreach(directory IN ITEMS cwd home spice)
  file(WRITE "${base}/${directory}/.spiceinit" "shell touch ${mark}\n")
endforeach()
file(WRITE "${base}/spice/spinit" "shell touch ${mark}\n")

function(no_command label)
  cp_assert_absent("${mark}" "${label}: a command was run")
endfunction()

fresh_bench()
file(COPY_FILE "${base}/cwd/.spiceinit" "${base}/bench/.spiceinit")
simulate("pass" 0 pass)
no_command("pass")
values_are_right("pass")
cp_json_assert_on("${out}" "pass: complete" complete)
file(GLOB files "${base}/output/new/*")
list(LENGTH files count)
# Three files for each of the 19 runs, the netlist and the report.
cp_assert_eq("${count}" "59" "pass: files ${files}")

simulate("violation" 3 fail requirements-violation.json)
run_is("violation" 10 pass "")
run_is("violation" 11 fail above_max)
run_is("violation" 13 fail above_max)

# Another order of the terminals in the model has no effect, because each pin
# names its terminal. Two terminals that change places give a wrong value.
fresh_bench(follower.lib "inp_a inn_a vdd" "inn_a inp_a vdd")
accept_model("order")
simulate("other order" 0 pass)
values_are_right("other order")
fresh_bench(bench.json "\"terminal\": \"vss\"" "\"terminal\": \"@\""
  bench.json "\"terminal\": \"inp_a\"" "\"terminal\": \"vss\""
  bench.json "\"terminal\": \"@\"" "\"terminal\": \"inp_a\"")
simulate("wrong terminals" 3 fail)

# A model that needs another model.
fresh_bench(follower.lib "rsupply vdd vss 10k" "dsupply vss vdd nothing")
accept_model("missing model")
simulate("missing model" 3 incomplete)
run_is("missing model" 1 not_checked missing_model)

# Two ideal sources with other values on one net have no solution.
fresh_bench(follower.lib "rsupply vdd vss 10k" "vsupply vdd vss 3")
accept_model("no solution")
simulate("no solution" 3 incomplete)
run_is("no solution" 1 not_checked not_converged)
run_is("no solution" 18 not_checked not_converged)

# Regression: a node with capacitors only. Each method of the solver fails, but
# ngspice ends with 0 and gives a plausible value.
fresh_bench(follower.lib "ea stage_a vss inp_a inn_a {gain}"
  "ca vdd stage_a 1n\ncb stage_a vss 1n"
  follower.lib "rina inp_a inn_a 10meg" "rina inp_a vss 10meg")
accept_model("floating node")
simulate("floating node" 3 incomplete)
run_is("floating node" 1 not_checked not_converged)
file(READ "${base}/output/new/run-001.log" text)
cp_assert_match("${text}" "[Ss]ource stepping failed" "floating node: log")

# Commands in a model file. ngspice runs them, also in a comment.
foreach(line IN ITEMS "*#shell touch ${mark}" ".control\nshell touch ${mark}\n.endc"
    ".include ${base}/spice/spinit" ".lib ${base}/spice/spinit part")
  fresh_bench(follower.lib ".subckt dual" "${line}\n.subckt dual")
  accept_model("command")
  simulate("command" 2 incomplete)
  no_command("${line}")
endforeach()
