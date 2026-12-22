# Ticket #16 without KiCad: the stub gives recorded answers of KiCad 10.0.8. The
# case changes one answer or one input at a time.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/schematic-check")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)
set(root "9d9cc497-5188-5798-98a3-64cb51260943")

# The verdict and the number of blocking differences of a complete check.
function(design label status verdict blocking)
  cp_snapshot("${base}/project" before)
  copperline("${label}" "${status}" check schematic "${base}/project"
    --expect "${base}/expect.json")
  cp_snapshot("${base}/project" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" verdict)
  cp_json_assert_on("${out}" "${label}: complete" complete)
  cp_json_assert_eq("${out}" "${blocking}" "${label}: blocking" differences
    blocking)
  cp_json_assert_eq("${out}" "not_applicable" "${label}: board" checks 10 result)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The expectation of an accepted project. The command never replaces a file.
fresh()
file(TOUCH "${base}/stub/bin/stub-settings")
copperline("baseline" 0 generate expectation --project "${base}/project"
  --output "${base}/expect.json")
foreach(pair IN ITEMS "sheets=3" "components=5" "pins=16" "findings=2")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 key)
  list(GET pair 1 number)
  cp_json_assert_eq("${out}" "${number}" "baseline" ${key})
endforeach()
file(READ "${base}/stub/bin/settings.txt" settings)
cp_assert_match("${settings}" "^LC_ALL=C\nLANGUAGE=\nKICAD10_SYMBOL_DIR=[^\n]*stub/share/kicad/symbols\n$"
  "settings of KiCad")
file(SHA256 "${base}/expect.json" first)
refused("no replacement" 2 destination_exists generate expectation
  --project "${base}/project" --output "${base}/expect.json")
# A name without a directory is a file in the working directory.
copperline("same baseline" 0 generate expectation --project "${base}/project"
  --output expect-2.json)
cp_assert_file_equal("${base}/expect.json" "${base}/cwd/expect-2.json" "baseline")
file(REMOVE "${base}/cwd/expect-2.json")
foreach(name IN ITEMS "no-directory/new.json" "new/")
  refused("output '${name}'" 2 destination_exists generate expectation
    --project "${base}/project" --output "${name}")
endforeach()

# The same project. Each part of the check has a result.
design("same" 0 pass 0)
string(JSON checks LENGTH "${out}" checks)
cp_assert_eq("${checks}" "11" "same: checks")
foreach(i RANGE 9)
  string(JSON result GET "${out}" checks ${i} result)
  string(JSON compared GET "${out}" checks ${i} compared)
  string(JSON id GET "${out}" checks ${i} id)
  cp_assert_eq("${result}" "pass" "same: ${id}")
  if(compared EQUAL 0)
    cp_fail("same: ${id} passes without a comparison")
  endif()
endforeach()
cp_json_assert_eq("${out}" "2" "same: findings" findings unchanged)
file(TOUCH "${base}/project/dual-follower.kicad_pcb")
copperline("board" 0 check schematic "${base}/project" --expect "${base}/expect.json")
cp_json_assert_eq("${out}" "not_checked" "board" checks 10 result)

# A report in another language, with the findings in another order.
fresh()
edit_answer(rules.json "Input Power pin not driven by any Output Power pins"
  "Eingangsstromanschluss wird nicht getrieben"
  "Symbol U1 Pin 8 [V+, Power input, Line]" "Symbol U1 Pin 8 [V+, Leistungseingang, Linie]"
  "Unconnected wire endpoint" "Nicht verbundenes Leitungsende"
  "Vertical Wire, length" "Vertikale Leitung, Länge"
  "SPICE model issue" "Problem mit dem SPICE-Modell")
design("german" 0 pass 0)
cp_json_assert_eq("${out}" "2" "german" findings unchanged)

# The same number of findings, but one is on another pin.
fresh()
edit_answer(rules.json "b9c64bd3-bfac-5e24-9364-f90a4ef6929c"
  "ca63dc78-2599-52f5-92ba-17804ace6eb3" "109.22" "109.22")
design("other finding" 3 fail 1)
cp_json_assert_eq("${out}" "1" "other finding: new" findings new)
cp_json_assert_eq("${out}" "1" "other finding: fixed" findings fixed)
has_difference("other finding" differences finding_new)
fresh()
edit_answer(rules.json "\"key\": \"footprint_filter\"" "\"key\": \"pin_to_pin\"")
design("ignored rule" 3 fail 1)
has_difference("ignored rule" differences rule_ignored)
fresh()
edit_answer(rules.json "\"severity\": \"error\""
  "\"severity\": \"error\",\n\"excluded\": true,\n\"comment\": \"accepted\"")
copperline("excluded" 3 check schematic "${base}/project" --expect "${base}/expect.json")
cp_json_assert_eq("${out}" "1" "excluded" findings excluded)
has_difference("excluded" differences exclusion_added)

# Reports that are not a result.
foreach(change IN ITEMS
    "source|\"source\": \"dual-follower.kicad_sch\"|\"source\": \"other.kicad_sch\"|erc_other_source"
    "version|\"kicad_version\": \"10.0.8\"|\"kicad_version\": \"10.0.80\"|erc_other_release"
    "sheet|64cb51260943/50f72d94|64cb51260943/50f72d95|erc_sheets_differ"
    "severity|\"exclusion\"|\"info\"|erc_partial")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 label)
  list(GET change 1 from)
  list(GET change 2 to)
  list(GET change 3 reason)
  fresh()
  edit_answer(rules.json "${from}" "${to}")
  refused("report ${label}" 5 "${reason}")
