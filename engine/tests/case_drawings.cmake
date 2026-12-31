# Ticket #15 without KiCad: the stub gives recorded answers of KiCad 10. The case
# checks the package, the refusals and that no failure of KiCad gives a pass.
cmake_policy(SET CMP0054 NEW)
# installed_review has the directory "review", and both cases can run at one time.
set(base "${WORK}/drawings")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)
set(root_sheet "${base}/project/dual-follower.kicad_sch")

# Each run leaves the project as it was, and no staging directory stays.
function(review label status)
  file(REMOVE_RECURSE "${base}/out")
  cp_snapshot("${base}/project" before)
  copperline("${label}" "${status}" generate review "${base}/project"
    --output "${base}/out" ${ARGN})
  cp_snapshot("${base}/project" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  file(GLOB stages "${base}/*stage*" "${base}/*.copperline*")
  cp_assert_eq("${stages}" "" "${label}: staging")
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(no_package label status reason)
  review("${label}" "${status}" ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_eq("${out}" "incomplete" "${label}: result" result)
  cp_json_assert_off("${out}" "${label}: complete" complete)
  cp_assert_absent("${base}/out" "${label}: output")
endfunction()

# The values that say what the review found.
function(results label overall electrical drawing complete)
  cp_json_assert_eq("${out}" "${overall}" "${label}: result" result)
  cp_json_assert_eq("${out}" "${electrical}" "${label}: electrical" electrical
    result)
  cp_json_assert_eq("${out}" "${drawing}" "${label}: drawing" drawing result)
  if(complete)
    cp_json_assert_on("${out}" "${label}: complete" complete)
  else()
    cp_json_assert_off("${out}" "${label}: complete" complete)
  endif()
endfunction()

function(page_has label name text)
  file(READ "${base}/out/${name}" page)
  string(FIND "${page}" "${text}" at)
  if(at EQUAL -1)
    cp_fail("${label}: ${name} does not have: ${text}")
  endif()
endfunction()

# The recorded findings of KiCad: one error and one warning. The drawing has no
# finding, and the result is still an error.
fresh()
file(READ "${source}/answers/rules.json" text)
cp_beside_old("review" 3 generate review "${base}/project" --output OUTPUT)
review("recorded" 3)
results("recorded" errors errors no_findings TRUE)
cp_json_assert_eq("${out}" "1" "recorded: errors" electrical errors)
cp_json_assert_eq("${out}" "1" "recorded: warnings" electrical warnings)
file(GLOB_RECURSE files RELATIVE "${base}/out" "${base}/out/*")
list(SORT files)
cp_assert_eq("${files}" "drawings.json;drawings/sheet-01.svg;drawings/sheet-02.svg;drawings/sheet-03.svg;index.html;sheets/sheet-01.html;sheets/sheet-02.html;sheets/sheet-03.html"
  "recorded: files")
page_has("recorded" index.html "DRAFT, NOT APPROVED")
page_has("recorded" drawings/sheet-01.svg "DRAFT, NOT APPROVED")
page_has("recorded" index.html "href=\"sheets/sheet-02.html\"")
page_has("recorded" sheets/sheet-01.html "src=\"../drawings/sheet-01.svg\"")
file(READ "${base}/out/drawings.json" full)
cp_json_assert_eq("${full}" "copperline.review-drawings.v1" "recorded: schema" schema)
cp_json_assert_eq("${full}" "draft" "recorded: authority" authority)
foreach(word IN ITEMS score rating percent)
  string(TOLOWER "${full}" lower)
  if(lower MATCHES "\"[a-z_]*${word}[a-z_]*\":")
    cp_fail("recorded: a review has no ${word}")
  endif()
endforeach()
file(RENAME "${base}/out" "${base}/first")
review("again" 3)
cp_snapshot("${base}/first" first)
cp_snapshot("${base}/out" second)
cp_assert_unchanged("${first}" "${second}" "same input, same package")

# Remove all findings from the recorded report of KiCad.
function(clean_rules)
  file(READ "${base}/stub/bin/answers/rules.json" clean)
  string(JSON sheets LENGTH "${clean}" sheets)
  math(EXPR last "${sheets} - 1")
  foreach(index RANGE ${last})
    string(JSON clean SET "${clean}" sheets ${index} violations "[]")
  endforeach()
  file(WRITE "${base}/stub/bin/answers/rules.json" "${clean}")
endfunction()

# The recorded netlist has the first unit of a part only. If another unit has
# other attributes, no list of unfitted parts is certain, and no exit is 0.
fresh(units)
clean_rules()
review("units" 0)
results("units" no_errors no_errors warnings TRUE)
page_has("units" index.html "<h2 id=\"unfitted\">Unfitted parts</h2>\n<p>None.</p>")
set_statement("${base}/project/outer.kicad_sch" "(dnp no)" "(dnp yes)"
  "(sheet\n" "\"LEFT\"" "(sheet\n")
review("units differ" 3)
results("units differ" incomplete incomplete warnings FALSE)
cp_json_assert_eq("${out}" "unit_attributes_differ" "units differ" electrical
  unfitted_problem reason)
cp_json_assert_eq("${out}" "U2" "units differ" electrical unit_differences 0
  reference)
cp_json_assert_eq("${out}" "do not populate" "units differ" electrical
  unit_differences 0 this_unit)
cp_json_assert_eq("${out}" "1" "units differ" electrical unit_difference_count)
page_has("units differ" index.html "NOT CERTAIN. The units of a part")
page_has("units differ" index.html "<p>KiCad states none.</p>")
# Other attributes do not change which parts are fitted.
foreach(pair IN ITEMS "(in_bom yes)=(in_bom no)" "(on_board yes)=(on_board no)")
  string(REPLACE "=" ";" pair "${pair}")
  fresh(units)
  clean_rules()
  set_statement("${base}/project/outer.kicad_sch" ${pair} "(sheet\n"
    "\"LEFT\"" "(sheet\n")
  add_area("${base}/project/units.kicad_sch" ${pair})
  review("units ${pair}" 0)
  results("units ${pair}" no_errors no_errors warnings TRUE)
  cp_json_assert_eq("${out}" "0" "units ${pair}" electrical
    unit_difference_count)
endforeach()
# Copperline cannot find which units are in a rule area.
fresh(units)
clean_rules()
add_area("${base}/project/units.kicad_sch" "(dnp no)" "(dnp yes)")
review("units area" 3)
results("units area" incomplete incomplete warnings FALSE)
cp_json_assert_eq("${out}" "rule_area_units" "units area" electrical
  unfitted_problem reason)

# A clean report of KiCad and a clear drawing are the only way to exit 0.
fresh()
set(clean "${text}")
string(JSON sheets LENGTH "${clean}" sheets)
math(EXPR last "${sheets} - 1")
foreach(index RANGE ${last})
  string(JSON clean SET "${clean}" sheets ${index} violations "[]")
endforeach()
file(WRITE "${base}/stub/bin/answers/rules.json" "${clean}")
review("no findings of KiCad" 0)
results("no findings of KiCad" no_errors no_errors no_findings TRUE)

# A failure of one part leaves the other part and is never a pass.
foreach(item IN ITEMS
    "netlist-fail=kicad_exit=incomplete=incomplete"
    "erc-fail=kicad_exit=incomplete=no_findings"
    "erc-silent=kicad_no_output=incomplete=no_findings"
    "svg-fail=kicad_exit=errors=incomplete"
    "svg-silent=drawings_partial=errors=incomplete"
    "svg-partial=drawings_partial=errors=incomplete")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 marker)
  list(GET item 1 reason)
  list(GET item 2 electrical)
  list(GET item 3 drawing)
  fresh()
  file(TOUCH "${base}/stub/bin/stub-${marker}")
  review("${marker}" 3)
  cp_json_assert_off("${out}" "${marker}: complete" complete)
  cp_json_assert_eq("${out}" "${electrical}" "${marker}" electrical result)
  cp_json_assert_eq("${out}" "${drawing}" "${marker}" drawing result)
  if(marker MATCHES "^svg")
    cp_json_assert_eq("${out}" "${reason}" "${marker}" drawing problem reason)
  else()
    cp_json_assert_eq("${out}" "${reason}" "${marker}" electrical problem reason)
  endif()
  if(NOT EXISTS "${base}/out/index.html")
    cp_fail("${marker}: no package")
  endif()
endforeach()
# Without a netlist, the finding of a child sheet is still on that sheet, also
# when KiCad lists it under the root sheet. The unknown facts have no count.
fresh()
edit_answer(rules.json "77edc7db-3a2b-5f09-97e6-2019f6f22938"
  "146ceacb-d5ee-57d6-9415-a2b9233083d8")
foreach(marker IN ITEMS none netlist-fail)
  file(TOUCH "${base}/stub/bin/stub-${marker}")
  review("rules with ${marker}" 3)
  cp_json_assert_eq("${out}" "1" "rules with ${marker}" electrical findings 0
    pages 0)
  cp_json_assert_eq("${out}" "2" "rules with ${marker}" electrical findings 1
    pages 0)
  cp_json_assert_eq("${out}" "146ceacb-d5ee-57d6-9415-a2b9233083d8"
    "rules with ${marker}: item" electrical findings 1 items 0 uuid)
endforeach()
cp_json_assert_type("${out}" "NULL" "no netlist: unknown facts" service unknown)
page_has("no netlist" index.html "cannot count the unknown facts")

# A rule that the project ignores can hide an error, so the review is not
# complete. The rules that KiCad ignores in each project do not count.
foreach(file IN ITEMS rules none)
  fresh()
  if(file STREQUAL "none")
    string(REPLACE "\"footprint_filter\"" "\"pin_to_pin\"" off "${clean}")
    file(WRITE "${base}/stub/bin/answers/rules.json" "${off}")
  else()
    edit_answer(rules.json "\"footprint_filter\"" "\"pin_to_pin\"")
  endif()
  review("rule off, ${file}" 3)
  cp_json_assert_off("${out}" "rule off: complete" complete)
  cp_json_assert_eq("${out}" "rules_turned_off" "rule off" electrical problem
    reason)
  page_has("rule off" index.html "TURNED OFF BY THE PROJECT: pin_to_pin")
  string(JSON ignored GET "${out}" electrical ignored_rules)
  if(NOT ignored MATCHES "\"project\",[^}]*\"pin_to_pin\"")
    cp_fail("rule off: ${ignored}")
  endif()
  if(file STREQUAL "none")
    results("rule off" incomplete incomplete no_findings FALSE)
  else()
    results("rule off" errors errors no_findings FALSE)
  endif()
endforeach()

# KiCad writes one drawing for two sheets with names that differ in the case of
# a letter, or in a hyphen and a slash. Copperline shows none of the two.
fresh()
cp_schem_edit("${root_sheet}" "\"Sheetname\" \"RIGHT\""
  "\"Sheetname\" \"left\"")
review("one drawing for two sheets" 3)
cp_json_assert_eq("${out}" "drawing_name_shared" "one drawing" drawing problem
  reason)
cp_json_assert_eq("${out}" "incomplete" "one drawing" drawing result)
cp_json_assert_off("${out}" "one drawing" complete)
foreach(number IN ITEMS 02 03)
  cp_assert_absent("${base}/out/drawings/sheet-${number}.svg" "one drawing")
endforeach()
page_has("one drawing" index.html "NO DRAWING")

# KiCad changes a backslash in the name of the file.
fresh()
cp_schem_edit("${root_sheet}" "\"Sheetname\" \"RIGHT\""
  "\"Sheetname\" \"A\\\\B\"")
file(WRITE "${base}/stub/bin/answers/drawings.txt"
  "dual-follower.svg\ndual-follower-LEFT.svg\ndual-follower-A_B.svg\n")
review("backslash" 3)
cp_json_assert_eq("${out}" "no_findings" "backslash" drawing result)
cp_schem_edit("${root_sheet}" "\"Sheetname\" \"LEFT\""
  "\"Sheetname\" \"a_b\"")
file(WRITE "${base}/stub/bin/answers/drawings.txt"
  "dual-follower.svg\ndual-follower-A_B.svg\n")
review("backslash and another name" 3)
cp_json_assert_eq("${out}" "drawing_name_shared" "backslash" drawing problem
  reason)

# The rules check gets a sheet with all pins, because KiCad adds an absent pin in
# a random order. The next command gets the sheet of the user again, also after a
# failure and after the end of the time limit.
foreach(item IN ITEMS "none=erc_ok" "erc-fail=kicad_exit"
    "erc-sleep=kicad_timeout")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 marker)
  list(GET item 1 reason)
  fresh()
  cp_schem_read("${root_sheet}" text style)
  string(REGEX REPLACE
    "\\(pin \"[0-9]+\"[ \t\r\n]*\\(uuid \"[^\"]*\"\\)[ \t\r\n]*\\)" "" less
    "${text}")
  if(less STREQUAL text)
    cp_fail("${marker}: the sheet has no pin with a UUID")
  endif()
  cp_schem_write("${root_sheet}" "${less}" "${style}")
  file(GLOB inputs "${base}/stub/bin/input-*")
  if(inputs)
    file(REMOVE ${inputs})
  endif()
  file(TOUCH "${base}/stub/bin/stub-input" "${base}/stub/bin/stub-${marker}")
  if(marker STREQUAL "erc-sleep")
    set(timeout 1000)
  endif()
  review("sheet after ${marker}" 3)
  set(timeout "")
  if(marker STREQUAL "none")
    results("sheet after none" errors errors no_findings TRUE)
  else()
    cp_json_assert_eq("${out}" "${reason}" "sheet after ${marker}" electrical
      problem reason)
  endif()
  file(SHA256 "${root_sheet}" own)
  file(SHA256 "${base}/stub/bin/input-erc.kicad_sch" checked)
  file(SHA256 "${base}/stub/bin/input-svg.kicad_sch" drawn)
  if(checked STREQUAL own)
    cp_fail("sheet after ${marker}: the rules check got an absent pin")
  endif()
  cp_assert_eq("${drawn}" "${own}" "sheet after ${marker}: drawings")
