# Ticket #22: the installed command calculates the constraints of the fixture
# and writes the KiCad files for a project of the synthetic libraries. KiCad
# itself is not necessary. The registered KiCad case proves the same files with
# the real tool. The expected numbers are those of
# fixtures/constraints/README.md, which a person can calculate again.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/constraints")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
file(COPY "${FIXTURES}/constraints" DESTINATION "${base}")
set(input "${base}/constraints")
set(model "${input}/nominal.constraints.json")
cp_snapshot("${input}" before)
set(command_count 0)

# Run the command without a KiCad installation and require the exit status.
function(run label expected)
  cp_run("${base}/cwd" out err status "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "${CLI}" ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${status}" "${expected}" "${label}: exit status (${out})")
  cp_json_assert_eq("${out}" "copperline.constraints.v1" "${label}" schema)
  cp_json_assert_off("${out}" "${label}: verified" design_verified)
  set(report "${out}" PARENT_SCOPE)
  math(EXPR command_count "${command_count}+1")
  set(command_count "${command_count}" PARENT_SCOPE)
endfunction()

# CMake prints a number of JSON with 17 digits. Round it to one nanometre.
function(round_number text out)
  if(text MATCHES "^([0-9]+)\\.([0-9][0-9][0-9][0-9][0-9][0-9])([0-9])[0-9]*$")
    set(whole "${CMAKE_MATCH_1}")
    set(next "${CMAKE_MATCH_3}")
    math(EXPR value "1${CMAKE_MATCH_2}")
    if(next GREATER 4)
      math(EXPR value "${value}+1")
    endif()
    math(EXPR whole "${whole}+${value}/1000000-1")
    string(SUBSTRING "${value}" 1 -1 value)
    string(REGEX REPLACE "0+$" "" value "${value}")
    set(text "${whole}")
    if(NOT value STREQUAL "")
      set(text "${whole}.${value}")
    endif()
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# Require members of one item of an array: ARRAY ID MEMBER VALUE [...]. ID is
# the member id, or net for the array nets.
function(expect array id)
  set(key id)
  if(array STREQUAL "nets")
    set(key net)
  endif()
  string(JSON count LENGTH "${report}" "${array}")
  set(index 0)
  while(index LESS count)
    string(JSON found GET "${report}" "${array}" ${index} ${key})
    if(found STREQUAL id)
      set(rest ${ARGN})
      while(rest)
        list(POP_FRONT rest member value)
        string(REPLACE "/" ";" member "${member}")
        string(JSON actual GET "${report}" "${array}" ${index} ${member})
        round_number("${actual}" actual)
        cp_assert_eq("${actual}" "${value}" "${id}: ${member}")
      endwhile()
      return()
    endif()
    math(EXPR index "${index}+1")
  endwhile()
  cp_fail("${array} has no item ${id}")
endfunction()

# The check
run("nominal" 0 check constraints "${model}")
set(nominal "${report}")
cp_json_assert_on("${report}" "nominal" ok)
cp_json_assert_on("${report}" "nominal" complete)
cp_json_assert_off("${report}" "nominal" changed)
cp_json_assert_eq("${report}" "check_constraints" "nominal" operation)
foreach(count IN ITEMS pass=60 fail=0 not_checked=0 open_obligations=6)
  string(REPLACE "=" ";" count "${count}")
  list(GET count 0 name)
  list(GET count 1 value)
  cp_json_assert_eq("${report}" "${value}" "nominal: ${name}" counts ${name})
endforeach()
expect(results "width:POWER/outer" kind track_width state pass minimum 0.60973
  limited_by voltage_drop electrical_minimum/temperature_rise 0.387834
  electrical_minimum/voltage_drop 0.60973 process_minimum 0.1 maximum 5
  preferred 2 current "4.208 A" severity error verification/method kicad_drc
  verification/rule "copperline width POWER outer")
expect(results "width:RETURN/inner" minimum 1.596961
  limited_by temperature_rise electrical_minimum/voltage_drop 1.255326)
expect(results "clearance:POWER/LOGIC" minimum 0.2 process_minimum 0.1
  voltage_difference "26 V" limited_by voltage_difference)
expect(results "clearance:LOGIC/SIGNAL" minimum 0.1 limited_by process
  verification/rule "copperline process clearance")
