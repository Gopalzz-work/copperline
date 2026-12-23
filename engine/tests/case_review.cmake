# The installed 'copperline review' without KiCad. This script calculates each
# digest again from docs/review.md, so the engine does not check itself.
cmake_policy(SET CMP0009 NEW)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/review")
set(work "${base}/my designs")
set(sim "PWR-1/nominal/ngspice:dc-load")
set(worst "PWR-1/worst_case/ngspice:dc-load")
set(polarity "POL-1/nominal/review:polarity")

function(fresh)
  file(REMOVE_RECURSE "${work}")
  file(MAKE_DIRECTORY "${work}" "${base}/empty")
  file(COPY "${FIXTURES}/review/" DESTINATION "${work}")
endfunction()

# Each run needs no KiCad and leaves each byte as it was.
function(review label status)
  cp_snapshot("${work}" before)
  cp_run("${work}" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty" "KICAD_CLI="
    "KICAD_SHARE=" "${CLI}" review ${ARGN})
  cp_snapshot("${work}" after)
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_unchanged("${before}" "${after}" "${label}")
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(edit file from to)
  file(READ "${work}/${file}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("${file} has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  file(WRITE "${work}/${file}" "${text}")
endfunction()

# A member of the row or item with this name.
function(member out_var list name value)
  string(JSON count LENGTH "${out}" "${list}")
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON id GET "${out}" "${list}" ${i} "${name}")
    if(id STREQUAL value)
      string(JSON got GET "${out}" "${list}" ${i} ${ARGN})
      set(${out_var} "${got}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  cp_fail("no ${value} in ${list}")
endfunction()

function(expect_row label key state reason)
  member(got rows key "${key}" state)
  cp_assert_eq("${got}" "${state}" "${label}: state of ${key}")
  member(got rows key "${key}" reason)
  cp_assert_eq("${got}" "${reason}" "${label}: reason of ${key}")
endfunction()

# The SHA-256 of the texts with a line feed after each one.
function(lines out_var)
  set(text "")
  foreach(i RANGE 1 ${ARGC})
    if(i LESS ARGC)
      string(APPEND text "${ARGV${i}}\n")
    endif()
  endforeach()
  string(SHA256 digest "${text}")
  set(${out_var} "${digest}" PARENT_SCOPE)
endfunction()

function(refuse label status reason)
  review("${label}" "${status}" amp.review.json ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}" error reason)
  cp_json_assert_off("${out}" "${label}" ok)
  cp_json_assert_off("${out}" "${label}" complete)
  cp_json_assert_eq("${out}" "draft" "${label}" authority)
  string(JSON count LENGTH "${out}" rows)
  cp_assert_eq("${count}" "0" "${label}: rows")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Each file of the project and of the review stays as it was. The names of the
# records are not in the list.
function(source_files out_var)
  cp_snapshot("${work}" files)
  string(REGEX REPLACE "[DF]:amp\\.decisions[^\n]*\n" "" files "${files}")
  set(${out_var} "${files}" PARENT_SCOPE)
endfunction()

# Add one record: the next number, the hash of the record before it, and no
# other changed byte.
function(decide label number)
  source_files(before)
  foreach(old RANGE 1 ${number})
    if(EXISTS "${work}/amp.decisions/000${old}.json")
      file(SHA256 "${work}/amp.decisions/000${old}.json" "old_${old}")
    endif()
  endforeach()
  cp_run("${work}" out err result "${CLI}" review amp.review.json ${ARGN})
  cp_assert_eq("${result}" "0" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  source_files(after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  file(GLOB records RELATIVE "${work}/amp.decisions" "${work}/amp.decisions/*")
  list(LENGTH records count)
  cp_assert_eq("${count}" "${number}" "${label}: records")
  file(READ "${work}/amp.decisions/000${number}.json" text)
  set(previous "")
  math(EXPR before_number "${number} - 1")
  if(before_number GREATER 0)
    file(SHA256 "${work}/amp.decisions/000${before_number}.json" previous)
    cp_assert_eq("${previous}" "${old_${before_number}}" "${label}: old record")
  endif()
  cp_json_assert_eq("${text}" "${previous}" "${label}: previous" previous)
  cp_json_assert_eq("${out}" "copperline.review-record.v1" "${label}" schema)
  cp_json_assert_on("${out}" "${label}" ok)
  cp_json_assert_eq("${out}" "${number}" "${label}" record sequence)
  cp_json_assert_match("${out}" "my designs/amp.decisions/000${number}.json$"
    "${label}" record file)
  set(out "${out}" PARENT_SCOPE)
  set(text "${text}" PARENT_SCOPE)
endfunction()

# Nothing is written.
function(refuse_decision label status reason)
  review("${label}" "${status}" amp.review.json ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}" error reason)
  cp_json_assert_off("${out}" "${label}" ok)
  # The report without an action has no such member.
  cp_json_get(got error "${out}" record)
  if(NOT got STREQUAL "" AND NOT got STREQUAL "record-NOTFOUND")
    cp_fail("${label}: record: ${got}")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# 1. The report of a draft.
fresh()
review("draft" 0 amp.review.json)
cp_json_assert_eq("${out}" "copperline.review-report.v1" "draft" schema)
cp_json_assert_on("${out}" "draft" ok)
cp_json_assert_on("${out}" "draft" complete)
cp_json_assert_eq("${out}" "draft" "draft" authority)
cp_json_assert_eq("${out}" "1" "draft" counts blocking)
cp_json_assert_eq("${out}" "2" "draft" counts later)
cp_json_assert_eq("${out}" "1" "draft" counts claimed)
cp_json_assert_eq("${out}" "${worst}" "draft" blocking rows 0)
cp_json_assert_eq("${out}" "production" "draft" later 1 due)
expect_row("draft" "${sim}" pass "")
expect_row("draft" "${worst}" fail above_max)
expect_row("draft" "${polarity}" pass claimed)
expect_row("draft" "PWR-1/nominal/bench:dc-load" not_checked missing_result)
member(got rows key "${worst}" expected)
cp_assert_eq("${got}" "4.75..5.25 V" "draft: expected")
# CMake rounds a number of JSON.
cp_assert_match("${out}" "\"measured\":{\"value\":5\\.31,\"unit\":\"V\"}"
  "draft: measured")
member(got rows key "${polarity}" expected)
cp_assert_eq("${got}" "<= 0.5 V" "draft: expected")
member(got items id part-u1 blocks)
string(REGEX REPLACE "[^a-z0-9,-]" "" got "${got}")
cp_assert_eq("${got}" "power-stage,schematic" "draft: blocks")
set(draft "${out}")

# 2. The digests.
foreach(name IN ITEMS amp.review.json requirements.json parts/u1.json
    models/u1.lib evidence/nominal.json evidence/worst.json
    evidence/polarity.txt amp/amp.kicad_pro amp/amp.kicad_sch)
  file(SHA256 "${work}/${name}" hash)
  get_filename_component(short "${name}" NAME)
  set("h_${short}" "${hash}")
endforeach()
lines(design "${h_amp.kicad_pro}" amp.kicad_pro "${h_amp.kicad_sch}"
  amp.kicad_sch)
lines(toolchain toolchain 10.0.8 e432beac2668303194ba2040274f9e5efe773fc0
  fnv1a64:017782bc0b8fe57c fnv1a64:ac4e8c6b11d70a54)
lines(nominal "+5V" steady_state_voltage "4.75 V" "5.25 V"
  input "24 V" "24 V" "" load "2 A" "2 A" "" ambient "25 degC" "25 degC" ""
  load_mode "" "" continuous)
lines(hot "+5V" steady_state_voltage "4.75 V" "5.25 V"
  input "26 V" "26 V" "" load "2.5 A" "2.5 A" "" ambient "85 degC" "85 degC" ""
  load_mode "" "" continuous)
lines(input VIN voltage_drop "" "0.5 V"
  input "24 V" "24 V" "" load "2 A" "2 A" "" ambient "25 degC" "25 degC" ""
  load_mode "" "" continuous)
# Without the limits: what a result is for.
lines(nominal_conditions "+5V" steady_state_voltage
  input "24 V" "24 V" "" load "2 A" "2 A" "" ambient "25 degC" "25 degC" ""
  load_mode "" "" continuous)
lines(hot_conditions "+5V" steady_state_voltage
  input "26 V" "26 V" "" load "2.5 A" "2.5 A" "" ambient "85 degC" "85 degC" ""
  load_mode "" "" continuous)
cp_json_assert_eq("${out}" "${nominal_conditions}" "requirement of row 1"
  rows 0 requirement_sha256)
cp_json_assert_eq("${out}" "${hot_conditions}" "requirement of row 4"
  rows 3 requirement_sha256)
cp_json_assert_eq("${out}" "${nominal}" "claim of row 1" rows 0 claim_sha256)
cp_json_assert_eq("${out}" "${input}" "claim of row 5" rows 4 claim_sha256)
# After the measured value: what the review file recorded, and what is there now.
# The two values of each hash are equal in this example.
set(simulated design "${design}" "${design}" model-u1 "${h_u1.lib}"
  "${h_u1.lib}" toolchain "${toolchain}" "${toolchain}")
lines(row1 row "${sim}" "${nominal}" pass "" "" "5.01 V" "ngspice 42"
  "${nominal_conditions}" evidence/nominal.json "${h_nominal.json}"
  "${h_nominal.json}" ${simulated})
lines(row2 row "PWR-1/nominal/bench:dc-load" "${nominal}" not_checked
  missing_result "" "" "" "" "" "" "")
lines(row3 row "${worst}" "${hot}" fail above_max "" "5.31 V" "ngspice 42"
  "${hot_conditions}" evidence/worst.json "${h_worst.json}" "${h_worst.json}"
  ${simulated})
lines(row4 row "PWR-1/worst_case/bench:dc-load" "${hot}" not_checked
  missing_result "" "" "" "" "" "" "")
lines(row5 row "${polarity}" "${input}" pass claimed "The connector has a key."
  "" "" "${input}" evidence/polarity.txt "${h_polarity.txt}" "${h_polarity.txt}"
  part-u1 "${h_u1.json}" "${h_u1.json}")
lines(item1 item part-u1 "Use this regulator" "No second source" inputs
  part-u1 "${h_u1.json}" rows "${row5}" after)
lines(item2 item power-stage "Accept the power stage"
  "The model is not from the manufacturer" inputs model-u1 "${h_u1.lib}" rows
  "${row1}" "${row3}" after "${item1}")
lines(manifest copperline.review.v1 "${h_amp.review.json}" inputs
  requirements "${h_requirements.json}" design "${design}"
  toolchain "${toolchain}" part-u1 "${h_u1.json}" model-u1 "${h_u1.lib}"
  evidence evidence/nominal.json "${h_nominal.json}" evidence/worst.json
  "${h_worst.json}" evidence/polarity.txt "${h_polarity.txt}"
  rows "${row1}" "${row2}" "${row3}" "${row4}" "${row5}")
foreach(i RANGE 1 5)
  math(EXPR at "${i} - 1")
  cp_json_assert_eq("${out}" "${row${i}}" "digest of row ${i}" rows ${at} digest)
endforeach()
cp_json_assert_eq("${out}" "${item1}" "digest of item 1" items 0 digest)
cp_json_assert_eq("${out}" "${item2}" "digest of item 2" items 1 digest)
cp_json_assert_eq("${out}" "${manifest}" "digest of the manifest" manifest)
cp_json_assert_eq("${out}" "${manifest}" "digest of schematic" items 2 digest)

# 3. The gate names what blocks, and the report stays complete.
review("gate" 3 amp.review.json --require approved)
cp_json_assert_eq("${out}" "not_approved" "gate" error reason)
cp_json_assert_off("${out}" "gate" ok)
cp_json_assert_on("${out}" "gate" complete)
cp_json_assert_eq("${out}" "${worst}" "gate" blocking rows 0)
cp_json_assert_eq("${out}" "schematic" "gate" blocking items 2)
cp_json_assert_eq("${out}" "${manifest}" "gate" manifest)

# 4. Another patch of KiCad changes each row that used the design, and no other
# row (K2).
edit(amp/copperline-toolchain.json 10.0.8 10.0.9)
review("patch" 0 amp.review.json)
expect_row("patch" "${sim}" not_checked stale_input)
expect_row("patch" "${worst}" not_checked stale_input)
expect_row("patch" "${polarity}" pass claimed)
cp_json_assert_eq("${out}" "${row5}" "patch" rows 4 digest)
cp_json_assert_eq("${out}" "${item1}" "patch" items 0 digest)
cp_json_assert_eq("${out}" "${design}" "patch" rows 0 inputs 0 current)
cp_json_assert_off("${out}" "patch" rows 0 inputs 0 stale)
cp_json_assert_on("${out}" "patch" rows 0 inputs 2 stale)
cp_json_assert_on("${out}" "patch" rows 2 inputs 2 stale)
fresh()
file(READ "${work}/amp.review.json" text)
string(JSON text REMOVE "${text}" results 1 inputs 2)
file(WRITE "${work}/amp.review.json" "${text}")
refuse("no toolchain" 2 invalid_review)
cp_json_assert_match("${out}" "Add the input 'toolchain'" "no toolchain" error
  message)

# 5. Evidence that is not there, and a project without a recorded toolchain.
fresh()
file(REMOVE "${work}/evidence/nominal.json"
  "${work}/amp/copperline-toolchain.json")
file(APPEND "${work}/evidence/polarity.txt" "More.\n")
review("evidence" 0 amp.review.json)
expect_row("evidence" "${sim}" not_checked evidence_missing)
expect_row("evidence" "${polarity}" not_checked evidence_changed)
fresh()
file(REMOVE "${work}/amp/copperline-toolchain.json")
review("no record" 0 amp.review.json)
expect_row("no record" "${sim}" not_checked toolchain_not_recorded)
expect_row("no record" "${worst}" not_checked toolchain_not_recorded)

# 6. An open question of the requirements gives the command that shows it.
fresh()
edit(requirements.json "\"mode\": \"continuous\"" "\"mode\": \"unspecified\"")
review("question" 0 amp.review.json)
expect_row("question" "${sim}" not_checked ambiguous_load_mode)
string(JSON next GET "${out}" next)
if(NOT next MATCHES "^copperline check requirements \".*my designs/requirements.json\"$")
  cp_fail("question: next: ${next}")
endif()
file(WRITE "${work}/requirements.json" "{")
refuse("requirements" 2 syntax)

# A changed load needs new evidence. A changed limit needs a comparison only.
fresh()
edit(requirements.json "\"value\": 2," "\"value\": 2.1,")
review("load" 0 amp.review.json)
expect_row("load" "${sim}" not_checked stale_requirement)
expect_row("load" "${polarity}" not_checked stale_requirement)
expect_row("load" "${worst}" fail above_max)
fresh()
edit(requirements.json "\"max\": 5.25" "\"max\": 5.4")
review("limit" 0 amp.review.json)
expect_row("limit" "${sim}" pass "")
expect_row("limit" "${worst}" pass "")
fresh()
edit(requirements.json "\"max\": 0.5" "\"max\": 0.4")
review("limit of a claim" 0 amp.review.json)
expect_row("limit of a claim" "${polarity}" not_checked stale_requirement)
fresh()
edit(requirements.json "\"max\": 5.25" "\"max\": 5.4")
review("limit" 0 amp.review.json)
cp_json_assert_eq("${out}" "${nominal_conditions}" "limit" rows 0
  requirement_sha256)

# 7. A damaged history is a draft, and the report names the file.
fresh()
file(WRITE "${work}/amp.decisions/0002.json" "{}")
review("damage" 0 amp.review.json)
cp_json_assert_eq("${out}" "draft" "damage" authority)
cp_json_assert_on("${out}" "damage" history damaged)
cp_json_assert_eq("${out}" "history_damaged" "damage" history reason)
# The first problem is the record that is missing.
cp_json_assert_eq("${out}" "0001.json" "damage" history file)
review("damage gate" 3 amp.review.json --require approved)

# 8. A link does not lead to another place. The target is a good file.
file(WRITE "${base}/outside.txt" "invented\n")
if(NOT WIN32)
  foreach(name IN ITEMS parts/u1.json evidence/nominal.json requirements.json
      amp/amp.kicad_sch)
    fresh()
    file(REMOVE "${work}/${name}")
    cp_require_symlink("${base}/outside.txt" "${work}/${name}" "link")
    refuse("link ${name}" 2 path_escape)
  endforeach()
  fresh()
  file(REMOVE "${work}/evidence/nominal.json")
  cp_require_symlink("${base}/none.txt" "${work}/evidence/nominal.json" "link")
  # A snapshot cannot read this link.
  cp_run("${work}" out err result "${CLI}" review amp.review.json)
  cp_assert_eq("${result}" "2" "link without a target")
  cp_json_assert_eq("${out}" "path_escape" "link without a target" error reason)
  fresh()
  file(RENAME "${work}/amp" "${work}/other")
  cp_require_symlink("${work}/other" "${work}/amp" "link")
  refuse("link of the project" 2 path_escape)
endif()

# A sheet that the digest of the design cannot cover. A sheet in a normal
# directory of the project is covered.
foreach(sheet IN ITEMS "../psu.kicad_sch|path_escape"
    ".history/psu.kicad_sch|unsupported_sheet_name"
    ".git/psu.kicad_sch|unsupported_sheet_name" "sub/psu.kicad_sch|none")
  string(REPLACE "|" ";" sheet "${sheet}")
  list(GET sheet 0 name)
  list(GET sheet 1 reason)
  fresh()
  file(WRITE "${work}/amp/${name}" "(kicad_sch (version 20260306)
  (generator \"copperline-fixture\")
  (uuid \"b1111111-1111-4111-8111-111111111111\"))\n")
  file(READ "${work}/amp/amp.kicad_sch" text)
  string(REGEX REPLACE "\\)[ \n]*$" "
  (sheet (at 10 10) (size 20 20)
    (uuid \"c1111111-1111-4111-8111-111111111111\")
    (property \"Sheetname\" \"PSU\")
    (property \"Sheetfile\" \"${name}\")))\n"
    text "${text}")
  file(WRITE "${work}/amp/amp.kicad_sch" "${text}")
  if(reason STREQUAL "none")
    review("sheet ${name}" 0 amp.review.json)
  else()
    refuse("sheet ${name}" 2 "${reason}")
    cp_json_assert_match("${out}" "cannot be approved" "sheet ${name}" error
      message)
  endif()
endforeach()

# 9. An interrupted change comes first.
fresh()
file(COPY "${work}/amp/" DESTINATION "${base}/content")
file(WRITE "${base}/content/amp.kicad_sch" "(kicad_sch (version 1))\n")
cp_run("${work}" out err result "${CMAKE_COMMAND}" -E env
  "COPPERLINE_TEST_TX_STOP=8" "${FAULT_CLI}" tx-test-apply amp
  "${base}/content")
if(NOT EXISTS "${work}/amp.copperline/pending")
  cp_fail("the change was not interrupted: ${result} ${out} ${err}")
endif()
refuse("transaction" 3 transaction_pending)
string(JSON next GET "${out}" next)
if(NOT next MATCHES "^copperline tx \".*my designs/amp\"$")
  cp_fail("transaction: next: ${next}")
endif()
refuse("transaction gate" 3 transaction_pending --require approved)

refuse_decision("transaction" 3 transaction_pending --reject part-u1
  --person "r.example" --reason no)

# 10. Arguments.
fresh()
foreach(arguments IN ITEMS "" "amp.review.json;--require"
    "amp.review.json;--require;draft" "amp.review.json;amp.review.json"
    "--other;amp.review.json"
    "amp.review.json;--require;approved;--require;approved")
  review("usage ${arguments}" 2 ${arguments})
  cp_json_assert_eq("${out}" "usage" "usage ${arguments}" error reason)
endforeach()
review("name" 2 requirements.json)
cp_json_assert_eq("${out}" "invalid_path" "name" error reason)
review("missing" 2 none.review.json)
cp_json_assert_eq("${out}" "missing_file" "missing" error reason)
review("help" 0 --help)
foreach(option IN ITEMS "--require approved" "--approve all" "--waive <row>"
    "--reject <item>" "--reopen <item-or-row>" "--sign <number> --key"
    "5 ssh-keygen gave no good" "6 no password in time")
  string(FIND "${out}" "${option}" at)
  if(at EQUAL -1)
    cp_fail("help: no ${option}: ${out}")
  endif()
endforeach()
set(who --person "r.example")
set(why --reason "A test")
foreach(arguments IN ITEMS
    "--approve;all" "--approve;all;--manifest;${manifest}"
    "--approve;all;--person;r.example" "--approve"
    "--approve;--manifest;${manifest};--person;r.example"
    "--approve;all;--manifest;${manifest};--person;r.example;--risk;x"
    "--approve;all;--manifest;${manifest};--person;r.example;--require;approved"
    "--approve;all;--reject;part-u1;--manifest;${manifest};--person;r.example"
    "--approve;all;--manifest;${manifest};--person;r.example;--person;S. Other"
    "--approve;all;--manifest;${manifest};--person;--reason;x"
    "--reject;part-u1;--person;r.example"
    "--reopen;part-u1;--person;r.example"
    "--waive;${worst};--manifest;${manifest};--person;r.example;--reason;x;--risk;x"
    "--waive;${worst};--manifest;${manifest};--person;r.example;--reason;x;--expires;revision"
    "--waive;${worst};${sim};--manifest;${manifest};--person;r.example;--reason;x;--risk;x;--expires;revision"
    "--sign;1" "--sign;--key;k" "--sign;1;2;--key;k" "--key;k"
    "--manifest;${manifest}")
  refuse_decision("usage ${arguments}" 2 usage ${arguments})
endforeach()
review("no file" 2 --approve all --manifest "${manifest}" ${who})
cp_json_assert_eq("${out}" "usage" "no file" error reason)

# 11. A prepared approval has no effect.
fresh()
review("before" 0 amp.review.json)
string(JSON seen GET "${out}" manifest)
decide("approve" 1 --approve part-u1 power-stage --manifest "${seen}" ${who})
cp_json_assert_eq("${out}" "missing" "approve" record signature)
cp_json_assert_off("${out}" "approve" record has_effect)
cp_json_assert_match("${out}" "NO effect" "approve" summary)
cp_json_assert_match("${out}"
  "^copperline review \".*my designs/amp.review.json\" --sign 1 --key <key-file>$"
  "approve" next)
cp_json_assert_eq("${text}" "approve" "approve" action)
cp_json_assert_eq("${text}" "${seen}" "approve" manifest)
foreach(i RANGE 0 1)
  math(EXPR item "${i} + 1")
  cp_json_assert_eq("${text}" "${item${item}}" "approve" targets ${i} digest)
  cp_json_assert_eq("${out}" "${item${item}}" "approve" record targets ${i} digest)
endforeach()
review("prepared" 3 amp.review.json --require approved)
cp_json_assert_eq("${out}" "draft" "prepared" authority)
cp_json_assert_eq("${out}" "pending" "prepared" items 0 state)
cp_json_assert_eq("${out}" "no_proof" "prepared" refused 0 refused_reason)
cp_json_assert_eq("${out}" "${seen}" "prepared" manifest)

# 12. A waiver keeps the result. A rejection has effect at once.
decide("waive" 2 --waive "${worst}" --manifest "${seen}" ${who} ${why}
  --risk "The part gets hot" --expires 2999-12-31)
foreach(pair IN ITEMS "state|fail" "reason|above_max" "expected|4.75..5.25 V"
    "measured|5.31 V")
  string(REPLACE "|" ";" pair "${pair}")
  list(GET pair 0 key)
  list(GET pair 1 value)
  cp_json_assert_eq("${text}" "${value}" "waive" original ${key})
  cp_json_assert_eq("${out}" "${value}" "waive" record original ${key})
endforeach()
cp_json_assert_off("${out}" "waive" record has_effect)
decide("reject" 3 --reject part-u1 ${who} ${why})
cp_json_assert_on("${out}" "reject" record has_effect)
cp_json_assert_eq("${out}" "not_necessary" "reject" record signature)
review("rejected" 0 amp.review.json)
cp_json_assert_eq("${out}" "rejected" "rejected" items 0 state)
expect_row("rejected" "${worst}" fail above_max)
decide("reopen" 4 --reopen part-u1 "${worst}" ${who} ${why})
review("reopened" 0 amp.review.json)
cp_json_assert_eq("${out}" "pending" "reopened" items 0 state)
decide("waive revision" 5 --waive "PWR-1/nominal/bench:dc-load" --manifest
  "${seen}" ${who} ${why} --risk "No bench" --expires revision)

# 13. Refusals: nothing is written.
set(as --manifest "${seen}" ${who})
set(waiver ${as} ${why} --risk x)
refuse_decision("blocked" 3 approval_blocked --approve all ${as})
cp_json_assert_match("${out}" "${worst}" "blocked" error message)
refuse_decision("blocked" 3 approval_blocked --approve schematic ${as})
refuse_decision("row" 2 unknown_target --approve "${worst}" ${as})
refuse_decision("unknown" 2 unknown_target --reject none ${who} ${why})
refuse_decision("reopen" 2 nothing_to_reopen --reopen part-u1 ${who} ${why})
foreach(target IN ITEMS part-u1 schematic all none "${sim}" "${polarity}")
  refuse_decision("waive ${target}" 2 cannot_waive --waive "${target}" ${waiver}
    --expires revision)
endforeach()
refuse_decision("date" 2 date_not_permitted --waive
  "PWR-1/nominal/bench:dc-load" ${waiver} --expires 2999-12-31)
cp_json_assert_match("${out}" "no result, two or more results, or evidence for"
  "date" error message)
refuse_decision("past" 2 waiver_expired --waive "${worst}" ${waiver}
  --expires 2000-01-01)
refuse_decision("no date" 2 invalid_expiry --waive "${worst}" ${waiver}
  --expires tomorrow)
refuse_decision("two times" 2 invalid_decision --approve part-u1 part-u1 ${as})
refuse_decision("control" 2 invalid_decision --reject part-u1 --person
  "R.\tExample" ${why})
# The list of approvers cannot have such a name.
refuse_decision("name" 2 name_not_permitted --approve part-u1 --manifest
  "${manifest}" --person "R. Example")
refuse_decision("no record" 2 unknown_record --sign 6 --key k)
refuse_decision("signature" 2 signature_not_necessary --sign 3 --key k)

# 14. The text for the person is at the terminal only. This test has no key, so
# there is no signature, also if it runs in a terminal. The text itself is in
# unit_review and unit_authority_faults.
source_files(before)
cp_run("${work}" out err result "${CLI}" review amp.review.json --sign 2 --key k)
source_files(after)
cp_assert_unchanged("${before}" "${after}" "sign")
if(result EQUAL 0 OR EXISTS "${work}/amp.decisions/0002.json.sig")
  cp_fail("sign: a signature without a key and a terminal")
endif()
cp_json_assert_match("${out}" "^(display_failed|key_unreadable|no_approvers)$"
  "sign" error reason)
if(NOT "${err}" STREQUAL "")
  cp_fail("sign: the text is not at the terminal only: ${err}")
endif()

# 15. The race: a file changes after the report.
file(APPEND "${work}/models/u1.lib" "* changed\n")
refuse_decision("race" 4 stale_manifest --approve part-u1 ${as})
cp_json_assert_match("${out}" "^copperline review \"" "race" next)
refuse_decision("race waiver" 4 stale_manifest --waive "${worst}" ${waiver}
  --expires revision)
refuse_decision("race signature" 4 stale_manifest --sign 1 --key k)
file(WRITE "${work}/amp.decisions/0009.json" "{}")
foreach(arguments IN ITEMS "--reject;part-u1;--person;r.example;--reason;x"
    "--reopen;part-u1;--person;r.example;--reason;x" "--sign;1;--key;k")
  refuse_decision("damaged ${arguments}" 3 history_damaged ${arguments})
endforeach()
file(REMOVE_RECURSE "${base}")
message(STATUS "PASS installed_review")
