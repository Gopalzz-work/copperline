# Ticket #16 without KiCad: the stub gives answers that were recorded with
# KiCad 10.0.8 and have the version text of 10.0.9. The case changes one answer or one input at a time.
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
cp_assert_match("${settings}" "^LC_ALL=C\nLANGUAGE=\nKICAD10_SYMBOL_DIR=[^\n]*stub/share/kicad/symbols\n"
  "settings of KiCad")
# KiCad gets a private directory for temporary files, with its lock file.
foreach(name IN ITEMS TMPDIR TMP TEMP)
  cp_assert_match("${settings}"
    "\n${name}=[^\n]*[/\\]copperline-check-[0-9]+-[0-9]+[/\\]temporary\n"
    "temporary directory of KiCad")
endforeach()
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
cp_beside_old("expectation" 0 generate expectation --project "${base}/project"
  --output OUTPUT)
cp_beside_old("check" 0 check schematic "${base}/project" --expect
  "${base}/expect.json")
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
cp_json_assert_eq("${out}" "board_parity" "board" not_checked 0 code)
string(JSON summary GET "${out}" summary)
cp_assert_match("${summary}" "The board was not compared.$" "board")

# The settings of the project can hide a finding. The report of KiCad does not
# show them, so each one that is not a default of KiCad is a difference.
function(set_rules group value)
  fresh()
  file(READ "${base}/project/dual-follower.kicad_pro" text)
  string(JSON text SET "${text}" "${group}" "${value}")
  file(WRITE "${base}/project/dual-follower.kicad_pro" "${text}")
endfunction()
set(map "")
foreach(row IN ITEMS 000000100002 020100102222 000000101012 010000112112
    000000100002 000000000002 111110111112 000100100002 021200102222
    020100102002 021100102002 222222222222)
  string(REGEX REPLACE "(.)" "\\1," row "${row}")
  string(REGEX REPLACE ",$" "" row "${row}")
  list(APPEND map "[${row}]")
endforeach()
list(JOIN map "," map)
set_rules(erc "{\"pin_map\":[${map}],\"rule_severities\":{\"pin_to_pin\":\"warning\"}}")
design("default settings" 0 pass 0)
string(REPLACE "[0,2,0,1,0,0,1,0,2,2,2,2]" "[0,0,0,1,0,0,1,0,2,2,2,2]" hidden
  "${map}")
set_rules(erc "{\"pin_map\":[${hidden}]}")
design("pin map" 3 fail 1)
has_difference("pin map" differences rule_setting_changed)
string(JSON subject GET "${out}" differences items 0 subject)
cp_assert_eq("${subject}" "pin_map.output.output" "pin map: subject")
set_rules(erc "{\"rule_severities\":{\"pin_not_driven\":\"ignore\",\"duplicate_pins\":\"ignore\"}}")
design("severity" 3 fail 2)
has_difference("severity" differences rule_setting_changed)
set_rules(schematic "{\"connection_grid_size\":10.0}")
design("connection grid" 3 fail 1)
has_difference("connection grid" differences rule_setting_changed)
foreach(value IN ITEMS "{\"pin_map\":[[0,1]]}" "{\"pin_map\":7}"
    "{\"rule_severities\":{\"pin_to_pin\":\"quiet\"}}" "[]")
  set_rules(erc "${value}")
  refused("settings ${value}" 2 rule_settings_malformed)
endforeach()
# An accepted project can have its own settings.
set_rules(erc "{\"rule_severities\":{\"pin_not_driven\":\"warning\"}}")
file(REMOVE "${base}/settings.json")
copperline("own settings" 0 generate expectation --project "${base}/project"
  --output "${base}/settings.json")
cp_json_assert_eq("${out}" "1" "own settings" rule_settings)
copperline("own settings" 0 check schematic "${base}/project"
  --expect "${base}/settings.json")

# A field of the user can have the name of a statement of KiCad.
foreach(name IN ITEMS dnp exclude_from_bom exclude_from_board)
  fresh()
  edit_answer(netlist.xml "<property name=\"MPN\" value=\"LM358DR\"/>"
    "<property name=\"MPN\" value=\"LM358DR\"/>\n<property name=\"${name}\"/>")
  design("statement ${name}" 3 fail 1)
  edit_answer(netlist.xml "<property name=\"${name}\"/>"
    "<property name=\"${name}\" value=\"yes\"/>")
  design("field ${name}" 0 pass 0)
