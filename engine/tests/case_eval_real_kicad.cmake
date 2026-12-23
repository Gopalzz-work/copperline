# Ticket #17 with the pinned KiCad 10: a regeneration keeps the work of a person
# (H3), and a small change touches only its sheet (H4).
cmake_policy(SET CMP0054 NEW)
set(real_case "eval-real-kicad")
# One evaluation starts KiCad for each side, so a busy machine needs longer.
set(CP_RUN_TIMEOUT 120)
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/review_helpers.cmake" NO_POLICY_SCOPE)
set(before "${base}/before")
set(new "${base}/new")
set(project "${base}/project")
set(preview "${base}/project.copperline-preview")
set(left "sheet-LEFT.kicad_sch")
set(right "sheet-RIGHT.kicad_sch")

function(evaluate label status state)
  cp_snapshot("${project}" files)
  copperline("${label}" "${status}" eval "${project}" ${ARGN})
  cp_snapshot("${project}" after)
  cp_assert_unchanged("${files}" "${after}" "${label}")
  cp_json_assert_eq("${out}" "${state}" "${label}: state ${out}" state)
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(apply label)
  string(JSON digest GET "${out}" digest)
  copperline("${label}" 0 eval "${project}" --apply "${digest}")
  cp_json_assert_eq("${out}" "applied" "${label}" state)
  file(REMOVE_RECURSE "${project}.copperline")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Each file of the project except the named ones has the bytes of the other
# directory.
function(others_equal label directory)
  file(GLOB_RECURSE names RELATIVE "${directory}" "${directory}/*")
  foreach(name IN LISTS names)
    if(NOT name IN_LIST ARGN)
      cp_assert_file_equal("${directory}/${name}" "${project}/${name}"
        "${label}: ${name}")
    endif()
  endforeach()
endfunction()

# Two similar channels on two sheets, and a design with another value in one.
foreach(design IN ITEMS before new)
  cp_schem_input("${base}/${design}-input" dual-follower
    "resistor=part-evidence/records/resistor.json;amplifier=part-evidence/stock/lm358-soic8.json")
  cp_schem_edit("${base}/${design}-input/dual-follower.json" "CPA201DR"
    "LM358DR")
  file(READ "${base}/${design}-input/plan.json" plan)
  string(JSON plan REMOVE "${plan}" sheets)
  if(design STREQUAL "new")
    file(READ "${base}/new-input/dual-follower.json" circuit)
    string(REGEX REPLACE
      "(\"source_component_id\": *\"c_right_r1\"[^}]*\"resistance\": *)10000"
      "\\122000" changed "${circuit}")
    if(changed STREQUAL circuit)
      cp_fail("the circuit has no resistor to change")
    endif()
    file(WRITE "${base}/new-input/dual-follower.json" "${changed}")
    string(JSON count LENGTH "${plan}" components)
    math(EXPR last "${count} - 1")
    foreach(index RANGE ${last})
      string(JSON name GET "${plan}" components ${index} component)
      if(name STREQUAL "c_right_r1")
        string(JSON plan SET "${plan}" components ${index} value "\"22k\"")
      endif()
    endforeach()
  endif()
  file(WRITE "${base}/${design}-input/plan.json" "${plan}")
  copperline("generate ${design}" 0 generate schematic
    "${base}/${design}-input/plan.json" --output "${base}/${design}")
endforeach()
set(from_plan --baseline "${before}" --proposed "${new}")

# H4: only the sheet of the changed channel and the record of the plan change.
file(COPY "${before}/" DESTINATION "${project}")
cp_review_place("${base}" amp project)
cp_review_decide("${base}/amp.review.json" approve part-u1 schematic)
evaluate("H4" 0 ready_for_confirmation ${from_plan} --scope "${right}:R301")
cp_review_effects(found "${out}" 0 decisions)
cp_assert_eq("${found}" "part-u1=unchanged;schematic=obsolete" "H4: review")
cp_json_length("${out}" count changed_files)
cp_assert_eq("${count}" "2" "H4: changed files")
cp_json_assert_eq("${out}" "copperline-schematic.json" "H4" changed_files 0
  file)
cp_json_assert_eq("${out}" "${right}" "H4" changed_files 1 file)
cp_json_length("${out}" count design_changes items)
cp_assert_eq("${count}" "1" "H4: design changes")
cp_json_assert_eq("${out}" "R301" "H4" design_changes items 0 subject)
cp_json_assert_eq("${out}" "0" "H4: findings" findings new)
apply("H4")
others_equal("H4" "${before}" "${right}" copperline-schematic.json)
others_equal("H4: proposal" "${new}")
copperline("H4: intent" 0 generate expectation "${base}/new-input/plan.json"
  --output "${base}/expect.json")
