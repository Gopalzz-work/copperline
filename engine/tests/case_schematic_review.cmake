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

# Git or an editor on Windows changes the line ends of the files. That is not an
# edit: no hash and no byte of the new project changes. A single carriage return
# between two words does not join them, and one in a string is refused.
string(ASCII 13 return)
file(COPY "${base}/edited/" DESTINATION "${base}/lines")
cp_schem_edit("${base}/lines/${local_file}" "(in_bom yes)" "(in_bom${return}yes)")
foreach(source IN ITEMS first edited lines)
  generate("${source}: line feeds" 0 "${source}" "${plan}" --output
    "${base}/${source}-lf")
  string(JSON wanted GET "${out}" parts)
  file(COPY "${base}/${source}/" DESTINATION "${base}/${source}-crlf")
  foreach(name IN ITEMS ${local_file} copperline-generated.kicad_sym
      copperline-schematic.json sym-lib-table)
    cp_schem_read("${base}/${source}/${name}" text style)
    cp_assert_eq("${style}" "LF" "${source}: ${name}")
    if(name MATCHES "json$")
      string(APPEND text "\n")
    endif()
    cp_schem_write("${base}/${source}-crlf/${name}" "${text}" CRLF)
  endforeach()
  generate("${source}: CRLF" 0 "${source}-crlf" "${plan}" --output
    "${base}/${source}-from-crlf")
  string(JSON parts GET "${out}" parts)
  cp_assert_eq("${parts}" "${wanted}" "${source}: parts after CRLF")
  cp_schem_same_files("${base}/${source}-lf" "${base}/${source}-from-crlf"
    "${source}: files after CRLF")
endforeach()
same_file(first first-from-crlf "${local_file}" "CRLF")
same_file(edited edited-from-crlf "${local_file}" "CRLF of an edit")
cp_schem_edit("${base}/edited-from-crlf/${local_file}" "(in_bom yes)"
  "(in_bom\nyes)")
same_file(edited-from-crlf lines-lf "${local_file}" "a carriage return")
cp_schem_edit("${base}/lines/${local_file}" "A person reviewed this symbol"
  "A person${return}reviewed this symbol")
preview("a line end in a string" lines "${plan}" local_symbol)
cp_part_find("${out}" "a line end in a string" changes items -- item
  local_symbol current unsupported_symbol)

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

# The preview shows the edit, and what replace would change.
generate("details" 3 edited "${changed}" --output "${base}/none")
cp_part_find("${out}" "details" changes symbols -- part switch library_id
  "Copperline_Local:CPS220D_TR" edited_after_generation ON replacement_id
  "Copperline_Local:CPS220D_TR")
cp_part_find("${out}" "details: edit" changes symbols 0 edit items -- item
  "field value Description" after "A person reviewed this symbol")
cp_part_find("${out}" "details: replacement" changes symbols 0 replacement items
  -- item "field value Description" before "A person reviewed this symbol")
cp_json_assert_on("${out}" "details: complete" changes symbols 0 edit complete)
cp_json_length("${out}" count changes symbols 0 edit items)
cp_assert_eq("${count}" "1" "details: one edit")

# An edit after the preview needs a new review: the decision is not used and
# the edit is not lost.
file(COPY "${base}/edited/" DESTINATION "${base}/later")
cp_schem_edit("${base}/later/${local_file}" "A person reviewed this symbol"
  "A person changed this symbol again")
foreach(choice IN ITEMS keep replace)
  generate("later ${choice}" 2 later "${changed}" --output "${base}/none"
    --local-symbols ${choice} --review "${record_digest}")
  cp_json_assert_eq("${out}" "stale_review" "later ${choice}" error reason)
endforeach()

# A pin of the edited symbol: one line for each property.
file(COPY "${base}/first/" DESTINATION "${base}/pins")
cp_schem_edit("${base}/pins/${local_file}" "(number \"10\"" "(number \"11\"")
preview("pins" pins "${changed}" part_record)
cp_part_find("${out}" "pins: removed" changes symbols 0 edit items -- item
  "pin 10" before present)
cp_part_find("${out}" "pins: added" changes symbols 0 edit items -- item
  "pin 11" after present)
cp_part_find("${out}" "pins: back" changes symbols 0 replacement items -- item
  "pin 10" after present)

# A revision without the generated definitions: the edit is not known, and the
# report says so.
file(REMOVE "${base}/pins/copperline-generated.kicad_sym")
preview("no baseline" pins "${changed}" part_record)
cp_part_find("${out}" "no baseline" changes symbols -- edited_after_generation
  ON)
cp_json_assert_type("${out}" "NULL" "no baseline: edit" changes symbols 0 edit)

# A corrected manufacturer does not hide the earlier symbol.
file(COPY "${base}/input/" DESTINATION "${base}/maker")
cp_schem_edit("${base}/maker/switch.json"
  "\"manufacturer\": \"Copperline Test Parts\""
  "\"manufacturer\": \"Copperline Test Parts Ltd\"")
preview("manufacturer" edited "${base}/maker/plan.json" manufacturer)
cp_part_find("${out}" "manufacturer" changes symbols -- edited_after_generation
  ON)
generate("manufacturer keep" 0 edited "${base}/maker/plan.json" --output
  "${base}/maker-keep" --local-symbols keep --review "${digest}")
