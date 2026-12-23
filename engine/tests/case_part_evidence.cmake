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
    "a.json;--reviewed;b.json;--reviewed;c.json"
    "a.json;--open-symbols;--open-symbols")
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

# The ground name of the exposed pad is not stated. The symbol repeats the name
# at pins 4 and 9, so this is not a swap. The record names the symbol or not.
set(pad_alias "\"function\": \"EP\",\n      \"symbol_names\": [\n        \"GND\"\n      ],")
foreach(name IN ITEMS CPR330QN ZQ77-1)
  cp_part_record(regulator "${record}" "${pad_alias}" "\"function\": \"EP\","
    "CPR330QN" "${name}" "\"CPR330\"" "\"CPR999\"")
  cp_part_check("${kicad}" "unnamed exposed pad ${name}" 3 unresolved_evidence
    unconfirmed_functions "${record}")
  cp_part_blocker("${out}" unconfirmed_functions "unnamed exposed pad ${name}")
endforeach()
cp_part_record(regulator "${record}" "${pad_alias}" "\"function\": \"EP\",")
cp_part_check("${kicad}" "unnamed exposed pad" 3 unresolved_evidence
  unconfirmed_functions "${record}")
cp_part_find("${out}" "unnamed exposed pad" candidates -- library_id
  Copperline_Power:CPR330 status unconfirmed)
cp_part_find("${out}" "unnamed exposed pad pin" candidates ${found_index}
  findings -- code function_unconfirmed number 9 expected EP actual GND)
# A real exchange of the supply pins is still a proved difference. The symbols
# without an exposed pad stay open, so the result is not a miss.
cp_part_record(regulator "${record}" "${pad_alias}" "\"function\": \"EP\","
  "\"IN\"" "\"SAVED\"" "\"GND\"" "\"IN\"" "\"SAVED\"" "\"GND\"")
cp_part_check("${kicad}" "exchanged supply pins" 3 unresolved_evidence
  type_or_unit_conflict "${record}")
cp_part_find("${out}" "exchanged supply pins" candidates -- library_id
  Copperline_Power:CPR330 status incompatible)
cp_part_find("${out}" "exchanged supply pins" candidates ${found_index}
  findings -- code swapped_pin number 2)

# Only an electrical type differs. A data sheet does not state KiCad types.
foreach(name IN ITEMS CPR330QN ZQ77-1)
  cp_part_record(regulator "${record}" "\"power_out\"" "\"output\""
    "CPR330QN" "${name}" "\"CPR330\"" "\"CPR999\"")
  cp_part_check("${kicad}" "other type ${name}" 3 unresolved_evidence
    type_or_unit_conflict "${record}")
endforeach()
# The five symbols before it leave out the exposed pad, so they are also open.
cp_json_assert_eq("${out}" "6" "other type" search type_or_unit_unlisted_count)
cp_json_assert_eq("${out}" "Copperline_Power:CPR330" "other type" search
  type_or_unit_unlisted 5)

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

cp_json_assert_eq("${out}" "proved_differences" "miss basis" binding miss_basis)

# The footprint has no pad for the pin without a connection, and the symbol has
# that pin. The symbol is correct for the part, so the result is not a miss.
cp_part_install("${base}/lands")
# file(COPY) keeps a file with the same time, so remove the first tables.
file(REMOVE_RECURSE "${base}/lands/share/kicad/template")
file(COPY "${FIXTURES}/part-evidence/sweep/kicad/"
  DESTINATION "${base}/lands/share/kicad")
cp_part_check("${base}/lands" "connector" 3 unresolved_evidence
  unconfirmed_functions "${part_records}/connector.json" --open-symbols)
cp_json_assert_eq("${out}" "2" "connector" open_symbols count)
cp_json_assert_eq("${out}" "0" "connector" open_symbols named_required)
cp_json_assert_eq("${out}" "1024" "connector" open_symbols named_limit)
cp_part_find("${out}" "connector" open_symbols symbols -- library_id
  Copperline_Sweep:CPJ10 reason unconfirmed_functions number_differences 0)
cp_json_assert_off("${out}" "connector" open_symbols symbols 0 named_required)
cp_part_find("${out}" "connector alias" open_symbols symbols -- library_id
  Copperline_Sweep:CPJ11)