copperline("H4: check" 0 check schematic "${project}" --expect
  "${base}/expect.json")
cp_json_assert_eq("${out}" "pass" "H4: check" verdict)

# The edits of a person in KiCad, as statements of the sheet file. 127 mm is on
# the grid.
function(move_sheet file)
  file(READ "${file}" text)
  string(FIND "${text}" "\t(lib_symbols" start)
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" "\n\t)\n" end)
  math(EXPR end "${start} + ${end}")
  string(SUBSTRING "${text}" 0 ${end} result)
  string(SUBSTRING "${text}" ${end} -1 rest)
  while(rest MATCHES "\\((at|xy) ([0-9]+)([. ])")
    set(from "${CMAKE_MATCH_0}")
    math(EXPR x "${CMAKE_MATCH_2} + 127")
    set(to "(${CMAKE_MATCH_1} ${x}${CMAKE_MATCH_3}")
    string(FIND "${rest}" "${from}" at)
    string(LENGTH "${from}" length)
    string(SUBSTRING "${rest}" 0 ${at} head)
    math(EXPR at "${at} + ${length}")
    string(SUBSTRING "${rest}" ${at} -1 rest)
    string(APPEND result "${head}${to}")
  endwhile()
  file(WRITE "${file}" "${result}${rest}")
endfunction()

# FROM TO pairs edit the symbol that has this reference.
function(edit_part file reference)
  file(READ "${file}" text)
  string(FIND "${text}" "(reference \"${reference}\")" end)
  string(SUBSTRING "${text}" 0 ${end} head)
  string(SUBSTRING "${text}" ${end} -1 tail)
  string(FIND "${head}" "\n\t(symbol\n" start REVERSE)
  string(SUBSTRING "${head}" ${start} -1 part)
  string(SUBSTRING "${head}" 0 ${start} head)
  set(pairs ${ARGN})
  while(pairs)
    list(POP_FRONT pairs from to)
    string(REPLACE "${from}" "${to}" changed "${part}")
    if(changed STREQUAL part)
      cp_fail("${reference} has no text: ${from}")
    endif()
    set(part "${changed}")
  endwhile()
  file(WRITE "${file}" "${head}${part}${tail}")
endfunction()

function(append_statement file statement)
  file(READ "${file}" text)
  string(REGEX REPLACE "\\)[ \r\n]*$" "" text "${text}")
  file(WRITE "${file}" "${text}${statement}\n)\n")
endfunction()

function(work_of_person)
  file(REMOVE_RECURSE "${project}" "${preview}")
  file(COPY "${before}/" DESTINATION "${project}")
  move_sheet("${project}/${left}")
  edit_part("${project}/${left}" R202 "(dnp no)" "(dnp yes)"
    "(property \"Datasheet\" \"\"" "(property \"Datasheet\" \"https://example.com/r\"")
  cp_schem_edit("${project}/${left}" "(reference \"R201\")"
    "(reference \"R77\")")
  append_statement("${project}/${left}"
    "\t(text \"Checked on the bench\" (exclude_from_sim no) (at 25.4 25.4 0) (effects (font (size 1.27 1.27))) (uuid \"11111111-2222-4333-8444-555555555555\"))")
  # KiCad saves each sheet in its own form.
  foreach(sheet IN ITEMS "${left}" "${right}" dual-follower.kicad_sch)
    kicad("save ${sheet}" sch upgrade --force "${project}/${sheet}")
  endforeach()
endfunction()

# H3: the channel moved with its wires, a note, a field, another reference and
# another fitted state. The regeneration changes the other channel.
work_of_person()
file(COPY "${project}/" DESTINATION "${base}/person")
kicad_nets("${project}" dual-follower nets components)
evaluate("H3" 3 needs_reconciliation ${from_plan} --scope "${right}")
cp_json_assert_eq("${out}" "1" "H3" open_decisions)
cp_json_assert_eq("${out}" "fitted" "H3" items 0 class)
cp_json_assert_eq("${out}" "R202" "H3" items 0 reference)
cp_json_assert_eq("${out}" "components.fitted" "H3" items 0 plan_member)
cp_json_assert_off("${out}" "H3" connections changed_by_person)
cp_json_assert_eq("${out}" "correct" "H3" connections result)
set(classes "")
cp_json_length("${out}" count items)
math(EXPR last "${count} - 1")
foreach(index RANGE ${last})
  string(JSON class GET "${out}" items ${index} class)
  list(APPEND classes "${class}")
endforeach()
foreach(class IN ITEMS geometry wiring note field reference fitted value)
  if(NOT class IN_LIST classes)
    cp_fail("H3: no item of the class ${class}: ${classes}")
  endif()
endforeach()
string(JSON item GET "${out}" items 0 id)
evaluate("H3 kept" 0 ready_for_confirmation ${from_plan} --scope "${right}"
  --keep "${item}")
