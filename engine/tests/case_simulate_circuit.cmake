# Ticket #20 without KiCad and without ngspice: the stubs give recorded answers
# of KiCad and of ngspice 42. The case changes one answer or one input at
# a time.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/simulate-circuit")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/simulate_helpers.cmake" NO_POLICY_SCOPE)
set(stub "${base}/ngspice")
set(program "${stub}/ngspice${EXE_SUFFIX}")
file(MAKE_DIRECTORY "${stub}" "${base}/spice")
file(COPY_FILE "${NGSPICE_STUB_EXE}" "${program}")
if(UNIX)
  file(CHMOD "${program}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endif()
set(program_env "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/stub/share/kicad" "COPPERLINE_KICAD_TIMEOUT_MS="
  "LANG=de_DE.UTF-8" "COPPERLINE_NGSPICE=${program}"
  "COPPERLINE_SIM_TIMEOUT_MS=20000")
fresh()

# The recorded results. FILE FROM TO triples edit them, and other arguments
# with the form stub-MODE select an end of the program.
function(solver)
  file(GLOB markers "${stub}/stub-*")
  file(REMOVE_RECURSE "${stub}/answers" ${markers})
  file(COPY "${simulation}/answers" DESTINATION "${stub}")
  set(edits ${ARGN})
  while(edits)
    list(POP_FRONT edits name)
    if(name MATCHES "^stub-")
      file(TOUCH "${stub}/${name}")
    else()
      list(POP_FRONT edits from to)
      cp_schem_edit("${stub}/answers/${name}" "${from}" "${to}")
    endif()
  endwhile()
endfunction()

# Accepted, with each value and each file.
solver()
fresh_bench()
foreach(item IN ITEMS "COPPERLINE_NGSPICE=${program}"
    "COPPERLINE_SIM_TIMEOUT_MS=20000" "SPICE_LIB_DIR=${base}/spice"
    "SPICE_SCRIPTS=${base}/spice")
  string(REGEX MATCH "^[^=]+" name "${item}")
  string(REPLACE "${name}=" "" value "${item}")
  set(ENV{${name}} "${value}")
endforeach()
cp_beside_old("simulation" 0 simulate circuit "${base}/project" --bench
  "${base}/bench/bench.json" --requirements "${base}/bench/requirements.json"
  --output OUTPUT)
cp_simulate_in_libraries(simulate circuit "${base}/project" --bench
  "${base}/bench/bench.json" --requirements "${base}/bench/requirements.json")
simulate("pass" 0 pass)
cp_json_assert_on("${out}" "pass: complete" complete)
values_are_right("pass")
cp_json_assert_eq("${out}" "42" "pass: version" solver version)
cp_json_length("${out}" tests tests)
cp_assert_eq("${tests}" "3" "pass: tests")
cp_json_length("${out}" runs tests 0 runs)
cp_assert_eq("${runs}" "17" "pass: runs")
file(STRINGS "${base}/stub/bin/stub-version.txt" kicad_version)
foreach(item IN ITEMS "0=bench=A" "1=requirements=" "2=model=1" "3=design="
    "4=netlist=KiCad ${kicad_version}")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 index)
  list(GET item 1 role)
  list(GET item 2 revision)
  cp_json_assert_eq("${out}" "${role}" "pass: input" inputs ${index} role)
  cp_json_assert_eq("${out}" "${revision}" "pass: input" inputs ${index} revision)
  cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "pass: input" inputs
    ${index} hash)
endforeach()
file(GLOB files RELATIVE "${base}/output/new" "${base}/output/new/*")
list(LENGTH files count)
# Three files for each of the 19 runs, the netlist and the report.
cp_assert_eq("${count}" "59" "pass: files ${files}")
cp_assert_file_equal("${base}/output/new/run-018.raw"
  "${simulation}/answers/run-018.raw" "pass: raw result")
# The report has the limits of its evidence. The pins 3 and 5 of the amplifier
# have the function +, so the netlist cannot show that they are exchanged.
note_is("pass" ambiguous_pins "U1")
note_is("pass" load_mode_not_simulated "")
note_is("pass" tolerance_not_stated "")
# The function - says nothing about the terminal inn_a, so a person compares it.
note_is("pass" pin_names_differ "of U1 .*: 1 '' = out_a, 2 '-' = inn_a, 3 '\\+' = inp_a, .* 8 'V\\+' = vdd\\.")
cp_json_assert_eq("${out}" "value of the voltage from /OUT_A to /GND. The ground is /GND."
  "pass: measured voltage" tests 0 measured_as)