endforeach()

# A stale report of another project is not a result.
fresh()
edit_answer(rules.json "\"source\": \"dual-follower.kicad_sch\""
  "\"source\": \"other.kicad_sch\"")
review("report of another project" 3)
cp_json_assert_eq("${out}" "erc_other_source" "other report" electrical problem
  reason)
cp_json_assert_eq("${out}" "incomplete" "other report" electrical result)

# A missing child sheet: the drawings of the other sheets are there.
fresh()
file(RENAME "${base}/project/bias.kicad_sch" "${base}/bias.kicad_sch")
file(WRITE "${base}/stub/bin/answers/drawings.txt"
  "dual-follower.svg\ndual-follower-LEFT.svg\ndual-follower-RIGHT.svg\n")
review("missing sheet" 3)
results("missing sheet" errors incomplete errors FALSE)
cp_json_assert_eq("${out}" "broken_sheet_link" "missing sheet" drawing findings 0
  rule)
cp_json_assert_eq("${out}" "missing_sheet" "missing sheet" electrical problem
  reason)
foreach(member IN ITEMS open_pins unfitted_parts unfitted_problem
    unit_difference_count unit_differences)
  string(JSON type TYPE "${out}" electrical ${member})
  cp_assert_eq("${type}" "NULL" "missing sheet: ${member}")
