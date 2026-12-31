# Ticket #12: generate KiCad sheets with the synthetic libraries. KiCad itself
# is not necessary: the engine reads the files back. The registered KiCad case
# proves the same files with the real tool.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/schematic")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
set(kicad "${base}/kicad")
set(symbols "${kicad}/share/kicad/symbols")
set(table "${kicad}/share/kicad/template/sym-lib-table")
set(marker "${kicad}/bin/stub-svg")

cp_part_install("${kicad}")
file(COPY_FILE "${FIXTURES}/schematic/share/kicad/symbols/power.kicad_sym"
  "${symbols}/power.kicad_sym")
cp_schem_edit("${table}" "(version 7)"
  "(version 7)\n\t(lib (name \"power\") (type \"KiCad\") (uri \"\${KICAD10_SYMBOL_DIR}/power.kicad_sym\") (options \"\") (descr \"\"))")
file(WRITE "${marker}" "1\n")

set(resistor "resistor=part-evidence/records/resistor.json")
set(amplifier "amplifier=part-evidence/records/dual-amplifier.json")
set(switch "switch=schematic/switch.json")
cp_schem_input("${base}/follower" dual-follower "${resistor};${amplifier}")
cp_schem_input("${base}/switch" dual-switch "${resistor};${switch}")

# Run one generation. The installation and the inputs must not change.
function(generate label status)
  cp_snapshot("${kicad}/share" before)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    generate schematic ${ARGN})
  cp_snapshot("${kicad}/share" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: installed libraries")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "${status}" "${label}: exit status (${out})")
  cp_json_assert_eq("${out}" "copperline.schematic.v1" "${label}" schema)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A refusal names its reason and leaves no file.
function(refuse label status reason output)
  generate("${label}" "${status}" ${ARGN} --output "${output}")
  cp_json_assert_eq("${out}" "${reason}" "${label}" error reason)
  cp_json_assert_eq("${out}" "refused" "${label}" status)
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_assert_absent("${output}.copperline-stage" "${label}: staging directory")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Both designs. A second run and a run from another directory give the same
# bytes.
foreach(design IN ITEMS follower switch)
  generate("${design}" 0 "${base}/${design}/plan.json" --output
    "${base}/${design}-1")
  cp_json_assert_on("${out}" "${design}: ok" ok)
  cp_json_assert_eq("${out}" "equal" "${design}" readback status)
  cp_json_assert_eq("${out}" "available" "${design}" drawings status)
  cp_json_assert_eq("${out}" "draft" "${design}" authority)
  set(${design}_report "${out}")
  file(COPY "${base}/${design}/" DESTINATION "${base}/other/${design}")
  generate("${design} again" 0 "${base}/other/${design}/plan.json" --output
    "${base}/${design}-2")
  cp_schem_same_files("${base}/${design}-1" "${base}/${design}-2" "${design}")
  cp_schem_portable("${base}/${design}-1" "${design}")
  # The drawings have no time, and the manifest has the hash of each one.
  cp_schem_same_files("${base}/${design}-1/copperline-review"
    "${base}/${design}-2/copperline-review" "${design} drawings")
  file(GLOB drawings "${base}/${design}-1/copperline-review/*")
  list(LENGTH drawings count)
  cp_json_length("${out}" listed drawings files)
  cp_assert_eq("${listed}" "${count}" "${design}: listed drawings")
  foreach(file IN LISTS drawings)
    file(READ "${file}" text)
    cp_assert_eq("${text}" "<svg>\n<title>SVG Image</title>\n</svg>\n"
      "${design}: drawing without a time")
  endforeach()
  cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "${design}: hash"
    drawings files 0 hash)
endforeach()

# Stock symbols stay in the installation: no local library, no local copy.
cp_part_find("${follower_report}" "stock" parts -- id amplifier origin stock
  library_id "Copperline_Analog:CPA201" outcome verified_match
  edited_after_generation OFF)
cp_assert_absent("${base}/follower-1/Copperline_Local.kicad_sym" "no library")
cp_assert_absent("${base}/follower-1/sym-lib-table" "no library table")
cp_json_assert_eq("${follower_report}" "7" "follower units" readback units)

# One physical part with both channels and the supply unit.
file(READ "${base}/follower-1/dual-follower.kicad_sch" sheet)
string(REGEX MATCHALL "\\(reference \"U1\"\\)" units "${sheet}")
list(LENGTH units count)
cp_assert_eq("${count}" "3" "three units of one part")

# A confirmed miss gives one local definition and a relative table.
cp_part_find("${switch_report}" "generated" parts -- id switch origin generated
  library_id "Copperline_Local:CPS220D_TR" outcome confirmed_miss
  miss_basis proved_differences)
