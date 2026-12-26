# L11: only a reviewed record changes a rotation, and pin 1 stays on its pad.
# F2: two exports of one revision are equal after the removal of their dates.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-rotation")
set(p "${base}/package")
set(records "${fab_fixture}/rotations.json")
cp_fab_package("${p}")

cp_fab_run(3 "records" check rotations "${records}")
cp_json_assert_eq("${report}" "copperline.rotation-check.v1" "records" "schema")
cp_json_assert_eq("${report}" "Fixture assembly house" "records" "assembler")
cp_json_assert_eq("${report}" "Test fixture, not a person" "records" "records" 0 "reviewer")
foreach(i 0 1 2)
  cp_json_assert_on("${report}" "reviewed record ${i}" "records" ${i} "reviewed")
endforeach()
cp_json_assert_off("${report}" "record without a review" "records" 3 "reviewed")
string(JSON digest GET "${report}" "records" 3 "digest")

# The corrected file has the reviewed corrections. The other parts keep the
# rotation of KiCad and are listed.
cp_fab_run(3 "export" export placement "${p}/fab-mini-pos.csv" --rotations "${records}"
  --output "${base}/new.csv")
cp_json_assert_off("${report}" "export" "complete")
cp_json_assert_eq("${report}" "C1" "part without a review" "not_checked" 0 "reference")
cp_json_assert_eq("${report}" "J2" "part without a record" "not_checked" 1 "reference")
cp_json_assert_eq("${report}" "D1" "corrected part" "reviewed" 0 "reference")
cp_json_assert_eq("${report}" "180" "correction" "reviewed" 0 "correction")
file(READ "${base}/new.csv" text)
string(CONCAT expected "Designator,Val,Package,Mid X,Mid Y,Rotation,Layer\n"
  "\"C1\",\"100n\",\"C_0603\",12.000000,-14.000000,180.000000,Bottom\n"
  "\"D1\",\"RED\",\"LED_0805\",20.000000,-8.000000,270.000000,Top\n"
  "\"J1\",\"IN\",\"Header_1x02\",5.000000,-10.000000,90.000000,Top\n"
  "\"J2\",\"TAB\",\"Tab\",24.000000,-14.000000,0.000000,Top\n"
  "\"R1\",\"330\",\"R_0603\",12.000000,-8.000000,0.000000,Top\n")
cp_assert_eq("${text}" "${expected}" "corrected placement file")
cp_fab_expect_error("output_exists" "no replacement" export placement "${p}/fab-mini-pos.csv"
  --rotations "${records}" --output "${base}/new.csv")
cp_fab_expect_error("invalid_output" "no directory" export placement "${p}/fab-mini-pos.csv"
  --rotations "${records}" --output "${base}/none/new.csv")
cp_fab_expect_error("invalid_placement" "not a placement file" export placement
  "${p}/fab-mini-bom.csv" --rotations "${records}" --output "${base}/other.csv")
# The corrected file has the columns of the assembler. Do not correct it again.
cp_fab_expect_error("invalid_placement" "second correction" export placement
  "${base}/new.csv" --rotations "${records}" --output "${base}/other.csv")
if(EXISTS "${base}/other.csv")
  message(FATAL_ERROR "A refused export has an output file")
endif()

# The corrected file agrees with the records and the pads of the Gerber files.
file(COPY_FILE "${base}/new.csv" "${p}/fab-mini-pos.csv")
cp_fab_check(3 "corrected" "${p}" --board "${fab_board}" --rotations "${records}")
cp_json_assert_on("${report}" "corrected" "ok")
cp_fab_expect_state("${report}" "placement" "pass" "corrected")
cp_fab_expect_state("${report}" "rotation" "not_checked" "corrected")
cp_fab_expect_reason("${report}" "rotation" "rotation_not_reviewed" "" "corrected")
string(FIND "${report}"
  "\"object\":\"Tab on the top\",\"other\":\"J2\",\"reason\":\"unknown_rotation\"" found)
if(found EQUAL -1)
  message(FATAL_ERROR "The part without a record is not in the list: ${report}")
endif()

# The file of KiCad without the corrections does not agree.
cp_fab_package("${p}")
cp_fab_check(3 "not corrected" "${p}" --rotations "${records}")
cp_fab_expect_failure("${report}" "rotation" "pin_1_mismatch" "D1" "LED_0805" "not corrected")
cp_fab_expect_failure("${report}" "rotation" "pin_1_mismatch" "J1" "Header_1x02" "not corrected")