# Package evidence that does not agree blocks the match and the generation.
function(expect_footprint footprint code label)
  cp_part_record(dual-amplifier "${record}" "Copperline_Packages:SOIC8"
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
cp_part_record(dual-amplifier "${record}" "Copperline_Packages:SOIC8"
  "Copperline_Packages:Absent")
cp_part_check("${kicad}" "missing footprint" 3 unresolved_evidence
  missing_footprint "${record}")
cp_part_record(dual-amplifier "${record}" "Copperline_Packages:SOIC8"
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

# The counts are complete also when the list of 64 issues is full.
set(empty_pins "{}")
foreach(index RANGE 2 70)
  string(APPEND empty_pins ",{}")
endforeach()
file(WRITE "${record}"
  "{\"schema\":\"copperline.part.v1\",\"pins\":[${empty_pins}]}")
cp_part_check("${kicad}" "many issues" 3 unresolved_evidence missing_evidence
  "${record}")
cp_json_length("${out}" listed missing_information)
cp_assert_eq("${listed}" "64" "many issues: list")
cp_json_get(issue_count error "${out}" issue_count)
cp_json_assert_eq("${out}" "${issue_count}" "many issues" missing_count)
cp_json_assert_eq("${out}" "0" "many issues" conflict_count)
cp_json_assert_on("${out}" "many issues: truncated" issues_truncated)
if(issue_count LESS 560)
  message(FATAL_ERROR "many issues: issue_count is only ${issue_count}")
endif()

# The record states the reviewed library revision.
cp_part_record(no-stock-symbol "${record}" "\"symbols\": \"10.0.8\""
  "\"symbols\": \"10.0.7\"")
cp_part_check("${kicad}" "library revision" 3 unresolved_evidence
  library_revision_changed "${record}")

# A symbol with the same numbers, types and units stays open when the record
# does not confirm its pin names, also when the record names no symbol.
function(read_without_names name symbols)
  file(READ "${part_records}/${name}.json" text)
  string(REPLACE "\r" "" text "${text}")
  string(REGEX REPLACE "\"symbol_names\": \\[[^]]*\\],[ \n]*" "" text "${text}")
  string(REGEX REPLACE "\"orderable_id\": \"[^\"]*\""
    "\"orderable_id\": \"ZQ77-1\"" text "${text}")
  string(REPLACE "${symbols}" "" text "${text}")
  file(WRITE "${record}" "${text}")
endfunction()
read_without_names(dual-amplifier "\"CPA201\"")
cp_part_check("${kicad}" "unconfirmed symbols" 3 unresolved_evidence
  unconfirmed_functions "${record}")
cp_json_assert_eq("${out}" "complete" "unconfirmed symbols" search status)
cp_json_assert_eq("${out}" "2" "unconfirmed symbols" search
  unconfirmed_unlisted_count)
cp_part_find("${out}" "unconfirmed symbols" blockers -- code
  unconfirmed_functions subject Copperline_Analog:CPA200)
# A type or a unit is not a proof. The record has only the names of a data
# sheet. The supply pins are in unit 1, and one type differs.
function(write_sheet supply type)
  read_without_names(dual-amplifier "\"CPA201\"")
  file(READ "${record}" text)
  foreach(pair IN ITEMS OUT1=VOUTA IN1-=VINA- IN1+=VINA+ IN2+=VINB+
      IN2-=VINB- OUT2=VOUTB V-=VSS V+=VDD)
    string(REPLACE "=" ";" pair "${pair}")
    list(GET pair 0 from)
    list(GET pair 1 to)
    string(REPLACE "\"function\": \"${from}\"" "\"function\": \"${to}\"" text
      "${text}")
  endforeach()
  string(REPLACE "\"unit\": 3" "\"unit\": ${supply}" text "${text}")
  string(REPLACE "\"output\"" "\"${type}\"" text "${text}")
  file(WRITE "${record}" "${text}")
endfunction()
foreach(row IN ITEMS "0:output:type_or_unit_conflict"
    "1:output:type_or_unit_conflict" "3:output:unconfirmed_functions"
    "1:open_collector:type_or_unit_conflict"
    "3:open_collector:type_or_unit_conflict")
  string(REPLACE ":" ";" row "${row}")
  list(GET row 0 supply)
  list(GET row 1 type)
  list(GET row 2 code)
  write_sheet("${supply}" "${type}")
  cp_part_check("${kicad}" "data sheet names ${row}" 3 unresolved_evidence
    "${code}" "${record}")
  cp_part_check("${kicad}" "data sheet names list ${row}" 3 unresolved_evidence
    "${code}" "${record}" --open-symbols)
  cp_json_assert_eq("${out}" "6" "data sheet names ${row}" open_symbols count)
  cp_json_assert_eq("${out}" "Copperline_Analog:CPA200"
    "data sheet names ${row}" open_symbols symbols 0 library_id)
  cp_part_find("${out}" "data sheet names ${row}" open_symbols symbols --
    library_id Copperline_Analog:CPA200 reason "${code}")
  # A symbol with an excluding footprint filter also counts.
  cp_part_find("${out}" "excluded symbol ${row}" open_symbols symbols --
    library_id Copperline_Analog:CPA201C reason type_or_unit_conflict
    package_fit excluded)
endforeach()

# A reviewer rejects the complete list. The report names the reviewer.
write_sheet(1 output)
cp_part_check("${kicad}" "open symbols" 3 unresolved_evidence
  type_or_unit_conflict "${record}")
cp_json_assert_type("${out}" "NULL" "the list is optional" open_symbols symbols)
cp_json_assert_type("${out}" "NULL" "no statement" reviewed_rejection)
cp_json_assert_on("${out}" "open symbols" open_symbols complete)
cp_part_reject("${record}" "${out}" "[]")
file(READ "${record}" rejected)
cp_part_check("${kicad}" "reviewed rejection" 3 confirmed_miss
  reviewed_rejection "${record}")
cp_json_assert_eq("${out}" "accepted" "reviewed rejection" reviewed_rejection
  status)
cp_json_assert_eq("${out}" "R. Example" "reviewed rejection"
  reviewed_rejection reviewer)
cp_json_assert_eq("${out}" "reviewed_rejection" "reviewed rejection" binding
  miss_basis)
cp_json_assert_eq("${out}" "2026-12-22" "reviewed rejection"
  reviewed_rejection date)
cp_json_assert_match("${out}" "A reviewer rejected" "reviewed rejection"
  summary)
cp_part_find("${out}" "reviewed rejection" not_checked -- code
  reviewed_rejection)
string(JSON text GET "${out}" binding)
file(WRITE "${base}/rejection.json" "${text}")
cp_part_check("${kicad}" "reviewed rejection again" 3 confirmed_miss
  reviewed_rejection "${record}" --reviewed "${base}/rejection.json")
cp_json_assert_eq("${out}" "current" "reviewed rejection again" review status)

# Without a complete search, nothing says that the basis of the miss changed.
set(changed "${base}/changed")
cp_part_install("${changed}")
file(REMOVE "${changed}/share/kicad/symbols/Copperline_Power.kicad_sym")
cp_part_check("${changed}" "reviewed miss, incomplete search" 3
  unresolved_evidence incomplete_search "${record}" --reviewed
  "${base}/rejection.json")
cp_json_assert_eq("${out}" "not_compared" "reviewed miss, incomplete search"
  review status)
cp_json_assert_eq("${out}" "0" "reviewed miss, incomplete search" review
  change_count)
cp_part_install("${changed}")
file(REMOVE "${changed}/bin/kicad-cli${EXE_SUFFIX}")
cp_part_check("${changed}" "reviewed miss, no installation" 7
  unavailable_installation missing_cli "${record}" --reviewed
  "${base}/rejection.json")
cp_json_assert_eq("${out}" "not_compared" "reviewed miss, no installation"
  review status)
cp_json_assert_eq("${out}" "0" "reviewed miss, no installation" review
  change_count)
# A changed library makes the statement stale. That is not a proof.
cp_part_install("${changed}")
cp_part_edit("${changed}/share/kicad/symbols/Device.kicad_sym" "\"D_*\""
  "\"D_* LED_*\"")
cp_part_check("${changed}" "reviewed miss, changed library" 3
  unresolved_evidence stale_review "${record}" --reviewed
  "${base}/rejection.json")
cp_part_find("${out}" "reviewed miss, changed library" review changes -- item
  installed_symbols stale ON)
cp_part_find("${out}" "reviewed miss, changed library" review changes -- item
  outcome target unresolved_evidence)
cp_json_assert_eq("${out}" "2" "reviewed miss, changed library" review
  change_count)

# A changed or an incomplete statement never permits generation.
function(expect_refused label status reason from to)
  string(FIND "${rejected}" "${from}" position)
  if(position EQUAL -1)
    message(FATAL_ERROR "${label}: no text ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${rejected}")
  file(WRITE "${record}" "${text}")
  cp_part_check("${kicad}" "${label}" 3 unresolved_evidence "${reason}"
    "${record}")
  cp_json_assert_eq("${out}" "${status}" "${label}" reviewed_rejection status)
  set(out "${out}" PARENT_SCOPE)
endfunction()
string(JSON digest GET "${rejected}" reviewed_rejection digest)
expect_refused("changed digest" stale stale_rejection "${digest}"
  "fnv1a64:0123456789abcdef")
expect_refused("changed evidence" stale stale_rejection "Page 2, table 1"
  "Page 3, table 1")
expect_refused("changed count" contradictory contradictory_rejection
  "\"symbol_count\": 6" "\"symbol_count\": 5")
expect_refused("symbol that is not open" contradictory contradictory_rejection
  "\"named_symbols\": []" "\"named_symbols\": [\"Device:R\"]")
expect_refused("no reviewer" not_compared missing_evidence "R. Example" "TBD")
expect_refused("no date" not_compared missing_evidence
  "\"date\": \"2026-12-22\"," "")
expect_refused("no names" not_compared missing_evidence
  ", \"named_symbols\": []" "")
cp_part_find("${out}" "no names" missing_information -- path
  reviewed_rejection.named_symbols)
expect_refused("conflicting rating" not_compared conflicting_evidence
  "\"max\": 30" "\"max\": 40")
string(REPLACE "\"reviewer\":" "\"approved\": true, \"reviewer\":" text
  "${rejected}")
file(WRITE "${record}" "${text}")
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err res check part
  "${record}")
cp_expect_error("${res}" "${out}" 2 invalid_input unsupported_field
  "unknown statement member")

# A library change, an incomplete search and a compatible symbol.
file(WRITE "${record}" "${rejected}")
cp_part_install("${changed}")
cp_part_edit("${changed}/share/kicad/symbols/Device.kicad_sym" "\"D_*\""
  "\"D_* LED_*\"")
cp_part_check("${changed}" "changed library" 3 unresolved_evidence
  stale_rejection "${record}")
cp_part_install("${changed}")
file(REMOVE "${changed}/share/kicad/symbols/Copperline_Power.kicad_sym")
cp_part_check("${changed}" "rejection, incomplete search" 3
  unresolved_evidence incomplete_search "${record}" --open-symbols)
cp_json_assert_eq("${out}" "not_compared" "rejection, incomplete search"
  reviewed_rejection status)
cp_json_assert_type("${out}" "NULL" "rejection, incomplete search" open_symbols
  digest)
cp_json_assert_off("${out}" "rejection, incomplete search" open_symbols
  complete)
cp_part_record(dual-amplifier "${record}" "CPA201DR" "ZQ77-1" "\"CPA201\""
  "\"CPA999\"")
cp_part_check("${kicad}" "compatible symbol" 3 unresolved_evidence
  unlisted_compatible_symbol "${record}")
cp_part_reject("${record}" "${out}"
  "[\"Copperline_Analog:CPA200\", \"Copperline_Analog:CPA201\"]")
cp_part_check("${kicad}" "rejected compatible symbol" 3 unresolved_evidence
  contradictory_rejection "${record}")
cp_part_blocker("${out}" unlisted_compatible_symbol
  "rejected compatible symbol")
cp_part_record(dual-amplifier "${record}")
cp_part_check("${kicad}" "selected symbol" 0 verified_match compatible_symbol
  "${record}")
cp_part_reject("${record}" "${out}" "[\"Copperline_Analog:CPA201\"]")
cp_part_check("${kicad}" "rejected selected symbol" 3 unresolved_evidence
  contradictory_rejection "${record}")

# The symbol with the name of the part needs its own entry.
write_sheet(1 output)
file(READ "${record}" text)
string(REPLACE "ZQ77-1" "CPA201DR" text "${text}")
file(WRITE "${record}" "${text}")
cp_part_check("${kicad}" "similar open symbol" 3 unresolved_evidence
  type_or_unit_conflict "${record}")
set(similar "${out}")
cp_json_assert_eq("${out}" "1" "similar open symbol" open_symbols
  named_required)
cp_part_reject("${record}" "${similar}" "[]")
cp_part_check("${kicad}" "similar symbol without entry" 3 unresolved_evidence
  partial_rejection "${record}")
file(WRITE "${record}" "${text}")
cp_part_reject("${record}" "${similar}" "[\"Copperline_Analog:CPA201\"]")
cp_part_check("${kicad}" "similar symbol with entry" 3 confirmed_miss
  reviewed_rejection "${record}")

# The list shows each of more than 16 symbols. The correct symbol comes last in
# the libraries, and the agreement moves it to the front.
cp_part_install("${changed}")
set(symbols_text "")
foreach(index RANGE 1 30)
  string(APPEND symbols_text "(symbol \"Q${index}\" (symbol \"Q${index}_1_1\"")
  foreach(number RANGE 1 8)
    string(APPEND symbols_text " (pin bidirectional line (at ${number} 0 0)"
      " (name \"X${number}\") (number \"${number}\"))")
  endforeach()
  string(APPEND symbols_text "))\n")
endforeach()
cp_part_edit("${changed}/share/kicad/symbols/Copperline_Analog.kicad_sym"
  "(symbol \"CPA200\"\n" "${symbols_text}(symbol \"CPA200\"\n")
write_sheet(1 output)
cp_part_check("${changed}" "more than 16 symbols" 3 unresolved_evidence
  type_or_unit_conflict "${record}" --open-symbols)
cp_json_assert_eq("${out}" "36" "more than 16 symbols" open_symbols count)
cp_json_length("${out}" shown open_symbols symbols)
cp_assert_eq("${shown}" "36" "more than 16 symbols: complete list")
cp_json_assert_eq("${out}" "Copperline_Analog:CPA200" "more than 16 symbols"
  open_symbols symbols 0 library_id)
cp_json_assert_eq("${out}" "Copperline_Analog:Q16" "more than 16 symbols"
  search type_or_unit_unlisted 15)
cp_part_record(dual-amplifier "${record}" "\"CPA201\"" "\"CPA999\"" "CPA201DR" "ZQ77-1"
  "Copperline_Packages:SOIC8" "Copperline_Packages:MSOP8")
cp_part_check("${kicad}" "excluded package" 3 unresolved_evidence
  footprint_mismatch "${record}")
cp_json_assert_eq("${out}" "2" "excluded package" search
  excluded_unlisted_count)
cp_part_blocker("${out}" package_filter_conflict "excluded package")

# Many open symbols give a full count and a bounded list.
set(many "${base}/many")
cp_part_install("${many}")
set(symbols_text "")
foreach(index RANGE 1 40)
  string(APPEND symbols_text "(symbol \"P${index}\" (symbol \"P${index}_1_1\""
    " (pin passive line (at 0 0 0) (name \"A\") (number \"1\"))"
    " (pin passive line (at 5 0 0) (name \"B\") (number \"2\"))))\n")
endforeach()
cp_part_edit("${many}/share/kicad/symbols/Device.kicad_sym" "(symbol \"R\"\n"
  "${symbols_text}(symbol \"R\"\n")
read_without_names(resistor "\"Device:R\"")
cp_part_check("${many}" "many open symbols" 3 unresolved_evidence
  unconfirmed_functions "${record}")
cp_json_assert_eq("${out}" "43" "many open symbols" search
  unconfirmed_unlisted_count)
cp_json_length("${out}" shown search unconfirmed_unlisted)
cp_assert_eq("${shown}" "16" "many open symbols: list")
cp_json_assert_eq("${out}" "4" "many open symbols: blockers" blocker_count)
cp_part_check("${many}" "a named symbol is still selected" 0 verified_match
  compatible_symbol "${part_records}/resistor.json")

# Each body style of the symbol must agree. Hidden pins are reported.
cp_part_install("${many}")
set(device "${many}/share/kicad/symbols/Device.kicad_sym")
cp_part_edit("${device}" "(symbol \"D_1_1\"\n" "(symbol \"D_1_2\"
      (pin passive line (at 0 0 0) (name \"K\") (number \"1\")))
    (symbol \"D_1_1\"\n")
cp_part_check("${many}" "body style" 3 unresolved_evidence
  unconfirmed_functions "${part_records}/diode.json")
cp_part_find("${out}" "body style" candidates -- library_id Device:D status
  unconfirmed)
cp_part_find("${out}" "body style pin" candidates ${found_index} findings --
  code missing_pin number 2 body_style 2)
cp_part_install("${many}")
file(READ "${device}" text)
string(REPLACE "(name \"K\"" "(hide yes) (name \"K\"" text "${text}")
file(WRITE "${device}" "${text}")
cp_part_check("${many}" "hidden pin" 0 verified_match compatible_symbol
  "${part_records}/diode.json")
cp_json_assert_eq("${out}" "1" "hidden pin" selection hidden_pins 0)
cp_part_find("${out}" "hidden pin limit" not_checked -- code hidden_pins)
cp_part_find("${out}" "rotation limit" not_checked -- code pad_rotation)

# A copper pad without a number. A paste pad is not a copper pad.
set(land
  "${many}/share/kicad/footprints/Copperline_Packages.pretty/SOIC8.kicad_mod")
function(expect_open_pad pad status outcome reason checked count)
  cp_part_install("${many}")
  cp_part_edit("${land}" "\t(pad \"1\"" "${pad}\n\t(pad \"1\"")
  cp_part_check("${many}" "${pad}" "${status}" "${outcome}" "${reason}"
    "${part_records}/dual-amplifier.json")
  cp_json_assert_eq("${out}" "${checked}" "${pad}" footprint checks exposed_pad)
  cp_json_assert_eq("${out}" "${count}" "${pad}" footprint
    unnumbered_copper_pads)
  set(out "${out}" PARENT_SCOPE)
endfunction()
expect_open_pad("(pad \"\" smd rect (at 0 0) (size 2.4 3.3) (property pad_prop_heatsink) (layers \"F.Cu\" \"F.Mask\"))"
  3 unresolved_evidence footprint_mismatch fail 1)
cp_part_find("${out}" "heat sink pad" footprint findings -- code unnumbered_pad)
expect_open_pad("(pad \"\" smd rect (at 0 0) (size 2.4 3.3) (layers \"F.Cu\" \"F.Mask\"))"
  3 unresolved_evidence footprint_mismatch fail 1)
expect_open_pad("(pad \"\" smd rect (at 0 5) (size 2.4 3.3) (layers \"F.Cu\" \"F.Mask\"))"
  0 verified_match compatible_symbol not_checked 1)
cp_part_find("${out}" "mounting pad" not_checked -- code unnumbered_pads)
expect_open_pad("(pad \"\" smd rect (at 0 0) (size 2.4 3.3) (layers \"F.Paste\"))"
  0 verified_match compatible_symbol pass 0)
expect_open_pad("(pad \"\" np_thru_hole circle (at 0 0) (size 3 3) (drill 3) (layers \"*.Cu\" \"*.Mask\"))"
  0 verified_match compatible_symbol pass 0)

# A large numbered pad between the terminals. The record states no exposed pad.
cp_part_install("${many}")
cp_part_edit("${land}" "\t(pad \"1\""
  "(pad \"4\" thru_hole rect (at 0 0) (size 2.4 3.3) (drill 0.3) (layers \"*.Cu\"))\n\t(pad \"1\"")
cp_run_stub("${many}" "${base}/empty" "${base}/cwd" out err res check part
  "${part_records}/dual-amplifier.json")
cp_json_assert_eq("${out}" "not_checked" "numbered inner pad" footprint checks
  exposed_pad)
cp_part_find("${out}" "numbered inner pad" not_checked -- code exposed_pad)

# A file system that ignores case can find a file of another name.
cp_part_install("${many}")
cp_part_edit("${land}" "(footprint \"SOIC8\"" "(footprint \"Soic8\"")
cp_part_check("${many}" "footprint name" 3 unresolved_evidence
  footprint_name_mismatch "${part_records}/dual-amplifier.json")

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
# A library that parses but has no symbols is a damaged installation.
foreach(empty IN ITEMS
    "(kicad_symbol_lib (version 20251024) (generator \"g\") (generator_version \"10.0\"))"
    "(kicad_symbol_lib (version 20251024))")
  cp_part_install("${broken}")
  file(WRITE "${library}" "${empty}\n")
  expect_incomplete("empty library" library_empty)
endforeach()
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

# An unavailable installation is not a miss. Discovery always reads the fixed
# standard paths, and not each build can hide a KiCad of the host. An explicit
# KICAD_CLI that does not exist is unavailable on each host. The supported stub
# on PATH stands for the KiCad of the host.
cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${kicad}/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/missing-bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${kicad}/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" check part "${part_records}/no-stock-symbol.json")
cp_expect_error("${res}" "${out}" 7 environment missing_cli
  "missing installation")
cp_json_assert_eq("${out}" "unavailable_installation" "missing installation"
  outcome)
cp_json_assert_eq("${out}" "not_run" "missing installation" search status)
cp_json_assert_off("${out}" "missing installation generation"
  generation_request_permitted)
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