cp_json_assert_type("${switch_report}" "NULL" "no reviewer" parts
  ${found_index} reviewed_statement)
cp_part_find("${switch_report}" "stock beside generated" parts -- id resistor
  origin stock library_id "Device:R")
file(READ "${base}/switch-1/Copperline_Local.kicad_sym" library)
string(REGEX MATCHALL "\n\t\\(symbol \"" definitions "${library}")
list(LENGTH definitions count)
cp_assert_eq("${count}" "1" "one local definition")
file(READ "${base}/switch-1/sym-lib-table" text)
cp_assert_match("${text}"
  "\\(uri \"\\\${KIPRJMOD}/Copperline_Local.kicad_sym\"\\)" "relative table")

# The comparison shows each pin of the record beside the pin of the symbol.
file(READ "${base}/switch-1/copperline-pins.json" pins)
cp_json_assert_eq("${pins}" "copperline.pin-comparison.v1" "pins" schema)
cp_part_find("${pins}" "pin comparison" pin_comparison -- part switch
  origin generated)
set(at "${found_index}")
string(JSON count LENGTH "${pins}" pin_comparison ${at} pins)
cp_assert_eq("${count}" "10" "compared pins")
foreach(index RANGE 9)
  foreach(key IN ITEMS number type unit)
    string(JSON left GET "${pins}" pin_comparison ${at} pins ${index} ${key})
    string(JSON right GET "${pins}" pin_comparison ${at} pins ${index} symbol 0
      ${key})
    cp_assert_eq("${right}" "${left}" "pin ${index} ${key}")
  endforeach()
endforeach()

# The values of R2 come from the circuit in the notation of KiCad. The report
# has the result for each statement of the circuit.
foreach(row IN ITEMS "c_left_r1;plan;equal" "c_left_r2;circuit;used")
  list(GET row 0 component)
  list(GET row 1 source)
  list(GET row 2 result)
  cp_part_find("${follower_report}" "values" components -- component
    "${component}" value 10k value_source "${source}")
  cp_part_find("${follower_report}" "statements" components ${found_index}
    circuit -- field resistance value 10000 result "${result}")
endforeach()
cp_json_length("${follower_report}" count overrides)
cp_assert_eq("${count}" "0" "no override")

# A circuit that states another part or another value than the project.
file(COPY "${base}/follower/" DESTINATION "${base}/stated")
cp_schem_edit("${base}/stated/dual-follower.json" "CPA201DR" "LM2904P")
refuse("other part" 2 part_number_conflict "${base}/stated-1"
  "${base}/stated/plan.json")
cp_json_assert_eq("${out}" "c_u1: manufacturer_part_number" "other part" error
  subject)
cp_schem_edit("${base}/stated/plan.json" "\"amplifier\", \"fitted\""
  "\"amplifier\", \"overrides\": [{\"field\": \"manufacturer_part_number\", \"circuit\": \"LM2904P\", \"reason\": \"Not in stock\"}], \"fitted\"")
generate("override" 0 "${base}/stated/plan.json" --output "${base}/stated-2")
cp_part_find("${out}" "override" overrides -- component c_u1 field
  manufacturer_part_number circuit LM2904P project CPA201DR reason
  "Not in stock")
file(READ "${base}/stated-2/copperline-schematic.json" text)
cp_part_find("${text}" "override in the manifest" overrides -- circuit LM2904P)
cp_schem_edit("${base}/stated/plan.json" "\"10k\"" "\"11k\"")
refuse("other value" 2 value_conflict "${base}/stated-3"
  "${base}/stated/plan.json")

# Without a drawing the project is complete, and the report says why.
file(REMOVE "${marker}")
generate("no drawing" 0 "${base}/switch/plan.json" --output "${base}/plain")
cp_json_assert_eq("${out}" "not_available" "no drawing" drawings status)
cp_json_assert_eq("${out}" "kicad_cli_failed" "no drawing" drawings reason)
cp_assert_absent("${base}/plain/copperline-review" "no drawing directory")
file(WRITE "${kicad}/bin/stub-svg-empty" "1\n")
generate("empty drawing" 0 "${base}/switch/plan.json" --output
  "${base}/plain-2")
cp_json_assert_eq("${out}" "no_drawing" "empty drawing" drawings reason)
file(REMOVE "${kicad}/bin/stub-svg-empty")
file(WRITE "${marker}" "1\n")