cp_json_assert_eq("${out}" "time_to of the voltage from /OUT_A to /GND. The ground is /GND."
  "pass: measured time" tests 1 measured_as)
cp_assert_match("${out}" "resistor 10 kohm \\(r_p0\\)" "pass: value of a part")
# The nets of the amplifier are in the order of the model, not of the pins.
file(READ "${base}/output/new/run-018.cir" deck)
cp_assert_match("${deck}" "\nx_p4 (n[0-9]+) (n[0-9]+) (n[0-9]+) 0 (n[0-9]+) (n[0-9]+) (n[0-9]+) (n[0-9]+) dual_amplifier\n"
  "pass: order of the terminals")
cp_assert_eq("${CMAKE_MATCH_2}" "${CMAKE_MATCH_4}" "pass: follower A")
cp_assert_eq("${CMAKE_MATCH_6}" "${CMAKE_MATCH_7}" "pass: follower B")

# The order of the pins in the bench has no effect on the circuit.
fresh_bench(bench.json "\"pin\": \"1\"" "\"pin\": \"@\""
  bench.json "\"pin\": \"7\"" "\"pin\": \"1\""
  bench.json "\"pin\": \"@\"" "\"pin\": \"7\""
  bench.json "\"terminal\": \"out_a\"" "\"terminal\": \"@\""
  bench.json "\"terminal\": \"out_b\"" "\"terminal\": \"out_a\""
  bench.json "\"terminal\": \"@\"" "\"terminal\": \"out_b\"")
simulate("other order" 0 pass)
file(READ "${base}/output/new/run-018.cir" other)
cp_assert_eq("${other}" "${deck}" "other order")

# A limit that two corners violate.
fresh_bench()
simulate("violation" 3 fail requirements-violation.json)
cp_json_assert_on("${out}" "violation: complete" complete)
foreach(number RANGE 1 17)
  if(number EQUAL 11 OR number EQUAL 13)
    run_is("violation" ${number} fail above_max)
  else()
    run_is("violation" ${number} pass "")
  endif()
endforeach()
cp_json_assert_eq("${out}" "-0.025474" "violation: margin" tests 0 runs 10
  margin value)

# The bench must model a load mode, and a part can have no stated tolerance.
fresh_bench(requirements.json "{
              \"name\": \"supply\",
              \"min\": 5," "{\"name\": \"load\", \"kind\": \"load_mode\", \"mode\": \"peak\"},
            {
              \"name\": \"supply\",
              \"min\": 5,"
  bench.json "\"kind\": \"resistor\",
      \"tolerance_percent\": 1
    },
    {
      \"reference\": \"U1\"" "\"kind\": \"resistor\"
    },
    {
      \"reference\": \"U1\"")
simulate("notes" 0 pass)
note_is("notes" load_mode_not_simulated "Tests: dc, start, corner")
note_is("notes" tolerance_not_stated "R302")

# A method without a test never passes.
fresh_bench(requirements.json "\"name\": \"ngspice:dc\"," "\"name\": \"ngspice:other\", \"kind\": \"simulation\", \"required_at\": [\"schematic\"]}, {\"name\": \"ngspice:dc\",")
simulate("coverage" 3 incomplete)
cp_json_assert_eq("${out}" "missing_coverage" "coverage" tests 3 runs 0 reason)
cp_json_type(kind error "${out}" tests 3 measured_as)
cp_assert_eq("${kind}" "NULL" "coverage: nothing is measured")

# Ends of the simulator. The first run or run 18 has the changed result.
fresh_bench()
file(READ "${simulation}/answers/run-018.raw" transient)
string(FIND "${transient}" "\n200\t" cut)
string(SUBSTRING "${transient}" 0 ${cut} transient)
string(REGEX REPLACE "No. Points: [0-9]+" "No. Points: 200" transient
  "${transient}")

function(one_end label run status reason)
  simulate("${label}" ${status} incomplete)
  run_is("${label}" ${run} not_checked ${reason})
  cp_json_assert_off("${out}" "${label}: complete" complete)
  set(out "${out}" PARENT_SCOPE)
endfunction()

solver(run-001.raw "2.499974987750248e+00" "nan")
one_end("not a number" 1 3 invalid_value)
run_is("not a number" 2 pass "")
solver(run-001.raw "v(n" "v(m")
one_end("missing variable" 1 5 tool_failure)
solver(run-001.raw "No. Points: 1 " "No. Points: 0 "
  run-001.raw "0\t\t2.499974987750248e+00\n" "\n")
one_end("empty result" 1 3 not_converged)
solver(run-001.raw "Values:" "Value")
one_end("damaged result" 1 5 tool_failure)
solver()
file(REMOVE "${stub}/answers/run-001.raw")
one_end("no result" 1 5 tool_failure)
solver()
file(WRITE "${stub}/answers/run-018.raw" "${transient}\n")
one_end("truncated transient" 18 3 not_converged)
run_is("truncated transient" 19 pass "")

# The measurement ends before the point at which the solver stopped. The
# analysis is still not complete.
fresh_bench(bench.json "\"function\": \"time_to\"," "\"function\": \"max\", \"stop\": {\"value\": 1, \"unit\": \"ms\"},"
  bench.json "\"level\": {
          \"value\": 2.25,
          \"unit\": \"V\"
        },
        \"edge\": \"rising\"," " "
  requirements.json "\"measurement\": \"time\"" "\"measurement\": \"voltage\""
  requirements.json "\"value\": 1.2," "\"value\": 3,"
  requirements.json "\"unit\": \"ms\"" "\"unit\": \"V\"")