endforeach()
page_has("missing sheet" index.html "FILE MISSING")
cp_assert_absent("${base}/out/drawings/sheet-02.svg" "missing sheet: drawing")

# This review makes its private copy without the copy of a project. The copy must
# not be in the libraries of another KiCad, and all libraries must be known (#140).
cp_beside_old("missing sheet" 3 generate review "${base}/project" --output OUTPUT)
set(workdir "${base}/cwd")
set(search_share "")
cp_install_stub("${base}/hidden-kicad" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_unread_searches("${base}" "${base}/hidden-kicad/bin")
foreach(name IN LISTS UNREAD_NAMES)
  foreach(temporary "${base}/tmp" "${base}/hidden-kicad/share/kicad")
    set(label "missing sheet, search ${name}, temporary files in ${temporary}")
    cp_refuse_search("${label}" "${UNREAD_${name}}"
      "${base}/stub/bin/kicad-cli${EXE_SUFFIX}" generate review
      "${base}/project" --output "${base}/unread")
    file(GLOB left "${temporary}/copperline*")
    cp_assert_eq("${left}" "" "${label}: private copies")
    cp_assert_absent("${base}/unread" "${label}")
  endforeach()
endforeach()
set(temporary "${base}/tmp")
file(REMOVE "${base}/bias.kicad_sch")

# What a person states. A hostile text stays a text.
fresh()
file(WRITE "${base}/facts.json" "{\"schema\":\"copperline.review-facts.v1\",\"print_paper\":\"A4\",\"connectors\":[{\"reference\":\"U1\",\"view\":\"<script>alert(1)</script>\",\"pins\":[{\"pin\":\"1\",\"socket\":\"\\\"><img src=x>\",\"source\":\"DS-1\",\"status\":\"verified\"},{\"pin\":\"2\",\"status\":\"disputed\",\"dispute\":\"Two lists\"}]}]}")
review("facts" 3 --facts "${base}/facts.json")
cp_json_assert_eq("${out}" "1" "facts: disputed" service disputed)
page_has("facts" index.html "&lt;script&gt;alert(1)&lt;/script&gt;")
page_has("facts" index.html "&quot;&gt;&lt;img src=x&gt;")
page_has("facts" index.html "DISPUTED:")
page_has("facts" index.html "UNKNOWN")
file(READ "${base}/out/index.html" page)
if(page MATCHES "<script|<img src=x")
  cp_fail("facts: a text of the facts file is markup")
endif()
no_package("no facts file" 2 unreadable_facts --facts "${base}/none.json")
file(WRITE "${base}/facts.json" "{\"schema\":\"copperline.review-facts.v1\",\"score\":9}")
no_package("facts with a score" 2 unsupported_field --facts "${base}/facts.json")

# Refusals before KiCad starts
cp_snapshot("${base}/project" before)
file(MAKE_DIRECTORY "${base}/project/nested")
foreach(place IN ITEMS project project/nested)
  set(temporary "${base}/${place}")
  old_directory("${temporary}")
  no_package("temporary files in ${place}" 2 temporary_in_project)
  is_old_directory(old "${temporary}")
  if(NOT old AND NOT "${SANITIZER_FLAGS}" MATCHES "-fsanitize=[a-z,]*thread")
    cp_fail("an entry was made in ${place}")
  endif()
endforeach()
set(temporary "${base}/tmp")
file(REMOVE_RECURSE "${base}/project/nested")
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "temporary files in the project")
no_package("no such option" 2 usage --score)
no_package("facts without a file" 2 usage --facts)
file(APPEND "${root_sheet}" "x")
no_package("damaged sheet" 2 malformed_sheet)
fresh()
file(REMOVE "${root_sheet}")
review("no root sheet" 2)
cp_assert_absent("${base}/out" "no root sheet")
fresh()
file(MAKE_DIRECTORY "${base}/used")
file(WRITE "${base}/used/note.txt" "mine")
foreach(item IN ITEMS "used=destination_exists" "none/out=invalid_destination"
    "project/out=invalid_destination")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 reason)
  copperline("${name}" 2 generate review "${base}/project" --output
    "${base}/${name}")
  cp_json_assert_eq("${out}" "${reason}" "${name}" error reason)