# Destinations. An existing directory, file or staging directory stays.
set(plan "${base}/switch/plan.json")
cp_snapshot("${base}/switch-1" before)
generate("existing" 2 "${plan}" --output "${base}/switch-1")
cp_json_assert_eq("${out}" "destination_exists" "existing" error reason)
cp_snapshot("${base}/switch-1" after)
cp_assert_unchanged("${before}" "${after}" "existing destination")
file(MAKE_DIRECTORY "${base}/new.copperline-stage")
file(WRITE "${base}/new.copperline-stage/mine.txt" "mine\n")
generate("existing stage" 2 "${plan}" --output "${base}/new")
cp_json_assert_eq("${out}" "staging_exists" "existing stage" error reason)
if(NOT EXISTS "${base}/new.copperline-stage/mine.txt")
  cp_fail("a staging directory of another owner was changed")
endif()
refuse("no parent" 2 invalid_destination "${base}/none/new" "${plan}")
refuse("in the libraries" 2 invalid_destination "${kicad}/share/kicad/new"
  "${plan}")
refuse("in the previous revision" 2 invalid_destination
  "${base}/switch-1/new" "${plan}" --previous "${base}/switch-1")
refuse("no previous revision" 2 invalid_previous "${base}/x" "${plan}"
  --previous "${base}/switch")
refuse("no plan" 2 unreadable_input "${base}/x" "${base}/none.json")

# An installation that an incomplete search did not find is protected too. The
# command does not know its libraries, so it refuses each destination.
set(workdir "${base}/cwd")
set(temporary "${base}/hidden-kicad-tmp")
file(MAKE_DIRECTORY "${temporary}")
cp_install_stub("${base}/hidden-kicad" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_unread_searches("${base}" "${base}/hidden-kicad/bin")
set(unread_cli "${kicad}/bin/kicad-cli${EXE_SUFFIX}")
cp_snapshot("${base}/hidden-kicad" unread_before)
# The case of the round trip has the other places.
list(REMOVE_ITEM UNREAD_NAMES entry_512 bytes_first installation_first)
foreach(name IN LISTS UNREAD_NAMES)
  foreach(output "${base}/hidden-kicad/share/kicad/new" "${base}/hidden-kicad-new")
    if(output MATCHES "hidden-kicad-new$" AND NOT name STREQUAL "entry_1025")
      continue()
    endif()
    cp_refuse_search("incomplete search ${name}, ${output}" "${UNREAD_${name}}"
      "${unread_cli}" generate schematic
      "${plan}" --output "${output}")
    cp_assert_absent("${output}" "incomplete search ${name}")
    cp_assert_absent("${output}.copperline-stage" "incomplete search ${name}")
  endforeach()
endforeach()
# A complete search finds the libraries.
cp_run_search("${base}/hidden-kicad/bin" "${unread_cli}" generate schematic
  "${plan}" --output
  "${base}/hidden-kicad/share/kicad/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input" "invalid_destination"
  "complete search")
cp_snapshot("${base}/hidden-kicad" unread_after)
cp_assert_unchanged("${unread_before}" "${unread_after}"
  "libraries of the other installation")
cp_protect_installations("${base}" "${kicad}" invalid_destination
  generate schematic "${plan}" --output OUTPUT)
cp_in_user_directory("${base}" "${kicad}" "${base}/switch" invalid_destination
  generate schematic PROJECT/plan.json --output OUTPUT)
# KiCad must not get a directory for temporary files in other libraries.
set(beside_stub "${kicad}")
cp_beside_old("schematic" 0 generate schematic "${plan}" --output OUTPUT)

# The installation through another spelling of its path is still the
# installation. The project must not get into it: not with a link in the path,
# not with a derived share, not in the directory of a linked library and not
# with other letter case.
function(protected label share output)
  cp_snapshot("${kicad}/share" before)
  cp_stub_cli(cli "${kicad}")
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty" "KICAD_CLI=${cli}"
    "KICAD_SHARE=${share}" "COPPERLINE_KICAD_TIMEOUT_MS=" "${CLI}"
    generate schematic "${plan}" --output "${output}")
  cp_assert_eq("${result}" "2" "${label}: exit status (${out})")
  cp_json_assert_eq("${out}" "invalid_destination" "${label}" error reason)
  cp_assert_absent("${output}" "${label}: output")
  cp_assert_absent("${output}.copperline-stage" "${label}: stage")
  cp_snapshot("${kicad}/share" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: installed libraries")
endfunction()
set(share "${kicad}/share/kicad")
protected("in a derived share" "" "${share}/new")
if(NOT CMAKE_HOST_WIN32)
  file(CREATE_LINK "${kicad}" "${base}/linked" SYMBOLIC)
  set(linked "${base}/linked/share/kicad")
  protected("share through a link" "${linked}" "${share}/new")
  protected("symbols of a share through a link" "${linked}"
    "${share}/symbols/new")
  protected("output through a link" "${share}" "${linked}/footprints/new")
  protected("both through a link" "${linked}" "${linked}/new")
  file(MAKE_DIRECTORY "${base}/vendor/deep")
  file(RENAME "${symbols}/Device.kicad_sym" "${base}/vendor/Device.kicad_sym")
  file(CREATE_LINK "${base}/vendor/Device.kicad_sym"
    "${symbols}/Device.kicad_sym" SYMBOLIC)
  protected("beside a linked library" "${share}" "${base}/vendor/deep/new")
  file(REMOVE "${symbols}/Device.kicad_sym")
  file(RENAME "${base}/vendor/Device.kicad_sym" "${symbols}/Device.kicad_sym")
  file(RENAME "${share}/footprints/Resistor_SMD.pretty"
    "${base}/vendor/Resistor_SMD.pretty")
  file(CREATE_LINK "${base}/vendor/Resistor_SMD.pretty"
    "${share}/footprints/Resistor_SMD.pretty" SYMBOLIC)
  protected("in a linked footprint library" "${share}"
    "${base}/vendor/Resistor_SMD.pretty/new")
  file(REMOVE "${share}/footprints/Resistor_SMD.pretty")
  file(RENAME "${base}/vendor/Resistor_SMD.pretty"
    "${share}/footprints/Resistor_SMD.pretty")
  # A library that is there but that nobody can follow can be anywhere. A row
  # without a library is nowhere.
  set(packages "${share}/template/fp-lib-table")
  file(COPY_FILE "${packages}" "${base}/packages")
  cp_schem_edit("${packages}" "(version 7)"
    "(version 7)\n\t(lib (name \"Linked\") (type \"KiCad\") (uri \"\${KICAD10_FOOTPRINT_DIR}/Linked.pretty\") (options \"\") (descr \"\"))")
  generate("a row without a library" 0 "${plan}" --output "${base}/no-library")
  file(CREATE_LINK "${base}/vendor/none" "${share}/footprints/Linked.pretty"
    SYMBOLIC)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    generate schematic "${plan}" --output "${base}/dangling")
  cp_json_assert_eq("${out}" "invalid_destination"
    "a library link without a target (${out})" error reason)
  cp_assert_absent("${base}/dangling" "a library link without a target")
  file(REMOVE "${share}/footprints/Linked.pretty")
  file(COPY_FILE "${base}/packages" "${packages}")
  generate("a link outside the libraries" 0 "${plan}" --output
    "${base}/vendor/new")
