# Ticket #17 without KiCad: values from the project settings, and parts, places and
# connections that one side adds or removes.
cmake_policy(SET CMP0054 NEW)
set(eval_case "eval-parts")
include("${SCRIPTS}/eval_helpers.cmake" NO_POLICY_SCOPE)

# The value of a part is a variable of the project settings, and the person
# changed the variable. No statement of a sheet shows this change.
start()
propose(22k)
merged_value(22k proposed)
file(APPEND "${project}/dual-follower.kicad_pro" "\n")
set(value_from "<comp ref=\"R202\">\n      <value>10k</value>")
set(value_to "<comp ref=\"R202\">\n      <value>33k</value>")
foreach(side IN ITEMS current merged)
  answer_of(${side} "${value_from}" "${value_to}")
endforeach()
evaluate("value from the settings" 3 needs_reconciliation ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "1" "value from the settings" open_decisions)
cp_json_assert_eq("${out}" "value_changed" "settings" other_changes 0 kind)
cp_json_assert_eq("${out}" "R202" "settings" other_changes 0 subject)
cp_json_assert_eq("${out}" "10k" "settings" other_changes 0 baseline)
cp_json_assert_eq("${out}" "33k" "settings" other_changes 0 current)
cp_json_assert_eq("${out}" "components.value" "settings" other_changes 0
  plan_member)
string(JSON item GET "${out}" other_changes 0 id)
string(JSON digest GET "${out}" digest)
no_apply("value from the settings" 3 preview_blocked "${digest}")
evaluate("value from the settings, kept" 0 ready_for_confirmation ${from_plan}
  --scope ${bias} --keep "${item}")
# With other settings in the proposal, the decision about the file is enough.
file(APPEND "${base}/new/dual-follower.kicad_pro" "\n\n")
evaluate("two settings" 3 needs_reconciliation ${from_plan} --scope all)
cp_json_assert_eq("${out}" "1" "two settings" open_decisions)
string(JSON item GET "${out}" items 0 id)
answer_of(merged "${value_to}" "${value_from}")
evaluate("two settings, taken" 0 ready_for_confirmation ${from_plan}
  --scope all --take "${item}")
# The result has an earlier value, and no decision is the reason.
file(COPY_FILE "${base}/before/dual-follower.kicad_pro"
  "${base}/new/dual-follower.kicad_pro")
evaluate("value of the settings lost" 3 blocked ${from_plan} --scope ${bias})
cp_json_assert_eq("${out}" "unexpected_change" "settings" blocked_by)

# The person changed the variable, and the proposal replaces the statement. The
# item of the proposal needs a decision, and the report has the three values. The
# sheet has two places, so two parts have this one item.
start()
propose(22k)
file(APPEND "${project}/dual-follower.kicad_pro" "\n")
merged_value(33k current)
merged_value(22k proposed)
evaluate("replaced variable" 3 needs_reconciliation ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "1" "replaced variable" open_decisions)
foreach(pair IN ITEMS "baseline=10k" "current=33k" "proposed=22k" "result=22k")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 name)
  list(GET pair 1 value)
  cp_json_assert_eq("${out}" "${value}" "replaced variable" other_changes 0
    ${name})
endforeach()
string(JSON item GET "${out}" items 0 id)
cp_json_assert_eq("${out}" "${item}" "replaced variable" other_changes 0 id)
string(JSON next GET "${out}" next)
if(NOT next MATCHES " --keep ${item}$")
  cp_fail("replaced variable: ${next}")
endif()
evaluate("replaced variable, taken" 0 ready_for_confirmation ${from_plan}
  --scope ${bias} --take "${item}")
merged_value(33k)
evaluate("replaced variable, kept" 0 no_change ${from_plan}
  --scope ${bias} --keep "${item}")

# The same with a field that the proposal removes or empties. The report must not
# say that the result has the value of the person.
function(answer_field side value)
  file(READ "${source}/answers/netlist.xml" text)
  if(value STREQUAL "removed")
    set(field "")
    set(property "")
  else()
    set(field "<field name=\"MPN\">${value}</field>")
    set(property "<property name=\"MPN\" value=\"${value}\"/>")
  endif()
  foreach(reference IN ITEMS R201 R301)
    string(FIND "${text}" "<comp ref=\"${reference}\">" at)
    string(SUBSTRING "${text}" 0 ${at} head)
    string(SUBSTRING "${text}" ${at} -1 tail)
    string(FIND "${tail}" "</comp>" at)
    string(SUBSTRING "${tail}" 0 ${at} part)
    string(SUBSTRING "${tail}" ${at} -1 tail)
    string(REPLACE "<field name=\"MPN\">CPT-R0603-10K</field>" "${field}"
      part "${part}")
    string(REPLACE "<property name=\"MPN\" value=\"CPT-R0603-10K\"/>"
      "${property}" part "${part}")
    set(text "${head}${part}${tail}")
  endforeach()
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endfunction()