one_end("short analysis" 18 3 not_converged)
solver()
simulate("short window" 0 pass)

# Regression: ngspice ended with 0 and a plausible value after each method of
# its solver failed. The log refuses the result. One failed method is only a
# warning.
fresh_bench()
solver()
file(WRITE "${stub}/answers/log.txt"
  "Warning: singular matrix:  check node n1\nWarning: Dynamic gmin stepping failed\nWarning: True gmin stepping failed\nNote: Source stepping completed\n")
simulate("later method" 0 pass)
file(APPEND "${stub}/answers/log.txt"
  "Warning: source stepping failed\nNote: Transient op finished successfully\n")
one_end("failed solver" 1 3 not_converged)
cp_json_assert_eq("${out}" "Warning: source stepping failed" "failed solver"
  tests 0 runs 0 detail)

# The output crosses the level before the step of the supply. The time is inside
# the limit, but it is not an effect of the step.
solver()
fresh_bench(bench.json "\"delay\": {
              \"value\": 100,
              \"unit\": \"us\"" "\"delay\": {
              \"value\": 2,
              \"unit\": \"ms\"")
one_end("event before the step" 18 3 invalid_value)
run_is("event before the step" 19 pass "")
# The output is at 2 V after 0.92 ms, and at 2.25 V after 1.25 ms. The time
# between them has the effect of a step at 1 ms, but not of one at 2 ms.
foreach(item IN ITEMS "1=0=pass=pass=" "2=3=incomplete=not_checked=invalid_value")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 delay)
  list(GET item 1 status)
  list(GET item 2 verdict)
  list(GET item 3 state)
  list(GET item 4 reason)
  fresh_bench(bench.json "\"function\": \"time_to\"," "\"function\": \"time_between\",
        \"to_level\": {\"value\": 2.25, \"unit\": \"V\"},"
    bench.json "\"value\": 2.25,
          \"unit\": \"V\"
        },
        \"edge\"" "\"value\": 2,
          \"unit\": \"V\"
        },
        \"edge\""
    bench.json "\"rise\": {
              \"value\": 1,
              \"unit\": \"us\"
            }
          }
        }," "\"rise\": {
              \"value\": 1,
              \"unit\": \"us\"
            }
          }
        },
        {\"name\": \"pull\", \"kind\": \"current_load\", \"plus\": \"U1.1\",
          \"minus\": \"ground\", \"value\": {\"value\": 1, \"unit\": \"mA\"},
          \"step\": {\"from\": {\"value\": 0, \"unit\": \"mA\"},
            \"delay\": {\"value\": ${delay}, \"unit\": \"ms\"},
            \"rise\": {\"value\": 1, \"unit\": \"us\"}}},")
  simulate("time between, step at ${delay} ms" ${status} ${verdict})
  run_is("time between, step at ${delay} ms" 18 ${state} "${reason}")
endforeach()
fresh_bench()