endif()
string(TOUPPER "${share}" upper)
if(EXISTS "${upper}")
  protected("other letter case of the output" "${share}" "${upper}/new")
  protected("other letter case of the share" "${upper}" "${share}/new")
endif()

# A relative output is below the current directory.
file(COPY "${base}/switch" DESTINATION "${base}/cwd")
generate("relative" 0 switch/plan.json --output out)
cp_schem_same_files("${base}/switch-1" "${base}/cwd/out" "relative output")

# The staging directory has the name of the output and a suffix of 17 bytes, and
# a name has at most 127 bytes. The path limit of Windows can stop a shorter one.
if(NOT CMAKE_HOST_WIN32)
  string(REPEAT "n" 110 name)
  generate("name of 110 bytes" 0 "${plan}" --output "${base}/${name}")
  cp_schem_same_files("${base}/switch-1" "${base}/${name}" "name of 110 bytes")
  foreach(bytes IN ITEMS 111 127)
    string(REPEAT "n" ${bytes} name)
    refuse("name of ${bytes} bytes" 2 limit_exceeded "${base}/${name}"
      "${plan}")
    cp_assert_absent("${base}/${name}" "name of ${bytes} bytes")
  endforeach()
endif()

# Inputs that cannot be joined.
macro(changed_input name)
  file(COPY "${base}/switch/" DESTINATION "${base}/${name}")
endmacro()
changed_input(open)
cp_schem_edit("${base}/open/plan.json" "\"p_r9_2\"" "")
generate("open pin" 0 "${base}/open/plan.json" --output "${base}/open-1")
cp_part_find("${out}" "an open pin stays visible" open_pins -- port p_r9_2)
changed_input(missing)
cp_schem_edit("${base}/missing/plan.json" "\"c_r9\"" "\"c_zz\"")
refuse("missing component" 2 missing_component "${base}/x"
  "${base}/missing/plan.json")
cp_assert_match("${out}" "c_r9" "the refusal names the component")
changed_input(unresolved)
cp_schem_edit("${base}/unresolved/switch.json" "\"type\": \"open_collector\""
  "\"type\": \"unspecified\"")
