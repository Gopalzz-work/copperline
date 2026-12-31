# The installed command checks each rail fixture. The expected numbers are those
# of fixtures/rails/README.md, which a person can calculate again.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

if(NOT DEFINED CLI OR NOT DEFINED FIXTURES OR NOT DEFINED WORK)
  message(FATAL_ERROR "CLI, FIXTURES and WORK are required")
endif()
set(base "${WORK}/rail-check")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
file(COPY "${FIXTURES}/rails" DESTINATION "${base}")
set(rails "${base}/rails")
cp_snapshot("${rails}" before)
set(check_count 0)

# Run the command without a KiCad installation and require the exit status.
function(rail_run label expected)
  cp_run("${base}/cwd" out err status "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "${CLI}" check rails
    ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${status}" "${expected}" "${label}: exit status")
  set(report "${out}" PARENT_SCOPE)
  math(EXPR check_count "${check_count}+1")
  set(check_count "${check_count}" PARENT_SCOPE)
endfunction()

# Require one result: ID STATE REASON VALUE LIMIT MARGIN. A minus sign is an
# absent value. limit_name is limit_max or limit_min.
function(expect_rail id state reason limit_name value limit margin)
  string(JSON count LENGTH "${report}" results)
  set(index 0)
  while(index LESS count)
    string(JSON found GET "${report}" results ${index} id)
    if(found STREQUAL id)
      cp_json_assert_eq("${report}" "${state}" "${id}" results ${index} state)
      if(NOT reason STREQUAL "-")
        cp_json_assert_eq("${report}" "${reason}" "${id}" results ${index}
          reason)
      endif()
      if(NOT value STREQUAL "-")
        cp_json_assert_eq("${report}" "${value}" "${id}" results ${index} value)
        cp_json_assert_eq("${report}" "${limit}" "${id}" results ${index}
          ${limit_name})
        cp_json_assert_eq("${report}" "${margin}" "${id}" results ${index}
          margin)
      endif()
      return()
    endif()
    math(EXPR index "${index}+1")
  endwhile()
  cp_fail("the report has no result ${id}")
endfunction()

function(expect_counts label pass fail not_checked not_applicable)
  foreach(name IN ITEMS pass fail not_checked not_applicable)
    cp_json_assert_eq("${report}" "${${name}}" "${label}: ${name}" counts
      ${name})
  endforeach()
  cp_json_assert_off("${report}" "${label}: verified" design_verified)
  cp_json_assert_off("${report}" "${label}: changed" changed)
endfunction()

rail_run("nominal" 0 "${rails}/nominal.rails.json")
set(nominal "${report}")
expect_counts("nominal" 77 0 0 5)
cp_json_assert_on("${report}" "nominal" ok)
cp_json_assert_on("${report}" "nominal" complete)
cp_json_assert_eq("${report}" "copperline.rail-check.v1" "nominal" schema)
cp_json_assert_eq("${report}" "check_rails" "nominal" operation)
cp_json_assert_eq("${report}" "c_r9" "the part that is not fitted" not_fitted 0
  component)
string(JSON count LENGTH "${report}" not_fitted)
cp_assert_eq("${count}" "1" "parts that are not fitted")
string(JSON count LENGTH "${report}" not_checked)
if(count LESS 10)
  cp_fail("the report names only ${count} limits of the check")
endif()
expect_rail("rail:V3V3/worst_case/continuous" pass - limit_max
  "0.146 A" "0.3 A" "0.154 A")
expect_rail("rail:V3V3/worst_case/peak" pass - limit_max
  "0.206 A" "0.35 A" "0.144 A")
expect_rail("dropout:ldo/worst_case" pass - limit_min
  "1.384 V" "0.3 V" "1.084 V")
expect_rail("logic_high:HOST_TX/worst_case" pass - limit_min
  "2.4 V" "2.3562 V" "0.0438 V")
expect_rail("requirement:SEQ-01/worst_case" pass - limit_max
  "2 ms" "10 ms" "8 ms")
rail_run("repeated" 0 "${rails}/nominal.rails.json")
cp_assert_eq("${report}" "${nominal}" "the same input gives the same report")

rail_run("overload" 3 "${rails}/overload.rails.json")
cp_json_assert_off("${report}" "overload" ok)
expect_rail("rail:V3V3/worst_case/continuous" fail over_capacity limit_max
  "0.306 A" "0.3 A" "-0.006 A")
expect_rail("requirement:PWR-02/worst_case" fail outside_requirement limit_max
  "0.311 A" "0.25 A" "-0.061 A")
rail_run("logic mismatch" 3 "${rails}/logic-mismatch.rails.json")
expect_rail("logic_high:HOST_TX/worst_case" fail high_below_threshold limit_min
  "1.7 V" "2.3562 V" "-0.6562 V")
rail_run("missing rating" 3 "${rails}/missing-rating.rails.json")
cp_json_assert_off("${report}" "missing rating" complete)
expect_counts("missing rating" 73 0 4 5)
expect_rail("supply:sensors/c_u4/worst_case" not_checked absolute_maximum_only
  limit_max - - -)
cp_assert_match("${report}" "absolute maximum" "missing rating: message")
rail_run("back power" 3 "${rails}/back-power.rails.json")
expect_rail("back_power:HOST_TX/worst_case" fail back_power limit_max
  "3.3 V" "0.3 V" "-3 V")
rail_run("sequence" 3 "${rails}/sequence.rails.json")
expect_rail("sequence:sensors-before-logic/worst_case" fail sequence_order
  limit_min - - -)

# The result changes with a source file, and an old review does not pass.
file(READ "${rails}/nominal.rails.json" text)
string(REPLACE "all_coincide" "one_at_a_time" changed "${text}")
file(WRITE "${rails}/stale.rails.json" "${changed}")
rail_run("stale review" 3 "${rails}/stale.rails.json")
cp_json_assert_off("${report}" "stale review" complete)
expect_rail("rail:V5/worst_case/continuous" not_checked stale_review
  limit_max - - -)
file(REMOVE "${rails}/stale.rails.json")

# Invalid input gives a report and the exit status 2.
file(WRITE "${base}/broken.json" "{not json")
string(REPLACE "\"board.plan.json\"" "\"../rails/board.plan.json\"" escape
  "${text}")
file(WRITE "${rails}/escape.rails.json" "${escape}")
foreach(path IN ITEMS "${base}/broken.json" "${base}/absent.json"
    "${rails}/escape.rails.json")
  rail_run("invalid ${path}" 2 "${path}")
  cp_json_assert_off("${report}" "invalid" ok)
  cp_json_assert_off("${report}" "invalid" complete)
  cp_json_assert_type("${report}" "OBJECT" "invalid" error)
endforeach()
file(REMOVE "${rails}/escape.rails.json")
rail_run("no path" 2)
cp_json_assert_eq("${report}" "usage" "no path" error reason)
rail_run("unknown option" 2 --fast "${rails}/nominal.rails.json")
rail_run("two paths" 2 "${rails}/nominal.rails.json" "${rails}/overload.rails.json")
rail_run("help" 0 --help)
cp_assert_match("${report}" "does not verify the design" "help")

# The operator document explains each code and each assumption.
file(READ "${SOURCE_DIR}/engine/src/rail_text.c" codes)
file(READ "${SOURCE_DIR}/docs/rail-check.md" document)
string(REGEX MATCHALL "{\"[a-z_]+\"," codes "${codes}")
list(LENGTH codes code_count)
if(code_count LESS 70)
  cp_fail("only ${code_count} codes were found")
endif()
foreach(code IN LISTS codes)
  string(REGEX REPLACE "[^a-z_]" "" code "${code}")
  string(FIND "${document}" "| `${code}` |" position)
  if(position EQUAL -1)
    cp_fail("docs/rail-check.md does not explain ${code}")
  endif()
endforeach()

cp_snapshot("${rails}" after)
cp_assert_eq("${after}" "${before}" "the check changed its input")
if(check_count LESS 15)
  cp_fail("only ${check_count} commands ran")
endif()
message(STATUS "PASS installed_rail_check (${check_count} commands)")