endforeach()
file(MAKE_DIRECTORY "${base}/new.copperline-stage")
file(WRITE "${base}/new.copperline-stage/note.txt" "mine")
copperline("stage" 2 generate review "${base}/project" --output "${base}/new")
cp_json_assert_eq("${out}" "staging_exists" "stage" error reason)
file(READ "${base}/new.copperline-stage/note.txt" note)
cp_assert_eq("${note}" "mine" "staging directory of another run")
cp_assert_absent("${base}/new" "stage: output")
if(NOT CMAKE_HOST_WIN32)
  string(REPEAT "n" 120 name)
  copperline("long name" 2 generate review "${base}/project" --output
    "${base}/${name}")
  cp_json_assert_eq("${out}" "limit_exceeded" "long name" error reason)
endif()
file(READ "${base}/used/note.txt" note)
cp_assert_eq("${note}" "mine" "used directory")
cp_assert_absent("${base}/project/out" "output in the project")

# A file that cannot be written: no package and no staging directory.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  function(fault label reason output)
    cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty" "ProgramFiles=${base}/empty" "TMPDIR=${base}/tmp"
      "TMP=${base}/tmp" "TEMP=${base}/tmp"
      "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
      "KICAD_SHARE=${base}/stub/share/kicad" "COPPERLINE_KICAD_TIMEOUT_MS="
      ${ARGN} "${FAULT_CLI}" generate review "${base}/project"
      --output "${output}")
    cp_assert_empty_stderr("${err}" "${label}")
    cp_assert_eq("${result}" "1" "${label}: exit ${out}")
    cp_json_assert_off("${out}" "${label}: complete" complete)
    cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
    cp_assert_absent("${output}" "${label}: output")
    cp_assert_absent("${output}.copperline-stage" "${label}: stage")
  endfunction()
  foreach(name IN ITEMS sheet-01.html sheet-02.svg index.html drawings.json)
    fresh()
    cp_snapshot("${base}/project" before)
    fault("${name}" write_failed "${base}/fault"
      "COPPERLINE_TEST_FAIL_CLOSE=destination:${name}:1")
    cp_snapshot("${base}/project" after)
    cp_assert_unchanged("${before}" "${after}" "${name}")
  endforeach()
  # Another directory at the path of the checked parent gets nothing.
  file(MAKE_DIRECTORY "${base}/parent")
  fault("parent swap" write_failed "${base}/parent/new"
    "COPPERLINE_TEST_DRAWINGS_SWAP=${base}/parent-aside")
  foreach(directory IN ITEMS parent parent-aside)
    file(GLOB names "${base}/${directory}/*")
    cp_assert_eq("${names}" "" "parent swap: ${directory}")
  endforeach()
endif()
message(STATUS "PASS installed_drawings")
