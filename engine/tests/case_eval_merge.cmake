# Ticket #17 without KiCad: the statements and the net classes that both sides can
# change, and the decisions of the person.
cmake_policy(SET CMP0054 NEW)
set(eval_case "eval-merge")
include("${SCRIPTS}/eval_helpers.cmake" NO_POLICY_SCOPE)

# The fitted state of a part. The statement can be there or not, and only this
# statement of the sheet changes. The sheet has two places.
function(set_fitted file from to)
  file(READ "${file}" text)
  string(FIND "${text}" "\"R301\"" at)
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  string(FIND "${head}" "${from}" at REVERSE)
  string(LENGTH "${from}" length)
  string(SUBSTRING "${head}" 0 ${at} start)
  math(EXPR at "${at} + ${length}")
  string(SUBSTRING "${head}" ${at} -1 head)
  cp_write_text("${file}" "${start}${to}${head}${tail}")
endfunction()
function(answer_fitted side)
  file(READ "${source}/answers/netlist.xml" text)
  string(REGEX REPLACE "(<comp ref=\"R[23]01\">\n      <value>10k</value>)"
    "\\1\n      <property name=\"dnp\"/>" text "${text}")
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endfunction()
set(fit --edit-sheet bias.kicad_sch --edit-ref R301 --fitted)
foreach(statement IN ITEMS "(dnp no)" "(dnp yes)" "")
  start()
  set(target "${project}/bias.kicad_sch")
  if(statement STREQUAL "(dnp yes)")
    set_fitted("${target}" "(dnp no)" "(dnp yes)")
    answer_fitted(current)
    set(state yes)
    set(result "(dnp no)")
  else()
    if(statement STREQUAL "")
      set_fitted("${target}" "\t\t(dnp no)\n" "")
    endif()
    answer_fitted(merged)
    set(state no)
    set(result "(dnp yes)")
  endif()
  evaluate("fitted ${state} '${statement}'" 0 ready_for_confirmation ${fit}
    ${state})
  cp_json_assert_eq("${out}" "fitted" "fitted" items 0 class)
  cp_json_assert_eq("${out}" "2" "fitted" design_changes count)
  cp_json_assert_eq("${out}" "fitted_changed" "fitted" design_changes items 0
    kind)
  file(READ "${target}" text)
  file(READ "${preview}/project/bias.kicad_sch" changed)
  if(statement STREQUAL "")
    string(REPLACE "(dnp yes)" "" rest "${changed}")
    string(REGEX REPLACE "[ \t\n]" "" rest "${rest}")
    string(REGEX REPLACE "[ \t\n]" "" text "${text}")
    cp_assert_eq("${rest}" "${text}" "fitted, new statement: other bytes")
  else()
    set_fitted("${target}" "${statement}" "${result}")
    file(READ "${target}" text)
    cp_assert_eq("${changed}" "${text}" "fitted: the sheet")
  endif()
endforeach()
start()
evaluate("fitted already" 0 no_change ${fit} yes)

# A decision about one object says nothing about another one. A connection of a
# side that the result does not have always blocks.
function(settings_conflict)
  file(APPEND "${project}/dual-follower.kicad_pro" "\n")
  file(APPEND "${base}/new/dual-follower.kicad_pro" "\n\n")
endfunction()
foreach(side IN ITEMS current proposed)
  start()
  propose(22k)
  merged_value(22k proposed)
  answer_of(current)
  move_pin(${side})
  settings_conflict()
  evaluate("lost beside a decision: ${side}" 3 blocked ${from_plan}
    --scope all)
  keep_all(keep)
  evaluate("lost beside a decision: ${side}, keep" 3 blocked ${from_plan}
    --scope all ${keep})
  cp_json_assert_eq("${out}" "merge_breaks_connections" "${side} lost"
    blocked_by)
  cp_json_assert_eq("${out}" "0" "${side} lost: decided" connections
    decided_pins)
  string(JSON lost GET "${out}" connections lost_requested_pins)
  if((side STREQUAL "proposed" AND lost EQUAL 0)
      OR (side STREQUAL "current" AND NOT lost EQUAL 0))
    cp_fail("${side} lost: ${lost} requested pins")
  endif()
  string(JSON missing GET "${out}" design_changes missing)
  cp_assert_eq("${missing}" "${lost}" "${side} lost: missing")
endforeach()

# A requested change that a decision about another object cannot explain.
start()
propose(22k)
merged_value(22k proposed)
file(COPY_FILE "${source}/answers/netlist.xml"
  "${base}/stub/bin/answers/merged-netlist.xml")