endforeach()

# The netlist has the statements of one unit of a part only.
fresh()
file(READ "${base}/project/dual-follower.kicad_sch" text)
string(FIND "${text}" "(unit 2)" at)
string(SUBSTRING "${text}" 0 ${at} head)
string(SUBSTRING "${text}" ${at} -1 tail)
string(FIND "${tail}" "(dnp no)" found)
string(SUBSTRING "${tail}" 0 ${found} middle)
math(EXPR found "${found} + 8")
string(SUBSTRING "${tail}" ${found} -1 tail)
file(WRITE "${base}/project/dual-follower.kicad_sch"
  "${head}${middle}(dnp yes)${tail}")
design("units differ" 3 fail 1)
has_difference("units differ" differences unit_attributes_differ)
string(JSON subject GET "${out}" differences items 0 subject)
cp_assert_eq("${subject}" "U1" "units differ: subject")

# KiCad uses the state of the symbol, of each sheet above it and of each rule
# area around it. The recorded netlist has the first unit only, and it stays
# the same.
fresh(units)
file(RENAME "${base}/expect.json" "${base}/plain.json")
copperline("units" 0 generate expectation --project "${base}/project"
  --output "${base}/expect.json")
design("units" 0 pass 0)
foreach(i RANGE 2)
  list(GET unit_statements ${i} pair)
  list(GET unit_names ${i} name)
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 from)
  list(GET pair 1 to)
  # RIGHT is one of two uses of a file, and it has U2 only.
  fresh(units)
  set_statement("${base}/project/outer.kicad_sch" "${from}" "${to}" "(sheet\n"
    "\"LEFT\"" "(sheet\n")
  design("sheet ${name}" 3 fail 1)
  cp_json_assert_eq("${out}" "unit_attributes_differ" "sheet ${name}"
    differences items 0 kind)
  cp_json_assert_eq("${out}" "U2" "sheet ${name}" differences items 0 subject)
  # OUTER is two levels above the units.
  fresh(units)
  set_statement("${base}/project/units.kicad_sch" "${from}" "${to}" "(sheet\n")
  design("outer sheet ${name}" 3 fail 2)
  has_difference("outer sheet ${name}" differences unit_attributes_differ)
  # The symbols of U1 and U2 on the root sheet have the state of OUTER.
  foreach(place IN ITEMS "116fe65c-7c69-5bff-a0ea-64ae49dc63e2"
      "5f3af2f7-8a24-5c07-ae65-92fc1aa5df28"
      "0f1450f1-79a2-5ffe-a8e5-6b593dfa26f1"
      "88aeb833-f685-57e5-aa94-c55c5ff727b8")
    file(READ "${base}/project/units.kicad_sch" text)
    string(FIND "${text}" "${place}" at)
    string(SUBSTRING "${text}" 0 ${at} head)
    string(SUBSTRING "${text}" ${at} -1 tail)
    string(FIND "${head}" "${from}" last REVERSE)
    string(LENGTH "${from}" length)
    string(SUBSTRING "${head}" 0 ${last} start)
    math(EXPR last "${last} + ${length}")
    string(SUBSTRING "${head}" ${last} -1 rest)
    file(WRITE "${base}/project/units.kicad_sch" "${start}${to}${rest}${tail}")
  endforeach()
  design("equal ${name}" 0 pass 0)
  # Copperline does not know if the area has the unit.
  fresh(units)
  add_area("${base}/project/inner.kicad_sch" "${from}" "${to}")
  refused("area ${name}" 3 rule_area_units)
endforeach()
set(from "(dnp no)")
set(to "(dnp yes)")
fresh(units)
add_area("${base}/project/units.kicad_sch" "${from}" "${to}")
refused("area on the root sheet" 3 rule_area_units)
# The area adds nothing to units that have its state.
fresh(units)
set_statement("${base}/project/units.kicad_sch" "${from}" "${to}" "(sheet\n")
add_area("${base}/project/inner.kicad_sch" "${from}" "${to}")
design("area below the sheet" 3 fail 2)
# A sheet without a unit, and an area without a state.
fresh(units)
add_area("${base}/project/outer.kicad_sch" "${from}" "${to}")
design("area without a unit" 0 pass 0)
fresh(units)
add_area("${base}/project/units.kicad_sch" "(exclude_from_sim no)"
  "(exclude_from_sim yes)")
