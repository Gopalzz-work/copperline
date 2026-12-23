# Ticket #8, criteria 5 and 8 and scenario K4: a reviewed result is current
# only for the same content, and nothing replaces a reviewed symbol.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/part-review")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
set(kicad "${base}/kicad")
set(symbols "${kicad}/share/kicad/symbols")
set(templates "${kicad}/share/kicad/template")
set(binding "${base}/binding.json")
set(miss "${base}/miss.json")
set(record "${base}/record.json")
set(amplifier "${part_records}/dual-amplifier.json")
set(no_stock "${part_records}/no-stock-symbol.json")

function(expect_stale label reason item)
  cp_part_check("${kicad}" "${label}" 3 unresolved_evidence "${reason}"
    "${amplifier}" --reviewed "${binding}")
  cp_json_assert_eq("${out}" "stale" "${label}: status" review status)
  cp_json_assert_eq("${out}" "Copperline_Analog:CPA201"
    "${label}: the reviewed symbol is kept" review reviewed_symbol)
  cp_part_blocker("${out}" stale_review "${label}")
  cp_part_find("${out}" "${label}" review changes -- item "${item}" stale ON)
  cp_json_assert_type("${out}" "NULL" "${label}: binding" binding)
  set(out "${out}" PARENT_SCOPE)
endfunction()

cp_part_install("${kicad}")
cp_part_check("${kicad}" "first review" 0 verified_match compatible_symbol
  "${amplifier}")
string(JSON text GET "${out}" binding)
file(WRITE "${binding}" "${text}")
cp_json_assert_type("${out}" "NULL" "no review was given" review)
cp_part_check("${kicad}" "first miss" 3 confirmed_miss no_compatible_symbol
  "${no_stock}")
string(JSON text GET "${out}" binding)
file(WRITE "${miss}" "${text}")
cp_json_assert_eq("${out}" "" "a miss has no symbol" binding symbol)

# The binding states the version of the comparison rules.
cp_json_get(checker error "${out}" checker)
cp_assert_match("${checker}" "^copperline\\.part-checker\\.[0-9]+$" "checker")
cp_json_assert_eq("${out}" "${checker}" "binding checker" binding checker)

# A binding from before the checker version has the same hashes. It is stale.
cp_part_check("${kicad}" "no checker version" 3 unresolved_evidence
  stale_review "${amplifier}" --reviewed
  "${FIXTURES}/part-evidence/bindings/without-checker.json")
cp_part_find("${out}" "no checker version" review changes -- item checker
  target "${checker}" stale ON)
cp_json_assert_eq("${out}" "1" "no checker version" review change_count)

# The same content keeps the review.
cp_part_check("${kicad}" "same content" 0 verified_match compatible_symbol
  "${amplifier}" --reviewed "${binding}")
cp_json_assert_eq("${out}" "current" "same content" review status)
cp_json_assert_eq("${out}" "0" "same content" review change_count)
cp_part_check("${kicad}" "same miss" 3 confirmed_miss no_compatible_symbol
  "${no_stock}" --reviewed "${miss}")
cp_json_assert_eq("${out}" "current" "same miss" review status)

# Another library changed. The match is current; the miss is not.
cp_part_edit("${symbols}/Device.kicad_sym" "\"D_*\"" "\"D_* LED_*\"")
cp_part_check("${kicad}" "another library" 0 verified_match compatible_symbol
  "${amplifier}" --reviewed "${binding}")
cp_part_find("${out}" "another library" review changes -- item
  installed_symbols stale OFF)
cp_part_check("${kicad}" "another library, miss" 3 unresolved_evidence
  stale_review "${no_stock}" --reviewed "${miss}")
cp_part_find("${out}" "another library, miss" review changes -- item
  installed_symbols stale ON)

# K4: the target library changes the mapping of the reviewed symbol.
cp_part_install("${kicad}")
cp_part_edit("${symbols}/Copperline_Analog.kicad_sym"
  "(name \"V+\" (effects (font (size 1.27 1.27)))) (number \"8\""
  "(name \"V-\" (effects (font (size 1.27 1.27)))) (number \"8\"")
expect_stale("changed mapping" stale_review symbol_definition)
cp_part_find("${out}" "changed mapping" review changes -- item symbol_pin_name
  pad 8 reviewed V+ target V-)
cp_part_find("${out}" "changed mapping" candidates -- library_id
  Copperline_Analog:CPA201 status unconfirmed)
cp_json_assert_type("${out}" "NULL" "changed mapping: no substitution" review
  possible_substitution)

# K4: a removed pin and a moved unit.
cp_part_install("${kicad}")
cp_part_edit("${symbols}/Copperline_Analog.kicad_sym" "(number \"6\""
  "(number \"16\"")
expect_stale("removed pin" stale_review symbol_pin_removed)

# K4: the target library does not have the reviewed symbol. The check shows a
# possible substitution and does not apply it.
cp_part_install("${kicad}")
cp_part_edit("${symbols}/Copperline_Analog.kicad_sym" "\"CPA201\"" "\"CPA299\"")
expect_stale("missing symbol" reviewed_symbol_missing symbol_id)
cp_json_assert_type("${out}" "NULL" "missing symbol: no listed substitution"
  review possible_substitution)