# The whole log must be read, also if the result is complete.
solver(stub-long-log)
one_end("long log" 1 5 output_limit)
solver(stub-no-log)
one_end("no log" 1 5 tool_failure)

# ngspice ends with 0 after it dropped or replaced a part of the model.
foreach(text IN ITEMS "unrecognized parameter (vbreak) - ignored"
    "Warning: 'r.x1.r9 3 0 ' is not a valid resistor instance line, ignored!"
    "Warning: r.x1.r9: resistance too low or not given, set to 1 mOhm"
    "Warning: x1:dd: junction potential VJ too large, limited to 1.010101"
    "Warning: Pb is clamped to 0.01."
    "BVS reset to 5."
    "Warning: IKF too small - model effect disabled!"
    "Warning: tc without parameters removed in line "
    "Warning: Rdsw is not supported"
    "node already connected; connection replaced"
    "  unknown parameter (foo) "
    "Error: no such function 'foo'"
    "Unknown device type for model x1:mm")
  solver()
  file(WRITE "${stub}/answers/log.txt" "Note: first line\n${text}\n")
  one_end("'${text}'" 1 3 unsupported)
  string(STRIP "${text}" text)
  string(JSON detail GET "${out}" tests 0 runs 0 detail)
  string(STRIP "${detail}" detail)
  cp_assert_eq("${detail}" "${text}" "'${text}': detail")
endforeach()
solver()
file(WRITE "${stub}/answers/log.txt" "Unable to find definition of given model\n")
one_end("no definition" 1 3 missing_model)

# Exits that are not 0 never pass, also with a complete result.
foreach(item IN ITEMS "Warning: singular matrix=3=not_converged"
    "Error: unknown subckt: x_p4=3=missing_model" "Error: other=5=tool_failure"
    "Unable to find definition of given model=3=missing_model"
    "Error: no such function 'foo'=3=unsupported"
    "=5=tool_failure")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 text)
  list(GET item 1 status)
  list(GET item 2 reason)
  solver(stub-fail)
  file(WRITE "${stub}/answers/log.txt" "${text}\n")
  one_end("exit 1 '${text}'" 1 ${status} ${reason})
endforeach()
# A line with a path is not in the report.
solver(stub-fail)
file(WRITE "${stub}/answers/log.txt" "Error: singular matrix in /private/name\n")
one_end("private path" 1 3 not_converged)
string(FIND "${out}" "/private/name" at)
cp_assert_eq("${at}" "-1" "private path")

solver(stub-flood)
one_end("flood" 1 5 output_limit)
# Only the first run is too slow. The limit is also for the version and for the
# other runs, and a slow computer can need more time for them. Then the report is
# correct too, and the case repeats with a longer limit.
solver(stub-sleep)
foreach(limit IN ITEMS 2000 4000 8000 16000)
  list(APPEND program_env "COPPERLINE_SIM_TIMEOUT_MS=${limit}")
  simulate("timeout" 6 incomplete)
  list(POP_BACK program_env)
  cp_json_assert_off("${out}" "timeout: complete" complete)
  set(late "version")
  string(JSON kind TYPE "${out}" error)
  if(NOT kind STREQUAL "NULL")
    cp_json_assert_eq("${out}" "simulator_timeout" "timeout" error reason)
    continue()
  endif()
  run_is("timeout" 1 not_checked timeout)
  set(late 0)
  foreach(place IN ITEMS "0;16" "1;0" "2;0")
    list(GET place 0 test)
    list(GET place 1 last)
    foreach(index RANGE ${last})
      string(JSON state GET "${out}" tests ${test} runs ${index} state)
      if(NOT state STREQUAL "pass")
        cp_json_assert_eq("${out}" "timeout" "timeout" tests ${test} runs ${index}
          reason)
        math(EXPR late "${late} + 1")
      endif()
    endforeach()
  endforeach()
  if(late EQUAL 1)
    break()
  endif()
endforeach()
cp_assert_eq("${late}" "1" "timeout: runs without a result")
run_is("timeout" 2 pass "")

# Another version is a note.
solver()
file(WRITE "${stub}/stub-version" "ngspice-46+")
fresh_bench()
simulate("version" 0 pass)
cp_json_assert_eq("${out}" "46+" "version" solver version)
cp_assert_match("${out}" "solver_version_not_tested" "version")
file(WRITE "${stub}/stub-version" "another program")
refuse("not ngspice" 7 invalid_simulator)
solver()
set(saved ${program_env})
list(APPEND program_env "COPPERLINE_NGSPICE=${base}/none")
refuse("missing program" 7 invalid_simulator)
set(program_env ${saved})

