# Ticket #8: stock lookup and package checks of the installed command.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/part-evidence")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
set(kicad "${base}/kicad")
cp_part_install("${kicad}")
set(record "${base}/record.json")
cp_snapshot("${FIXTURES}/part-evidence" fixture_before)

# Usage and input errors.
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res check part --help)
cp_assert_eq("${res}" "0" "help exit")
cp_assert_match("${out}" "^Usage: copperline check part <record.json>" "help")
foreach(arguments IN ITEMS "" "--unknown" "--reviewed" "a.json;b.json"
    "a.json;--reviewed;b.json;--reviewed;c.json")
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res
    check part ${arguments})
  cp_expect_error("${res}" "${out}" 2 invalid_input usage
    "usage '${arguments}'")
endforeach()
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res
  check part "${base}/absent.json")
cp_expect_error("${res}" "${out}" 2 invalid_input missing_file "missing record")
file(WRITE "${record}" "{")
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res check part "${record}")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_json "invalid JSON")
cp_part_record(resistor "${record}" "\"manufacturer\":"
  "\"lifecycle\": \"active\", \"manufacturer\":")
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res check part "${record}")
cp_expect_error("${res}" "${out}" 2 invalid_input unsupported_field
  "unknown member")
cp_json_assert_eq("${out}" "lifecycle" "unknown member path" error path)

# A generic two-terminal part from stock.
cp_part_check("${kicad}" "resistor" 0 verified_match compatible_symbol
  "${part_records}/resistor.json")
cp_json_assert_on("${out}" "resistor: complete" complete)
cp_json_assert_eq("${out}" "Copperline Test Parts" "manufacturer" part
  manufacturer)
cp_json_assert_eq("${out}" "CPT-R0603-10K" "orderable identifier" part
  orderable_id)
cp_json_assert_eq("${out}" "A" "source revision" part source revision)
cp_json_assert_match("${out}" "^0+1$" "source hash" part source sha256)
cp_json_assert_eq("${out}" "Page 2, table 1" "evidence table" part source
  pin_evidence)
cp_json_assert_eq("${out}" "0603" "package" part package name)
cp_json_assert_off("${out}" "model" part model applicable)
cp_json_assert_match("${out}" "^0\\.05 ?W$" "recommended rating" part ratings
  recommended 0 max)
cp_json_assert_match("${out}" "^0\\.1 ?W$" "absolute maximum rating" part
  ratings absolute_maximum 0 max)
cp_json_assert_eq("${out}" "Device:R" "resistor symbol" selection library_id)
cp_json_assert_eq("${out}" "generic" "resistor basis" selection basis)
cp_json_assert_eq("${out}" "10.0.8+${part_commit}" "library revision"
  selection library_revision)
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "definition hash"
  selection definition_hash)
cp_json_assert_eq("${out}" "4" "libraries" search libraries_read)
cp_part_find("${out}" "resistor pin map" selection pin_map -- pad 2 number 2
  type passive symbol_unit 1)
cp_part_find("${out}" "resistor pitch limit" not_checked -- code pitch)

# A polarized two-terminal part. The reversed symbol does not match.
cp_part_check("${kicad}" "diode" 0 verified_match compatible_symbol
  "${part_records}/diode.json")
cp_json_assert_eq("${out}" "Device:D" "diode symbol" selection library_id)
cp_part_find("${out}" "diode pin map" selection pin_map -- pad 1 function K
  symbol_name K)
cp_part_record(diode "${record}" "\"D\"" "\"D_Reversed\"" "Device:D"
  "Device:D_Reversed")
cp_part_check("${kicad}" "reversed diode" 3 unresolved_evidence
  unlisted_compatible_symbol "${record}")
cp_part_find("${out}" "reversed diode" candidates -- library_id
  Device:D_Reversed status incompatible)
cp_part_find("${out}" "reversed diode pin" candidates ${found_index} findings
  -- code swapped_pin number 1)

# A multi-unit part through an alias, with supply pins.
cp_part_check("${kicad}" "amplifier" 0 verified_match compatible_symbol
  "${part_records}/dual-amplifier.json")
cp_json_assert_eq("${out}" "Copperline_Analog:CPA201" "amplifier symbol"
  selection library_id)