same_file(edited maker-keep "${local_file}" "manufacturer keep")
generate("manufacturer again" 0 maker-keep "${base}/maker/plan.json" --output
  "${base}/maker-again")
same_file(edited maker-again "${local_file}" "manufacturer again")

# A part that left the plan. Its symbol stays or goes only with a decision.
cp_schem_input("${base}/left" dual-follower
  "resistor=part-evidence/records/resistor.json;amplifier=part-evidence/records/dual-amplifier.json")
set(left "${base}/left/plan.json")
preview("removed" edited "${left}" part_removed)
cp_part_find("${out}" "removed" changes items -- item part_removed part switch
  previous "Copperline_Local:CPS220D_TR")
cp_part_find("${out}" "removed" changes symbols -- edited_after_generation ON)
cp_json_assert_type("${out}" "NULL" "removed" changes symbols 0
  replacement_hash)
generate("removed replace" 0 edited "${left}" --output "${base}/gone"
  --local-symbols replace --review "${digest}")
cp_assert_absent("${base}/gone/${local_file}" "removed replace")
generate("removed keep" 0 edited "${left}" --output "${base}/left-1"
  --local-symbols keep --review "${digest}")
cp_part_find("${out}" "removed keep" kept_symbols -- id switch
  edited_after_generation ON)
same_file(edited left-1 "${local_file}" "removed keep")
generate("still unused" 0 left-1 "${left}" --output "${base}/left-2")
same_file(edited left-2 "${local_file}" "still unused")
generate("used again" 0 left-2 "${plan}" --output "${base}/left-3")
cp_part_find("${out}" "used again" parts -- id switch origin kept
  edited_after_generation ON)
cp_json_length("${out}" count kept_symbols)
cp_assert_eq("${count}" "0" "used again")
same_file(edited left-3 "${local_file}" "used again")

# The symbol changes after its description and before it is kept. The decision is
# not about the new symbol.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  file(COPY "${base}/edited/" DESTINATION "${base}/swapped")
  cp_schem_edit("${base}/swapped/${local_file}" "A person reviewed this symbol"
    "Another person changed this symbol")
  # The other directory can have a link in its path, as each temporary directory
  # of macOS, or a short name, as on the Windows runners.
  set(targets edited swapped)
  if(NOT CMAKE_HOST_WIN32)
    file(MAKE_DIRECTORY "${base}/linked")
    foreach(target IN LISTS targets)
      file(CREATE_LINK "${base}/${target}" "${base}/linked/${target}" SYMBOLIC)
      list(APPEND targets "linked/${target}")
    endforeach()
  endif()
  cp_stub_cli(fault_kicad "${kicad}")
  cp_stub_share(fault_share "${kicad}")
  foreach(change IN ITEMS changed=part_record left=part_removed)
    string(REGEX REPLACE "=.*" "" name "${change}")
    string(REGEX REPLACE ".*=" "" item "${change}")
    preview("swap ${name}" edited "${${name}}" "${item}")
    foreach(target IN LISTS targets)
      string(REPLACE "/" "-" output "swap-${name}-${target}")
      cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
        "PATH=${base}/empty" "ProgramFiles=${base}/empty"
        "KICAD_CLI=${fault_kicad}" "KICAD_SHARE=${fault_share}"
        "COPPERLINE_KICAD_TIMEOUT_MS="
        "COPPERLINE_TEST_OTHER_PREVIOUS=${base}/${target}"
        "${FAULT_CLI}" generate schematic "${${name}}" --previous
        "${base}/edited" --local-symbols keep --review "${digest}"
        --output "${base}/${output}")
      if(target MATCHES "edited$")
        cp_assert_eq("${result}" "0" "${output} of equal text (${out})")
      else()
        cp_json_assert_eq("${out}" "stale_review" "${output} (${out})" error
          reason)
        cp_assert_absent("${base}/${output}" "${output}")
      endif()
    endforeach()
  endforeach()
endif()
file(REMOVE "${base}/left-2/${local_file}")
preview("unused missing" left-2 "${left}" unused_symbol_missing)
generate("unused missing keep" 2 left-2 "${left}" --output "${base}/none"
  --local-symbols keep --review "${digest}")
cp_json_assert_eq("${out}" "local_symbol_not_usable" "unused missing" error
  reason)

# Two parts that get the same name in the project library.
file(COPY "${base}/input/" DESTINATION "${base}/twice")
file(READ "${base}/twice/switch.json" text)
string(REPLACE "\"CPS220D/TR\"" "\"CPS220D_TR\"" text "${text}")
file(WRITE "${base}/twice/second.json" "${text}")
cp_schem_edit("${base}/twice/plan.json" "\"parts\": ["
  "\"parts\": [{\"id\": \"second\", \"record\": \"second.json\"},")
generate("one name" 2 "" "${base}/twice/plan.json" --output "${base}/none")
cp_json_assert_eq("${out}" "duplicate_local_symbol" "one name" error reason)

# Two parts of the plan with the same manufacturer and part number.
file(COPY_FILE "${base}/twice/switch.json" "${base}/twice/second.json")
generate("one part" 2 "" "${base}/twice/plan.json" --output "${base}/none")
cp_json_assert_eq("${out}" "duplicate_part_record" "one part" error reason)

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