cp_json_assert_eq("${out}" "0" "H3: findings" findings new)
kicad_nets("${preview}/project" dual-follower staged components)
cp_assert_eq("${staged}" "${nets}" "H3: nets of the staged project")
apply("H3")
others_equal("H3" "${base}/person" "${right}" copperline-schematic.json)
file(READ "${project}/${right}" text)
cp_assert_match("${text}" "\"22k\"" "H3: new value")
cp_assert_match("${text}" "generator \"eeschema\"" "H3: form of KiCad")

# The next regeneration is for the moved channel. The value goes to the new
# place, and the decision for the fitted state is still valid.
file(REMOVE_RECURSE "${base}/newer")
file(COPY "${new}/" DESTINATION "${base}/newer")
edit_part("${base}/newer/${left}" R201 "\"10k\"" "\"33k\"")
evaluate("moved channel" 0 ready_for_confirmation --baseline "${new}"
  --proposed "${base}/newer" --scope "${left}" --keep "${item}")
cp_json_assert_eq("${out}" "R77" "moved channel" design_changes items 0
  subject)
file(READ "${base}/person/${left}" expected)
file(WRITE "${base}/expected.txt" "${expected}")
edit_part("${base}/expected.txt" R77 "\"10k\"" "\"33k\"")
cp_assert_file_equal("${base}/expected.txt" "${preview}/project/${left}"
  "moved channel")

# The proposal has a new wire at the earlier place of the channel. It has no
# connection there, so the result is not correct.
set(wire "\t(wire (pts (xy 30.48 15.24) (xy 53.34 15.24)) (stroke (width 0) (type default)) (uuid \"22222222-2222-4333-8444-555555555555\"))")
file(REMOVE_RECURSE "${base}/newer")
file(COPY "${new}/" DESTINATION "${base}/newer")
append_statement("${base}/newer/${left}" "${wire}")
evaluate("wire at the earlier place" 3 blocked --baseline "${new}"
  --proposed "${base}/newer" --scope "${left}" --keep "${item}")
cp_json_assert_eq("${out}" "merge_breaks_connections" "wire" blocked_by)
cp_json_assert_on("${out}" "wire" connections changed_by_proposal)

# The person made the same connection. It needs a decision, and a regeneration
# of the other channel keeps it.
file(REMOVE_RECURSE "${project}")
file(COPY "${before}/" DESTINATION "${project}")
append_statement("${project}/${left}" "${wire}")
evaluate("connection of the person" 3 needs_reconciliation ${from_plan}
  --scope "${right}")
cp_json_assert_on("${out}" "connection" connections changed_by_person)
cp_json_assert_eq("${out}" "correct" "connection" connections result)
cp_json_assert_eq("${out}" "circuit" "connection" changed_connections 0
  plan_member)
string(JSON next GET "${out}" next)
string(REGEX MATCHALL "--keep [0-9a-f]+" keep "${next}")
string(REPLACE " " ";" keep "${keep}")
evaluate("connection kept" 0 ready_for_confirmation ${from_plan}
  --scope "${right}" ${keep})
string(FIND "${out}" "\"needs_decision\":true" at)
cp_assert_eq("${at}" "-1" "connection kept: other decisions")

# The same connection is lost when the proposal moves the channel. The decision
# about a new part on the other sheet is not a decision about this connection.
file(REMOVE_RECURSE "${base}/newer")
file(COPY "${before}/" DESTINATION "${base}/newer")
move_sheet("${base}/newer/${left}")
file(READ "${project}/${right}" text)
string(FIND "${text}" "(reference \"R301\")" end)
string(SUBSTRING "${text}" 0 ${end} head)
string(FIND "${head}" "\n\t(symbol\n" start REVERSE)
string(SUBSTRING "${text}" ${start} -1 part)
string(FIND "${part}" "\n\t)\n" end)
math(EXPR end "${end} + 3")
string(SUBSTRING "${part}" 0 ${end} part)
string(REPLACE "\"R301\"" "\"R900\"" part "${part}")
string(REGEX REPLACE "\\(uuid \"[0-9a-f]+-" "(uuid \"aaaaaaaa-" part "${part}")
string(REGEX REPLACE "\\(at ([0-9])" "(at 1\\1" part "${part}")
append_statement("${project}/${right}" "${part}")
evaluate("lost connection" 3 blocked --baseline "${before}"
  --proposed "${base}/newer" --scope "${left}")
set(keep "")
foreach(list IN ITEMS items changed_connections)
  cp_json_length("${out}" count ${list})
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON item GET "${out}" ${list} ${index} id)
    string(JSON class ERROR_VARIABLE ignored GET "${out}" ${list} ${index}
      needs_decision)
    if(NOT class STREQUAL "OFF")
      list(APPEND keep --keep "${item}")
    endif()
  endforeach()