expect(results "creepage:POWER/LOGIC" minimum 0.6
  verification/rule "copperline creepage POWER LOGIC")
expect(results "preference:track_width" kind price_preference preferred 0.15
  verification/method engine)
expect(classes LOGIC router_defaults/track_width 0.48447
  router_defaults/clearance 0.15 router_defaults/via_diameter 0.6
  router_defaults/via_hole 0.3)
expect(nets FB class SIGNAL state pass)
# An obligation stays open, and it names the person or the check that closes it.
expect(obligations decoupling kind placement state not_checked stage board
  pins/0/component c_u1 pins/0/pin 2 pins/0/net V5
  verification/method human_review verification/by "Layout reviewer")
expect(obligations feedback away_from/0 V24F cases/0 nominal cases/1 worst_case)
cp_json_assert_eq("${report}" "worst_case" "nominal: cases" cases 1)
set(open "")
string(JSON count LENGTH "${report}" not_checked)
set(index 0)
while(index LESS count)
  string(JSON code GET "${report}" not_checked ${index} code)
  list(APPEND open "${code}")
  math(EXPR index "${index}+1")
endwhile()
foreach(code IN ITEMS operating_cases zones zone_fills effective_classes local_clearances pads_without_class
    copper_graphics creepage_between_sides narrow_slots signal_numbers part_values
    pulsed_current missing_obligations)
  if(NOT code IN_LIST open)
    cp_fail("the report does not name ${code}: ${open}")
  endif()
endforeach()
expect(obligations data-return reference_net GND verification/method checker)
expect(obligations data-pair limits/0/quantity track_length limits/0/maximum 80
  limits/0/kicad_rule "copperline track_length data-pair")
expect(obligations sense-probe verification/method bench_test)
cp_json_length("${report}" count not_checked)
if(count LESS 10)
  cp_fail("the report names only ${count} limits of the check")
endif()
run("repeated" 0 check constraints "${model}")
cp_assert_eq("${report}" "${nominal}" "the same input gives the same report")

# The schematic project
set(kicad "${base}/kicad")
set(table "${kicad}/share/kicad/template/sym-lib-table")
cp_part_install("${kicad}")
file(COPY_FILE "${FIXTURES}/schematic/share/kicad/symbols/power.kicad_sym"
  "${kicad}/share/kicad/symbols/power.kicad_sym")
cp_schem_edit("${table}" "(version 7)"
  "(version 7)\n\t(lib (name \"power\") (type \"KiCad\") (uri \"\${KICAD10_SYMBOL_DIR}/power.kicad_sym\") (options \"\") (descr \"\"))")
file(WRITE "${kicad}/bin/stub-svg" "1\n")
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err status
  generate schematic "${input}/board.plan.json" --output "${base}/project")
cp_assert_eq("${status}" "0" "schematic: exit status (${out})")
cp_snapshot("${base}/project" project_before)

# The files
run("generation" 0 generate constraints "${model}" --project "${base}/project"
  --output "${base}/first")
cp_json_assert_on("${report}" "generation" changed)
cp_json_assert_eq("${report}" "generate_constraints" "generation" operation)
expect(nets SENSE_L class SIGNAL kicad_name "/LEFT/SENSE")
expect(nets V24 class POWER kicad_name "/V24" pins/0/reference F1)
file(GLOB names RELATIVE "${base}/first" "${base}/first/*")
cp_assert_eq("${names}"
  "constraint-board.kicad_dru;constraint-board.kicad_pro;copperline-constraints.json"
  "output files")
file(READ "${base}/first/copperline-constraints.json" text)
string(STRIP "${text}" text)
string(STRIP "${report}" printed)
cp_assert_eq("${text}" "${printed}" "the stored report")
file(READ "${base}/first/constraint-board.kicad_dru" rules)
cp_assert_match("${rules}" "^\\(version 1\\)\n" "rules: version")
string(FIND "${rules}" "(constraint track_width (min 0.60973mm) (opt 2mm) (max 5mm))" at)
if(at EQUAL -1)
  cp_fail("the rules do not have the width of POWER")
endif()
file(READ "${base}/first/constraint-board.kicad_pro" settings)
cp_json_length("${settings}" count net_settings netclass_patterns)
cp_assert_eq("${count}" "9" "one pattern for each net")
cp_json_assert_eq("${settings}" "2" "default width of POWER" net_settings
  classes 1 track_width)
