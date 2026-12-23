# F5: the same package against the JLCPCB profile, a stricter profile and a
# profile without one tolerance. Also the errors of a profile.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-profile")
set(p "${base}/package")
cp_fab_package("${p}")
set(limits board_length board_width board_thickness track_width clearance hole_size
  npth_hole_size slot_width via_diameter annular_width via_annular_width hole_to_hole
  via_hole_to_hole hole_clearance via_hole_clearance npth_hole_clearance inner_hole_clearance
  inner_via_hole_clearance edge_clearance silk_line_width silk_clearance plated_hole_tolerance)

cp_fab_check(3 "JLCPCB" "${p}")
cp_json_assert_eq("${report}" "JLCPCB FR-4" "JLCPCB" "profile" "process")
foreach(check IN LISTS limits)
  cp_fab_expect_state("${report}" "${check}" "pass" "JLCPCB")
endforeach()

# Each limit of the stricter profile is a little more than the board has.
cp_fab_run(3 "strict" check package "${p}" --profile "${fab_fixture}/profile-strict.json")
foreach(check IN LISTS limits ITEMS npth_hole_tolerance)
  cp_fab_expect_state("${report}" "${check}" "fail" "strict")
endforeach()
cp_fab_expect_failure("${report}" "board_thickness" "not_offered" "board" "" "strict")
cp_fab_expect_failure("${report}" "board_length" "above_limit" "board" "" "strict")
cp_fab_expect_failure("${report}" "track_width" "below_limit" "LED_A" "fab-mini-F_Cu.gtl" "strict")
cp_fab_expect_failure("${report}" "clearance" "below_limit" "VCC" "GND" "strict")
string(JSON count LENGTH "${report}" "failures")
math(EXPR last "${count}-1")
foreach(i RANGE ${last})
  string(JSON check GET "${report}" "failures" ${i} "check")
  if("${check}" STREQUAL "npth_hole_size")
    cp_json_assert_eq("${report}" "2.5" "limit of the hole" "failures" ${i} "limit")
    if(NOT "${report}" MATCHES "\"measured\":2[.]2,\"limit\":2[.]5")
      message(FATAL_ERROR "The measured hole is not in the report: ${report}")
    endif()
  endif()
endforeach()

# Only the field without a value is not checked. No other profile fills the gap.
cp_fab_run(3 "no tolerance" check package "${p}" --profile "${fab_fixture}/profile-no-tolerance.json")
cp_json_assert_on("${report}" "no tolerance" "ok")
cp_fab_expect_reason("${report}" "plated_hole_tolerance" "missing_limit" "plated_hole_tolerance"
  "no tolerance")
list(REMOVE_ITEM limits plated_hole_tolerance)
foreach(check IN LISTS limits ITEMS npth_hole_tolerance)
  cp_fab_expect_state("${report}" "${check}" "pass" "no tolerance")
endforeach()

# A profile for other boards does not judge this one.
file(READ "${fab_fixture}/profile-strict.json" text)
string(REPLACE "\"layers_min\": 1" "\"layers_min\": 6" text "${text}")
file(WRITE "${base}/other-board.json" "${text}")
cp_fab_run(3 "other board" check package "${p}" --profile "${base}/other-board.json")
foreach(check track_width clearance hole_size edge_clearance)
  cp_fab_expect_state("${report}" "${check}" "not_checked" "other board")
endforeach()

# check fab-profile lists the limits that a profile does not state.
cp_fab_run(0 "profile" check fab-profile "${fab_jlcpcb}")
cp_json_assert_eq("${report}" "copperline.fab-profile-check.v1" "profile" "schema")
cp_json_assert_match("${report}" "\"npth_hole_tolerance\"" "missing limits")
cp_fab_run(0 "strict profile" check fab-profile "${fab_fixture}/profile-strict.json")
cp_json_assert_eq("${report}" "[]" "no gap" "boards" 0 "missing_limits")

# Each value needs a source, a date and evidence.
foreach(change
    "\"source\": \"data-sheet\"|\"source\": \"other\""
    "\"read\": \"2026-12-23\"|\"read\": \"yesterday\""
    "\"read\": \"2026-12-23\"|\"read\": \"2026-13-23\""
    "\"evidence\": \"Fixture value\"|\"evidence\": \"\""
    "\"unit\": \"mm\"|\"unit\": \"inch\""
    "\"min\": 0.3|\"min\": \"0.3\""
    "\"min\": 0.3|\"min\": -0.3"
    "\"min\": 0.3|\"min\": 0.3, \"maximum\": 1"
    "\"id\": \"clearance\"|\"id\": \"track_width\""
    "\"id\": \"clearance\"|\"id\": \"clearence\""
    "\"plus\": 0.6|\"min\": 0.6"
    "\"max\": 25|\"max\": 2"
    "\"layers_min\": 1|\"layers_min\": 9"
    "\"schema\": \"copperline.fab-profile.v1\"|\"schema\": \"copperline.fab-profile.v2\""
    "\"process\": \"Strict fixture process\"|\"process\": \"\"")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  file(COPY_FILE "${fab_fixture}/profile-strict.json" "${base}/bad.json")
  cp_fab_change("${base}/bad.json" "${old}" "${new}")
  cp_fab_expect_error("invalid_document" "profile with ${new}" check fab-profile "${base}/bad.json")
endforeach()
cp_fab_expect_error("invalid_document" "package with a bad profile" check package "${p}"
  --profile "${base}/bad.json")
message(STATUS "PASS installed_fab_profile")