settings_conflict()
evaluate("missing beside an open item" 3 blocked ${from_plan} --scope all)
cp_json_assert_eq("${out}" "requested_change_missing" "missing" blocked_by)

# A conflict about a definition that a symbol needs has no decision. It is no
# open item, and it does not explain a wrong pin.
start()
file(READ "${source}/project/${bias}" text)
string(FIND "${text}" "\t\t(symbol \"Device:R\"" at)
string(SUBSTRING "${text}" ${at} -1 rest)
string(FIND "${rest}" "\n\t\t)\n" length)
math(EXPR length "${length} + 5")
string(SUBSTRING "${rest}" 0 ${length} definition)
string(REPLACE "\"Device:R\"" "\"Device:R2\"" definition "${definition}")
string(REPLACE "(offset 0)" "(offset 1)" other "${definition}")
edit_first("${base}/before/${bias}" "\t(lib_symbols\n"
  "\t(lib_symbols\n${definition}")
edit_first("${base}/new/${bias}" "\t(lib_symbols\n" "\t(lib_symbols\n${other}")
edit_first("${base}/new/${bias}" "(lib_id \"Device:R\")" "(lib_id \"Device:R2\")")
foreach(side IN ITEMS proposed merged)
  file(READ "${source}/answers/netlist.xml" text)
  foreach(reference IN ITEMS R202 R302)
    string(FIND "${text}" "<comp ref=\"${reference}\">" at)
    string(SUBSTRING "${text}" 0 ${at} head)
    string(SUBSTRING "${text}" ${at} -1 tail)
    string(FIND "${tail}" "part=\"R\"" at)
    math(EXPR end "${at} + 8")
    string(SUBSTRING "${tail}" 0 ${at} middle)
    string(SUBSTRING "${tail}" ${end} -1 tail)
    set(text "${head}${middle}part=\"R2\"${tail}")
  endforeach()
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endforeach()
evaluate("overruled conflict" 0 ready_for_confirmation ${from_plan}
  --scope all)
string(FIND "${out}" "\"overruled\":true" at)
if(at EQUAL -1)
  cp_fail("overruled conflict: no such item")
endif()
move_pin(merged)
evaluate("wrong pin beside an overruled conflict" 3 blocked ${from_plan}
  --scope all)
cp_json_assert_eq("${out}" "0" "overruled conflict" open_decisions)

# A scope with a reference permits only statements of a sheet.
start()
file(APPEND "${base}/new/dual-follower.kicad_pro" "\n")
no_preview("settings with a reference" 4 outside_scope ${from_plan}
  --scope dual-follower.kicad_pro:R301)
start()
file(COPY_FILE "${base}/new/${bias}" "${base}/new/spare.kicad_sch")
no_preview("new sheet with a reference" 4 outside_scope ${from_plan}
  --scope spare.kicad_sch:R301)
cp_json_assert_eq("${out}" "spare.kicad_sch" "new sheet" outside_scope 0)
foreach(directory IN ITEMS before project)
  file(RENAME "${base}/new/spare.kicad_sch" "${base}/place.txt")
  file(COPY_FILE "${base}/place.txt" "${base}/${directory}/spare.kicad_sch")
  file(COPY_FILE "${base}/place.txt" "${base}/new/spare.kicad_sch")
endforeach()
file(REMOVE "${base}/new/spare.kicad_sch")
no_preview("deleted sheet with a reference" 4 outside_scope ${from_plan}
  --scope spare.kicad_sch:R301)

# The reference of a scope must mean one part. The person changed the
# references of two parts, and the proposal changes both values.
start()
file(READ "${project}/${bias}" text)
foreach(pair IN ITEMS "R201=RX" "R202=R201" "RX=R202")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 from_name)
  list(GET pair 1 to_name)
  string(REPLACE "\"${from_name}\"" "\"${to_name}\"" text "${text}")
endforeach()
cp_write_text("${project}/${bias}" "${text}")
propose(22k)
foreach(reference IN ITEMS R201 R202)
  no_preview("reference with two meanings: ${reference}" 4 outside_scope
    ${from_plan} --scope ${bias}:${reference})
endforeach()
start()
file(READ "${project}/${bias}" text)
string(REPLACE "\"R201\"" "\"R77\"" text "${text}")
cp_write_text("${project}/${bias}" "${text}")
propose(22k)
merged_value(22k proposed)
answer_of(merged "\"R201\"" "\"R77\"")
answer_of(current "\"R201\"" "\"R77\"")
foreach(reference IN ITEMS R201 R77)
  evaluate("reference with one meaning: ${reference}" 0 ready_for_confirmation
    ${from_plan} --scope ${bias}:${reference})