# Inputs that are refused before a run.
fresh_bench(follower.lib "10meg" "11meg")
refuse("changed model" 2 model_changed)
foreach(item IN ITEMS "unapproved_command|*#shell echo done"
    "external_include|.include other.lib" "unapproved_command|.control")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 reason)
  list(GET item 1 text)
  fresh_bench(follower.lib ".subckt" "${text}\n.subckt")
  accept_model("${text}")
  refuse("${text}" 2 ${reason})
endforeach()
# Regression: the last value of a parameter silently changed the first model.
fresh_bench(follower.lib ".subckt" ".param g0=1\n.param g0=100000\n.subckt")
accept_model("repeated parameter")
refuse("repeated parameter" 2 repeated_model)

# Regression: a text in one model file silently changed another model, or
# ngspice used another number than the text shows. The follower alone passes.
foreach(item IN ITEMS
    "repeated_model|.param g0=1\n.func f0(x) {x}\n.param f0=2"
    "repeated_model|.model rm r(r=1k)\n.param rm=1k"
    "malformed_model|.param g0=1.2\n.param g0.x=1"
    "malformed_model|.param +g0=1"
    "malformed_model|.func max(a,b) {a/1.2}"
    "malformed_model|.func v(a) {1}"
    "malformed_model|.param g0=1k5"
    "malformed_model|.param g0={2*-g1+3} g1=2"
    "malformed_model|.model dd d(rs=5,00)"
    "malformed_model|.subckt aa a b\nR1 a b 1k5\n.ends"
    "malformed_model|.subckt aa a b\nR1 a b 1k 5\n.ends"
    "malformed_model|.subckt aa a b\nC1 a b ic=0\n.ends"
    "malformed_model|.subckt aa a b\nC1 a b 1u ic=5\n.ends"
    "malformed_model|.subckt aa a b\nV1 a b sin(0 1 1k) td=1m\n.ends"
    "malformed_model|.subckt aa a b\nV1 a b dc 0 ac 1\n.ends"
    "malformed_model|.subckt aa a b\nB1 a b v={pwl(v(a),0,0,1,1)}\n.ends"
    "malformed_model|.param g0={2**3**2}"
    "malformed_model|.param g0={0==0>1}"
    "malformed_model|.model qq npn(level=4 cbeo=1p cbe0=2p)"
    "malformed_model|.subckt aa a b\nD1 a b dd 2\n.ends\n.model dd d"
    "malformed_model|.param g0=1k\n.subckt aa a b\nR1 a b g0\n.ends"
    "malformed_model|.subckt aa a b\nS1 a b a b sm on off\n.ends\n.model sm sw"
    "malformed_model|.subckt aa a b\nX1 a b aa\n.ends"
    "malformed_model|.subckt aa a b\nI1 a b\n.ends"
    "malformed_model|.subckt aa a b\nX1 a b bb params: kk=0.5\n.ends\n.subckt bb a b params: k=1\nR1 a b {k}\n.ends")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 reason)
  list(GET item 1 text)
  fresh_bench(follower.lib ".subckt" "${text}\n.subckt")
  accept_model("${text}")
  refuse("${text}" 2 ${reason})
endforeach()

# Regression: a node with the name of a message refused a valid result. ngspice
# prints each node at the start of a transient analysis.
fresh_bench()
solver()
set(table "Initial Transient Solution\n--------------------------\n\nNode                                   Voltage\n----                                   -------\n")
file(WRITE "${stub}/answers/log.txt"
  "${table}n1                                           5\nx_u1.removed                            2.5\nignored                              -1e-05\nx.replaced#branch                       nan\n\nNo. of Data Rows : 59\n")
simulate("node names" 0 pass)
file(WRITE "${stub}/answers/log.txt"
  "${table}ignored                                      5\nWarning: rs ignored\nremoved 5\n\n")
one_end("message in the table" 1 3 unsupported)
string(JSON detail GET "${out}" tests 0 runs 0 detail)
cp_assert_eq("${detail}" "Warning: rs ignored" "message in the table")
file(WRITE "${stub}/answers/log.txt" "${table}n1    5\n\nignored    5\n")
one_end("row after the table" 1 3 unsupported)
file(WRITE "${stub}/answers/log.txt" "ignored    5\n${table}n1    5\n\n")
one_end("row before the table" 1 3 unsupported)

