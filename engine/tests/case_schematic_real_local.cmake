# Ticket #12 with the pinned KiCad 10 and a project-local symbol: a move to a
# clean profile (S8), a kept symbol (S9) and the upgrade of old sheets (K3).
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-local")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

# A generated symbol for a miss that rests on a reviewer. The footprint is a
# stock footprint, so that KiCad finds each library.
cp_schem_input("${base}/switch" dual-switch
  "resistor=part-evidence/records/resistor.json;switch=schematic/switch.json")
set(record "${base}/switch/switch.json")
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
copperline("switch" 0 generate schematic "${base}/switch/plan.json" --output
  "${base}/switch-1")
intent_check("${base}/switch" "${base}/switch-1")
string(JSON statement GET "${out}" parts 1 reviewed_statement)
cp_json_assert_eq("${statement}" "R. Example" "reviewer" reviewer)
cp_json_assert_eq("${statement}" "not_verified" "reviewer" identity)
file(READ "${base}/switch-1/Copperline_Local.kicad_sym" text)
cp_assert_match("${text}" "Not verified: the record states that R. Example"
  "the symbol shows the claim")

# S8: the next revision has the same definition. S9: it is the kept symbol.
copperline("switch again" 0 generate schematic "${base}/switch/plan.json"
  --previous "${base}/switch-1" --output "${base}/switch-2")
cp_json_assert_eq("${out}" "kept" "switch again" parts 1 origin)
foreach(name IN ITEMS Copperline_Local.kicad_sym sym-lib-table
    dual-switch.kicad_sch channel.kicad_sch filter.kicad_sch)
  cp_assert_file_equal("${base}/switch-1/${name}" "${base}/switch-2/${name}"
    "switch again: ${name}")
endforeach()

# S8: move the project. The clean profile finds the local symbol.
file(RENAME "${base}/switch-2" "${base}/moved")
file(REMOVE_RECURSE "${base}/switch" "${base}/switch-1")
electrical_rules("${base}/moved" dual-switch)
short_profile(Device power Resistor_SMD Package_SO)
set(profile short)
set(switch_nets "R201.1 U1.1
R201.2 R302.1
R302.2 R303.1 U1.6
R303.2 R503.2 U1.7 U1.9
R401.1 U1.10
R401.2 R502.1
R502.2 R503.1 U1.3 U1.5
R9.1 U1.2 U1.8
R9.2
U1.4
")
kicad_nets("${base}/moved" dual-switch nets components)
cp_assert_eq("${nets}" "${switch_nets}" "switch: nets of the input")
cp_assert_match("${components}" "<comp ref=\"R9\">.*<property name=\"dnp\"/>"
  "switch: fitted state")
file(COPY "${base}/moved/" DESTINATION "${base}/saved")
resave("${base}/saved" dual-switch "${nets}" "${components}" switch)
kicad("switch: library re-save" sym upgrade --force
  "${base}/saved/Copperline_Local.kicad_sym")
electrical_rules("${base}/saved" dual-switch)
file(GLOB rescue "${base}/saved/*rescue*")
cp_assert_eq("${rescue}" "" "switch: no rescue library")

# K3: the same project with its sheets and its library in the formats of KiCad 9.
# The conversion copy keeps the nets, the fields and the identifiers.
file(COPY "${base}/moved/" DESTINATION "${base}/old")
file(REMOVE_RECURSE "${base}/old/copperline-review")
file(GLOB old "${base}/old/copperline-*" "${base}/old/*.kicad_prl")
file(REMOVE ${old})
file(GLOB old "${base}/old/*.kicad_sch" "${base}/old/*.kicad_sym")
foreach(file IN LISTS old)
  file(READ "${file}" text)
  string(REGEX REPLACE
    "\n\t*\\((show_name no|do_not_autoplace no|in_pos_files yes|duplicate_pin_numbers_are_jumpers no|body_style 1)\\)"
    "" text "${text}")
  string(REPLACE "(version 20260306)" "(version 20250114)" text "${text}")
  string(REPLACE "(version 20251024)" "(version 20241209)" text "${text}")
  string(REPLACE "(generator_version \"10.0\")" "(generator_version \"9.0\")"
    text "${text}")
  file(WRITE "${file}" "${text}")
endforeach()
copperline("upgrade" 0 roundtrip "${base}/old" --copy "${base}/new" --convert)
cp_json_assert_eq("${out}" "Copperline_Local.kicad_sym" "upgrade: library"
  conversion converted_libraries 0)
kicad_nets("${base}/new" dual-switch nets upgraded)
cp_assert_eq("${nets}" "${switch_nets}" "upgrade: nets")
cp_assert_eq("${upgraded}" "${components}" "upgrade: components")
electrical_rules("${base}/new" dual-switch)

# K3: a project in the formats of KiCad 9 throughout: two sheets, a local
# library, both tables, a part with two units on two sheets, values with
# quotation marks and other characters.
set(kicad9_nets "R1.1
R1.2 U1.1
R2.1 U1.2
R2.2 U1.3
U1.4
")
set(source "${FIXTURES}/kicad9-mini")
function(assert_text text part label)
  string(FIND "${text}" "${part}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${label}: no ${part} in ${text}")
  endif()
endfunction()
foreach(row "kicad9-mini.kicad_sch;20250114" "sheets/second.kicad_sch;20250114"
    "Kicad9_Local.kicad_sym;20241209" "sym-lib-table;7" "fp-lib-table;7")
  list(GET row 0 name)
  list(GET row 1 version)
  file(READ "${source}/${name}" text)
  assert_text("${text}" "(version ${version})" "KiCad 9 fixture: ${name}")
endforeach()
file(COPY "${source}/" DESTINATION "${base}/nine")
cp_snapshot("${base}/nine" before)
copperline("KiCad 9" 0 roundtrip "${base}/nine" --copy "${base}/ten" --convert)
cp_snapshot("${base}/nine" after)
cp_assert_unchanged("${before}" "${after}" "KiCad 9: original files")
cp_json_length("${out}" count changed_files)
cp_assert_eq("${count}" "3" "KiCad 9: changed files")
foreach(name IN ITEMS sym-lib-table fp-lib-table kicad9-mini.kicad_pro)
  cp_assert_file_equal("${base}/nine/${name}" "${base}/ten/${name}"
    "KiCad 9: ${name}")
endforeach()
kicad_nets("${base}/ten" kicad9-mini nets upgraded)
cp_assert_eq("${nets}" "${kicad9_nets}" "KiCad 9: nets")
foreach(text IN ITEMS "<value>10k \"1 %\" Ω</value>"
    "<value>DUAL \"é\"</value>" "<value>4k7</value>")
  assert_text("${upgraded}" "${text}" "KiCad 9: value")
endforeach()
# No warning about a definition: each embedded symbol is that of the library.
electrical_rules("${base}/ten" kicad9-mini)
# KiCad reads and writes the converted library without a further change.
file(COPY "${base}/ten/Kicad9_Local.kicad_sym" DESTINATION "${base}/again")
kicad("KiCad 9: library re-save" sym upgrade --force
  "${base}/again/Kicad9_Local.kicad_sym")
cp_assert_file_equal("${base}/ten/Kicad9_Local.kicad_sym"
  "${base}/again/Kicad9_Local.kicad_sym" "KiCad 9: library re-save")
file(GLOB_RECURSE rescue "${base}/ten/*rescue*")
cp_assert_eq("${rescue}" "" "KiCad 9: no rescue library")

check_installation()
message(STATUS "PASS installed_schematic_real_local")
