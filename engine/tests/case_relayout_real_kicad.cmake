# Ticket #14 with the pinned KiCad 10: the netlist and the findings of the
# electrical rules check are equal before the layout change, after it, and after
# KiCad saves the result. The projects have open pins and an unfitted part.
cmake_policy(SET CMP0054 NEW)
set(real_case "relayout-real-kicad")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

# The stock libraries of the project only, because the rules check loads each
# library of the tables.
short_profile(Device power Resistor_SMD Package_SO)
set(profile short)

# Each finding with its objects, without the places on the sheet, sorted.
function(findings directory name out_findings out_count)
  kicad("${name}: ERC" sch erc --severity-all --format json --output
    "${base}/erc.json" "${directory}/${name}.kicad_sch")
  file(READ "${base}/erc.json" text)
  string(JSON sheets LENGTH "${text}" sheets)
  set(lines "")
  math(EXPR last_sheet "${sheets}-1")
  foreach(sheet RANGE ${last_sheet})
    string(JSON path GET "${text}" sheets ${sheet} uuid_path)
    string(JSON count LENGTH "${text}" sheets ${sheet} violations)
    set(index 0)
    while(index LESS count)
      string(JSON finding GET "${text}" sheets ${sheet} violations ${index})
      string(JSON type GET "${finding}" type)
      string(JSON severity GET "${finding}" severity)
      string(REGEX MATCHALL "\"uuid\" *: *\"[^\"]*\"" uuids "${finding}")
      list(SORT uuids)
      list(JOIN uuids " " uuids)
      list(APPEND lines "${path} ${severity} ${type} ${uuids}")
      math(EXPR index "${index}+1")
    endwhile()
  endforeach()
  list(SORT lines)
  list(LENGTH lines count)
  list(JOIN lines "\n" lines)
  set(${out_findings} "${lines}" PARENT_SCOPE)
  set(${out_count} "${count}" PARENT_SCOPE)
endfunction()

# Change each named sheet, one after the other. The other files stay equal.
# Then compare the last project with the first one, also after a re-save.
function(change_layout directory name)
  kicad_nets("${directory}" "${name}" nets components)
  findings("${directory}" "${name}" before count)
  string(FIND "${before}" "pin_not_connected" open)
  if(open EQUAL -1)
    cp_fail("${name}: the source has no open pin (${before})")
  endif()
  string(FIND "${components}" "<property name=\"dnp\"" unfitted)
  if(unfitted EQUAL -1)
    cp_fail("${name}: the source has no unfitted part")
  endif()
  set(from "${directory}")
  foreach(sheet IN LISTS ARGN)
    set(to "${base}/${name}-${sheet}")
    copperline("${name}: ${sheet}" 0 relayout "${from}" --sheet
      "${sheet}.kicad_sch" --output "${to}")
    file(GLOB files RELATIVE "${from}" "${from}/*.kicad_*" "${from}/*.json")
    foreach(file IN LISTS files)
      if(NOT file STREQUAL "${sheet}.kicad_sch")
        cp_assert_file_equal("${from}/${file}" "${to}/${file}"
          "${name}: ${sheet}: ${file}")
      endif()
    endforeach()
    file(SHA256 "${from}/${sheet}.kicad_sch" old)
    file(SHA256 "${to}/${sheet}.kicad_sch" new)
    if(old STREQUAL new)
      cp_fail("${name}: ${sheet} did not change")
    endif()
    set(from "${to}")
  endforeach()
  kicad_nets("${to}" "${name}" nets_after components_after)
  cp_assert_eq("${nets_after}" "${nets}" "${name}: nets of KiCad")
  cp_assert_eq("${components_after}" "${components}" "${name}: components")
  findings("${to}" "${name}" after count_after)
  cp_assert_eq("${after}" "${before}" "${name}: findings of KiCad")
  reader_nets("${directory}" "${name}" read)
  resave("${to}" "${name}" "${nets}" "${components}" "${name}" "${read}")
  findings("${to}" "${name}" saved count_after)
  cp_assert_eq("${saved}" "${before}" "${name}: findings after a re-save")
  # The command also reads what KiCad saved, and it finds nothing to move.
  list(GET ARGN -1 sheet)
  copperline("${name}: saved" 0 relayout "${to}" --sheet "${sheet}.kicad_sch"
    --output "${base}/${name}-saved")
  cp_json_assert_eq("${out}" "0" "${name}: saved" blocks moved)
  cp_assert_file_equal("${to}/${sheet}.kicad_sch"
    "${base}/${name}-saved/${sheet}.kicad_sch" "${name}: second change")
endfunction()

# A sheet as a person draws it: texts on other parts, a heading, a free text,
# an open input, an unfitted part and equal networks far from each other.
file(COPY "${FIXTURES}/relayout/dense" DESTINATION "${base}")
change_layout("${base}/dense" dense dense)

# A generated project with one sheet that has two instances. The switch is a
# miss that rests on a reviewer, so the project also has a local library.
cp_schem_input("${base}/input" dual-switch
  "resistor=part-evidence/records/resistor.json;switch=schematic/switch.json")
set(record "${base}/input/switch.json")
cp_schem_edit("${record}" "Copperline_Packages:SOIC10"
  "Package_SO:SOIC-10_3.9x4.9mm_P1mm")
cp_schem_edit("${record}" "\"pitch_mm\": 1.27" "\"pitch_mm\": 1.0")
file(READ "${record}" text)
string(REGEX REPLACE "\"body_mm\": \\[[^]]*\\]" "\"body_mm\": [4.9, 3.9]" text
  "${text}")
file(WRITE "${record}" "${text}")
copperline("open symbols" 3 check part "${record}")
string(JSON count GET "${out}" open_symbols count)
string(JSON digest GET "${out}" open_symbols digest)
cp_schem_edit("${record}" "\"schema\":" "\"reviewed_rejection\": {\"reviewer\": \"R. Example\", \"date\": \"2026-12-22\", \"reason\": \"No open symbol has this pinout\", \"symbol_count\": ${count}, \"digest\": \"${digest}\", \"named_symbols\": []}, \"schema\":")
file(READ "${base}/input/plan.json" text)
string(REGEX REPLACE "\"no_connects\": \\[[^]]*\\]" "\"no_connects\": []" text
  "${text}")
file(WRITE "${base}/input/plan.json" "${text}")
copperline("generate" 0 generate schematic "${base}/input/plan.json" --output
  "${base}/switch")
change_layout("${base}/switch" dual-switch dual-switch channel filter)

check_installation()
message(STATUS "PASS installed_relayout_real_kicad")