# Regression: a message with a / had no text in the report.
foreach(item IN ITEMS
    "Warning: ratio w/l ignored=Warning: ratio w/l ignored"
    "Error: v(a)/2 / 3 ignored=Error: v(a)/2 / 3 ignored"
    "/private/ignored=(path)"
    "ignored in \"/private/my name/a.cir\", line 5=ignored in \"(path)\", line 5"
    "ignored: C:\\private\\name\\a.cir=ignored: (path)"
    "ignored: d:/private/name=ignored: (path)"
    "ignored: \\\\private\\name x=ignored: (path) x")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 text)
  list(GET item 1 expected)
  file(WRITE "${stub}/answers/log.txt" "${text}\n")
  one_end("'${text}'" 1 3 unsupported)
  string(JSON detail GET "${out}" tests 0 runs 0 detail)
  cp_assert_eq("${detail}" "${expected}" "'${text}': detail")
endforeach()
solver()
fresh_bench(bench.json "\"file\": \"follower.lib\"" "\"file\": \"../follower.lib\"")
simulate("model outside" 2 incomplete)
fresh_bench()
file(REMOVE "${base}/bench/follower.lib")
refuse("no model file" 2 unreadable_model)
fresh_bench(bench.json "ca63dc78-2599-52f5-92ba-17804ace6eb3" "ca63dc78-2599-52f5-92ba-17804ace6eb4")
refuse("other symbol" 2 other_part)
fresh_bench(bench.json "\"function\": \"-\"" "\"function\": \"+\"")
refuse("other pin function" 2 other_function)
fresh_bench(requirements.json "\"id\": \"SIM-02\"" "\"id\": \"SIM-04\"")
refuse("unknown requirement" 2 unknown_requirement)
fresh_bench(requirements.json "\"mandatory\": true" "\"mandatory\": 1")
simulate("damaged requirements" 2 incomplete)
fresh_bench(bench.json "\"tests\"" "\"test\"")
simulate("damaged bench" 2 incomplete)

# The model has only the first amplifier. A load or a measurement on the pins of
# the other one has no effect on the simulated circuit.
foreach(item IN ITEMS "unconnected_stimulus|U1.3" "unconnected_measurement|U1.1")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 reason)
  list(GET item 1 pin)
  fresh_bench(follower.lib " inp_b inn_b out_b\n" "\n"
    bench.json "\"terminal\": \"inp_b\"" "\"terminal\": null"
    bench.json "\"terminal\": \"inn_b\"" "\"terminal\": null"
    bench.json "\"terminal\": \"out_b\"" "\"terminal\": null"
    bench.json "\"plus\": \"${pin}\"" "\"plus\": \"U1.7\"")
  accept_model("one amplifier")
  refuse("${reason}" 2 ${reason})
endforeach()

# Regression: the ground was on such a pin, so the circuit had no ground.
fresh_bench(follower.lib " inp_b inn_b out_b\n" "\n"
  bench.json "\"terminal\": \"inp_b\"" "\"terminal\": null"
  bench.json "\"terminal\": \"inn_b\"" "\"terminal\": null"
  bench.json "\"terminal\": \"out_b\"" "\"terminal\": null"
  bench.json "\"ground\": \"U1.4\"" "\"ground\": \"U1.7\"")
accept_model("other ground")
refuse("other ground" 2 unconnected_ground)

# Regression: values of the bench without an effect gave a pass.
fresh_bench(bench.json "\"delay\": {
              \"value\": 100," "\"delay\": {
              \"value\": 5000,")
refuse("late step" 2 unused_step)
fresh_bench(bench.json "\"ac\": {
            \"value\": 1," "\"ac\": {
            \"value\": 0,")
refuse("no amplitude" 2 missing_stimulus)
fresh_bench(bench.json "\"plus\": \"U1.3\"" "\"plus\": \"R201.1\"")
refuse("load at the source" 2 unused_stimulus)
fresh_bench(bench.json "\"kind\": \"resistor\"" "\"kind\": \"capacitor\"")
refuse("other kind" 2 wrong_kind)

