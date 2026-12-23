# Ticket #23 with the pinned KiCad 10 and a real ngspice.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
foreach(required CLI REAL_KICAD_CLI REAL_KICAD_SHARE REAL_NGSPICE)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/variation-real")
include("${SCRIPTS}/variation_helpers.cmake" NO_POLICY_SCOPE)
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/tmp" "${base}/home"
  "${base}/spice")
file(COPY "${FIXTURES}/schematic-check/project" DESTINATION "${base}")
set(launcher "")
set(program_env "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
  "COPPERLINE_KICAD_TIMEOUT_MS=60000" "HOME=${base}/home"
  "COPPERLINE_NGSPICE=${REAL_NGSPICE}" "COPPERLINE_SIM_TIMEOUT_MS=30000")

# The gain of the amplifier in the model is 100000, so the output is 25 uV below
# the output of the divider.
set(room 40)
fresh_study(study.json "\"runs\": 30" "\"runs\": 100")
accept_study("pass" incomplete)
study("pass" 0 pass complete)
count_is("pass" passed 100)
values_are_right("pass" ${room} 2400000 2600000)
number_is("pass" 2500000 ${room} nominal measured value)
# 5 V x 10 / (9.9 + 10) and 5 V x 10 / (10.1 + 10).
change_is("pass" 1 R201 2512563 2487562 ${room})
change_is("pass" 2 R202 2493734 2506234 ${room})
# The 100th root of 0.025.
number_is("pass" 963783 1 yield low)
cp_json_assert_eq("${out}" "ngspice 42" "pass" identity solver)
string(JSON independent GET "${out}" measured standard_deviation)
file(RENAME "${base}/output/new" "${base}/earlier")

study("replay" 0 pass complete --replay "${base}/earlier")
cp_json_assert_eq("${out}" "equal" "replay" replay state)
cp_json_assert_eq("${out}" "100" "replay" replay compared)

cp_schem_edit("${base}/bench/requirements.json" "\"value\": 2.6" "\"value\": 2.505")
study("violation" 3 fail complete)
values_are_right("violation" ${room} 2400000 2505000)
string(JSON violated GET "${out}" samples violated)
if(violated LESS 10)
  cp_fail("violation: only ${violated} samples")
endif()

# Parts that change together change the ratio less.
fresh_study(study.json "\"runs\": 30" "\"runs\": 100"
  study.json "\"assumption\": \"independent\"," "\"assumption\": \"correlated\",
    \"pairs\": [{\"between\": [\"R201\", \"R202\"], \"coefficient\": 0.95}],")
study("correlated" 3 incomplete complete)
count_is("correlated" passed 100)
values_are_right("correlated" ${room} 2400000 2600000)
string(JSON together GET "${out}" measured standard_deviation)
if(NOT together LESS independent)
  cp_fail("correlated: ${together} is not less than ${independent}")
endif()