design("area of the simulation" 0 pass 0)

# A unit without a UUID has no known state, and that is never the usual one.
fresh(units)
file(READ "${base}/project/inner.kicad_sch" text)
string(REGEX MATCH "\\(dnp no\\)\n\t\t\\(uuid \"[^\"]*\"\\)" found "${text}")
if(found STREQUAL "")
  cp_fail("the fixture has no UUID of unit 2")
endif()
cp_schem_edit("${base}/project/inner.kicad_sch" "${found}" "(dnp yes)")
refused("unit without a UUID" 3 unit_not_found)
file(RENAME "${base}/plain.json" "${base}/expect.json")

# The private directory is never made in the project.
fresh()
cp_snapshot("${base}/project" before)
refused_temporary("temporary files in the project" "${base}/project")
refused_temporary("baseline in the project" "${base}/project"
  generate expectation --project "${base}/project" --output "${base}/none.json")
file(MAKE_DIRECTORY "${base}/project/nested")
refused_temporary("temporary files below the project" "${base}/project/nested")
file(REMOVE_RECURSE "${base}/project/nested")
# The control: a directory that is made and removed again is found.
if(UNIX)
  file(MAKE_DIRECTORY "${base}/control")
  old_directory("${base}/control")
  is_old_directory(old "${base}/control")
  cp_assert_eq("${old}" "ON" "control: old directory")
  file(MAKE_DIRECTORY "${base}/control/short")
  file(REMOVE_RECURSE "${base}/control/short")
  is_old_directory(old "${base}/control")
  cp_assert_eq("${old}" "OFF" "control: a directory for a short time")
endif()
file(GLOB left "${base}/project/copperline*")
cp_assert_eq("${left}" "" "temporary files in the project")
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "temporary files in the project")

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

# The same number of findings, but one is on a pin of another net.
fresh()
edit_answer(rules.json "b9c64bd3-bfac-5e24-9364-f90a4ef6929c"
  "ca63dc78-2599-52f5-92ba-17804ace6eb3" "50.8" "66.04")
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
    "version|\"kicad_version\": \"10.0.9\"|\"kicad_version\": \"10.0.90\"|erc_other_release"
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
edit_answer(netlist.xml "Eeschema 10.0.9" "Eeschema 9.0.8")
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
    # The programs before this one must end in this time, also on a slow computer.
    # This one sleeps for 30 seconds.
    set(timeout 5000)
  endif()
  refused("${marker}" "${status}" "${reason}")
  set(timeout "")
endforeach()
fresh()
file(WRITE "${base}/stub/bin/answers/drawings.txt"
  "dual-follower.svg\ndual-follower-LEFT.svg\n")
refused("one drawing less" 5 drawings_partial)

# KiCad takes the second name of a net at random. The check reads the names from the
# sheet, and it stops if there are too many objects. A sheet with two names has no
# choice, and a drawing or the size of a text has no effect.
function(named_net label status names wires text)
  fresh()
  set(sheet "${base}/project/dual-follower.kicad_sch")
  cp_schem_read("${sheet}" content style)
  string(REPLACE "(label " "(text " content "${content}")
  set(more "(wire (pts (xy 0 0) (xy 50 0)))\n${text}")
  foreach(name IN LISTS names)
    string(APPEND more "(label \"${name}\" (at 10 0 0) (uuid \"90000000-0000-4000-8000-00000000000${name}\"))\n")
  endforeach()
  string(REPEAT "(wire (pts (xy 0 90) (xy 50 90)))\n" "${wires}" rest)
  string(REPLACE "(sheet_instances" "${more}${rest}(sheet_instances" content
    "${content}")
  cp_schem_write("${sheet}" "${content}" "${style}")
  set(items "")
  foreach(name IN ITEMS 1 2)
    list(APPEND items "{\"description\":\"Label '${name}'\",\"pos\":{\"x\":10,\"y\":0},\"uuid\":\"90000000-0000-4000-8000-00000000000${name}\"}")
  endforeach()
  list(JOIN items "," items)
  file(READ "${base}/stub/bin/answers/rules.json" rules)
  string(JSON rules SET "${rules}" sheets 0 violations "[{\"description\":\"Both\",\"severity\":\"warning\",\"type\":\"multiple_net_names\",\"items\":[${items}]}]")
  file(WRITE "${base}/stub/bin/answers/rules.json" "${rules}")
  file(REMOVE "${base}/names.json")
  copperline("${label}" "${status}" generate expectation --project
    "${base}/project" --output "${base}/names.json")
  set(out "${out}" PARENT_SCOPE)
