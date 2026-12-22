# Ticket #12 and scenario S9: a local symbol that a person reviewed or edited
# stays. Changed evidence and a new installed symbol give a preview, and only an
# explicit decision with the digest of that preview changes the symbol.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/schematic-review")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
set(kicad "${base}/kicad")
set(symbols "${kicad}/share/kicad/symbols")
set(table "${kicad}/share/kicad/template/sym-lib-table")
set(local_file "Copperline_Local.kicad_sym")
cp_part_install("${kicad}")
file(COPY_FILE "${FIXTURES}/schematic/share/kicad/symbols/power.kicad_sym"
  "${symbols}/power.kicad_sym")
cp_schem_edit("${table}" "(version 7)"
  "(version 7)\n\t(lib (name \"power\") (type \"KiCad\") (uri \"\${KICAD10_SYMBOL_DIR}/power.kicad_sym\") (options \"\") (descr \"\"))")
cp_schem_input("${base}/input" dual-switch
  "resistor=part-evidence/records/resistor.json;switch=schematic/switch.json")
file(COPY "${base}/input/" DESTINATION "${base}/changed")
set(plan "${base}/input/plan.json")
set(changed "${base}/changed/plan.json")

# Run one generation. The previous revision must not change.
function(generate label status previous)
  if(NOT previous STREQUAL "")
    cp_snapshot("${base}/${previous}" before)
    set(previous_option --previous "${base}/${previous}")
  endif()
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    generate schematic ${ARGN} ${previous_option})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "${status}" "${label}: exit status (${out})")
  if(NOT previous STREQUAL "")
    cp_snapshot("${base}/${previous}" after)
    cp_assert_unchanged("${before}" "${after}" "${label}: previous revision")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A preview shows the change and writes nothing.
function(preview label previous plan item)
  generate("${label}" 3 "${previous}" "${plan}" --output "${base}/none")
  cp_json_assert_eq("${out}" "review_required" "${label}" status)
  cp_part_find("${out}" "${label}" changes items -- item "${item}")
  cp_assert_absent("${base}/none" "${label}: output")
  cp_assert_absent("${base}/none.copperline-stage" "${label}: stage")
  string(JSON digest GET "${out}" changes digest)
  set(digest "${digest}" PARENT_SCOPE)
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(same_file left right name label)
  cp_assert_file_equal("${base}/${left}/${name}" "${base}/${right}/${name}"
    "${label}: ${name}")
endfunction()

generate("first" 0 "" "${plan}" --output "${base}/first")

# The same evidence: the symbol stays and the files are equal.
generate("same" 0 first "${plan}" --output "${base}/same")
cp_part_find("${out}" "same" parts -- id switch origin kept
  edited_after_generation OFF)
cp_json_assert_type("${out}" "NULL" "same: no change" changes)
foreach(name IN ITEMS ${local_file} sym-lib-table dual-switch.kicad_sch
    channel.kicad_sch filter.kicad_sch dual-switch.kicad_pro)
  same_file(first same "${name}" "same")
endforeach()

# An edit by a person also stays, in the library and in the sheets.
file(COPY "${base}/first/" DESTINATION "${base}/edited")
cp_schem_edit("${base}/edited/${local_file}"
  "Symbol that Copperline generated from the part record"
  "A person reviewed this symbol")
generate("edited" 0 edited "${plan}" --output "${base}/edited-2")
cp_part_find("${out}" "edited" parts -- id switch origin kept
  edited_after_generation ON)
same_file(edited edited-2 "${local_file}" "edited")
file(READ "${base}/edited-2/dual-switch.kicad_sch" text)
cp_assert_match("${text}" "A person reviewed this symbol" "edited sheet")
generate("edited twice" 0 edited-2 "${plan}" --output "${base}/edited-3")
cp_part_find("${out}" "edited twice" parts -- id switch
  edited_after_generation ON)
same_file(edited edited-3 "${local_file}" "edited twice")

# No change needs no decision.
generate("nothing to review" 2 first "${plan}" --output "${base}/none"
  --local-symbols replace --review fnv1a64:0000000000000000)
cp_json_assert_eq("${out}" "nothing_to_review" "nothing" error reason)

# Changed evidence. A digest of other changes is not a decision.
cp_schem_edit("${base}/changed/switch.json" "\"revision\": \"A\""
  "\"revision\": \"B\"")
preview("changed record" edited "${changed}" part_record)
set(record_digest "${digest}")
foreach(choice IN ITEMS keep replace)
  generate("stale ${choice}" 2 edited "${changed}" --output "${base}/none"
    --local-symbols ${choice} --review fnv1a64:0000000000000000)
  cp_json_assert_eq("${out}" "stale_review" "stale ${choice}" error reason)
  cp_assert_absent("${base}/none" "stale ${choice}: output")