endforeach()

# A person made a variant that does not have the part.
start()
propose(22k)
merged_value(22k proposed)
edit_first("${project}/${bias}"
  "(reference \"R201\")\n\t\t\t\t\t(unit 1)"
  "(reference \"R201\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t\t(variant\n\t\t\t\t\t\t(name \"LowCost\")\n\t\t\t\t\t\t(dnp yes)\n\t\t\t\t\t)")
evaluate("variant" 3 needs_reconciliation ${from_plan} --scope ${bias})
cp_json_assert_eq("${out}" "variant LowCost" "variant" items 0 attribute)
cp_json_assert_on("${out}" "variant" items 0 needs_decision)
cp_json_assert_on("${out}" "variant" items 0 both_sources_preserved)

set(type_from "ref=\"U1\" pin=\"3\" pinfunction=\"+_3\" pintype=\"input\"")
set(type_to "ref=\"U1\" pin=\"3\" pinfunction=\"+_3\" pintype=\"passive\"")
# Each kind of a connection change needs somebody who asked for it.
foreach(kind IN ITEMS class type)
  start()
  propose(22k)
  merged_value(22k proposed)
  answer_of(merged "${${kind}_from}" "${${kind}_to}")
  evaluate("${kind} that nobody asked for" 3 blocked ${from_plan}
    --scope ${bias})
  cp_json_assert_eq("${out}" "unexpected_change" "${kind}" blocked_by)
  string(FIND "${out}" "\"requested\":false" at)
  if(at EQUAL -1)
    cp_fail("${kind}: each difference is a requested one")
  endif()
  answer_of(proposed "${${kind}_from}" "${${kind}_to}")
  evaluate("${kind} of the proposal" 0 ready_for_confirmation ${from_plan}
    --scope ${bias})
  answer_of(merged "${${kind}_to}" "${${kind}_from}")
  evaluate("${kind} of the proposal lost" 3 blocked ${from_plan}
    --scope ${bias})
  cp_json_assert_eq("${out}" "requested_change_missing" "${kind} lost"
    blocked_by)
endforeach()

# The proposal gives a net a class with a directive, or with a field of a label.
# The person can decide against it.
set(flag_start "\t(netclass_flag \"\"\n\t\t(length 2.54)\n\t\t(shape round)\n\t\t(at 50.8 50.8 0)\n\t\t(uuid \"33333333-2222-4333-8444-555555555555\")\n\t\t(property \"Netclass\" \"")
set(flag_end "\"\n\t\t\t(at 50.8 50.8 0)\n\t\t)\n\t)\n")
foreach(kind IN ITEMS directive field)
  start()
  propose(22k)
  merged_value(22k proposed)
  if(kind STREQUAL "field")
    foreach(directory IN ITEMS before project)
      edit_first("${base}/${directory}/${bias}" "\t(symbol\n\t\t(lib_id"
        "${flag_start}LV${flag_end}\t(symbol\n\t\t(lib_id")
    endforeach()
  endif()
  edit_first("${base}/new/${bias}" "\t(symbol\n\t\t(lib_id"
    "${flag_start}HV${flag_end}\t(symbol\n\t\t(lib_id")
  answer_of(proposed "${class_from}" "${class_to}")
  file(COPY_FILE "${base}/stub/bin/answers/merged-netlist.xml"
    "${base}/place.txt")
  answer_of(merged "${class_from}" "${class_to}")
  evaluate("class with a ${kind}" 0 ready_for_confirmation ${from_plan}
    --scope ${bias})
  cp_json_length("${out}" count items)
  set(keep "")
  foreach(index RANGE ${count})
    if(index LESS count)
      string(JSON object GET "${out}" items ${index} object)
      if(object STREQUAL "netclass_flag")
        string(JSON item GET "${out}" items ${index} id)
        list(APPEND keep --keep "${item}")
      endif()
    endif()
  endforeach()
  file(COPY_FILE "${base}/place.txt"
    "${base}/stub/bin/answers/merged-netlist.xml")
  # The sheet does not show the net of a directive, so the report names it.
  evaluate("class with a ${kind}, kept" 3 needs_reconciliation ${from_plan}
    --scope ${bias} ${keep})
  class_change(HV missing /BIAS_A accept)
  evaluate("class with a ${kind}, accepted" 0 ready_for_confirmation
    ${from_plan} --scope ${bias} ${keep} --keep "${accept}")
  file(REMOVE_RECURSE "${preview}")
  no_preview("class with a ${kind}, taken" 2 invalid_decision ${from_plan}
    --scope ${bias} ${keep} --take "${accept}")
  # Without the decision, the same result does not have the request.
  evaluate("class with a ${kind}, lost" 3 blocked ${from_plan} --scope ${bias})
  cp_json_assert_eq("${out}" "requested_change_missing" "${kind}" blocked_by)