endfunction()
named_net("three names" 0 "1;2;3" 1 "")
named_net("size of a text" 0 "1;2;3" 1
  "(text \"note\" (at 0 0 0) (effects (font (size 0 0))))\n")
named_net("two names, many wires" 0 "1;2" 16384 "")
named_net("three names, many wires" 2 "1;2;3" 16384 "")
cp_json_assert_eq("${out}" "limit_exceeded" "many wires" error reason)
string(JSON message GET "${out}" error message)
cp_assert_match("${message}"
  "dual-follower.kicad_sch.*16384 connected objects, 16384 instances .*32768 pins"
  "many wires")

# Git can give the list the line ends of Windows. file(WRITE) on Windows adds a
# second CR to such a text, so the end of the line is a parameter here.
fresh()
file(STRINGS "${base}/stub/bin/answers/drawings.txt" lines)
list(JOIN lines "\n" text)
file(CONFIGURE OUTPUT "${base}/stub/bin/answers/drawings.txt"
  CONTENT "${text}\n" @ONLY NEWLINE_STYLE WIN32)
file(READ "${base}/stub/bin/answers/drawings.txt" bytes HEX)
cp_assert_match("${bytes}" "^(([2-7].)+0d0a)+$" "line ends of Windows: bytes")
design("line ends of Windows" 0 pass 0)

# A signal during a run of KiCad leaves no private copy.
if(UNIX)
  fresh()
  file(TOUCH "${base}/stub/bin/stub-svg-sleep")
  file(WRITE "${base}/signal.sh" "
TMPDIR='${base}/tmp' KICAD_CLI='${base}/stub/bin/kicad-cli' KICAD_SHARE='${base}/stub/share/kicad' PATH='${base}/empty' '${CLI}' check schematic '${base}/project' --expect '${base}/expect.json' &
pid=$!
n=0
while [ $n -lt 200 ]; do
  set -- '${base}/tmp'/copperline-check-*/project-drawings
  [ -d \"$1\" ] && break
  n=$((n + 1))
  sleep 0.1
done
[ -d \"$1\" ] || exit 99
sleep 0.2
kill -TERM $pid
wait $pid
")
  execute_process(COMMAND sh "${base}/signal.sh" RESULT_VARIABLE result
    OUTPUT_QUIET ERROR_QUIET TIMEOUT 25)
  cp_assert_match("${result}" "^143$" "signal TERM: exit")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "signal TERM: temporary files")
endif()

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

# The document has each reason that these commands can give.
file(READ "${SOURCE_DIR}/docs/schematic-check.md" document)
set(reasons "")
foreach(name IN ITEMS check check_side check_rules check_files check_cli
    check_verdict
    kicad_run erc_report netlist_read expectation)
  file(READ "${SOURCE_DIR}/engine/src/${name}.c" text)
  string(REPLACE ";" " " text "${text}")
  string(REGEX MATCHALL
    "\"[a-z]+_[a-z_]+\",[ \n]*(c->error|message|\"[A-Z])" found "${text}")
  list(APPEND reasons ${found})
endforeach()
list(TRANSFORM reasons REPLACE "^\"([a-z_]+)\".*" "\\1")
list(REMOVE_DUPLICATES reasons)
list(LENGTH reasons count)
if(count LESS 30)
  cp_fail("the search found only ${count} reasons")
endif()
foreach(reason IN LISTS reasons)
  string(FIND "${document}" "`${reason}`" at)
  if(at EQUAL -1)
    cp_fail("docs/schematic-check.md does not have the reason ${reason}")
  endif()
endforeach()
message(STATUS "PASS installed_schematic_check")