foreach(change IN ITEMS removed "")
  set(label "field with the change '${change}'")
  start()
  file(READ "${base}/new/${bias}" text)
  string(FIND "${text}" "\n\t\t(property \"MPN\"" at REVERSE)
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  if(change STREQUAL "removed")
    string(FIND "${tail}" "\n\t\t)" at)
    math(EXPR at "${at} + 4")
    string(SUBSTRING "${tail}" ${at} -1 tail)
  else()
    string(REPLACE "\"CPT-R0603-10K\"" "\"\"" tail "${tail}")
  endif()
  cp_write_text("${base}/new/${bias}" "${head}${tail}")
  file(APPEND "${project}/dual-follower.kicad_pro" "\n")
  answer_field(current NEW-10K)
  answer_field(proposed "${change}")
  answer_field(merged "${change}")
  evaluate("${label}" 3 needs_reconciliation ${from_plan} --scope ${bias})
  cp_json_assert_eq("${out}" "1" "${label}" open_decisions)
  cp_json_assert_eq("${out}" "NEW-10K" "${label}" other_changes 0 current)
  foreach(name IN ITEMS proposed result)
    if(change STREQUAL "removed")
      cp_json_assert_type("${out}" NULL "${label}" other_changes 0 ${name})
    else()
      cp_json_assert_type("${out}" STRING "${label}" other_changes 0 ${name})
      cp_json_assert_eq("${out}" "" "${label}" other_changes 0 ${name})
    endif()
  endforeach()
  string(JSON item GET "${out}" items 0 id)
  cp_json_assert_eq("${out}" "${item}" "${label}" other_changes 0 id)
  evaluate("${label}, taken" 0 ready_for_confirmation ${from_plan}
    --scope ${bias} --take "${item}")
  answer_field(merged NEW-10K)
  evaluate("${label}, kept" 0 no_change ${from_plan}
    --scope ${bias} --keep "${item}")
endforeach()

# Both sides use the same new variable in a value, but their settings give it
# different texts. The equal statements do not show this.
foreach(sides IN ITEMS "project;new" "new")
  start()
  foreach(directory IN LISTS sides)
    set_value("${base}/${directory}/${bias}" "\${RVAL}")
  endforeach()
  file(APPEND "${project}/dual-follower.kicad_pro" "\n")
  merged_value(22k proposed)
  if(sides STREQUAL "new")
    # The variable of the person was not in use before the proposal.
    merged_value(33k)
    evaluate("other variable" 3 blocked ${from_plan} --scope ${bias})
    cp_json_assert_eq("${out}" "unexpected_change" "variable" blocked_by)
    string(JSON item GET "${out}" items 0 id)
    evaluate("other variable, taken" 3 blocked ${from_plan} --scope ${bias}
      --take "${item}")
  else()
    merged_value(33k current)
    cp_write_text("${base}/new/copperline-schematic.json" "{}\n")
    evaluate("same variable" 3 needs_reconciliation ${from_plan}
      --scope ${bias})
    cp_json_assert_eq("${out}" "2" "same variable" open_decisions)
    cp_json_assert_eq("${out}" "33k" "same variable" other_changes 0 current)
  endif()
endforeach()

# A new resistor R5 in one revision.
function(add_part directory digit)
  edit_first("${base}/${directory}/dual-follower.kicad_sch"
    "\n\t(symbol\n\t\t(lib_id"
    "\n\t(symbol\n\t\t(lib_id \"Device:R\")\n\t\t(at 1${digit} 20 0)\n\t\t(unit 1)\n\t\t(uuid \"7000000${digit}-0000-4000-8000-000000000000\")\n\t\t(property \"Reference\" \"R5\"\n\t\t\t(at 0 0 0)\n\t\t)\n\t\t(property \"Value\" \"${digit}k\"\n\t\t\t(at 0 0 0)\n\t\t)\n\t\t(instances\n\t\t\t(project \"dual-follower\"\n\t\t\t\t(path \"/9d9cc497-5188-5798-98a3-64cb51260943\"\n\t\t\t\t\t(reference \"R5\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n\t)\n\t(symbol\n\t\t(lib_id")