cp_schem_edit("${base}/unresolved/switch.json" "\"terminal_count\": 10"
  "\"terminal_count\": 11")
refuse("unresolved part" 2 part_not_resolved "${base}/x"
  "${base}/unresolved/plan.json")

# S9: the evidence has no pin 5. Copperline names the gap and invents no pin.
changed_input(gap)
file(READ "${base}/gap/switch.json" text)
string(REGEX REPLACE "{[^{}]*\"number\": \"5\"[^{}]*},[ \n\r]*" "" text
  "${text}")
file(WRITE "${base}/gap/switch.json" "${text}")
refuse("missing evidence" 2 part_not_resolved "${base}/x"
  "${base}/gap/plan.json")
cp_schem_edit("${base}/gap/switch.json" "\"terminal_count\": 10"
  "\"terminal_count\": 9")
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
  generate schematic "${base}/gap/plan.json" --output "${base}/x")
cp_json_assert_off("${out}" "pin only in the circuit: ok" ok)
cp_assert_absent("${base}/x" "pin only in the circuit")
changed_input(link)
cp_schem_edit("${base}/link/plan.json" "\"switch.json\"" "\"../switch.json\"")
refuse("record outside" 2 invalid_path "${base}/x" "${base}/link/plan.json")
file(REMOVE "${base}/link/resistor.json")
cp_schem_edit("${base}/link/plan.json" "\"../switch.json\"" "\"switch.json\"")
refuse("no record" 2 missing_file "${base}/x" "${base}/link/plan.json")

# Another library can already have the name of the project library.
file(COPY_FILE "${table}" "${base}/table")
cp_schem_edit("${table}" "(name \"Copperline_Other\")"
  "(name \"Copperline_Local\")")
refuse("library name" 2 library_name_conflict "${base}/x" "${plan}")
file(COPY_FILE "${base}/table" "${table}")

# A close that fails at each step leaves nothing and keeps the revision.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_stub_cli(fault_kicad "${kicad}")
  cp_stub_share(fault_share "${kicad}")
  foreach(step IN ITEMS destination:dual-switch.kicad_pro:1
      destination:channel.kicad_sch:1 source:channel.kicad_sch:1
      destination:Copperline_Local.kicad_sym:1 destination:sym-lib-table:1
      destination:copperline-pins.json:1
      destination:copperline-schematic.json:1)
    string(REGEX REPLACE "[:.]" "_" name "fault_${step}")
    cp_snapshot("${base}/switch-1" before)
    cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty" "ProgramFiles=${base}/empty"
      "KICAD_CLI=${fault_kicad}" "KICAD_SHARE=${fault_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "COPPERLINE_TEST_FAIL_CLOSE=${step}"
      "${FAULT_CLI}" generate schematic "${plan}" --previous
      "${base}/switch-1" --output "${base}/${name}")
    cp_assert_empty_stderr("${err}" "${step}")
    cp_json_assert_off("${out}" "${step}: ok" ok)
    if(result EQUAL 0)
      cp_fail("${step}: a close failure was not reported: ${out}")
    endif()
    cp_assert_absent("${base}/${name}" "${step}: output")
    cp_assert_absent("${base}/${name}.copperline-stage" "${step}: stage")
    cp_snapshot("${base}/switch-1" after)
    cp_assert_unchanged("${before}" "${after}" "${step}: previous revision")
  endforeach()

  # Each table is read for the toolchain and later for the check of the
  # destination. A table that cannot be read then adds no directory, and the
  # libraries stay protected without it.
  foreach(item IN ITEMS "sym-lib-table|${base}" "fp-lib-table|${base}"
      "sym-lib-table|${fault_share}" "fp-lib-table|${fault_share}")
    string(REPLACE "|" ";" item "${item}")
    list(GET item 0 name)
    list(GET item 1 place)
    set(reasons "")
    foreach(number RANGE 1 12)
      cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
        "PATH=${base}/empty" "ProgramFiles=${base}/empty"
        "KICAD_CLI=${fault_kicad}" "KICAD_SHARE=${fault_share}"
        "COPPERLINE_KICAD_TIMEOUT_MS="
        "COPPERLINE_TEST_FAIL_CLOSE=source:${name}:${number}"
        "${FAULT_CLI}" generate schematic "${plan}"
        --output "${place}/${name}-${number}")
      string(JSON reason ERROR_VARIABLE none GET "${out}" error reason)
      list(APPEND reasons "${reason}")
      if(place STREQUAL fault_share)
        cp_assert_absent("${place}/${name}-${number}" "${name}: ${reasons}")
      endif()
    endforeach()
    message(STATUS "${name}: ${reasons}")
    if(place STREQUAL base AND "invalid_destination" IN_LIST reasons)
      cp_fail("${name}: a read failure refuses each destination: ${reasons}")
    endif()
  endforeach()

  # Another directory at the path of the checked parent gets nothing.
  file(MAKE_DIRECTORY "${base}/parent")
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${fault_kicad}" "KICAD_SHARE=${fault_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_PARENT_SWAP=${base}/parent-aside"
    "${FAULT_CLI}" generate schematic "${plan}" --output "${base}/parent/new")
  cp_assert_eq("${result}" "1" "parent swap: exit (${out})")
  cp_json_assert_eq("${out}" "write_failed" "parent swap" error reason)
  cp_assert_match("${out}" "changed after the check" "parent swap")
  foreach(directory IN ITEMS parent parent-aside)
    if(NOT IS_DIRECTORY "${base}/${directory}")
      cp_fail("parent swap: ${directory} is missing")
    endif()
    file(GLOB names "${base}/${directory}/*")
    cp_assert_eq("${names}" "" "parent swap: ${directory}")
  endforeach()

  # A drawing that cannot be read again is not a part of the project.
  file(GLOB drawing RELATIVE "${base}/switch-1/copperline-review"
    "${base}/switch-1/copperline-review/*")
  list(GET drawing 0 drawing)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${fault_kicad}" "KICAD_SHARE=${fault_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_FAIL_CLOSE=source:${drawing}:1"
    "${FAULT_CLI}" generate schematic "${plan}" --output "${base}/unread")
  cp_assert_eq("${result}" "0" "unreadable drawing: exit (${out})")
  cp_json_assert_eq("${out}" "drawing_unreadable" "unreadable drawing"
    drawings reason)
  cp_assert_absent("${base}/unread/copperline-review" "unreadable drawing")

  # The sheets are compared with the installed library, not only with the text
  # in memory: the library is read when the symbol is copied, and once more
  # before the publication. Each of these reads can fail.
  set(reasons "")
  foreach(number RANGE 1 9)
    cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty" "ProgramFiles=${base}/empty"
      "KICAD_CLI=${fault_kicad}" "KICAD_SHARE=${fault_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "COPPERLINE_TEST_FAIL_CLOSE=source:Device.kicad_sym:${number}"
      "${FAULT_CLI}" generate schematic "${plan}"
      --output "${base}/library-${number}")
    string(JSON reason ERROR_VARIABLE none GET "${out}" error reason)
    list(APPEND reasons "${reason}")
  endforeach()
  list(FILTER reasons INCLUDE REGEX "^symbol_not_available$")
  cp_assert_eq("${reasons}" "symbol_not_available;symbol_not_available"
    "reads of the installed symbol")