# A person who reviews the last records makes the check complete.
file(READ "${records}" text)
set(tab "{\"footprint\":\"Tab\",\"side\":\"top\",\"correction\":0,\"pin\":\"1\",\"pin_angle\":0,\"turns\":\"counterclockwise\",\"source\":\"Fixture\",\"evidence\":\"Fixture\"}")
string(JSON text SET "${text}" "records" 4 "${tab}")
string(JSON text SET "${text}" "records" 3 "review"
  "{\"reviewer\":\"Test fixture, not a person\",\"date\":\"2026-12-23\",\"digest\":\"${digest}\"}")
file(WRITE "${base}/records.json" "${text}")
cp_fab_run(3 "new record" check rotations "${base}/records.json")
cp_json_assert_on("${report}" "new review" "records" 3 "reviewed")
string(JSON digest GET "${report}" "records" 4 "digest")
string(JSON text SET "${text}" "records" 4 "review"
  "{\"reviewer\":\"Test fixture, not a person\",\"date\":\"2026-12-23\",\"digest\":\"${digest}\"}")
file(WRITE "${base}/records.json" "${text}")
cp_fab_run(0 "all reviewed" check rotations "${base}/records.json")
cp_fab_run(0 "complete export" export placement "${p}/fab-mini-pos.csv"
  --rotations "${base}/records.json" --output "${base}/complete.csv")
cp_json_assert_on("${report}" "complete export" "complete")
file(COPY_FILE "${base}/complete.csv" "${p}/fab-mini-pos.csv")
cp_fab_check(3 "pin in the middle" "${p}" --board "${fab_board}" --rotations "${base}/records.json")
cp_fab_expect_reason("${report}" "rotation" "no_pin_direction" "J2" "pin in the middle")
file(READ "${p}/fab-mini-pos.csv" csv)
string(REGEX REPLACE "\"J2\"[^\n]*\n" "" csv "${csv}")
file(WRITE "${p}/fab-mini-pos.csv" "${csv}")
cp_fab_check(3 "all rotations" "${p}" --rotations "${base}/records.json")
cp_fab_expect_state("${report}" "rotation" "pass" "all rotations")

# A change after the review removes the review.
string(JSON text SET "${text}" "records" 0 "correction" "90")
file(WRITE "${base}/records.json" "${text}")
cp_fab_run(3 "changed record" check rotations "${base}/records.json")
cp_json_assert_off("${report}" "changed record" "records" 0 "reviewed")

# A review is for one assembler.
file(COPY_FILE "${records}" "${base}/records.json")
cp_fab_change("${base}/records.json" "Fixture assembly house" "Another assembly house")
cp_fab_run(3 "other assembler" check rotations "${base}/records.json")
foreach(i 0 1 2)
  cp_json_assert_off("${report}" "review of another assembler" "records" ${i} "reviewed")
endforeach()

# Two pads with the number of the pin give no direction.
cp_fab_package("${p}")
file(COPY_FILE "${base}/new.csv" "${p}/fab-mini-pos.csv")
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "%TO.P,D1,2*%" "%TO.P,D1,1*%")
cp_fab_check(3 "two pads with pin 1" "${p}" --rotations "${records}")
string(FIND "${report}" "\"object\":\"D1\",\"other\":\"LED_0805\",\"reason\":\"no_pin_direction\"" found)
if(found EQUAL -1)
  message(FATAL_ERROR "Two pads with one number give a direction: ${report}")
endif()

foreach(change
    "\"side\": \"top\"|\"side\": \"left\""
    "\"turns\": \"clockwise\"|\"turns\": \"both\""
    "\"correction\": 180|\"correction\": 400"
    "\"pin_angle\": 90|\"angle\": 90"
    "\"footprint\": \"R_0603\"|\"footprint\": \"LED_0805\""
    "\"date\": \"2026-12-23\"|\"date\": \"today\""
    "\"assembler\": \"Fixture assembly house\"|\"assembler\": \"\"")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  file(COPY_FILE "${records}" "${base}/bad.json")
  cp_fab_change("${base}/bad.json" "${old}" "${new}")
  cp_fab_expect_error("invalid_document" "records with ${new}" check rotations "${base}/bad.json")
endforeach()

# F2: only the dates are different.
cp_fab_package("${p}")
set(q "${base}/second")
cp_fab_package("${q}")
file(GLOB names RELATIVE "${q}" "${q}/*")
set(dated 0)
foreach(name IN LISTS names)
  file(READ "${q}/${name}" hex HEX)
  # 2026-12-23T and 2026-12-23 become another day.
  string(REPLACE "323032362d31322d3233" "323032372d30312d3031" changed "${hex}")
  if(NOT "${changed}" STREQUAL "${hex}" AND NOT name MATCHES "[.](png|pdf)$")
    file(READ "${q}/${name}" text)
    # Write both files, because Windows changes the ends of the lines.
    file(WRITE "${p}/${name}" "${text}")
    string(REPLACE "2026-12-23" "2027-01-01" text "${text}")
    file(WRITE "${q}/${name}" "${text}")
    math(EXPR dated "${dated}+1")
  endif()