endfunction()
function(answer_part side digit)
  answer_of(${side} "  <components>\n" "  <components>\n    <comp ref=\"R5\">\n      <value>${digit}k</value>\n      <libsource lib=\"Device\" part=\"R\" description=\"\"/>\n      <sheetpath names=\"/\" tstamps=\"/\"/>\n      <tstamps>7000000${digit}-0000-4000-8000-000000000000</tstamps>\n    </comp>\n")
endfunction()

# Each side adds a part, and both parts have the same reference.
start()
add_part(project 1)
add_part(new 2)
answer_part(current 1)
answer_part(proposed 2)
no_preview("one reference for two new parts" 3 duplicate_reference
  ${from_plan} --scope all)
cp_json_assert_match("${out}" "^The person and the proposal gave .*R5" "R5"
  error message)
cp_json_assert_match("${out}" "Change the reference of this part" "R5" error
  recovery)

# The proposal adds a part with a text that a setting of the person changes. The
# part is not the one that the proposal asks for.
foreach(kind IN ITEMS value field none)
  start()
  file(APPEND "${project}/dual-follower.kicad_pro" "\n")
  add_part(new 2)
  answer_of(current)
  foreach(side IN ITEMS proposed merged)
    answer_part(${side} 2)
    set(text 10k)
    if(side STREQUAL "merged" AND NOT kind STREQUAL "none")
      set(text 33k)
    endif()
    if(kind STREQUAL "value")
      answer_of(${side} "<value>2k</value>" "<value>${text}</value>")
    else()
      answer_of(${side} "<value>2k</value>"
        "<value>2k</value><fields><field name=\"Tol\">${text}</field></fields>")
    endif()
  endforeach()
  if(kind STREQUAL "none")
    evaluate("new part" 0 ready_for_confirmation ${from_plan} --scope all)
  else()
    evaluate("new part with another ${kind}" 3 blocked ${from_plan} --scope all)
    cp_json_assert_eq("${out}" "unexpected_change" "new part" blocked_by)
    string(JSON item GET "${out}" items 0 id)
    evaluate("new part with another ${kind}, taken" 3 blocked ${from_plan}
      --scope all --take "${item}")
  endif()
endforeach()

# The proposal removes a part with a value from the settings, and also a wire
# and another part. The next command keeps the first part and the wire.
start()
file(APPEND "${project}/dual-follower.kicad_pro" "\n")
foreach(directory IN ITEMS before project)
  add_part(${directory} 3)
  file(READ "${base}/${directory}/dual-follower.kicad_sch" text)
  string(REPLACE "\"R5\"" "\"R6\"" text "${text}")
  cp_write_text("${base}/${directory}/dual-follower.kicad_sch" "${text}")
  add_part(${directory} 1)
endforeach()
answer_of(merged)
foreach(side IN ITEMS baseline current)
  answer_part(${side} 3)
  answer_of(${side} "\"R5\"" "\"R6\"")
  answer_part(${side} 1)
endforeach()
answer_of(current "<value>1k</value>" "<value>33k</value>")
answer_of(proposed)
file(READ "${base}/new/dual-follower.kicad_sch" text)
string(FIND "${text}" "\n\t(wire\n" at)
string(SUBSTRING "${text}" 0 ${at} head)
string(SUBSTRING "${text}" ${at} -1 tail)
string(FIND "${tail}" "\n\t)\n" at)
math(EXPR at "${at} + 3")
string(SUBSTRING "${tail}" ${at} -1 tail)
cp_write_text("${base}/new/dual-follower.kicad_sch" "${head}${tail}")
evaluate("removed part" 3 needs_reconciliation ${from_plan} --scope all)
cp_json_assert_eq("${out}" "1" "removed part" open_decisions)
cp_json_assert_type("${out}" NULL "removed part" other_changes 0 result)
string(JSON next GET "${out}" next)
string(REGEX MATCHALL "--keep" keeps "${next}")
list(LENGTH keeps count)
cp_assert_eq("${count}" "2" "removed part: next")
string(REGEX REPLACE "^.* --scope all " "" keeps "${next}")
string(REPLACE " " ";" keeps "${keeps}")
answer_part(merged 1)
answer_of(merged "<value>1k</value>" "<value>33k</value>")
evaluate("removed part, kept" 0 ready_for_confirmation ${from_plan} --scope all
  ${keeps})
cp_json_assert_eq("${out}" "1" "removed part, kept" design_changes count)
cp_json_assert_eq("${out}" "R6" "removed part, kept" design_changes items 0
  subject)