run("second generation" 0 generate constraints "${model}" --project
  "${base}/project" --output "${base}/second")
cp_schem_same_files("${base}/first" "${base}/second" "generation")
# Each file has line feeds only and no path of the test. The report is too long
# for one regular expression, so examine it in parts.
foreach(name IN LISTS names)
  file(SIZE "${base}/first/${name}" size)
  set(offset 0)
  while(offset LESS size)
    file(READ "${base}/first/${name}" hex OFFSET ${offset} LIMIT 4096 HEX)
    string(REGEX MATCH "^([0-9a-f][0-9a-f])*0d" carriage "${hex}")
    cp_assert_eq("${carriage}" "" "${name}: line endings")
    math(EXPR offset "${offset}+4096")
  endwhile()
  file(READ "${base}/first/${name}" text)
  string(FIND "${text}" "${WORK}" at)
  cp_assert_eq("${at}" "-1" "${name}: absolute path")
endforeach()
cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}" "the project")

# A refusal names its reason and leaves no file.
function(refuse label status reason output)
  run("${label}" "${status}" ${ARGN} --output "${output}")
  if(NOT reason STREQUAL "-")
    cp_json_assert_eq("${report}" "${reason}" "${label}: ${report}" error reason)
  endif()
  cp_json_assert_off("${report}" "${label}: ok" ok)
  cp_json_assert_off("${report}" "${label}: changed" changed)
  cp_assert_absent("${output}.copperline-stage" "${label}: staging directory")
  set(report "${report}" PARENT_SCOPE)
  set(command_count "${command_count}" PARENT_SCOPE)
endfunction()

set(good generate constraints "${model}" --project "${base}/project")
refuse("existing output" 2 destination_exists "${base}/first" ${good})
cp_schem_same_files("${base}/first" "${base}/second" "existing output")
refuse("no parent" 2 invalid_destination "${base}/none/out" ${good})
refuse("inside the project" 2 invalid_destination "${base}/project/out" ${good})
file(MAKE_DIRECTORY "${base}/third.copperline-stage")
run("old stage" 2 ${good} --output "${base}/third")
cp_json_assert_eq("${report}" "staging_exists" "old stage" error reason)
cp_assert_absent("${base}/third" "old stage")
refuse("no project" 2 unreadable_input "${base}/out" generate constraints
  "${model}" --project "${base}/none")

# Change one file of a copy of the project: FILE FROM TO.
function(refuse_project label reason name from to)
  file(REMOVE_RECURSE "${base}/changed")
  file(COPY "${base}/project/" DESTINATION "${base}/changed")
  cp_schem_edit("${base}/changed/${name}" "${from}" "${to}")
  refuse("${label}" 2 "${reason}" "${base}/out" generate constraints "${model}"
    --project "${base}/changed")
  cp_assert_absent("${base}/out" "${label}")
  set(command_count "${command_count}" PARENT_SCOPE)
endfunction()

set(manifest copperline-schematic.json)
set(sheet constraint-board.kicad_sch)
refuse_project("another manifest" invalid_manifest ${manifest}
  "schematic-manifest.v1" "schematic-manifest.v9")
refuse_project("another component" invalid_manifest ${manifest} "\"c_r1\""
  "\"c_r9\"")
refuse_project("project name" invalid_manifest ${manifest}
  "\"project\":\"constraint-board\"" "\"project\":\"../constraint-board\"")
refuse_project("edited settings" edited_project constraint-board.kicad_pro "{"
  "{ ")
refuse_project("two nets joined" different_connection ${sheet}
  "(label \"DATA-\"" "(label \"DATA+\"")
refuse_project("quotation mark" unsupported_net_name ${sheet} "(label \"FB\""
  "(label \"F'B\"")
# The length rule of the pair compares names. KiCad has wildcards there, and it
# ignores the case of the letters.
refuse_project("wildcard" unsupported_net_name ${sheet} "(label \"DATA+\""
  "(label \"DATA*\"")
# KiCad replaces a text variable in a label. An open one disables all rules.
refuse_project("text variable" unsupported_net_name ${sheet} "(label \"FB\""
  "(label \"\${X}\"")
refuse_project("open variable" unsupported_net_name ${sheet} "(label \"FB\""
  "(label \"A\${B\"")
refuse_project("expression" unsupported_net_name ${sheet} "(label \"FB\""
  "(label \"@{1+1}\"")