endif()

# Usage
foreach(arguments IN ITEMS "" "${plan}" "${plan};--output"
    "${plan};--output;x;--output;y" "${plan};--output;x;--review;y"
    "${plan};--output;x;--local-symbols;keep"
    "${plan};--output;x;--local-symbols;keep;--review;y"
    "${plan};--output;x;--local-symbols;maybe;--review;y;--previous;z"
    "${plan};${plan};--output;x" "${plan};--output;x;--grid")
  generate("usage ${arguments}" 2 ${arguments})
  cp_json_assert_eq("${out}" "usage" "usage ${arguments}" error reason)
endforeach()
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
  generate schematic --help)
cp_assert_eq("${result}" "0" "help")
cp_assert_match("${out}" "Usage: copperline generate schematic" "help")

# The largest number of components and pins, with 128 groups. The manifest is
# larger than one JSON tree, and the next revision reads it.
set(large "${base}/largest-input")
file(MAKE_DIRECTORY "${large}")
file(COPY_FILE "${FIXTURES}/part-evidence/records/resistor.json"
  "${large}/resistor.json")
file(COPY_FILE "${FIXTURES}/part-evidence/records/dual-amplifier.json"
  "${large}/amplifier.json")
set(records "{\"type\":\"source_group\",\"source_group_id\":\"group_root\",\"name\":\"board\"}")
foreach(group RANGE 126)
  string(APPEND records ",\n{\"type\":\"source_group\",\"source_group_id\":\"group_${group}\",\"name\":\"S${group}\",\"parent_source_group_id\":\"group_root\",\"is_subcircuit\":true}")
endforeach()
foreach(net RANGE 507)
  string(APPEND records ",\n{\"type\":\"source_net\",\"source_net_id\":\"net_${net}\",\"name\":\"NET_${net}\",\"member_source_group_ids\":[]}")