# One side adds a second place of a sheet, and the other side changes a value in
# this sheet. The new part has this value too, but never a third one.
function(cut text_name from to)
  set(text "${${text_name}}")
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("nothing to cut: ${from}")
  endif()
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  string(FIND "${tail}" "${to}" at)
  string(LENGTH "${to}" length)
  math(EXPR at "${at} + ${length}")
  string(SUBSTRING "${tail}" ${at} -1 tail)
  set(${text_name} "${head}${tail}" PARENT_SCOPE)
endfunction()
function(one_place directory side)
  set(name "${base}/${directory}/dual-follower.kicad_sch")
  file(READ "${name}" text)
  cut(text "\t(sheet\n" "\n\t)\n")
  cp_write_text("${name}" "${text}")
  file(READ "${base}/${directory}/${bias}" text)
  foreach(part IN ITEMS R302 R301)
    cut(text "\t\t\t\t(path \"/9d9cc497-5188-5798-98a3-64cb51260943/50f72d94"
      "\n\t\t\t\t)\n")
  endforeach()
  cp_write_text("${base}/${directory}/${bias}" "${text}")
  answer_of(${side})
  set(name "${base}/stub/bin/answers/${side}-netlist.xml")
  file(READ "${name}" text)
  cut(text "    <sheet number=\"3\"" "    </sheet>\n")
  foreach(part IN ITEMS R301 R302)
    cut(text "    <comp ref=\"${part}\">" "    </comp>\n")
  endforeach()
  string(REGEX REPLACE "      <node ref=\"R30[12]\"[^\n]*\n" "" text "${text}")
  cp_write_text("${name}" "${text}")
  file(READ "${source}/answers/rules.json" text)
  cut(text ",\n        {\n            \"path\": \"/RIGHT/\"" "\n        }")
  cp_write_text("${base}/stub/bin/answers/${side}-rules.json" "${text}")
endfunction()
function(answer_value side reference value)
  answer_of(${side} "<comp ref=\"${reference}\">\n      <value>10k</value>"
    "<comp ref=\"${reference}\">\n      <value>${value}</value>")
endfunction()
foreach(place_of IN ITEMS new project)
  set(label "new place of ${place_of}")
  start()
  one_place(before baseline)
  if(place_of STREQUAL "new")
    one_place(project current)
    set_value("${project}/${bias}" 33k)
    answer_value(current R201 33k)
    answer_of(proposed)
    # The proposal adds the parts of the new place to a net that has a finding.
    set(good 3 needs_review)
  else()
    set(good 0 ready_for_confirmation)
    one_place(new proposed)
    propose(33k)
    answer_value(proposed R201 33k)
    answer_of(current)
  endif()
  answer_of(merged)
  answer_value(merged R201 33k)
  file(COPY_FILE "${base}/stub/bin/answers/merged-netlist.xml"
    "${base}/one.xml")
  answer_value(merged R301 47k)
  evaluate("${label}, other value" 3 blocked ${from_plan} --scope all)
  cp_json_assert_eq("${out}" "unexpected_change" "${label}" blocked_by)
  file(COPY_FILE "${base}/one.xml"
    "${base}/stub/bin/answers/merged-netlist.xml")
  answer_value(merged R301 33k)
  evaluate("${label}" 3 needs_reconciliation ${from_plan} --scope all)
  cp_json_assert_eq("${out}" "0" "${label}" design_changes not_requested)
  keep_all(keep)
  evaluate("${label}, kept" ${good} ${from_plan} --scope all ${keep})
  # Two parts with one reference beside a new place. The report must also name
  # a new part of the sheet as a possible cause.
  add_part(project 1)
  add_part(new 2)
  answer_part(current 1)
  answer_part(proposed 2)
  no_preview("${label}, one reference" 3 duplicate_reference ${from_plan}
    --scope all)
  cp_json_assert_match("${out}" "added a place of this sheet.*R5" "${label}"
    error message)
  cp_json_assert_match("${out}" "Make the proposal again" "${label}" error
    recovery)
endforeach()
# A connection that the person changed is not at the new place.
start()
one_place(before baseline)
one_place(project current)
file(APPEND "${project}/dual-follower.kicad_pro" "\n")
answer_of(proposed)
set(ground "      <node ref=\"R202\" pin=\"2\" pintype=\"passive\"/>\n")
set(output "      <node ref=\"U1\" pin=\"1\" pintype=\"output\"/>\n")
foreach(side IN ITEMS current merged)
  answer_of(${side} "${ground}" " " "${output}" "${output}${ground}")