cp_part_record(dual-amplifier "${record}" "\"CPA201\""
  "\"CPA201\", \"CPA200\"")
cp_part_install("${kicad}")
cp_part_check("${kicad}" "review with two names" 0 verified_match
  compatible_symbol "${record}")
cp_json_assert_eq("${out}" "Copperline_Analog:CPA201" "two names" selection
  library_id)
string(JSON text GET "${out}" binding)
file(WRITE "${base}/two.json" "${text}")
cp_part_edit("${symbols}/Copperline_Analog.kicad_sym" "\"CPA201\"" "\"CPA299\"")
cp_part_check("${kicad}" "substitution" 3 unresolved_evidence
  reviewed_symbol_missing "${record}" --reviewed "${base}/two.json")
cp_json_assert_eq("${out}" "Copperline_Analog:CPA200" "substitution" review
  possible_substitution library_id)
cp_json_assert_off("${out}" "substitution is not applied" review
  possible_substitution applied)

# K4: the target library is missing. No fallback, with or without its row.
cp_part_install("${kicad}")
file(REMOVE "${symbols}/Copperline_Analog.kicad_sym")
expect_stale("missing library file" incomplete_search symbol_library)
cp_part_blocker("${out}" reviewed_library_missing "missing library file")
file(READ "${templates}/sym-lib-table" text)
string(REGEX REPLACE "[^\n]*Copperline_Analog[^\n]*\n" "" text "${text}")
file(WRITE "${templates}/sym-lib-table" "${text}")
expect_stale("missing library row" reviewed_library_missing symbol_library)
cp_json_assert_off("${out}" "an unresolved check is not complete" complete)
cp_json_assert_eq("${out}" "complete" "the search itself is complete" search
  status)
cp_part_install("${kicad}")
file(APPEND "${symbols}/Copperline_Analog.kicad_sym" "(")
expect_stale("malformed library" incomplete_search symbol_library)
cp_part_blocker("${out}" reviewed_library_unreadable "malformed library")

# Configuration, build and footprint changes.
cp_part_install("${kicad}")
cp_part_edit("${templates}/sym-lib-table" "Synthetic fixture" "Changed row")
expect_stale("changed symbol table" stale_review symbol_library_table)
cp_part_install("${kicad}")
cp_part_edit("${templates}/fp-lib-table" "Synthetic fixture" "Changed row")
expect_stale("changed footprint table" stale_review footprint_library_table)
cp_part_install("${kicad}")
file(WRITE "${kicad}/bin/stub-commit.txt"
  "0000000000000000000000000000000000000000\n")
expect_stale("changed build" stale_review kicad_build)
cp_part_install("${kicad}")
cp_part_edit(
  "${kicad}/share/kicad/footprints/Copperline_Packages.pretty/SOIC8.kicad_mod"
  "Synthetic fixture footprint" "Changed footprint")
expect_stale("changed footprint" stale_review footprint_definition)
cp_part_install("${kicad}")
file(REMOVE
  "${kicad}/share/kicad/footprints/Copperline_Packages.pretty/SOIC8.kicad_mod")
expect_stale("missing footprint" missing_footprint footprint_definition)

# Changed and omitted evidence.
cp_part_install("${kicad}")
cp_part_record(dual-amplifier "${record}" "\"revision\": \"A\""
  "\"revision\": \"B\"")
cp_part_check("${kicad}" "changed evidence" 3 unresolved_evidence stale_review
  "${record}" --reviewed "${binding}")
cp_part_find("${out}" "changed evidence" review changes -- item part_record
  stale ON)
cp_part_record(dual-amplifier "${record}" "\"revision\": \"A\""
  "\"revision\": \"\"")
cp_part_check("${kicad}" "omitted evidence" 3 unresolved_evidence
  missing_evidence "${record}" --reviewed "${binding}")
cp_json_assert_eq("${out}" "stale" "omitted evidence" review status)
cp_json_assert_eq("${out}" "Copperline_Analog:CPA201" "omitted evidence"
  review reviewed_symbol)

# A changed binding is refused.
file(READ "${binding}" text)
string(REPLACE "Copperline_Analog:CPA201" "Copperline_Analog:CPA200" edited
  "${text}")
file(WRITE "${base}/edited.json" "${edited}")
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err res check part
  "${amplifier}" --reviewed "${base}/edited.json")
cp_expect_error("${res}" "${out}" 2 invalid_input digest_mismatch
  "changed binding")
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err res check part
  "${amplifier}" --reviewed "${base}/absent.json")
cp_expect_error("${res}" "${out}" 2 invalid_input missing_file
  "missing binding")

# An unavailable installation keeps the reviewed selection.
file(REMOVE "${kicad}/bin/kicad-cli${EXE_SUFFIX}")
cp_part_check("${kicad}" "unavailable" 7 unavailable_installation missing_cli
  "${amplifier}" --reviewed "${binding}")
cp_json_assert_eq("${out}" "not_compared" "unavailable" review status)
cp_json_assert_eq("${out}" "Copperline_Analog:CPA201" "unavailable" review
  reviewed_symbol)
message(STATUS "PASS installed_part_review")
