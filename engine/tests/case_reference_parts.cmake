# One instance of a synthetic circuit with a multi-unit part: exact values,
# units in the Circuit JSON output, and the blockers and errors that the
# example of ticket #11 cannot give.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/reference_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/reference-parts")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
set(good "${base}/good")
file(COPY "${FIXTURES}/reference-circuits/" DESTINATION "${good}")
foreach(record IN ITEMS dual-amplifier resistor)
  file(COPY "${FIXTURES}/part-evidence/records/${record}.json"
    DESTINATION "${good}")
endforeach()
file(COPY "${FIXTURES}/requirements/" DESTINATION "${good}")

# 10 V over 10 kohm and 10000 ohm is exactly 0.5 mA and 5 V.
cp_ref_check("${good}" "divider" 0 one-divider.json)
cp_ref_text("${out}" "current" "\"meaning\":\"Current of the divider\",\"min\":0.5,\"max\":0.5,\"unit\":\"mA\"")
cp_ref_text("${out}" "output" "\"meaning\":\"Output voltage\",\"min\":5,\"max\":5,\"unit\":\"V\"")
cp_ref_text("${out}" "a source as the origin" "\"requirement\":null,\"condition\":null,\"source\":\"Label of the test supply\"")
cp_ref_check("${good}" "divider graph" 0 one-divider.json --circuit-json)
file(WRITE "${base}/graph.json" "${out}")
cp_run_no_cli("${base}/empty" "${base}" out err result
  inspect --circuit-json graph.json)
cp_assert_eq("${result}" "0" "divider graph: ${out}")
cp_json_assert_eq("${out}" "3" "divider graph" graph component_count)
cp_json_assert_eq("${out}" "12" "divider graph" graph connected_pin_count)
foreach(_pin IN ITEMS "1;1;HALF" "2;1;HALF" "3;1;DIV1/MID" "4;3;GND"
    "5;2;GND" "6;2;DIV1/SPARE" "7;2;DIV1/SPARE" "8;3;+10V")
  list(GET _pin 0 number)
  list(GET _pin 1 unit)
  list(GET _pin 2 net)
  cp_part_find("${out}" "pin ${number}" graph pins -- source_component_id
    DIV1.U1 pin_number ${number} unit ${unit} net "${net}")
endforeach()

# Change one place: LABEL FILE ANCHOR FROM TO.
function(cp_div_edit label file anchor from to)
  file(REMOVE_RECURSE "${base}/case")
  file(COPY "${good}/" DESTINATION "${base}/case")
  cp_ref_edit("${base}/case/${file}" "${anchor}" "${from}" "${to}")
endfunction()
function(cp_div_blocked label file anchor from to)
  cp_div_edit("${label}" "${file}" "${anchor}" "${from}" "${to}")
  cp_ref_blockers("${base}/case" "${label}" one-divider.json ${ARGN})
  set(out "${out}" PARENT_SCOPE)
endfunction()
function(cp_div_error label file anchor from to reason)
  cp_div_edit("${label}" "${file}" "${anchor}" "${from}" "${to}")
  cp_ref_error("${base}/case" "${label}" "${reason}" one-divider.json)
endfunction()

# A record with other pins than the circuit
cp_div_blocked("another pin number" dual-amplifier.json "\"pins\""
  "\"number\": \"8\"" "\"number\": \"9\"" DIV1 pin_missing U1.8
  DIV1 pin_unexpected U1.9)
cp_json_assert_off("${out}" "another pin number" instances 0 accepted)
cp_div_blocked("pin that must stay open" dual-amplifier.json
  "\"number\": \"5\"" "\"no_connect\": false" "\"no_connect\": true"
  DIV1 incomplete_record U1 DIV1 no_connect_conflict U1.5)
cp_div_blocked("record without evidence" dual-amplifier.json "\"source\""
  "\"revision\": \"A\"" "\"revision\": \"\""
  DIV1 incomplete_record U1)

# Values that the check cannot use
cp_div_blocked("part without a value" one-divider.json "\"part\": \"R2\""
  ",\n          \"value\": 10000,\n          \"unit\": \"ohm\",\n          \"tolerance_percent\": 0"
  "" DIV1 missing_value R2 DIV1 limit_not_checked imax)

# The circuit changes here, so its review is stale too.
cp_div_blocked("zero in a divisor" buffered-divider.json
  "\"id\": \"leak\"" "\"min\": 0.05" "\"min\": -0.05"
  DIV1 stale_reference_review buffered-divider
  DIV1 calculation_not_checked share)