endforeach()
if(dated LESS 12)
  message(FATAL_ERROR "Only ${dated} files have a date")
endif()
cp_fab_run(0 "same export" check same-package "${p}" "${q}")
cp_json_assert_eq("${report}" "20" "same export" "compared")
cp_json_assert_on("${report}" "same export" "ok")
cp_fab_change("${q}/fab-mini-PTH.drl" "X20.0Y-11.0" "X20.0Y-11.1")
file(REMOVE "${q}/fab-mini.d356")
file(WRITE "${q}/extra.txt" "extra\n")
cp_fab_run(3 "other export" check same-package "${p}" "${q}")
cp_json_assert_eq("${report}" "fab-mini-PTH.drl" "changed file" "differences" 0 "file")
cp_json_assert_eq("${report}" "content_differs" "changed file" "differences" 0 "code")
cp_json_assert_eq("${report}" "fab-mini.d356" "missing file" "differences" 1 "file")
cp_json_assert_eq("${report}" "missing_file" "missing file" "differences" 1 "code")
cp_json_assert_eq("${report}" "extra.txt" "added file" "differences" 2 "file")
# Only the date of a line is ignored, not the rest of the line or other lines.
function(cp_fab_one_change name old new label)
  cp_fab_package("${p}")
  cp_fab_package("${q}")
  cp_fab_change("${q}/${name}" "${old}" "${new}")
  cp_fab_run(3 "${label}" check same-package "${p}" "${q}")
  cp_json_assert_eq("${report}" "${name}" "${label}" "differences" 0 "file")
endfunction()
cp_fab_one_change("fab-mini-F_Cu.gtl" "G04 Created by KiCad (PCBNEW" "G04 Created by KiCad (PCBNEW 9" "version")
cp_fab_one_change("fab-mini-F_Cu.gtl" "M02*" "X1000000Y-1000000D03*G04 TF.CreationDate,*\nM02*" "copper before a comment")
cp_fab_one_change("fab-mini.step" "FILE_NAME('fab-mini.step'" "FILE_NAME('other.step'" "name of the model")
foreach(name p q)
  cp_fab_package("${${name}}")
endforeach()
file(READ "${p}/fab-mini-job.gbrjob" text)
string(REGEX REPLACE "[\n ]+" " " text "${text}")
file(WRITE "${p}/fab-mini-job.gbrjob" "${text}")
string(REPLACE "\"BoardThickness\": 1.6" "\"BoardThickness\": 0.8" text "${text}")
file(WRITE "${q}/fab-mini-job.gbrjob" "${text}")
cp_fab_run(3 "job file in one line" check same-package "${p}" "${q}")
cp_json_assert_eq("${report}" "fab-mini-job.gbrjob" "one line" "differences" 0 "file")
cp_fab_package("${p}")
cp_fab_package("${q}")
file(READ "${p}/fab-mini-F_Cu.gtl" text)
string(REPLACE "\n" "\r" text "${text}")
file(WRITE "${p}/fab-mini-F_Cu.gtl" "${text}")
string(REPLACE "D03*" "D02*" text "${text}")
file(WRITE "${q}/fab-mini-F_Cu.gtl" "${text}")
cp_fab_run(3 "other line ends" check same-package "${p}" "${q}")
cp_json_assert_eq("${report}" "fab-mini-F_Cu.gtl" "other line ends" "differences" 0 "file")
cp_make_empty("${base}/none1")
cp_make_empty("${base}/none2")
cp_fab_run(3 "nothing to compare" check same-package "${base}/none1" "${base}/none2")
cp_json_assert_off("${report}" "nothing to compare" "ok")

cp_fab_package("${p}")
# Test access: a net with a test pad, a net that no probe can reach, and a net
# with another method.
cp_fab_check(3 "access" "${p}" --access "${fab_fixture}/access.json")
cp_fab_expect_state("${report}" "test_access" "pass" "access")
file(READ "${fab_fixture}/access.json" text)
string(JSON text SET "${text}" "nets" 2 "{\"net\":\"LED_A\",\"method\":\"probe\"}")
file(WRITE "${base}/access.json" "${text}")
cp_fab_check(3 "no access" "${p}" --access "${base}/access.json")
cp_fab_expect_failure("${report}" "test_access" "no_test_access" "LED_A" "" "no access")
string(JSON text SET "${text}" "nets" 2 "{\"net\":\"LED_A\",\"method\":\"other\"}")
file(WRITE "${base}/access.json" "${text}")
cp_fab_expect_error("invalid_document" "method without evidence" check package "${p}"
  --profile "${fab_jlcpcb}" --access "${base}/access.json")
message(STATUS "PASS installed_fab_rotation")