refuse_project("replaced word" unsupported_net_name ${sheet} "(label \"FB\""
  "(label \"{lt}\"")
refuse_project("replaced word in a name" unsupported_net_name ${sheet}
  "(label \"FB\"" "(label \"{slash}A{space}B\"")
# A field of a label can give a second class to its net.
foreach(field IN ITEMS "(property \"Netclass\"" "(property \"Net Class\""
    "(property \"NETCLASS\"" "(property \"Net\\x63lass\""
    "(property private \"Netclass\"" "(property Netclass"
    "( property\tprivate\n\"Netclass\"" "(property\"Netclass\""
    "(property \"Netzklasse\"" "(property \"网络类\"" "(property \"Note\"")
  refuse_project("field ${field}" net_class_in_sheet ${sheet} "(label \"FB\""
    "(label \"FB\" ${field} \"POWER\" (at 0 0 0))")
endforeach()
# KiCad does not read a line that starts with a number sign.
refuse_project("comment before a name" comment_in_sheet ${sheet}
  "(label \"FB\"" "(label \"FB\" (property\n# note\n\"Netclass\" \"POWER\")")
refuse_project("label in a comment" comment_in_sheet ${sheet}
  "(label \"FB\"" "\n #(label \"FB\"")
# KiCad loads the first file of a child sheet.
foreach(field IN ITEMS "Sheetfile" "Sheet file" "Sheetname" "Netclass" "Note")
  refuse_project("child sheet with ${field}" unsupported_sheet_field ${sheet}
    "(property \"Sheetfile\"" "(property \"${field}\" \"other.kicad_sch\" (at 0 0 0)) (property \"Sheetfile\"")
endforeach()
refuse_project("field of a child sheet" net_class_in_sheet sense.kicad_sch
  "(hierarchical_label \"" "(hierarchical_label (property private\n\"Netclass\" \"POWER\") \"")
refuse_project("letter case" unsupported_net_name ${sheet} "(label \"DATA+\""
  "(label \"fb\"")
refuse_project("damaged sheet" - ${sheet} "(kicad_sch" "(kicad_pcb")
refuse_project("another reference" different_connection ${sheet}
  "(reference \"R102\"" "(reference \"R99\"")

# Change the first occurrence only.
function(edit_first file from to)
  file(READ "${file}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("${file} has no text: ${from}")
  endif()
  string(LENGTH "${from}" length)
  math(EXPR rest "${at}+${length}")
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${rest} -1 tail)
  file(WRITE "${file}" "${head}${to}${tail}")
endfunction()

function(refuse_first label reason from to)
  file(REMOVE_RECURSE "${base}/changed")
  file(COPY "${base}/project/" DESTINATION "${base}/changed")
  edit_first("${base}/changed/${sheet}" "${from}" "${to}")
  refuse("${label}" 2 "${reason}" "${base}/out" generate constraints "${model}"
    --project "${base}/changed")
  set(command_count "${command_count}" PARENT_SCOPE)
endfunction()

# Mark the part R102 in the sheet. The plan has it as fitted.
file(READ "${base}/project/${sheet}" text)
string(FIND "${text}" "(property \"Reference\" \"R102\"" at)
string(SUBSTRING "${text}" 0 ${at} head)
string(FIND "${head}" "(dnp no)" at REVERSE)
string(SUBSTRING "${text}" ${at} 200 found)
string(REPLACE "(dnp no)" "(dnp yes)" marked "${found}")
refuse_first("part that is not fitted" different_parts "${found}" "${marked}")
refuse_first("net divided" different_connection "(label \"FB\"" "(label \"FBX\"")
file(READ "${base}/project/${sheet}" text)
string(REGEX MATCH "\\(label \"FB\"[ \n\t]*(\\(at [^)]*\\))" found "${text}")
set(place "${CMAKE_MATCH_1}")
refuse_first("two labels" ambiguous_net_name "(label \"FB\""
  "(label \"FB2\" ${place} (effects (font (size 1.27 1.27))) (uuid \"00000000-0000-4000-8000-000000000001\"))\n\t(label \"FB\"")
