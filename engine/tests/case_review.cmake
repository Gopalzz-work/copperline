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
lines(row1 row "${sim}" "${nominal}" pass "" "" "5.01 V" "${h_nominal.json}"
  design "${design}" model-u1 "${h_u1.lib}" toolchain "${toolchain}")
lines(row2 row "PWR-1/nominal/bench:dc-load" "${nominal}" not_checked
  missing_result "" "" "")
lines(row3 row "${worst}" "${hot}" fail above_max "" "5.31 V" "${h_worst.json}"
  design "${design}" model-u1 "${h_u1.lib}")
lines(row4 row "PWR-1/worst_case/bench:dc-load" "${hot}" not_checked
  missing_result "" "" "")
lines(row5 row "${polarity}" "${input}" pass claimed "The connector has a key."
  "" "${h_polarity.txt}" part-u1 "${h_u1.json}")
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

# 4. Another patch of KiCad changes only the row that used the toolchain (K2).
edit(amp/copperline-toolchain.json 10.0.8 10.0.9)
review("patch" 0 amp.review.json)
expect_row("patch" "${sim}" not_checked stale_input)
expect_row("patch" "${worst}" fail above_max)
cp_json_assert_eq("${out}" "${row3}" "patch" rows 2 digest)
cp_json_assert_eq("${out}" "${row5}" "patch" rows 4 digest)
cp_json_assert_eq("${out}" "${item1}" "patch" items 0 digest)
cp_json_assert_eq("${out}" "${design}" "patch" rows 0 inputs 0 current)
cp_json_assert_off("${out}" "patch" rows 0 inputs 0 stale)
cp_json_assert_on("${out}" "patch" rows 0 inputs 2 stale)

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
if(NOT out MATCHES "--require approved")
  cp_fail("help: ${out}")
endif()
file(REMOVE_RECURSE "${base}")
message(STATUS "PASS installed_review")
