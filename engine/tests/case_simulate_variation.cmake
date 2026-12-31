# Ticket #23 without KiCad and without ngspice. The stub of ngspice calculates
# the divider from its input, so each sample has its own value.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/simulate-variation")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/variation_helpers.cmake" NO_POLICY_SCOPE)
set(stub "${base}/ngspice")
set(program "${stub}/ngspice${EXE_SUFFIX}")
file(MAKE_DIRECTORY "${stub}" "${base}/spice")
file(COPY_FILE "${DIVIDER_STUB_EXE}" "${program}")
if(UNIX)
  file(CHMOD "${program}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endif()
if(NOT DEFINED FAULT_CLI OR NOT EXISTS "${FAULT_CLI}")
  cp_fail("the program for tests is missing: ${FAULT_CLI}")
endif()
set(program_env "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/stub/share/kicad" "COPPERLINE_KICAD_TIMEOUT_MS="
  "LANG=de_DE.UTF-8" "COPPERLINE_NGSPICE=${program}"
  "COPPERLINE_SIM_TIMEOUT_MS=20000")
set(normal_env ${program_env})
set(real_cli "${CLI}")
set(launcher "")
fresh()

# NAME TEXT pairs set the behaviour of the stub.
function(solver)
  file(GLOB markers "${stub}/stub-*")
  if(markers)
    file(REMOVE ${markers})
  endif()
  set(pairs ${ARGN})
  while(pairs)
    list(POP_FRONT pairs name text)
    file(WRITE "${stub}/stub-${name}" "${text}")
  endwhile()
endfunction()

# The range in ohm that has only the value of R201 of one sample.
function(only_sample number out_var)
  read_samples("${base}/pass" lines)
  math(EXPR index "${number} - 1")
  list(GET lines ${index} line)
  string(REPLACE "," ";" fields "${line}")
  list(GET fields 7 value)
  micro("${value}" value)
  set(range "")
  foreach(step IN ITEMS -1 1)
    math(EXPR end "${value} + (${step})")
    math(EXPR whole "${end} / 1000")
    math(EXPR part "${end} % 1000 + 1000")
    string(SUBSTRING "${part}" 1 3 part)
    string(APPEND range "${whole}.${part} ")
  endforeach()
  set(${out_var} "${range}" PARENT_SCOPE)
endfunction()

# Put the hash of a changed bench into the study. text gets the report.
function(accept_bench)
  cp_run("${base}/cwd" text err result "${CMAKE_COMMAND}" -E env ${program_env}
    "TMPDIR=${base}/tmp" "TMP=${base}/tmp" "TEMP=${base}/tmp"
    "${CLI}" simulate circuit "${base}/project" --bench "${base}/bench/bench.json"
    --requirements "${base}/bench/requirements.json" --output "${base}/output/new")
  string(JSON hash GET "${text}" inputs 0 hash)
  file(READ "${base}/bench/study.json" study)
  string(REGEX REPLACE "\"bench\": \"[^\"]*\"" "\"bench\": \"${hash}\""
    study "${study}")
  file(WRITE "${base}/bench/study.json" "${study}")
  set(text "${text}" PARENT_SCOPE)
endfunction()

macro(fault_program)
  set(program_env ${normal_env} ${ARGN})
  set(CLI "${FAULT_CLI}")
endmacro()
macro(released_program)
  set(program_env ${normal_env})
  set(CLI "${real_cli}")
endmacro()

# A complete and reviewed study.
solver()
fresh_study()
accept_study("pass" incomplete)
cp_json_assert_on("${out}" "not reviewed: complete" complete)
foreach(item IN ITEMS "COPPERLINE_NGSPICE=${program}"
    "COPPERLINE_SIM_TIMEOUT_MS=20000" "SPICE_LIB_DIR=${base}/spice"
    "SPICE_SCRIPTS=${base}/spice")
  string(REGEX MATCH "^[^=]+" name "${item}")
  string(REPLACE "${name}=" "" value "${item}")
  set(ENV{${name}} "${value}")
endforeach()
cp_beside_old("study" 0 simulate variation "${base}/project" --study
  "${base}/bench/study.json" --bench "${base}/bench/bench.json" --requirements
  "${base}/bench/requirements.json" --output OUTPUT)
cp_simulate_in_libraries(simulate variation "${base}/project" --study
  "${base}/bench/study.json" --bench
  "${base}/bench/bench.json" --requirements "${base}/bench/requirements.json")
study("pass" 0 pass complete)
file(COPY "${base}/bench/study.json" DESTINATION "${base}/reviewed")
cp_json_assert_eq("${out}" "current" "pass" study review)
count_is("pass" requested 30)
count_is("pass" passed 30)
values_are_right("pass" 1 2400000 2600000)
number_is("pass" 2500000 1 nominal measured value)
string(JSON independent GET "${out}" measured standard_deviation)
divider(9900000 10000000 low)
divider(10100000 10000000 high)
change_is("pass" 1 R201 "${low}" "${high}" 1)
divider(10000000 9950000 low)
divider(10000000 10050000 high)
change_is("pass" 2 R202 "${low}" "${high}" 1)
# The interval of 30 of 30: the lower end is the 30th root of 0.025.
number_is("pass" 1000000 0 yield estimate)
number_is("pass" 884296 0 yield low)
number_is("pass" 1000000 0 yield high)
cp_json_type(kind error "${out}" yield_reason)
cp_assert_eq("${kind}" "NULL" "pass: yield_reason")
cp_json_type(kind error "${out}" replay)
cp_assert_eq("${kind}" "NULL" "pass: replay")
cp_json_assert_eq("${out}" "17" "pass" corners runs)
cp_json_assert_eq("${out}" "pass" "pass" corners verdict)
cp_json_assert_eq("${out}" "bench:output-voltage" "pass" required_methods 0 method)
cp_json_assert_eq("${out}" "bench" "pass" required_methods 0 kind)
cp_json_assert_eq("${out}" "SIM-01" "pass" required_methods 0 requirement)
cp_json_assert_eq("${out}" "ngspice 42" "pass" identity solver)
# The stub gives the tested release, which changes with the shared helpers.
string(JSON kicad GET "${out}" identity kicad)
if(NOT kicad MATCHES "^KiCad 10[.]0[.][0-9]+$" OR kicad STREQUAL "KiCad 10.0.7")
  message(FATAL_ERROR "pass: unexpected KiCad identity: ${kicad}")
endif()
string(REPLACE " " "%20" kicad_text "${kicad}")
cp_json_assert_eq("${out}" "value of the voltage from /OUT_A to /GND. The ground is /GND."
  "pass" test measured_as)
foreach(code IN ITEMS models_only distributions_not_verified
    correlation_not_verified one_parameter_at_a_time samples_without_files
    aging_not_compared parts_not_varied bounds_inside_tolerance conditions_fixed)
  string(REGEX MATCHALL "\"${code}\"" found "${out}")
  list(LENGTH found count)
  cp_assert_eq("${count}" "1" "pass: note ${code}")
endforeach()
cp_assert_match("${out}" "nominal value in the study: R301, R302\\." "pass: other parts")
if(out MATCHES "corners_not_run|other_simulators|no_visible_change")
  cp_fail("pass: a note without an item")
endif()
# The report has no private path but the output and the program.
string(REPLACE "${base}/output/new" "" text "${out}")
string(REPLACE "${program}" "" text "${text}")
string(FIND "${text}" "${base}" at)
cp_assert_eq("${at}" "-1" "pass: private path")
file(REMOVE_RECURSE "${base}/pass")
file(RENAME "${base}/output/new" "${base}/pass")

# The corners are those of the circuit simulation: each file is the same.
cp_run("${base}/cwd" corners err result "${CMAKE_COMMAND}" -E env ${program_env}
  "TMPDIR=${base}/tmp" "TMP=${base}/tmp" "TEMP=${base}/tmp"
  "${CLI}" simulate circuit "${base}/project" --bench "${base}/bench/bench.json"
  --requirements "${base}/bench/requirements.json" --output "${base}/output/new")
cp_assert_eq("${result}" "0" "corners: exit ${corners}")
file(GLOB files RELATIVE "${base}/pass" "${base}/pass/*")
list(REMOVE_ITEM files variation.json samples.csv)
file(GLOB others RELATIVE "${base}/output/new" "${base}/output/new/*")
cp_assert_eq("${files}" "${others}" "corners: files")
# The netlist has the private path of the project, so its hash is different.
foreach(directory IN ITEMS pass output/new)
  file(READ "${base}/${directory}/report.json" text)
  string(JSON role GET "${text}" inputs 4 role)
  cp_assert_eq("${role}" "netlist" "corners: input")
  string(JSON text SET "${text}" inputs 4 hash "\"\"")
  file(WRITE "${base}/${directory}/report.json" "${text}")
endforeach()
list(REMOVE_ITEM files netlist.xml)
foreach(name IN LISTS files)
  cp_assert_file_equal("${base}/pass/${name}" "${base}/output/new/${name}"
    "corners: ${name}")
endforeach()

# Replay

study("replay" 0 pass complete --replay "${base}/pass")
cp_json_assert_eq("${out}" "equal" "replay" replay state)
cp_json_assert_eq("${out}" "30" "replay" replay compared)
cp_json_assert_eq("${out}" "0" "replay" replay different)
cp_assert_file_equal("${base}/pass/samples.csv" "${base}/output/new/samples.csv"
  "replay: samples")
# A difference inside the tolerance of 0.01 mV, and outside it.
solver(offset 0.000005)
study("small difference" 0 pass complete --replay "${base}/pass")
cp_json_assert_eq("${out}" "equal" "small difference" replay state)
number_is("small difference" 5 1 replay largest_difference value)
solver(offset 0.00002)
study("difference" 3 incomplete complete --replay "${base}/pass")
cp_json_assert_eq("${out}" "different" "difference" replay state)
cp_json_assert_eq("${out}" "30" "difference" replay different)
cp_json_assert_eq("${out}" "1" "difference" replay first_different)
number_is("difference" 20 1 replay largest_difference value)
# The same study without the comparison passes.
study("without a comparison" 0 pass complete)
# A sample that no longer has a value is different.
only_sample(4 range)
solver(fail "${range}")
study("lost value" 3 incomplete complete --replay "${base}/pass")
cp_json_assert_eq("${out}" "different" "lost value" replay state)
cp_json_assert_eq("${out}" "4" "lost value" replay first_different)
solver()

function(other_input label member)
  refuse_study("${label}" 2 replay_input_changed --replay "${base}/pass")
  cp_json_assert_match("${out}" "member: ${member}$" "${label}" error message)
endfunction()
cp_schem_edit("${base}/bench/study.json" "\"seed\": 42" "\"seed\": 43")
other_input("another seed" study)
cp_schem_edit("${base}/bench/study.json" "\"seed\": 43" "\"seed\": 42")
cp_schem_edit("${base}/bench/requirements.json" "2.6" "2.60")
other_input("other requirements" requirements)
# The same bytes again. An edit back is not enough: on Windows, file(WRITE)
# changes the ends of the lines, and the hash of the file is another one.
file(COPY_FILE "${variation}/requirements.json" "${base}/bench/requirements.json")
solver(version "ngspice-46+")
other_input("another version" solver)
solver()
file(APPEND "${base}/project/dual-follower.kicad_sch" "\n")
other_input("another design" design)
fresh()
refuse_study("no earlier study" 2 unreadable_replay --replay "${base}/empty")
# FROM TO: a changed table of the earlier study.
function(damage from to)
  file(READ "${base}/pass/samples.csv" table)
  string(FIND "${table}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("the table has no text ${from}")
  endif()
  string(REPLACE "${from}" "${to}" table "${table}")
  # file(WRITE) would also change the ends of the lines on Windows.
  file(CONFIGURE OUTPUT "${base}/damaged/samples.csv" CONTENT "${table}" @ONLY
    NEWLINE_STYLE LF)
endfunction()
function(damaged from to)
  damage("${from}" "${to}")
  refuse_study("damaged '${from}'" 2 invalid_replay --replay "${base}/damaged")
endfunction()
damaged("\n7,pass," "\n8,pass,")
damaged("\n30,pass,none," "\n30,pass,above_max,")
damaged("executed=30" "executed=29")
damaged("requested=30" "requested=31")
damaged("variation-samples.v1" "variation-samples.v2")
damaged("R202[kohm]" "R203[kohm]")
damaged("R202[kohm]" "R202[ohm]")
# A changed value is a difference.
file(STRINGS "${base}/pass/samples.csv" lines REGEX "^9,")
string(REGEX MATCH "^9,pass,none,2\\.[0-9][0-9]" from "${lines}")
damage("${from}" "9,pass,none,2.41")
study("changed table" 3 incomplete complete --replay "${base}/damaged")
cp_json_assert_eq("${out}" "different" "changed table" replay state)
cp_json_assert_eq("${out}" "1" "changed table" replay different)
cp_json_assert_eq("${out}" "9" "changed table" replay first_different)
# The value is the same and the margin is not.
string(REGEX MATCH "^9,pass,none,[0-9.]+,V,0\\.[0-9]" from "${lines}")
string(REGEX REPLACE "[0-9]$" "3" to "${from}")
damage("${from}" "${to}")
study("changed margin" 3 incomplete complete --replay "${base}/damaged")
cp_json_assert_eq("${out}" "different" "changed margin" replay state)
cp_json_assert_eq("${out}" "9" "changed margin" replay first_different)
damage("kicad=${kicad_text}" "kicad=KiCad%2010.0.7")
refuse_study("another KiCad" 2 replay_input_changed --replay "${base}/damaged")
cp_json_assert_match("${out}" "member: kicad$" "another KiCad" error message)
# A bench with another hash is refused also without an earlier study.
cp_schem_edit("${base}/bench/bench.json" "\"revision\": \"A\"" "\"revision\": \"B\"")
refuse_study("another bench" 2 bench_changed)

# Violations and missing results

# Each sample is inside the limits, but two corners are not: 5.1 V with R201 at
# its lower end and R202 at its upper end, for each temperature.
fresh_study(requirements.json "\"value\": 2.6" "\"value\": 2.55")
file(COPY "${base}/reviewed/study.json" DESTINATION "${base}/bench")
study("failed corner" 3 fail complete)
count_is("failed corner" passed 30)
cp_json_assert_eq("${out}" "fail" "failed corner" corners verdict)
cp_json_assert_eq("${out}" "2" "failed corner" corners violated)
number_is("failed corner" 1000000 0 yield estimate)

# Limits that some samples violate. The review has no effect on a violation.
fresh_study(requirements.json "\"value\": 2.6" "\"value\": 2.505")
study("violation" 3 fail complete)
values_are_right("violation" 1 2400000 2505000)
string(JSON violated GET "${out}" samples violated)
if(violated LESS 5)
  cp_fail("violation: only ${violated} samples")
endif()
count_is("violation" without_value 0)
cp_json_assert_eq("${out}" "${violated}" "violation" samples reasons above_max)
cp_json_assert_eq("${out}" "above_max" "violation" samples not_passed 0 reason)
cp_json_assert_eq("${out}" "fail" "violation" sensitivity 0 at_min state)

# The unit of a limit has no effect on the samples. With the limits 2400 mV and
# 0.0026 kV, a value in kV would lose three digits.
function(limits_of min min_unit max max_unit)
  fresh_study(requirements.json "\"value\": 2.4,
          \"unit\": \"V\"" "\"value\": ${min},
          \"unit\": \"${min_unit}\"" requirements.json "\"value\": 2.6,
          \"unit\": \"V\"" "\"value\": ${max},
          \"unit\": \"${max_unit}\"")
endfunction()
limits_of(2400 mV 2600 mV)
study("one unit" 3 incomplete complete)
set(one_unit "${out}")
read_samples("${base}/output/new" lines)
limits_of(2400 mV 0.0026 kV)
study("two units" 3 incomplete complete)
read_samples("${base}/output/new" others)
cp_assert_eq("${others}" "${lines}" "two units: samples")
foreach(member IN ITEMS measured margin nominal sensitivity samples)
  string(JSON expected GET "${one_unit}" ${member})
  string(JSON found GET "${out}" ${member})
  if(member STREQUAL "samples")
    string(JSON expected REMOVE "${expected}" hash)
    string(JSON found REMOVE "${found}" hash)
  endif()
  cp_assert_eq("${found}" "${expected}" "two units: ${member}")
endforeach()
cp_json_assert_eq("${out}" "mV" "two units" measured unit)
cp_json_assert_eq("${out}" "kV" "two units" test limits max unit)
# Each value is that of the study in V, with three more digits.
read_samples("${base}/pass" others)
foreach(line other IN ZIP_LISTS lines others)
  string(REPLACE "," ";" line "${line}")
  string(REPLACE "," ";" other "${other}")
  foreach(field IN ITEMS 3 5)
    list(GET line ${field} value)
    list(GET other ${field} expected)
    micro("${value}" value)
    micro("${expected}" expected)
    math(EXPR difference "${value} - ${expected} * 1000")
    if(difference GREATER 500 OR difference LESS -500)
      cp_fail("two units: ${value} is not ${expected} V: ${line}")
    endif()
  endforeach()
endforeach()
file(REMOVE_RECURSE "${base}/units")
file(RENAME "${base}/output/new" "${base}/units")
study("replay in two units" 3 incomplete complete --replay "${base}/units")
cp_json_assert_eq("${out}" "equal" "replay in two units" replay state)
solver(offset 0.00002)
study("difference in two units" 3 incomplete complete --replay "${base}/units")
cp_json_assert_eq("${out}" "different" "difference in two units" replay state)
cp_json_assert_eq("${out}" "30" "difference in two units" replay different)
solver()
fresh_study(study.json "\"value\": 0.01," "\"value\": 0.0001,")
refuse_study("small tolerance" 2 tolerance_too_small)

# A part of another circuit does not change this output.
fresh_study()
cp_schem_edit("${base}/bench/study.json" "\n  ],\n  \"correlation\"" ",
    {\"component\": \"R301\", \"unit\": \"kohm\", \"nominal\": 10, \"min\": 9.9,
     \"max\": 10.1, \"distribution\": {\"kind\": \"uniform\"}, \"evidence\": \"An example.\"}
  ],\n  \"correlation\"")
study("no change" 3 incomplete complete)
values_are_right("no change" 1 2400000 2600000)
cp_json_assert_eq("${out}" "R301" "no change" sensitivity 2 component)
cp_json_assert_eq("${out}" "0" "no change" sensitivity 2 change value)
cp_assert_match("${out}" "a millionth of its unit: R301\\." "no change: note")

# One limit, a test that varies only one of the parts, and a method of another
# simulator. The notes name what did not run.
fresh_study(requirements.json "\"min\": {
          \"value\": 2.4,
          \"unit\": \"V\"
        }," " "
  requirements.json "\"name\": \"bench:output-voltage\",
          \"kind\": \"bench\"" "\"name\": \"openmodelica:dc\",
          \"kind\": \"simulation\""
  bench.json "\"R201\",
        \"R202\"" "\"R201\"")
file(REMOVE_RECURSE "${base}/output/new")
accept_bench()
study("notes" 3 incomplete complete)
values_are_right("notes" 1 0 2600000)
cp_json_assert_eq("${out}" "9" "notes" corners runs)
cp_json_length("${out}" methods required_methods)
cp_assert_eq("${methods}" "0" "notes: required methods")
cp_assert_match("${out}" "no corners for these parameters: R202\\." "notes: corners")
cp_assert_match("${out}" "they stay necessary: openmodelica:dc\\." "notes: simulators")

# Two parts that change together change the output less.
fresh_study(study.json "\"assumption\": \"independent\"," "\"assumption\": \"correlated\",
    \"pairs\": [{\"between\": [\"R201\", \"R202\"], \"coefficient\": 0.95}],")
study("correlated" 3 incomplete complete)
values_are_right("correlated" 1 2400000 2600000)
cp_json_assert_eq("${out}" "R202" "correlated" study correlation pairs 0 between 1)
number_is("correlated" 950000 0 study correlation pairs 0 coefficient)
string(JSON together GET "${out}" measured standard_deviation)
if(NOT together LESS independent)
  cp_fail("correlated: ${together} is not less than ${independent}")
endif()

# The solver finds no result for a part of the samples. Each stays in the
# table, and none has another sample in its place.
fresh_study()
file(COPY "${base}/reviewed/study.json" DESTINATION "${base}/bench")
solver(fail "10050 10099.999999")
study("no convergence" 3 incomplete complete)
values_are_right("no convergence" 1 2400000 2600000)
read_samples("${base}/output/new" lines)
read_samples("${base}/pass" others)
set(lost 0)
foreach(line other IN ZIP_LISTS lines others)
  string(REGEX MATCH "[0-9.]+,[0-9.]+$" values "${line}")
  string(REGEX MATCH "[0-9.]+,[0-9.]+$" expected "${other}")
  cp_assert_eq("${values}" "${expected}" "no convergence: parameters")
  if(line MATCHES "not_checked,not_converged,,,,,")
    math(EXPR lost "${lost} + 1")
    if(values LESS 10.05)
      cp_fail("no convergence: another sample is lost: ${line}")
    endif()
  else()
    cp_assert_eq("${line}" "${other}" "no convergence: other samples")
  endif()
endforeach()
if(lost LESS 3)
  cp_fail("no convergence: only ${lost} samples")
endif()
count_is("no convergence" without_value ${lost})
cp_json_assert_off("${out}" "no convergence: complete" complete)
cp_json_assert_eq("${out}" "${lost}" "no convergence" samples reasons not_converged)
cp_json_assert_eq("${out}" "pass" "no convergence" corners verdict)
math(EXPR estimate "((30 - ${lost}) * 2000000 + 30) / 60")
number_is("no convergence" "${estimate}" 0 yield estimate)
number_is("no convergence" 1000000 0 yield high)
string(JSON low GET "${out}" yield low)
if(NOT low LESS 0.85)
  cp_fail("no convergence: the lower end of the yield is ${low}")
endif()

# A bound without a result has no rank, and it is the last item.
solver(fail "10099.9 10100.1")
study("lost bound" 3 incomplete complete)
cp_json_assert_eq("${out}" "R202" "lost bound" sensitivity 0 component)
cp_json_assert_eq("${out}" "1" "lost bound" sensitivity 0 rank)
cp_json_assert_eq("${out}" "R201" "lost bound" sensitivity 1 component)
foreach(name IN ITEMS rank change)
  cp_json_type(kind error "${out}" sensitivity 1 ${name})
  cp_assert_eq("${kind}" "NULL" "lost bound: ${name}")
endforeach()
cp_json_assert_eq("${out}" "incomplete" "lost bound" corners verdict)
solver(fail "9999.9 10000.1")
study("lost nominal" 3 incomplete complete)
cp_json_assert_eq("${out}" "not_converged" "lost nominal" nominal reason)
count_is("lost nominal" passed 30)

# One sample is too slow. The others run. On a slow computer, another run can also
# need more than the limit. Then the report is correct too, and the case repeats
# with a longer limit.
only_sample(3 range)
foreach(limit IN ITEMS 4000 8000 16000)
  solver(sleep "${range}")
  set(program_env ${normal_env} "COPPERLINE_SIM_TIMEOUT_MS=${limit}")
  study("timeout" 3 incomplete complete)
  string(JSON count GET "${out}" samples without_value)
  cp_json_assert_eq("${out}" "${count}" "timeout" samples reasons timeout)
  if(count EQUAL 1)
    break()
  endif()
endforeach()
count_is("timeout" without_value 1)
count_is("timeout" passed 29)
cp_json_assert_eq("${out}" "3" "timeout" samples not_passed 0 sample)
cp_json_assert_eq("${out}" "timeout" "timeout" samples not_passed 0 reason)
set(program_env ${normal_env})
solver()

# A part without a model: nothing runs, and each sample has the reason.
fresh_study(bench.json "\"reference\": \"R302\",
      \"path\": \"/9d9cc497-5188-5798-98a3-64cb51260943/50f72d94-0d86-5b6a-b4f1-2e8265bc0383/11ed9435-c314-53e3-9062-cbaafb5f92e9\",
      \"kind\": \"resistor\",
      \"tolerance_percent\": 1
    },
    {
      \"reference\": \"U1\"" "\"reference\": \"U1\"")
refuse_study("changed bench" 2 bench_changed)
accept_bench()
cp_json_assert_eq("${text}" "missing_model" "missing model" tests 0 runs 0 reason)
study("missing model" 3 incomplete complete)
count_is("missing model" without_value 30)
cp_json_assert_eq("${out}" "missing_model" "missing model" nominal reason)
cp_json_assert_eq("${out}" "no_model" "missing model" yield_reason)
cp_json_type(kind error "${out}" yield)
cp_assert_eq("${kind}" "NULL" "missing model: yield")
cp_json_assert_eq("${out}" "30" "missing model" samples reasons missing_model)
cp_json_type(kind error "${out}" measured)
cp_assert_eq("${kind}" "NULL" "missing model: measured")

# Reviews

fresh_study()
file(COPY "${base}/reviewed/study.json" DESTINATION "${base}/bench")
cp_schem_edit("${base}/bench/study.json" "An assumed measurement" "A measurement")
study("stale review" 3 incomplete complete)
cp_json_assert_eq("${out}" "stale" "stale review" study review)
cp_json_assert_eq("${out}" "unreviewed" "stale review" yield_reason)
cp_json_assert_on("${out}" "stale review: complete" complete)
count_is("stale review" passed 30)

# A load mode is not a value of the study.
fresh_study(requirements.json "{
              \"name\": \"supply\",
              \"min\": 4.9," "{\"name\": \"load\", \"kind\": \"load_mode\", \"mode\": \"peak\"},
            {
              \"name\": \"supply\",
              \"min\": 4.9,")
file(COPY "${base}/reviewed/study.json" DESTINATION "${base}/bench")
study("load mode" 0 pass complete)

# Stop

fresh_study()
file(COPY "${base}/reviewed/study.json" DESTINATION "${base}/bench")

# The study has 1 nominal run, 4 runs of the sensitivity and 30 samples.
foreach(item IN ITEMS "0=0" "3=0" "12=7" "34=29")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 after)
  list(GET item 1 executed)
  fault_program("COPPERLINE_TEST_CANCEL_AFTER=${after}")
  study("cancel after ${after}" 3 incomplete cancelled)
  math(EXPR left "30 - ${executed}")
  count_is("cancel after ${after}" run ${executed})
  count_is("cancel after ${after}" passed ${executed})
  count_is("cancel after ${after}" not_run ${left})
  cp_json_assert_eq("${out}" "${left}" "cancel" samples reasons not_run)
  cp_json_assert_off("${out}" "cancel after ${after}: complete" complete)
  cp_json_assert_eq("${out}" "cancelled" "cancel after ${after}" yield_reason)
  cp_json_type(kind error "${out}" yield)
  cp_assert_eq("${kind}" "NULL" "cancel after ${after}: yield")
  cp_json_assert_eq("${out}" "pass" "cancel after ${after}" corners verdict)
  if(after EQUAL 0)
    cp_json_assert_eq("${out}" "not_run" "cancel at the start" nominal reason)
    cp_json_type(kind error "${out}" sensitivity 0 rank)
    cp_assert_eq("${kind}" "NULL" "cancel at the start: rank")
  elseif(after EQUAL 3)
    cp_json_assert_eq("${out}" "1" "cancel in the sensitivity" sensitivity 0 rank)
    cp_json_assert_eq("${out}" "not_run" "cancel in the sensitivity"
      sensitivity 1 at_min reason)
  elseif(after EQUAL 12)
    file(REMOVE_RECURSE "${base}/cancelled")
    file(RENAME "${base}/output/new" "${base}/cancelled")
  endif()
endforeach()
# The signal came after the last sample, so nothing is missing.
fault_program("COPPERLINE_TEST_CANCEL_AFTER=35")
study("signal after the end" 0 pass complete)
# A simulation that ran is a result, also if the user stops the study then.
only_sample(6 range)
solver(fail "${range}")
fault_program("COPPERLINE_TEST_CANCEL_AFTER=11")
study("cancel a run" 3 incomplete cancelled)
count_is("cancel a run" run 6)
count_is("cancel a run" without_value 1)
cp_json_assert_eq("${out}" "1" "cancel a run" samples reasons not_converged)
cp_json_assert_eq("${out}" "6" "cancel a run" samples not_passed 0 sample)
solver()
# The user can stop the corners too.
fault_program("COPPERLINE_TEST_CANCEL_CORNERS=5")
study("cancel in the corners" 3 incomplete cancelled)
cp_json_assert_eq("${out}" "12" "cancel in the corners" corners without_result)
count_is("cancel in the corners" not_run 30)
# A violation stays a violation.
cp_schem_edit("${base}/bench/requirements.json" "\"value\": 2.6" "\"value\": 2.505")
fault_program("COPPERLINE_TEST_CANCEL_AFTER=12")
study("violation before the end" 3 fail cancelled)
file(COPY_FILE "${variation}/requirements.json" "${base}/bench/requirements.json")

# The time of all simulations ends in sample 8. On a slow computer, it can end in
# an earlier sample. Then the report is correct too, and the case repeats with more
# time. The first time is always too short: one simulation uses it.
foreach(total IN ITEMS 3000 5000 10000 20000)
  set(number 8)
  if(total EQUAL 3000)
    set(number 1)
  endif()
  only_sample(${number} range)
  solver(sleep "${range}")
  fault_program("COPPERLINE_SIM_TIMEOUT_MS=60000"
    "COPPERLINE_TEST_SIM_TOTAL_MS=${total}")
  study("time limit" 3 incomplete time_limit)
  string(JSON count GET "${out}" samples run)
  if(count GREATER 7)
    cp_fail("time limit: ${count} samples ran")
  endif()
  count_is("time limit" passed ${count})
  math(EXPR rest "30 - ${count}")
  count_is("time limit" not_run ${rest})
  if(count EQUAL 7)
    break()
  endif()
endforeach()
count_is("time limit" run 7)
count_is("time limit" passed 7)
count_is("time limit" not_run 23)
cp_json_assert_eq("${out}" "time_limit" "time limit" yield_reason)
solver()

# The released program ignores the variables of the tests.
released_program()
list(APPEND program_env "COPPERLINE_TEST_CANCEL_AFTER=0"
  "COPPERLINE_TEST_CANCEL_CORNERS=0" "COPPERLINE_TEST_SIM_TOTAL_MS=1")
study("released program" 0 pass complete)
released_program()

# A study that is not complete cannot show that a replay is equal.
study("replay of a cancelled study" 3 incomplete complete
  --replay "${base}/cancelled")
cp_json_assert_eq("${out}" "incomplete" "cancelled" replay state)
cp_json_assert_eq("${out}" "7" "cancelled" replay compared)
cp_json_assert_off("${out}" "replay of a cancelled study: complete" complete)

# Real signals of another process, while the simulator of sample 5 runs. Each
# study is published, no simulator runs after it, and no private file stays.
if(UNIX)
  only_sample(5 range)
  # A burst sends hundreds of signals without a pause. It finds a handler that is
  # lost for a moment.
  foreach(signals IN ITEMS "INT" "TERM" "HUP" "INT INT" "TERM INT TERM"
      "burst TERM" "burst INT" "burst TERM INT HUP")
    solver(slow "${range}")
    set(program_env ${normal_env} "PATH=$ENV{PATH}")
    set(launcher sh "${SCRIPTS}/variation_signal.sh" "${stub}/stub-asleep"
      "${signals}" "${base}/ngspice/ngspice")
    study("signal ${signals}" 3 incomplete cancelled)
    count_is("signal ${signals}" run 5)
    count_is("signal ${signals}" passed 5)
  endforeach()
  # The solver finds no result during the signal. The sample is not lost.
  solver(slow "${range}" fail "${range}")
  study("signal without convergence" 3 incomplete cancelled)
  count_is("signal without convergence" run 5)
  count_is("signal without convergence" passed 4)
  count_is("signal without convergence" without_value 1)
  count_is("signal without convergence" not_run 25)
  cp_json_assert_eq("${out}" "1" "signal without convergence" samples reasons
    not_converged)
  cp_json_assert_eq("${out}" "5" "signal without convergence" samples
    not_passed 0 sample)
  # The caller ignores the signal, for example in a background process.
  solver(slow "${range}")
  list(REMOVE_AT launcher 3)
  list(INSERT launcher 3 "ignored INT")
  study("ignored signal" 0 pass complete)
  set(launcher "")
  solver()

  # KiCad hangs before the first simulation. The signal then has its normal
  # effect: it ends the command, and KiCad does not run after it.
  file(WRITE "${base}/stub/bin/stub-hang-descendant" "hang\n")
  file(REMOVE_RECURSE "${base}/output")
  file(MAKE_DIRECTORY "${base}/output" "${base}/ended")
  foreach(signal IN ITEMS "INT=130" "TERM=143")
    string(REPLACE "=" ";" signal "${signal}")
    list(GET signal 0 name)
    list(GET signal 1 status)
    cp_run("${base}/cwd" text err result "${CMAKE_COMMAND}" -E env
      ${program_env} "TMPDIR=${base}/ended" "COPPERLINE_KICAD_TIMEOUT_MS=60000"
      "COPPERLINE_TEST_WORKER_PID=${base}/worker"
      sh "${SCRIPTS}/variation_signal.sh" "${base}/worker" "${name}"
      "${base}/stub/bin/kicad-cli" "${CLI}" simulate variation
      "${base}/project" --study "${base}/bench/study.json"
      --bench "${base}/bench/bench.json"
      --requirements "${base}/bench/requirements.json"
      --output "${base}/output/new")
    cp_assert_eq("${result}" "${status}" "signal at KiCad: exit ${text}${err}")
    cp_assert_eq("${text}" "" "signal at KiCad: report")
    cp_assert_absent("${base}/output/new" "signal at KiCad")
  endforeach()
  file(REMOVE "${base}/stub/bin/stub-hang-descendant")
  released_program()
endif()

# Refused before the first simulation

foreach(item IN ITEMS
    "limit_exceeded|\"runs\": 30|\"runs\": 1001"
    "invalid_value|\"runs\": 30|\"runs\": 0"
    "missing_member|\"runs\": 30,|"
    "unknown_member|\"runs\": 30,|\"runs\": 30, \"limit\": 1,"
    "nominal_changed|\"nominal\": 10,|\"nominal\": 10.01,"
    "bounds_outside_tolerance|\"max\": 10.1,|\"max\": 10.2,"
    "condition_outside_range|\"value\": 5,|\"value\": 5.2,"
    "unknown_test|\"test\": \"dc\"|\"test\": \"dd\""
    "missing_parameter|\"component\": \"R202\"|\"component\": \"R301\"")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 reason)
  list(GET item 1 from)
  list(GET item 2 to)
  fresh_study(study.json "${from}" "${to}")
  refuse_study("${to}" 2 ${reason})