cp_json_assert_eq("${out}" "CPA200" "amplifier base" selection extends)
cp_part_find("${out}" "amplifier unit 2" selection pin_map -- pad 6 function
  IN2- symbol_name - type input symbol_unit 2)
cp_part_find("${out}" "amplifier supply" selection pin_map -- pad 8 function
  V+ symbol_name V+ type power_in symbol_unit 3)
foreach(check IN ITEMS pads pitch body pad_order exposed_pad)
  cp_json_assert_eq("${out}" "pass" "amplifier ${check}" footprint checks
    ${check})
endforeach()

# An exposed pad, an intentional no-connect and stacked supply pins.
cp_part_check("${kicad}" "regulator" 0 verified_match compatible_symbol
  "${part_records}/regulator.json")
cp_part_find("${out}" "regulator exposed pad" selection pin_map -- pad 9
  function EP symbol_name GND)
cp_part_find("${out}" "regulator no-connect" selection pin_map -- pad 3
  function NC type no_connect)
cp_part_find("${out}" "regulator exposed pin" part pins -- number 9
  exposed_pad ON)

# The symbol of an alternate package has another pinout.
cp_part_record(dual-amplifier "${record}" "\"CPA201\"" "\"CPA201C\"")
cp_part_check("${kicad}" "alternate package" 3 unresolved_evidence
  unlisted_compatible_symbol "${record}")
cp_part_find("${out}" "alternate package" candidates -- library_id
  Copperline_Analog:CPA201C status incompatible alternate_package CSP8)

# A complete search without a compatible symbol. A similar name with the
# wrong pinout does not match.
cp_part_check("${kicad}" "confirmed miss" 3 confirmed_miss
  no_compatible_symbol "${part_records}/no-stock-symbol.json")
cp_json_assert_eq("${out}" "complete" "miss search" search status)
cp_part_find("${out}" "similar name" candidates -- library_id
  Copperline_Other:CPB500 basis similar_name status incompatible)
cp_part_find("${out}" "similar name pin" candidates ${found_index} findings
  -- code swapped_pin number 8)
cp_part_find("${out}" "similar alias" candidates -- library_id
  Copperline_Other:CPB5xx extends CPB500 status incompatible)

# Package evidence that does not agree blocks the match and the generation.
function(expect_footprint footprint code label)
  cp_part_record(no-stock-symbol "${record}" "Copperline_Packages:SOIC8"
    "Copperline_Packages:${footprint}")
  cp_part_check("${kicad}" "${label}" 3 unresolved_evidence
    footprint_mismatch "${record}")
  cp_part_find("${out}" "${label}" footprint findings -- code "${code}")
  cp_json_assert_type("${out}" "NULL" "${label}: binding" binding)
endfunction()
expect_footprint(SOIC8_Swapped pad_order_mismatch "swapped pad")
expect_footprint(SOIC8_Seven_Pads missing_pad "missing pad")
expect_footprint(MSOP8 pitch_mismatch "wrong pitch")
expect_footprint(MSOP8 body_mismatch "wrong package")
expect_footprint(QFN8_EP exposed_pad_mismatch "unexpected exposed pad")
cp_part_record(no-stock-symbol "${record}" "Copperline_Packages:SOIC8"
  "Copperline_Packages:Absent")
cp_part_check("${kicad}" "missing footprint" 3 unresolved_evidence
  missing_footprint "${record}")
cp_part_record(no-stock-symbol "${record}" "Copperline_Packages:SOIC8"
  "Absent:SOIC8")
cp_part_check("${kicad}" "missing footprint library" 3 unresolved_evidence
  missing_footprint_library "${record}")

# Contradictory and omitted statements. The search does not run.
cp_part_record(dual-amplifier "${record}" "\"max\": 30" "\"max\": 40")
cp_part_check("${kicad}" "conflicting rating" 3 unresolved_evidence
  conflicting_evidence "${record}")
cp_part_find("${out}" "conflicting rating" conflicts -- code rating_conflict
  path ratings.recommended)
cp_json_assert_eq("${out}" "not_run" "conflicting rating" search status)
cp_part_record(dual-amplifier "${record}" "\"function\": \"IN2-\""
  "\"function\": \"TBD\"")
cp_part_check("${kicad}" "missing function" 3 unresolved_evidence
  missing_evidence "${record}")