endforeach()
set(components "")
set(open "")
foreach(item RANGE 1 512)
  math(EXPR group "${item} % 127")
  set(id "source_component_${item}")
  set(common "\"type\":\"source_component\",\"source_component_id\":\"${id}\",\"source_group_id\":\"group_${group}\",\"supplier_part_numbers\":{\"supplier\":[\"C${item}\"]}")
  if(item LESS_EQUAL 170)
    set(part amplifier)
    set(pins 8)
    string(APPEND records ",\n{${common},\"name\":\"U${item}\",\"ftype\":\"simple_chip\",\"unit_count\":3,\"manufacturer_part_number\":\"CPA201DR\"}"
      ",\n{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"${id}\",\"units\":[{\"unit\":1,\"pins\":[1,2,3]},{\"unit\":2,\"pins\":[5,6,7]},{\"unit\":3,\"pins\":[4,8]}]}")
  else()
    set(part resistor)
    set(pins 2)
    string(APPEND records ",\n{${common},\"name\":\"R${item}\",\"ftype\":\"simple_resistor\",\"resistance\":10000,\"display_resistance\":\"10k 1%\",\"manufacturer_part_number\":\"CPT-R0603-10K\"}")
  endif()
  string(APPEND components ",\n{\"component\":\"${id}\",\"part\":\"${part}\",\"fitted\":true}")
  foreach(pin RANGE 1 ${pins})
    set(port "source_port_${item}_${pin}")
    string(APPEND records ",\n{\"type\":\"source_port\",\"source_port_id\":\"${port}\",\"source_component_id\":\"${id}\",\"name\":\"pin${pin}\",\"pin_number\":${pin}}")
    if(part STREQUAL "amplifier")
      string(APPEND open ",\"${port}\"")
    else()
      math(EXPR net "((${item} - 171) * 2 + ${pin} - 1) % 508")
      string(APPEND records ",\n{\"type\":\"source_trace\",\"source_trace_id\":\"trace_${item}_${pin}\",\"connected_source_port_ids\":[\"${port}\"],\"connected_source_net_ids\":[\"net_${net}\"]}")
    endif()
  endforeach()
endforeach()
file(WRITE "${large}/largest.json" "[${records}]\n")
string(SUBSTRING "${components}" 1 -1 components)
string(SUBSTRING "${open}" 1 -1 open)
file(WRITE "${large}/plan.json" "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"largest\",\"circuit\":\"largest.json\",\"parts\":[{\"id\":\"resistor\",\"record\":\"resistor.json\"},{\"id\":\"amplifier\",\"record\":\"amplifier.json\"}],\"components\":[${components}],\"sheets\":[],\"no_connects\":[${open}]}\n")
generate("largest" 0 "${large}/plan.json" --output "${base}/largest-1")
cp_assert_match("${out}" "\"readback\":{\"status\":\"equal\",\"instances\":128,\"components\":512,\"units\":852,\"pins\":2044," "largest: comparison")
file(SIZE "${base}/largest-1/copperline-schematic.json" size)
if(size LESS_EQUAL 262144)
  message(FATAL_ERROR "largest: the manifest has only ${size} bytes")
endif()
generate("largest later" 0 "${large}/plan.json" --previous
  "${base}/largest-1" --output "${base}/largest-2")
cp_schem_same_files("${base}/largest-1" "${base}/largest-2" "largest later")
# Ticket #16: the plan states the intent before a sheet exists. The findings of
# an accepted project can go with it.
file(COPY "${FIXTURES}/schematic-check/answers" DESTINATION "${kicad}/bin")
file(TOUCH "${kicad}/bin/stub-answers")
function(expectation label status)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    generate expectation ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "${status}" "${label}: exit status (${out})")
  cp_json_assert_eq("${out}" "copperline.expectation-report.v1" "${label}" schema)
  set(out "${out}" PARENT_SCOPE)
endfunction()
expectation("intent" 0 "${base}/follower/plan.json" --output "${base}/intent.json")
expectation("intent again" 0 "${base}/other/follower/plan.json" --output
  "${base}/intent-2.json")
cp_assert_file_equal("${base}/intent.json" "${base}/intent-2.json" "intent")
file(READ "${base}/intent.json" text)
foreach(pair IN ITEMS "sheets=3" "components=5" "nets=6")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 list)
  list(GET pair 1 number)
  string(JSON count LENGTH "${text}" content ${list})
  cp_assert_eq("${count}" "${number}" "intent: ${list}")