endforeach()
string(REPLACE "R202" "R302" ground "${ground}")
answer_of(merged "${ground}" " " "${output}" "${output}${ground}")
evaluate("new place and moved pin" 3 blocked ${from_plan} --scope all)
cp_json_assert_eq("${out}" "connection_conflict" "new place" blocked_by)
cp_json_assert_match("${out}" "make the proposal again from the current"
  "new place" summary)

# The proposal removes a place with a value from the settings. The next command
# also keeps the references of this place.
start()
one_place(new proposed)
file(APPEND "${project}/dual-follower.kicad_pro" "\n")
answer_of(baseline)
answer_of(current)
answer_value(current R201 33k)
answer_value(current R301 33k)
file(COPY_FILE "${base}/stub/bin/answers/proposed-netlist.xml"
  "${base}/stub/bin/answers/merged-netlist.xml")
file(COPY_FILE "${base}/stub/bin/answers/proposed-rules.json"
  "${base}/stub/bin/answers/merged-rules.json")
answer_value(merged R201 33k)
evaluate("removed place" 3 needs_reconciliation ${from_plan} --scope all)
string(JSON next GET "${out}" next)
string(REGEX REPLACE "^.* --scope all " "" keeps "${next}")
string(REPLACE " " ";" keeps "${keeps}")
file(COPY_FILE "${base}/stub/bin/answers/current-netlist.xml"
  "${base}/stub/bin/answers/merged-netlist.xml")
file(REMOVE "${base}/stub/bin/answers/merged-rules.json")
evaluate("removed place, kept" 0 no_change ${from_plan} --scope all ${keeps})

# Each side changes only connections. The proposal removes the first pins of a
# net, and the net has only a pin that the person put there. It is not clear if
# somebody took the class away, so the person decides.
start()
propose(22k)
merged_value(22k proposed)
answer_of(baseline "${class_from}" "${class_to}")
answer_of(current "${class_from}" "${class_to}")
move_pin(current)
foreach(side IN ITEMS current merged)
  file(READ "${base}/stub/bin/answers/${side}-netlist.xml" text)
  set(node "      <node ref=\"R302\" pin=\"2\" pintype=\"passive\"/>\n")
  string(REPLACE "${node}" "" text "${text}")
  string(REPLACE "      <node ref=\"R201\" pin=\"2\""
    "${node}      <node ref=\"R201\" pin=\"2\"" text "${text}")
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endforeach()
foreach(side IN ITEMS proposed merged)
  file(READ "${base}/stub/bin/answers/${side}-netlist.xml" text)
  set(nodes "      <node ref=\"R201\" pin=\"2\" pintype=\"passive\"/>\n      <node ref=\"R202\" pin=\"1\" pintype=\"passive\"/>\n      <node ref=\"U1\" pin=\"3\" pinfunction=\"+_3\" pintype=\"input\"/>\n")
  string(REPLACE "${nodes}" "" text "${text}")
  string(REGEX REPLACE "    <net [^>]*>\n    </net>\n" "" text "${text}")
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endforeach()
evaluate("class of a net without its first pins" 3 needs_reconciliation
  ${from_plan} --scope ${bias})
class_change(HV missing /BIAS_A accept)
keep_all(keep)
evaluate("class of a net without its first pins, kept" 0
  ready_for_confirmation ${from_plan} --scope ${bias} ${keep} --keep "${accept}")

# The person adds a part to two nets, and the proposal moves a pin from one of
# them to another net. The moved pin does not hold the added one.
start()
propose(22k)
merged_value(22k proposed)
add_part(project 1)
foreach(side IN ITEMS current merged)
  answer_part(${side} 1)
  set(net "name=\"/V5\" class=\"Default\">\n")
  set(ground "name=\"/GND\" class=\"Default\">\n")
  answer_of(${side}
    "${net}" "${net}      <node ref=\"R5\" pin=\"1\" pintype=\"passive\"/>\n"
    "${ground}" "${ground}      <node ref=\"R5\" pin=\"2\" pintype=\"passive\"/>\n")
endforeach()
move_pin(proposed)
evaluate("added part and moved pin lost" 3 blocked ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "connection_conflict" "moved pin" blocked_by)
cp_json_assert_match("${out}" "^[1-9]" "moved pin" connections
  lost_requested_pins)
move_pin(merged)
evaluate("added part and moved pin" 3 needs_reconciliation ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "correct" "added part" connections result)
keep_all(keep)
evaluate("added part and moved pin, kept" 0 ready_for_confirmation
  ${from_plan} --scope ${bias} ${keep})

message(STATUS "PASS installed_eval_parts")