# A part without a model gives an incomplete report, not an error.
file(READ "${simulation}/bench.json" text)
string(REGEX REPLACE "{[ \r\n]*\"reference\": \"R301\"[^}]*}," "" text "${text}")
fresh_bench()
file(WRITE "${base}/bench/bench.json" "${text}")
simulate("no model" 3 incomplete)
run_is("no model" 1 not_checked missing_model)
cp_json_assert_eq("${out}" "missing_model" "no model" tests 2 runs 0 reason)

# KiCad fails, or the netlist is of another project.
fresh_bench()
file(TOUCH "${base}/stub/bin/stub-netlist-fail")
refuse("no netlist" 5 kicad_exit)
fresh()

# The output directory is new, and it is not in the project.
function(output label path reason)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env ${program_env}
    "${CLI}" simulate circuit "${base}/project" --bench
    "${base}/bench/bench.json" --requirements "${base}/bench/requirements.json"
    --output "${path}")
  cp_assert_eq("${result}" "2" "${label}: exit ${out}")
  cp_json_assert_eq("${out}" "${reason}" "${label}" error reason)
endfunction()
cp_snapshot("${base}/project" before)
output("in the project" "${base}/project/new" invalid_destination)
output("existing" "${base}/bench" destination_exists)
output("no parent" "${base}/none/new" invalid_destination)
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "output")

# Arguments.
foreach(arguments IN ITEMS "simulate" "simulate;system" "simulate;circuit"
    "simulate;circuit;${base}/project" "simulate;circuit;a;b"
    "simulate;circuit;a;--bench" "simulate;circuit;a;--other;b"
    "simulate;circuit;a;--bench;b;--bench;c")
  copperline("usage ${arguments}" 2 ${arguments})
  cp_json_assert_eq("${out}" "usage" "${arguments}" error reason)
endforeach()
# Without a known name, the answer names each simulate command.
foreach(arguments IN ITEMS "simulate" "simulate;--help" "simulate;circus")
  copperline("names ${arguments}" 2 ${arguments})
  string(JSON message GET "${out}" error message)
  foreach(name IN ITEMS circuit system variation)
    cp_assert_match("${message}" "'copperline simulate ${name}'"
      "${arguments} ${name}")
  endforeach()
endforeach()
copperline("help" 0 simulate circuit --help)
cp_assert_match("${out}" "COPPERLINE_NGSPICE" "help")

# Without the variable, the first absolute directory of PATH that has the
# program is used. A relative directory, an empty one and a directory with the
# name of the program are not.
fresh_bench()
solver()
set(without ${program_env})
list(FILTER without EXCLUDE REGEX "^(PATH|COPPERLINE_NGSPICE)=")
# Windows has a console program with another name.
set(console "ngspice${EXE_SUFFIX}")
if(WIN32)
  set(console "ngspice_con${EXE_SUFFIX}")
  file(COPY_FILE "${program}" "${stub}/${console}")
endif()
file(MAKE_DIRECTORY "${base}/directory/${console}" "${base}/cwd/relative")
file(COPY_FILE "${program}" "${base}/cwd/relative/${console}")
function(search label path)
  set(program_env ${saved} "--unset=COPPERLINE_NGSPICE" "PATH=${path}")
  if(ARGN)
    refuse("${label}" 7 "${ARGN}")
  else()
    simulate("${label}" 0 pass)
    values_are_right("${label}")
  endif()
endfunction()
set(saved ${without})
# A semicolon in a list of CMake must be escaped, so Windows has one directory.
if(WIN32)
  search("found" "${stub}")
  search("relative" "relative" missing_simulator)
else()
  search("found" "relative::${base}/empty:${base}/directory:${stub}")
  search("relative" "relative:${base}/directory:" missing_simulator)
endif()
search("not in PATH" "${base}/empty" missing_simulator)
# The PATH of the host can be longer than the limit for the search of KiCad.
list(APPEND without "PATH=${base}/empty")
set(program_env ${without} "COPPERLINE_NGSPICE=ngspice")
refuse("relative program" 7 invalid_simulator)

# The time limit of a run: the default, both limits, and refused values.
set(program_env ${without} "COPPERLINE_NGSPICE=${program}")
list(FILTER program_env EXCLUDE REGEX "^COPPERLINE_SIM_TIMEOUT_MS=")
list(APPEND program_env "--unset=COPPERLINE_SIM_TIMEOUT_MS")
simulate("default time limit" 0 pass)
list(POP_BACK program_env)
set(saved ${program_env})
foreach(value IN ITEMS "99" "60001" "1000000" "10s" "-1" "0x100" " 1000")
  set(program_env ${saved} "COPPERLINE_SIM_TIMEOUT_MS=${value}")
  refuse("time limit '${value}'" 7 invalid_timeout)