endforeach()
cp_json_assert_eq("${text}" "design" "intent" content origin kind)
cp_json_assert_type("${text}" "NULL" "intent: findings" content findings)
cp_json_assert_eq("${text}" "U1" "intent" content components 0 reference)
string(JSON count LENGTH "${text}" content components 0 units)
cp_assert_eq("${count}" "3" "intent: units")
expectation("intent with findings" 0 "${base}/follower/plan.json"
  --findings-from "${FIXTURES}/schematic-check/project" --output
  "${base}/intent-3.json")
cp_json_assert_eq("${out}" "2" "intent with findings" findings)
# A plan that gives no project also gives no expectation.
foreach(pair IN ITEMS "missing=missing_component" "link=missing_file"
    "unresolved=part_not_resolved")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 name)
  list(GET pair 1 reason)
  expectation("refused plan ${name}" 2 "${base}/${name}/plan.json" --output
    "${base}/intent-4.json")
  cp_json_assert_eq("${out}" "${reason}" "refused plan ${name}" error reason)
endforeach()
expectation("no plan" 2 "${base}/absent.json" --output "${base}/intent-4.json")
expectation("no directory" 2 "${base}/follower/plan.json" --output
  "${base}/absent/intent.json")
cp_json_assert_eq("${out}" "destination_exists" "no directory" error reason)
expectation("bad findings" 2 "${base}/follower/plan.json" --findings-from
  "${base}/absent" --output "${base}/intent-4.json")
expectation("findings without a plan" 2 --project "${base}/absent"
  --findings-from "${base}/absent" --output "${base}/intent-4.json")
cp_json_assert_eq("${out}" "usage" "findings without a plan" error reason)
cp_assert_absent("${base}/intent-4.json" "a refused expectation")
foreach(command IN ITEMS "check;schematic" "check;upgrade" "generate;expectation")
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    ${command} --help)
  cp_assert_eq("${result}" "0" "help of ${command}")
  cp_assert_match("${out}" "^Usage: copperline" "help of ${command}")
endforeach()
# Ticket #13: the report has each overview with the kind of each path, and a
# reason for each path with labels. The real KiCad case proves the drawing.
file(COPY "${base}/switch/" DESTINATION "${base}/overview")
cp_schem_edit("${base}/overview/plan.json" "\"no_connects\""
  "\"layouts\": [{\"sheet\": \"dual-switch\", \"style\": \"overview\"}, {\"sheet\": \"channel\", \"style\": \"overview\"}],\n  \"no_connects\"")
generate("overview" 0 "${base}/overview/plan.json" --output
  "${base}/overview-1")
cp_json_assert_eq("${out}" "equal" "overview" readback status)
cp_json_length("${out}" count overviews)
cp_assert_eq("${count}" "2" "two overviews")
set(kinds "")
foreach(overview RANGE 1)
  cp_json_assert_eq("${out}" "complete" "overview order" overviews ${overview}
    order_search)
  cp_json_length("${out}" count overviews ${overview} paths)
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON path GET "${out}" overviews ${overview} paths ${index} path)
    string(JSON type TYPE "${out}" overviews ${overview} paths ${index} reason)
    if(path STREQUAL "labels")
      cp_assert_eq("${type}" "STRING" "overview: a reason for the labels")
    else()
      cp_assert_eq("${type}" "NULL" "overview: a wire without a reason")
    endif()
    list(APPEND kinds "${path}")
  endforeach()
endforeach()
foreach(kind IN ITEMS labels power_lane straight_wire)
  if(NOT kind IN_LIST kinds)
    message(FATAL_ERROR "overview: no path is a ${kind}: ${kinds}")
  endif()
endforeach()
# The notes give zones of the page, so a layout change refuses both sheets.
foreach(sheet IN ITEMS dual-switch channel)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    relayout "${base}/overview-1" --sheet "${sheet}.kicad_sch" --output
    "${base}/overview-moved")
  cp_assert_eq("${result}" "2" "relayout ${sheet}: exit status (${out})")
  cp_json_assert_eq("${out}" "generated_overview" "relayout ${sheet}" error
    reason)
  cp_assert_absent("${base}/overview-moved" "relayout ${sheet}: output")
  file(READ "${base}/overview-1/${sheet}.kicad_sch" drawing)
  if(NOT drawing MATCHES "\\(reference \"([A-Z]+[0-9]+)\"\\)")
    message(FATAL_ERROR "preview ${sheet}: the sheet has no part")
  endif()
  set(reference "${CMAKE_MATCH_1}")
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    preview "${base}/overview-1" --sheet "${sheet}.kicad_sch" --reference
    "${reference}" --place)
  cp_assert_eq("${result}" "2" "preview ${sheet}: exit status (${out})")
  cp_json_assert_eq("${out}" "generated_overview" "preview ${sheet}" error
    reason)
endforeach()
message(STATUS "PASS installed_schematic")