endforeach()
fresh_study()
file(REMOVE "${base}/bench/study.json")
refuse_study("no study" 2 unreadable_study)
cp_json_type(kind error "${out}" study)
cp_assert_eq("${kind}" "NULL" "no study")
fresh_study()
refuse_study("repeated option" 2 usage --bench "${base}/bench/bench.json")
cp_run("${base}/cwd" text err result "${CLI}" simulate variation "${base}/project")
cp_assert_eq("${result}" "2" "missing options: exit")
cp_json_assert_eq("${text}" "usage" "missing options" error reason)
foreach(path IN ITEMS "a\"b" "a\tb")
  cp_run("${base}/cwd" text err result "${CLI}" simulate variation
    "${base}/project" --study "${path}")
  cp_assert_eq("${result}" "2" "path: exit")
  cp_json_assert_match("${text}" "quotation mark" "path" error message)
  cp_run("${base}/cwd" text err result "${CLI}" simulate variation "${path}")
  cp_assert_eq("${result}" "2" "project path: exit")
  cp_json_assert_match("${text}" "quotation mark" "project path" error message)
endforeach()
cp_run("${base}/cwd" text err result "${CLI}" simulate variation --help)
cp_assert_eq("${result}" "0" "help: exit")
cp_assert_match("${text}" "--replay" "help")
file(WRITE "${stub}/stub-version" "another program")
refuse_study("not ngspice" 7 invalid_simulator)