cp_part_find("${out}" "missing function" missing_information -- pin 6
  path "pins[5].function")
cp_json_length("${out}" conflict_count conflicts)
cp_assert_eq("${conflict_count}" "0" "missing function is not a conflict")
cp_json_assert_eq("${out}" "CPA201DR" "missing function part" part
  orderable_id)

# The record states the reviewed library revision.
cp_part_record(no-stock-symbol "${record}" "\"symbols\": \"10.0.8\""
  "\"symbols\": \"10.0.7\"")
cp_part_check("${kicad}" "library revision" 3 unresolved_evidence
  library_revision_changed "${record}")

# An incomplete search never permits generation.
function(expect_incomplete label code)
  cp_part_check("${broken}" "${label}" 3 unresolved_evidence
    incomplete_search "${part_records}/no-stock-symbol.json")
  cp_json_assert_off("${out}" "${label}: complete" complete)
  cp_json_assert_eq("${out}" "incomplete" "${label}" search status)
  cp_part_find("${out}" "${label}" search problems -- code "${code}")
  cp_part_check("${broken}" "${label}, match" 3 unresolved_evidence
    incomplete_search "${part_records}/resistor.json")
endfunction()
set(broken "${base}/broken")
set(library "${broken}/share/kicad/symbols/Copperline_Power.kicad_sym")
set(symbol_table "${broken}/share/kicad/template/sym-lib-table")
cp_part_install("${broken}")
file(REMOVE "${library}")
expect_incomplete("missing library" library_missing)
cp_part_install("${broken}")
file(APPEND "${library}" ")")
expect_incomplete("malformed library" library_malformed)
cp_part_install("${broken}")
cp_part_edit("${library}" "20251024" "20231120")
expect_incomplete("older library" library_format)
cp_part_install("${broken}")
cp_part_edit("${symbol_table}"
  "{KICAD10_SYMBOL_DIR}/Copperline_Power" "{OTHER_DIR}/Copperline_Power")
expect_incomplete("unresolved row" unsupported_library_row)
cp_part_install("${broken}")
cp_part_edit("${broken}/share/kicad/symbols/Copperline_Other.kicad_sym"
  "(extends \"CPB500\")" "(extends \"CPB501\")")
expect_incomplete("broken alias" broken_alias)
cp_part_install("${broken}")
cp_part_edit("${broken}/share/kicad/symbols/Copperline_Other.kicad_sym"
  "(symbol \"CPB5xx\"" "(symbol \"CPB500\"")
expect_incomplete("duplicate symbol" duplicate_symbol)

# An unavailable installation is not a miss.
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res check part
  "${part_records}/no-stock-symbol.json")
if("${res}" STREQUAL "3")
  message(FATAL_ERROR "missing installation: reported as a miss")
endif()
cp_part_install("${broken}")
file(REMOVE "${broken}/bin/kicad-cli${EXE_SUFFIX}")
cp_part_check("${broken}" "missing CLI" 7 unavailable_installation missing_cli
  "${part_records}/no-stock-symbol.json")
cp_json_assert_eq("${out}" "not_run" "missing CLI" search status)
cp_part_install("${broken}")
file(REMOVE_RECURSE "${broken}/share/kicad/symbols")
cp_run_stub("${broken}" "${base}/empty" "${base}/cwd" out err res check part
  "${part_records}/no-stock-symbol.json")
cp_assert_eq("${res}" "7" "missing libraries exit")
cp_json_assert_eq("${out}" "unavailable_installation" "missing libraries"
  outcome)
cp_json_assert_off("${out}" "missing libraries generation"
  generation_request_permitted)
cp_part_install("${broken}")
file(WRITE "${broken}/bin/stub-version.txt" "9.0.1\n")
cp_run_stub("${broken}" "${base}/empty" "${base}/cwd" out err res check part
  "${part_records}/no-stock-symbol.json")
cp_assert_eq("${res}" "7" "unsupported version exit")
cp_json_assert_eq("${out}" "unavailable_installation" "unsupported version"
  outcome)

cp_snapshot("${FIXTURES}/part-evidence" fixture_after)
cp_assert_unchanged("${fixture_before}" "${fixture_after}" "part fixtures")
message(STATUS "PASS installed_part_evidence")