endforeach()
file(READ "${source}/answers/rules.json" text)
string(SUBSTRING "${text}" 0 1200 part)
file(WRITE "${base}/stub/bin/answers/rules.json" "${part}")
refused("report cut" 5 erc_malformed)
file(WRITE "${base}/stub/bin/answers/rules.json" "")
refused("report empty" 5 kicad_no_output)
fresh()
edit_answer(netlist.xml "@SOURCE@" "/elsewhere/other.kicad_sch")
refused("netlist source" 5 netlist_other_source)
fresh()
edit_answer(netlist.xml "Eeschema 10.0.8" "Eeschema 9.0.8")
refused("netlist version" 5 netlist_other_release)

# Each distinct end of a command.
foreach(item IN ITEMS "netlist-fail=5=kicad_exit" "netlist-silent=5=kicad_no_output"
    "netlist-flood=5=kicad_output_limit" "erc-fail=5=kicad_exit"
    "erc-silent=5=kicad_no_output" "svg-fail=5=kicad_exit"
    "svg-silent=5=drawings_partial" "svg-partial=5=drawing_malformed"
    "upgrade-fail=5=kicad_exit" "netlist-crash=5=kicad_signal"
    "erc-sleep=6=kicad_timeout")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 marker)
  list(GET item 1 status)
  list(GET item 2 reason)
  if(WIN32 AND marker STREQUAL "netlist-crash")
    continue()
  endif()
  fresh()
  file(TOUCH "${base}/stub/bin/stub-${marker}")
  if(marker STREQUAL "erc-sleep")
    set(timeout 1000)
  endif()
  refused("${marker}" "${status}" "${reason}")
  set(timeout "")
endforeach()
fresh()
file(WRITE "${base}/stub/bin/answers/drawings.txt"
  "dual-follower.svg\ndual-follower-LEFT.svg\n")
refused("one drawing less" 5 drawings_partial)

# A label on another net: the rules report is the same, but the pins are not.
fresh()
string(CONCAT pin "      <node ref=\"U1\" pin=\"3\" pinfunction=\"+_3\" pintype=\"input\"/>\n")
file(READ "${base}/stub/bin/answers/netlist.xml" text)
string(REGEX MATCH "      <node ref=\"U1\" pin=\"3\"[^\n]*\n" pin "${text}")
string(REGEX MATCH "      <node ref=\"U1\" pin=\"4\"[^\n]*\n" ground "${text}")
if(pin STREQUAL "" OR ground STREQUAL "")
  cp_fail("the recorded netlist has no pins of U1")
endif()
string(REPLACE "${pin}" "" text "${text}")
string(REPLACE "${ground}" "${ground}${pin}" text "${text}")
file(WRITE "${base}/stub/bin/answers/netlist.xml" "${text}")
copperline("moved pin" 3 check schematic "${base}/project" --expect "${base}/expect.json")
cp_json_assert_eq("${out}" "fail" "moved pin" verdict)
cp_json_assert_eq("${out}" "fail" "moved pin: connectivity" checks 4 result)
cp_json_assert_eq("${out}" "pass" "moved pin: rules" checks 5 result)
has_difference("moved pin" differences pin_moved)

# The save of KiCad changes a sheet, or only the netlist after it.
fresh()
file(COPY_FILE "${base}/project/bias.kicad_sch"
  "${base}/stub/bin/answers/bias.kicad_sch")
edit_answer(bias.kicad_sch "ca63dc78-2599-52f5-92ba-17804ace6eb3"
  "ca63dc78-2599-52f5-92ba-17804ace6eb4")
answer(netlist.xml project-netlist.xml)
answer(netlist.xml saved-netlist.xml)
edit_answer(saved-netlist.xml "ca63dc78-2599-52f5-92ba-17804ace6eb3"
  "ca63dc78-2599-52f5-92ba-17804ace6eb4")
design("identifier lost" 3 fail 0)
cp_json_assert_eq("${out}" "fail" "identifier lost" checks 7 result)
has_difference("identifier lost" resave_differences identifier_missing)
has_difference("identifier lost" resave_differences component_missing)
fresh()
answer(netlist.xml project-netlist.xml)
file(WRITE "${base}/stub/bin/answers/saved-netlist.xml" "${text}")
design("other nets after the save" 3 fail 0)
has_difference("other nets after the save" resave_differences pin_moved)

# Another project has nothing in common with the expectation.
fresh()
set(other "19d9c497-5188-5798-98a3-64cb51260943")
cp_schem_edit("${base}/project/dual-follower.kicad_sch" "${root}" "${other}")
cp_schem_edit("${base}/project/bias.kicad_sch" "${root}" "${other}")
edit_answer(rules.json "${root}" "${other}")
refused("another project" 3 nothing_to_compare)

# A changed or foreign expectation.
fresh()
file(READ "${base}/expect.json" text)
string(REPLACE "\"value\":\"10k\"" "\"value\":\"11k\"" changed "${text}")
file(WRITE "${base}/changed.json" "${changed}")
refused("changed expectation" 2 expectation_changed check schematic
  "${base}/project" --expect "${base}/changed.json")
file(WRITE "${base}/changed.json" "{\"schema\":\"copperline.part.v1\"}")
refused("foreign expectation" 2 invalid_expectation check schematic
  "${base}/project" --expect "${base}/changed.json")
refused("no expectation file" 2 unreadable_expectation check schematic
  "${base}/project" --expect "${base}/absent.json")
refused("no option" 2 usage check schematic "${base}/project")
refused("two sources" 2 usage generate expectation "${base}/plan.json"
  --project "${base}/project" --output "${base}/x.json")
message(STATUS "PASS installed_schematic_check")