refuse_first("two global names" ambiguous_net_name "(label \"FB\""
  "(global_label \"FB2\" (shape input) ${place} (effects (font (size 1.27 1.27))) (uuid \"00000000-0000-4000-8000-000000000001\"))\n\t(global_label \"FB3\" (shape input) ${place} (effects (font (size 1.27 1.27))) (uuid \"00000000-0000-4000-8000-000000000002\"))\n\t(label \"FB\"")

# KiCad adds this field to a global label. It gives no class.
file(REMOVE_RECURSE "${base}/changed")
file(COPY "${base}/project/" DESTINATION "${base}/changed")
cp_schem_edit("${base}/changed/${sheet}" "(label \"FB\""
  "(label \"FB\" (property \"Intersheetrefs\" \"# (1)\" (at 0 0 0))")
run("field for the sheet numbers" 0 generate constraints "${model}"
  --project "${base}/changed" --output "${base}/sheet-numbers")

file(REMOVE_RECURSE "${base}/changed")
file(COPY "${base}/project/" DESTINATION "${base}/changed")
file(WRITE "${base}/changed/constraint-board.kicad_dru" "(version 1)\n")
refuse("existing rules" 2 existing_rules "${base}/out" generate constraints
  "${model}" --project "${base}/changed")
file(REMOVE "${base}/changed/constraint-board.kicad_dru"
  "${base}/changed/constraint-board.kicad_pro")
refuse("no settings" 2 unreadable_input "${base}/out" generate constraints
  "${model}" --project "${base}/changed")

# A global name and a name with a slash are supported.
file(REMOVE_RECURSE "${base}/changed")
file(COPY "${base}/project/" DESTINATION "${base}/changed")
cp_schem_edit("${base}/changed/${sheet}" "(label \"FB\"" "(label \"A/B\"")
edit_first("${base}/changed/${sheet}" "(label \"DATA+\""
  "(global_label \"D[0]\" (shape input)")
file(READ "${base}/changed/${sheet}" text)
string(REPLACE "(label \"DATA+\"" "(global_label \"D[0]\" (shape input)" text
  "${text}")
file(WRITE "${base}/changed/${sheet}" "${text}")
run("other names" 0 generate constraints "${model}" --project "${base}/changed"
  --output "${base}/names")
expect(nets FB kicad_name "/A{slash}B")
expect(nets DATA+ kicad_name "D[0]")
file(READ "${base}/names/constraint-board.kicad_pro" settings)
foreach(pattern IN ITEMS "/A[{]slash[}]B" "D\\\\[0\\\\]")
  string(FIND "${settings}" "\"pattern\":\"${pattern}\"" at)
  if(at EQUAL -1)
    cp_fail("the settings have no pattern ${pattern}: ${settings}")
  endif()
endforeach()

# A changed circuit, a conflict and an old review stop the generation.
function(refuse_input label status reason name from to)
  file(REMOVE_RECURSE "${base}/edited")
  file(COPY "${input}/" DESTINATION "${base}/edited")
  edit_first("${base}/edited/${name}" "${from}" "${to}")
  refuse("${label}" "${status}" "${reason}" "${base}/out" generate constraints
    "${base}/edited/nominal.constraints.json" --project "${base}/project")
  cp_assert_absent("${base}/out" "${label}")
  set(report "${report}" PARENT_SCOPE)
  set(command_count "${command_count}" PARENT_SCOPE)
endfunction()

refuse_input("another circuit file" 2 stale_project board.circuit.json "[" "[ ")
refuse_input("another plan" 2 stale_project board.plan.json "{" "{ ")
refuse_input("conflict" 3 - nominal.constraints.json "\"max\": 5," "\"max\": 0.5,")
cp_json_assert_off("${report}" "conflict: the changed class needs a review"
  complete)
refuse_input("old review" 3 - process.profile.json "\"min\": 0.1," "\"min\": 0.09,")
expect(results "process:track_width" state not_checked reason stale_review
  blockers/0/subject "limit:track_width")
expect(results "creepage:POWER/LOGIC" state pass)
# The digest of the report makes the new value current again. The conflict is
# then a failure, and not a missing review.
file(REMOVE_RECURSE "${base}/edited")
file(COPY "${input}/" DESTINATION "${base}/edited")
set(edited "${base}/edited/nominal.constraints.json")
edit_first("${edited}" "\"max\": 5," "\"max\": 0.5,")
run("conflict before the review" 3 check constraints "${edited}")
string(JSON count LENGTH "${report}" declarations)
set(index 0)
while(index LESS count)
  string(JSON id GET "${report}" declarations ${index} id)
  if(id STREQUAL "class:POWER")
    string(JSON digest GET "${report}" declarations ${index} digest)
  endif()
  math(EXPR index "${index}+1")