endforeach()

# A decision about one directive says nothing about the class of another net.
function(add_directives directory)
  foreach(pair IN ITEMS "HV=3" "LV=4")
    string(REPLACE "=" ";" pair "${pair}")
    list(GET pair 0 name)
    list(GET pair 1 digit)
    string(REPLACE "33333333-" "${digit}3333333-" flag
      "${flag_start}${name}${flag_end}")
    edit_first("${base}/${directory}/${bias}" "\t(symbol\n\t\t(lib_id"
      "${flag}\t(symbol\n\t\t(lib_id")
  endforeach()
endfunction()
set(other_from "name=\"/BIAS_B\" class=\"Default\"")
set(other_to "name=\"/BIAS_B\" class=\"LV\"")
function(find_directive class out_id)
  cp_json_length("${out}" count items)
  foreach(index RANGE ${count})
    if(index LESS count)
      string(JSON item GET "${out}" items ${index})
      if(item MATCHES "Netclass" AND item MATCHES "${class}")
        string(JSON id GET "${item}" id)
        set(${out_id} "${id}" PARENT_SCOPE)
      endif()
    endif()
  endforeach()
endfunction()
start()
propose(22k)
merged_value(22k proposed)
add_directives(new)
answer_of(proposed "${class_from}" "${class_to}" "${other_from}" "${other_to}")
evaluate("two directives lost" 3 blocked ${from_plan} --scope ${bias})
find_directive(HV high)
find_directive(LV low)
foreach(item IN ITEMS ${high} ${low})
  evaluate("two directives, one decision" 3 needs_reconciliation ${from_plan}
    --scope ${bias} --keep "${item}")
  cp_json_assert_eq("${out}" "2" "directives" open_decisions)
  class_change(HV missing /BIAS_A lost_high)
  class_change(LV missing /BIAS_B lost_low)
endforeach()
evaluate("two directives, one class accepted" 3 needs_reconciliation
  ${from_plan} --scope ${bias} --keep "${high}" --keep "${lost_high}")
cp_json_assert_eq("${out}" "1" "directives" open_decisions)
# The result has the class of the other directive.
answer_of(merged "${other_from}" "${other_to}")
evaluate("two directives, two decisions" 0 ready_for_confirmation ${from_plan}
  --scope ${bias} --keep "${high}" --keep "${lost_high}")
# The directives of the person.
start()
propose(22k)
merged_value(22k proposed)
add_directives(project)
answer_of(current "${class_from}" "${class_to}" "${other_from}" "${other_to}")
evaluate("two directives of the person" 3 blocked ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "unexpected_change" "directives" blocked_by)
find_directive(HV high)
keep_all(keep)
evaluate("two directives of the person, one taken" 3 needs_reconciliation
  ${from_plan} --scope ${bias} --take "${high}" ${keep})
cp_json_assert_eq("${out}" "2" "directives" open_decisions)
class_change(HV missing /BIAS_A lost_high)
class_change(LV missing /BIAS_B lost_low)

# A directive is on another net in the result. The decision about the settings
# says nothing about this.
start()
propose(22k)
merged_value(22k proposed)
foreach(side IN ITEMS baseline current proposed)
  answer_of(${side} "${class_from}" "${class_to}")
endforeach()
answer_of(merged "name=\"/BIAS_B\" class=\"Default\""
  "name=\"/BIAS_B\" class=\"HV\"")
settings_conflict()
evaluate("directive beside the settings" 3 needs_reconciliation ${from_plan}
  --scope all)
cp_json_assert_eq("${out}" "0" "directive beside the settings"
  design_changes not_requested)
string(JSON item GET "${out}" items 0 id)
foreach(option IN ITEMS --keep --take)
  evaluate("directive beside the settings ${option}" 3 needs_reconciliation
    ${from_plan} --scope all ${option} "${item}")
  class_change(HV missing /BIAS_A lost)
  class_change(HV extra /BIAS_B added)
endforeach()
string(FIND "${out}" "\"requested\":false" at)
if(at EQUAL -1)
  cp_fail("directive beside the settings: each change is a requested one")
endif()

message(STATUS "PASS installed_eval_merge")
