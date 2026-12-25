# Ticket #162 with the pinned KiCad 10: a backup, a cache, a note or a record of
# Copperline is no input of a finding of a library. The library of the symbol is one.
cmake_policy(SET CMP0054 NEW)
set(real_case "files-real-kicad")
# One evaluation starts KiCad for each side, so a busy machine needs longer.
set(CP_RUN_TIMEOUT 120)
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

function(symbol out name value place)
  set(${out} "(symbol \"${name}\" (in_bom yes) (on_board yes) (property \"Reference\" \"R\" (at 0 0 0)) (property \"Value\" \"${value}\" (at 0 0 0)) (property \"Footprint\" \"\" (at 0 0 0)) (property \"Datasheet\" \"\" (at 0 0 0)) (symbol \"${value}_1_1\" (pin passive line (at 0 ${place} 270) (length 1.27) (name \"P\") (number \"1\"))))"
    PARENT_SCOPE)
endfunction()

# place is the distance of the pin, which KiCad compares with the symbol of the sheet.
function(write_library path name place)
  symbol(body "${name}" "${name}" "${place}")
  file(WRITE "${path}" "(kicad_symbol_lib (version 20251024) (generator \"test\") ${body})\n")
endfunction()

function(part out id library reference footprint x)
  set(${out} "(symbol (lib_id \"${library}\") (at ${x} 50.8 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid \"${id}\") (property \"Reference\" \"${reference}\" (at 0 0 0)) (property \"Value\" \"1k\" (at 0 0 0)) (property \"Footprint\" \"${footprint}\" (at 0 0 0)) (property \"Datasheet\" \"\" (at 0 0 0))${ARGV6} (instances (project \"p\" (path \"/11111111-1111-4111-8111-111111111111\" (reference \"${reference}\") (unit 1)))))\n"
    PARENT_SCOPE)
endfunction()

# R1 differs from its library, the library of R2 does not have its symbol, and no
# library has the footprint of R3. A text of R2 names a field of another part, so its
# finding needs the digest of all files.
set(project "${base}/project")
symbol(one "one:A" A 2.54)
symbol(two "two:C" C 2.54)
part(r1 22222222-2222-4222-8222-222222222221 one:A R1 "" 50.8)
part(r2 22222222-2222-4222-8222-222222222222 two:C R2 "" 76.2
  " (property \"Note\" \"\${R1:VALUE} \${GONE}\" (at 0 0 0))")
part(r3 22222222-2222-4222-8222-222222222223 one:A R3 "own:NONE" 101.6)
file(WRITE "${project}/p.kicad_sch" "(kicad_sch (version 20260306) (generator \"test\") (uuid \"11111111-1111-4111-8111-111111111111\") (paper \"A4\") (lib_symbols ${one} ${two})\n${r1}${r2}${r3}(sheet_instances (path \"/\" (page \"1\"))))\n")
file(WRITE "${project}/p.kicad_pro" "{\"meta\":{\"filename\":\"p.kicad_pro\",\"version\":3}}\n")
set(rows "")
foreach(name IN ITEMS one two)
  string(APPEND rows " (lib (name \"${name}\") (type \"KiCad\") (uri \"\${KIPRJMOD}/lib/${name}.kicad_sym\") (options \"\") (descr \"\"))\n")
endforeach()
file(WRITE "${project}/sym-lib-table" "(sym_lib_table (version 7)\n${rows})\n")
file(WRITE "${project}/fp-lib-table" "(fp_lib_table (version 7) (lib (name \"own\") (type \"KiCad\") (uri \"\${KIPRJMOD}/lib/own.pretty\") (options \"\") (descr \"\")))\n")
write_library("${project}/lib/one.kicad_sym" A 5.08)
write_library("${project}/lib/two.kicad_sym" B 2.54)
file(WRITE "${project}/lib/own.pretty/F.kicad_mod" "(footprint \"F\" (version 20260206) (generator \"test\") (layer \"F.Cu\"))\n")

copperline("accept" 0 generate expectation --project "${project}" --output
  "${base}/accepted.json")
file(READ "${base}/accepted.json" accepted)
foreach(rule IN ITEMS lib_symbol_mismatch lib_symbol_issues
    footprint_link_issues unresolved_variable text_value)
  cp_assert_match("${accepted}" "\"${rule}[\" ]" "accepted findings")
endforeach()
file(COPY "${project}/" DESTINATION "${base}/original")

# The files that KiCad and Copperline write beside a design that did not change.
file(WRITE "${project}/p-backups/p-2026-12-25_100000.zip" "backup")
file(WRITE "${project}/fp-info-cache" "cache")
file(WRITE "${project}/p.kicad_prl" "{}\n")
file(WRITE "${project}/copperline-schematic.json" "{}\n")
file(WRITE "${project}/copperline-review/A.svg" "<svg/>\n")
copperline("saved" 0 check schematic "${project}" --expect
  "${base}/accepted.json")

function(evaluate label code state new)
  file(REMOVE_RECURSE "${base}/current")
  file(COPY "${base}/original/" DESTINATION "${base}/current")
  copperline("${label}" ${code} eval "${base}/current" --baseline "${base}/original"
    --proposed "${project}" --scope all)
  cp_json_assert_eq("${out}" "${state}" "${label}" state)
  cp_json_assert_eq("${out}" "${new}" "${label}" findings new)
  set(out "${out}" PARENT_SCOPE)
endfunction()

evaluate("records" 0 ready_for_confirmation 0)

# KiCad reads the library of R1 and R3. The library of R2 is another one, but a
# finding that is not sure is new after each change of a file that KiCad can read.
write_library("${project}/lib/one.kicad_sym" A 7.62)
copperline("changed library" 3 check schematic "${project}" --expect
  "${base}/accepted.json")
string(JSON count LENGTH "${out}" differences items)
math(EXPR last "${count} - 1")
set(new "")
foreach(i RANGE "${last}")
  string(JSON kind GET "${out}" differences items ${i} kind)
  if(kind STREQUAL "finding_new")
    string(JSON subject GET "${out}" differences items ${i} subject)
    list(APPEND new "${subject}")
  endif()
endforeach()
list(SORT new)
cp_assert_eq("${new}"
  "lib_symbol_mismatch;lib_symbol_mismatch;unresolved_variable"
  "changed library: new findings")
evaluate("changed library" 3 needs_review 3)