endwhile()
file(READ "${edited}" text)
string(JSON old GET "${text}" classes 0 review digest)
cp_schem_edit("${edited}" "${old}" "${digest}")
run("conflict after the review" 3 check constraints "${edited}")
expect(results "width:POWER/outer" state fail reason conflicting_bounds
  minimum 0.60973 maximum 0.5)

# A change of the profile after the files are in the project. The working copy
# is refused, and the unchanged project gives the new limits.
file(COPY "${base}/project/" DESTINATION "${base}/working")
foreach(extension IN ITEMS kicad_pro kicad_dru)
  file(COPY_FILE "${base}/first/constraint-board.${extension}"
    "${base}/working/constraint-board.${extension}")
endforeach()
refuse("working copy" 2 edited_project "${base}/out" generate constraints
  "${model}" --project "${base}/working")
file(REMOVE_RECURSE "${base}/edited")
file(COPY "${input}/" DESTINATION "${base}/edited")
set(edited "${base}/edited/process.profile.json")
edit_first("${edited}" "\"min\": 0.1," "\"min\": 0.12,")
run("new process" 3 check constraints "${base}/edited/nominal.constraints.json")
string(JSON count LENGTH "${report}" declarations)
set(index 0)
while(index LESS count)
  string(JSON id GET "${report}" declarations ${index} id)
  if(id STREQUAL "limit:track_width")
    string(JSON digest GET "${report}" declarations ${index} digest)
  endif()
  math(EXPR index "${index}+1")
endwhile()
file(READ "${edited}" text)
string(JSON old GET "${text}" limits 0 review digest)
cp_schem_edit("${edited}" "${old}" "${digest}")
run("generation with the new process" 0 generate constraints
  "${base}/edited/nominal.constraints.json" --project "${base}/project"
  --output "${base}/newer")
expect(results "width:SIGNAL/outer" state pass minimum 0.12)
expect(results "width:POWER/outer" state pass minimum 0.60973)

# Invalid input gives a report and the exit status 2.
file(WRITE "${base}/broken.json" "{not json")
foreach(path IN ITEMS "${base}/broken.json" "${base}/absent.json")
  run("invalid ${path}" 2 check constraints "${path}")
  cp_json_assert_type("${report}" "OBJECT" "invalid" error)
endforeach()
foreach(arguments IN ITEMS "check;constraints"
    "check;constraints;--fast;${model}" "check;constraints;${model};${model}"
    "check;constraints;${model};--project;x" "generate;constraints;${model}"
    "generate;constraints;${model};--project" "generate;constraints;${model};--project;${base}/project"
    "generate;constraints;${model};--output;a;--output;b")
  run("usage ${arguments}" 2 ${arguments})
  cp_json_assert_eq("${report}" "usage" "usage" error reason)
endforeach()
foreach(verb IN ITEMS check generate)
  cp_run("${base}/cwd" out err status "${CLI}" ${verb} constraints --help)
  cp_assert_eq("${status}" "0" "${verb} help")
  cp_assert_match("${out}" "^Usage: copperline ${verb} constraints" "help")
endforeach()

# The operator document explains each code and each assumption.
file(READ "${SOURCE_DIR}/engine/src/pcb_text.c" codes)
file(READ "${SOURCE_DIR}/docs/pcb-constraints.md" document)
string(REGEX MATCHALL "{\"[a-z_]+\"," codes "${codes}")
list(LENGTH codes code_count)
if(code_count LESS 30)
  cp_fail("only ${code_count} codes were found")
endif()
foreach(code IN LISTS codes)
  string(REGEX REPLACE "[^a-z_]" "" code "${code}")
  string(FIND "${document}" "| `${code}` |" position)
  if(position EQUAL -1)
    cp_fail("docs/pcb-constraints.md does not explain ${code}")
  endif()
endforeach()

cp_snapshot("${input}" after)
cp_assert_eq("${after}" "${before}" "the command changed its input")
if(command_count LESS 70)
  cp_fail("only ${command_count} commands ran")
endif()
message(STATUS "PASS installed_constraints (${command_count} commands)")