cp_part_find("${out}" "zero in a divisor" instances 0 calculations -- id share
  state not_checked reason division_by_zero)

# A pin number with a letter has an exact entry in the report, but none in the
# Circuit JSON output.
cp_div_edit("letter pin" buffered-divider.json "\"id\": \"R1\""
  "\"number\": \"1\"" "\"number\": \"A1\"")
cp_ref_edit("${base}/case/resistor.json" "\"pins\"" "\"number\": \"1\""
  "\"number\": \"A1\"")
cp_ref_edit("${base}/case/resistor.json" "\"numbering\"" "two_terminal"
  "other")
cp_ref_edit("${base}/case/one-divider.json" "\"part\": \"R2\""
  "resistor.json" "resistor-2.json")
file(COPY_FILE "${good}/resistor.json" "${base}/case/resistor-2.json")
file(READ "${base}/case/buffered-divider.json" text)
string(REGEX REPLACE "\"review\": {[^}]*}," "" text "${text}")
file(WRITE "${base}/case/buffered-divider.json" "${text}")
cp_ref_review("${base}/case" buffered-divider.json)
cp_ref_check("${base}/case" "letter pin" 0 one-divider.json)
cp_part_find("${out}" "letter pin" instances 0 pins -- part R1 number A1
  net +10V matched ON)
cp_ref_check("${base}/case" "letter pin" 4 one-divider.json --circuit-json)
cp_json_assert_eq("${out}" "unsupported_pin_number" "letter pin" error reason)

# Requirements. HALF applies to a supply of 10 V. Its limits are 4.75 V to
# 5.25 V.
set(head "\"id\": \"one-divider\",")
function(cp_div_requirement label file link)
  file(REMOVE_RECURSE "${base}/case")
  file(COPY "${good}/" DESTINATION "${base}/case")
  cp_ref_edit("${base}/case/one-divider.json" "{" "${head}"
    "${head} \"requirements\": \"${file}\",")
  cp_ref_edit("${base}/case/one-divider.json" "{" "\"connections\""
    "\"requirements\": [${link}], \"connections\"")
endfunction()
set(half "{\"id\": \"HALF\", \"calculation\": \"vout\"")
cp_div_requirement("requirement" half-rail.json
  "${half}, \"conditions\": [{\"condition\": \"input\", \"parameter\": \"vp\"}]}")
cp_ref_check("${base}/case" "requirement" 0 one-divider.json)
cp_part_find("${out}" "requirement" instances 0 requirements -- id HALF
  state pass)
cp_div_requirement("condition without a statement" half-rail.json "${half}}")
cp_ref_blockers("${base}/case" "condition without a statement"
  one-divider.json DIV1 condition_not_covered HALF.input
  DIV1 requirement_not_checked HALF)

# The limits of a requirement as the origin of a parameter
cp_ref_edit("${base}/case/one-divider.json" "\"name\": \"vp\""
  "\"source\": \"Label of the test supply\"" "\"requirement\": \"HALF\"")
cp_ref_blockers("${base}/case" "limits as the origin" one-divider.json
  DIV1 requirement_not_covered vp DIV1 limit_not_checked imax
  DIV1 condition_not_covered HALF.input DIV1 requirement_not_checked HALF)
cp_ref_edit("${base}/case/one-divider.json" "\"name\": \"vp\""
  "\"value\": 10" "\"min\": 4.75, \"max\": 10")
cp_ref_blockers("${base}/case" "limits as the range" one-divider.json
  DIV1 condition_not_covered HALF.input DIV1 requirement_not_checked HALF)

# The load mode of PWR-01 is open in one of the two files. A changed
# resolution opens the requirement.
set(link "{\"id\": \"PWR-01\", \"verification\": [\"bench\"]}")
cp_div_requirement("resolution" requirements-resolved.json "${link}")
cp_ref_check("${base}/case" "resolution" 0 one-divider.json)
string(JSON binding GET "${out}" binding)
file(WRITE "${base}/case/binding.json" "${binding}")
cp_ref_edit("${base}/case/requirements-resolved.json" "\"resolutions\""
  "engineer:review-1" "engineer:review-2")
cp_ref_check("${base}/case" "changed resolution" 3 one-divider.json
  --reviewed binding.json)
cp_part_find("${out}" "changed resolution" review needs_review --
  item requirement:PWR-01 change changed)
set(link "{\"id\": \"PWR-01\", \"calculation\": \"vout\"}")
cp_div_requirement("open load mode" requirements-ambiguous.json "${link}")
cp_ref_blockers("${base}/case" "open load mode" one-divider.json
  DIV1 ambiguous_requirement PWR-01)
