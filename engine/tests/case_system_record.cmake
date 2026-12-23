# Ticket #21: a new recording with the installed OpenModelica. A model with
# other values than the calculation by hand never changes the recorded files.
cmake_policy(SET CMP0054 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/system-record")
set(cp_run_seconds 180)
cp_make_empty("${base}")
file(COPY "${FIXTURES}/system-simulation" DESTINATION "${base}")
set(copy "${base}/system-simulation")
set(model "${copy}/RailSequence.mo")

function(record label expected)
  cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env
    "COPPERLINE_OMC=${REAL_OMC}" "${REAL_TESTS}" "${copy}" --record)
  if((expected STREQUAL "good" AND NOT result EQUAL 0)
     OR (expected STREQUAL "refused" AND result EQUAL 0))
    cp_fail("${label}: exit ${result}: ${out} ${err}")
  endif()
  # A timeout or a crash is no refusal of the values.
  if(expected STREQUAL "refused")
    cp_assert_match("${out}" "The recorded files are not changed[.]" "${label}")
  endif()
endfunction()

# Only the cases with a load step use this resistance, so the values of the
# cases before them are correct.
cp_snapshot("${copy}/recorded" before)
file(READ "${model}" text)
string(REPLACE "rStep5(unit=\"Ohm\") = 0.1" "rStep5(unit=\"Ohm\") = 0.2" wrong
  "${text}")
if(wrong STREQUAL text)
  cp_fail("The model does not have the text to change.")
endif()
file(WRITE "${model}" "${wrong}")
record("wrong model" refused)
cp_snapshot("${copy}/recorded" after)
cp_assert_unchanged("${before}" "${after}" "wrong model")

# The correct model gives the same bytes again. The recorded files can be from
# another version of omc, so the comparison is with a recording of this omc.
# real_openmodelica compares the recorded files with a tolerance.
file(WRITE "${model}" "${text}")
file(REMOVE "${copy}/recorded/run-0.csv")
record("correct model" good)
file(RENAME "${copy}/recorded/run-0.csv" "${base}/first.csv")
record("correct model again" good)
cp_assert_file_equal("${copy}/recorded/run-0.csv" "${base}/first.csv"
  "correct model")
message(STATUS "PASS real_openmodelica_record")