endforeach()
evaluate("lost connection, all kept" 3 blocked --baseline "${before}"
  --proposed "${base}/newer" --scope "${left}" ${keep})
cp_json_assert_eq("${out}" "0" "lost connection" open_decisions)
cp_json_assert_eq("${out}" "merge_breaks_connections" "lost connection"
  blocked_by)

# The person takes the proposal for the new part itself. Its connections are then
# lost because of this decision, and the report names the pins.
file(REMOVE_RECURSE "${project}" "${preview}")
file(COPY "${before}/" DESTINATION "${project}")
append_statement("${project}/${right}" "${part}")
evaluate("own part" 3 needs_reconciliation ${from_plan} --scope "${right}")
cp_json_assert_eq("${out}" "1" "own part" open_decisions)
cp_json_assert_eq("${out}" "R900" "own part" items 0 reference)
cp_json_assert_eq("${out}" "correct" "own part" connections result)
string(JSON item GET "${out}" items 0 id)
evaluate("own part taken away" 0 ready_for_confirmation ${from_plan}
  --scope "${right}" --take "${item}")
cp_json_assert_eq("${out}" "decided" "own part" connections result)
cp_json_assert_eq("${out}" "R900 1, R900 2" "own part" connections
  first_decided_pins)

# A variant in which the person does not fit a part needs a decision, also after
# KiCad wrote the sheet.
file(REMOVE_RECURSE "${project}" "${preview}")
file(COPY "${before}/" DESTINATION "${project}")
file(READ "${project}/${left}" text)
string(REGEX REPLACE "(\\(reference \"R201\"\\)[ \r\n\t]*\\(unit 1\\))"
  "\\1 (variant (name \"LowCost\") (dnp yes))" changed "${text}")
if(changed STREQUAL text)
  cp_fail("R201 has no instance")
endif()
file(WRITE "${project}/${left}" "${changed}")
kicad("save the variant" sch upgrade --force "${project}/${left}")
evaluate("variant" 3 needs_reconciliation ${from_plan} --scope "${right}")
cp_json_assert_eq("${out}" "1" "variant" open_decisions)
cp_json_assert_eq("${out}" "variant LowCost" "variant" items 0 attribute)

# A direct edit of the fitted state, and its undo.
file(REMOVE_RECURSE "${project}" "${preview}")
file(COPY "${before}/" DESTINATION "${project}")
evaluate("not fitted" 0 ready_for_confirmation --edit-sheet "${left}"
  --edit-ref R201 --fitted no)
cp_json_assert_eq("${out}" "fitted_changed" "not fitted" design_changes items 0
  kind)
string(JSON digest GET "${out}" digest)
copperline("not fitted: apply" 0 eval "${project}" --apply "${digest}")
others_equal("not fitted" "${before}" "${left}")
file(READ "${before}/${left}" text)
file(WRITE "${base}/expected.txt" "${text}")
edit_part("${base}/expected.txt" R201 "(dnp no)" "(dnp yes)")
cp_assert_file_equal("${base}/expected.txt" "${project}/${left}" "not fitted")
evaluate("same state" 0 no_change --edit-sheet "${left}" --edit-ref R201
  --fitted no)
copperline("undo: digest" 0 tx "${project}" --checkpoint 0001)
string(JSON digest GET "${out}" transaction digest)
copperline("undo" 0 tx "${project}" --checkpoint 0001 --recover "${digest}")
others_equal("undo" "${before}")

# The pins of this fixture have no UUID, and its symbols are off the grid. KiCad
# then names a random pin of each symbol. The preview must be equal in each run.
file(REMOVE_RECURSE "${project}" "${preview}")
file(COPY "${FIXTURES}/roundtrip-mini/" DESTINATION "${project}")
file(GLOB_RECURSE sheets "${project}/*.kicad_sch")
foreach(sheet IN LISTS sheets)
  file(READ "${sheet}" text)
  if(text MATCHES "\\(pin \"[^\"]*\"[ \r\n\t]*\\(uuid")
    cp_fail("the fixture has a pin with a UUID: ${sheet}")
  endif()
endforeach()
set(first "")
foreach(run RANGE 1 8)
  evaluate("off grid ${run}" 0 ready_for_confirmation
    --edit-sheet roundtrip-mini.kicad_sch --edit-ref R1 --edit-value 99k)
  string(JSON digest GET "${out}" digest)
  if(first STREQUAL "")
    set(first "${digest}")
  endif()
  cp_assert_eq("${digest}" "${first}" "off grid ${run}: digest")
endforeach()
apply("off grid")

check_installation()
message(STATUS "PASS installed_eval_real_kicad")