endforeach()
set(program_env ${saved} "COPPERLINE_SIM_TIMEOUT_MS=60000")
simulate("largest time limit" 0 pass)

# A name without a directory is in the working directory.
file(REMOVE_RECURSE "${base}/cwd/new")
cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env ${program_env}
  "${CLI}" simulate circuit "${base}/project" --bench "${base}/bench/bench.json"
  --requirements "${base}/bench/requirements.json" --output new)
cp_assert_eq("${result}" "0" "plain name: exit ${out}${err}")
file(READ "${base}/cwd/new/report.json" stored)
cp_assert_eq("${stored}" "${out}" "plain name: report")
file(REMOVE_RECURSE "${base}/cwd/new")

# The directory for temporary files is never in the project.
file(MAKE_DIRECTORY "${base}/project/temporary")
cp_snapshot("${base}/project" before)
foreach(place IN ITEMS "${base}/project" "${base}/project/temporary")
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env ${program_env}
    "TMPDIR=${place}" "TMP=${place}" "TEMP=${place}"
    "${CLI}" simulate circuit "${base}/project" --bench "${base}/bench/bench.json"
    --requirements "${base}/bench/requirements.json" --output "${base}/cwd/new")
  cp_assert_eq("${result}" "2" "temporary files in the project: ${out}")
  cp_json_assert_eq("${out}" "temporary_in_project" "temporary files" error reason)
  cp_assert_absent("${base}/cwd/new" "temporary files in the project")
endforeach()
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "temporary files in the project")
file(REMOVE_RECURSE "${base}/project/temporary")

# The directory for temporary files must exist and be writable.
if(UNIX)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env ${program_env}
    "TMPDIR=${base}/none" "${CLI}" simulate circuit "${base}/project"
    --bench "${base}/bench/bench.json"
    --requirements "${base}/bench/requirements.json"
    --output "${base}/cwd/new")
  if(result EQUAL 0)
    cp_fail("no temporary directory: ${out}")
  endif()
  cp_assert_absent("${base}/cwd/new" "no temporary directory")
endif()

# The first run uses the rest of the total time, so no later run starts. The
# program for tests has a shorter total time. The real program ignores it.
if(NOT DEFINED FAULT_CLI OR NOT EXISTS "${FAULT_CLI}")
  cp_fail("the program for tests is missing: ${FAULT_CLI}")
endif()
# The time starts with the question for the version, thus before the first run. On
# a slow computer it can end before that run starts. The report must say this, and
# the case repeats with more time until the first run starts. With 1450, the stub
# itself uses that time, so each computer has the slow start one time.
set(real_cli "${CLI}")
set(CLI "${FAULT_CLI}")
foreach(late IN ITEMS 0 1450)
  solver(stub-sleep)
  file(WRITE "${stub}/stub-late" "${late}")
  set(first "")
  set(tries 0)
  foreach(total IN ITEMS 1500 3000 6000 12000 24000)
    math(EXPR tries "${tries} + 1")
    set(program_env ${saved} "COPPERLINE_SIM_TIMEOUT_MS=60000"
      "COPPERLINE_TEST_SIM_TOTAL_MS=${total}")
    simulate("total time" 6 incomplete)
    string(JSON kind TYPE "${out}" error)
    if(NOT kind STREQUAL "NULL")
      cp_json_assert_eq("${out}" "simulator_timeout" "total time" error reason)
      continue()
    endif()
    foreach(number RANGE 1 19)
      run_is("total time" ${number} not_checked timeout)
    endforeach()
    cp_json_assert_match("${out}" "did not start" "total time: second run"
      tests 0 runs 1 detail)
    string(JSON first GET "${out}" tests 0 runs 0 detail)
    if(first MATCHES "did not end")
      break()
    endif()
    cp_assert_match("${first}" "did not start" "total time: first run")
  endforeach()
  cp_assert_match("${first}" "did not end" "total time: first run")
  if(late GREATER 0 AND tries LESS 2)
    cp_fail("total time: the slow start did not use the time")
  endif()
endforeach()
set(CLI "${real_cli}")
solver()
simulate("total time of the real program" 0 pass)