cp_ref_edit("${base}/case/one-divider.json" "\"name\": \"vp\""
  "\"source\": \"Label of the test supply\""
  "\"requirement\": \"PWR-01\", \"condition\": \"input\"")
cp_ref_blockers("${base}/case" "open load mode of a parameter"
  one-divider.json DIV1 ambiguous_requirement PWR-01
  DIV1 limit_not_checked imax)

# A requirement that only a later test can close is open, not a blocker.
cp_div_requirement("test only" requirements-resolved.json
  "{\"id\": \"PWR-01\", \"verification\": [\"bench\"]}")
cp_ref_check("${base}/case" "test only" 0 one-divider.json)
cp_part_find("${out}" "test only" instances 0 requirements -- id PWR-01
  state not_checked reason open_item)
foreach(_link IN ITEMS "missing_verification@{\"id\": \"PWR-01\"}"
    "duplicate_item@${link}, ${link}"
    "duplicate_item@{\"id\": \"PWR-01\", \"verification\": [\"bench\", \"bench\"]}"
    "duplicate_item@{\"id\": \"PWR-01\", \"calculation\": \"vout\", \"conditions\": [{\"condition\": \"input\", \"parameter\": \"vp\"}, {\"condition\": \"input\", \"parameter\": \"vp\"}]}"
    "unit_mismatch@{\"id\": \"PWR-01\", \"calculation\": \"vout\", \"conditions\": [{\"condition\": \"load\", \"parameter\": \"vp\"}]}"
    "unknown_condition@{\"id\": \"PWR-01\", \"calculation\": \"vout\", \"conditions\": [{\"condition\": \"loads\", \"parameter\": \"vp\"}]}"
    "unknown_item@{\"id\": \"PWR-01\", \"calculation\": \"vout\", \"conditions\": [{\"condition\": \"input\", \"parameter\": \"R1\"}]}"
    "unexpected_value@{\"id\": \"PWR-01\", \"verification\": [\"bench\"], \"conditions\": [{\"condition\": \"input\", \"parameter\": \"vp\"}]}"
    "unknown_requirement@{\"id\": \"PWR-02\", \"calculation\": \"vout\"}")
  string(REPLACE "@" ";" _link "${_link}")
  list(GET _link 0 reason)
  list(GET _link 1 text)
  cp_div_requirement("${reason}" requirements-resolved.json "${text}")
  cp_ref_error("${base}/case" "link ${text}" "${reason}" one-divider.json)
endforeach()
cp_div_edit("not a requirements file" one-divider.json "{" "${head}"
  "${head} \"requirements\": \"resistor.json\",")
cp_ref_error("${base}/case" "not a requirements file" invalid_requirements
  one-divider.json)

# Local edits: an open pin, and each edit that is not valid.
set(edits "\"connections\"")
function(cp_div_edits text)
  cp_div_edit("edit" one-divider.json "{" "${edits}"
    "\"edits\": [${text}], ${edits}")
endfunction()
set(open_pin "{\"part\": \"R1\", \"pin\": \"2\", \"net\": null, \"reason\": \"Test\"}")
cp_div_edits("${open_pin}")
cp_ref_blockers("${base}/case" "open pin" one-divider.json DIV1 local_edit
  R1.2)
cp_part_find("${out}" "open pin" instances 0 pins -- part R1 number 2
  edited ON reference_node MID)
foreach(_edit IN ITEMS "duplicate_item@${open_pin}, ${open_pin}"
    "unknown_item@{\"part\": \"R1\", \"pin\": \"3\", \"net\": null, \"reason\": \"Test\"}"
    "unused_edit@{\"part\": \"R1\", \"pin\": \"2\", \"net\": \"MID\", \"reason\": \"Test\"}"
    "unknown_net@{\"part\": \"R1\", \"pin\": \"2\", \"net\": \"GN\", \"reason\": \"Test\"}")
  string(REPLACE "@" ";" _edit "${_edit}")
  list(GET _edit 0 reason)
  list(GET _edit 1 text)
  cp_div_edits("${text}")
  cp_ref_error("${base}/case" "edit ${text}" "${reason}" one-divider.json)
endforeach()

# The help text and a circuit file with the wrong option
cp_ref_check("${good}" "help" 0 --help)
cp_assert_match("${out}" "Usage: copperline check reference" "help")
cp_ref_error("${good}" "circuit file as Circuit JSON" usage
  buffered-divider.json --circuit-json)
message(STATUS "PASS installed_reference_parts")