endforeach()
generate("keep" 0 edited "${changed}" --output "${base}/keep"
  --local-symbols keep --review "${record_digest}")
cp_part_find("${out}" "keep" parts -- id switch origin kept
  edited_after_generation ON)
cp_part_find("${out}" "keep: changes" changes items -- item part_record)
same_file(edited keep "${local_file}" "keep")
generate("replace" 0 edited "${changed}" --output "${base}/replace"
  --local-symbols replace --review "${record_digest}")
cp_part_find("${out}" "replace" parts -- id switch origin generated
  edited_after_generation OFF)
file(READ "${base}/replace/${local_file}" text)
cp_assert_match("${text}" "revision B" "the new evidence is in the symbol")

# After the decision, the next run has no change.
generate("after keep" 0 keep "${changed}" --output "${base}/keep-2")
same_file(keep keep-2 "${local_file}" "after keep")

# An edit that contradicts the record is not used.
file(COPY "${base}/first/" DESTINATION "${base}/broken")
cp_schem_edit("${base}/broken/${local_file}" "(number \"10\"" "(number \"11\"")
preview("broken" broken "${plan}" local_symbol)
generate("broken keep" 2 broken "${plan}" --output "${base}/none"
  --local-symbols keep --review "${digest}")
cp_json_assert_eq("${out}" "local_symbol_not_usable" "broken keep" error reason)
generate("broken replace" 0 broken "${plan}" --output "${base}/repaired"
  --local-symbols replace --review "${digest}")
same_file(first repaired "${local_file}" "broken replace")
file(REMOVE "${base}/broken/${local_file}")
preview("no library" broken "${plan}" local_symbol)

# A changed definition of an installed symbol.
file(COPY "${symbols}/" DESTINATION "${base}/symbols")
cp_schem_edit("${symbols}/Device.kicad_sym" "(property \"Footprint\" \"\" (at 0 0 0)"
  "(property \"Footprint\" \"\" (at 0 1.27 0)")
preview("changed stock symbol" first "${plan}" stock_definition)
generate("changed stock keep" 0 first "${plan}" --output "${base}/stock"
  --local-symbols keep --review "${digest}")
cp_part_find("${out}" "changed stock" parts -- id resistor origin stock)
cp_part_find("${out}" "changed stock" parts -- id switch origin kept)
file(COPY "${base}/symbols/" DESTINATION "${symbols}")

# A new installed symbol for the part. Copperline does not select it alone.
file(READ "${base}/first/${local_file}" text)
string(REGEX REPLACE "^.*\n\t\\(symbol \"" "\t(symbol \"" text "${text}")
string(REPLACE "CPS220D_TR" "CPS220D" text "${text}")
file(READ "${symbols}/Copperline_Other.kicad_sym" library)
string(REGEX REPLACE "\\)[ \n\t]*$" "" library "${library}")
file(WRITE "${symbols}/Copperline_Other.kicad_sym" "${library}\n${text}")
generate("open stock symbol" 2 first "${plan}" --output "${base}/none")
cp_json_assert_eq("${out}" "part_not_resolved" "open stock" error reason)
file(READ "${base}/input/switch.json" text)
string(REPLACE "\"names\": []" "\"names\": [\"CPS220D\"]" text
  "${text}")
file(WRITE "${base}/changed/switch.json" "${text}")
preview("new stock symbol" first "${changed}" stock_symbol_available)
generate("new stock keep" 0 first "${changed}" --output "${base}/new-keep"
  --local-symbols keep --review "${digest}")
cp_part_find("${out}" "new stock keep" parts -- id switch origin kept
  library_id "Copperline_Local:CPS220D_TR")
same_file(first new-keep "${local_file}" "new stock keep")
generate("new stock replace" 0 first "${changed}" --output "${base}/new-stock"
  --local-symbols replace --review "${digest}")
cp_part_find("${out}" "new stock replace" parts -- id switch origin stock
  library_id "Copperline_Other:CPS220D")
cp_assert_absent("${base}/new-stock/${local_file}" "no local duplicate")

# The installed symbol is not there any more.
file(COPY "${base}/symbols/" DESTINATION "${symbols}")
preview("stock symbol missing" new-stock "${plan}" stock_symbol_missing)
generate("stock symbol missing" 0 new-stock "${plan}" --output "${base}/again"
  --local-symbols replace --review "${digest}")
same_file(first again "${local_file}" "generated again")
message(STATUS "PASS installed_schematic_review")
