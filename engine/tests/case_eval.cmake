# Ticket #17 without KiCad: a preview of a change, and its apply. The stub gives
# recorded answers of KiCad for each revision of the project.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/eval")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/review_helpers.cmake" NO_POLICY_SCOPE)
set(project "${base}/project")
set(preview "${base}/project.copperline-preview")

function(start)
  file(REMOVE_RECURSE "${preview}" "${base}/project.copperline"
    "${base}/before" "${base}/new" "${base}/place")
  fresh()
  file(COPY "${source}/project/" DESTINATION "${base}/before")
  file(COPY "${source}/project/" DESTINATION "${base}/new")
endfunction()

# A preview command. It must not change the project.
function(evaluate label status state)
  cp_snapshot("${project}" before)
  copperline("${label}" "${status}" eval "${project}" ${ARGN})
  cp_snapshot("${project}" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  cp_json_assert_eq("${out}" "copperline.eval.v1" "${label}: schema" schema)
  cp_json_assert_eq("${out}" "${state}" "${label}: state" state)
  cp_json_assert_eq("${out}" "draft" "${label}: authority" authority)
  cp_json_assert_off("${out}" "${label}: approvals" approvals_carried_over)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A refused preview changes nothing and leaves no directory.
function(no_preview label status reason)
  evaluate("${label}" "${status}" incomplete ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_assert_absent("${preview}" "${label}: preview")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A refused apply changes nothing in the project.
function(no_apply label status reason)
  evaluate("${label}" "${status}" incomplete --apply ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_assert_absent("${base}/project.copperline/pending" "${label}: transaction")
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(apply label)
  string(JSON digest GET "${out}" digest)
  copperline("${label}" 0 eval "${project}" --apply "${digest}")
  cp_json_assert_eq("${out}" "applied" "${label}: state" state)
  cp_json_assert_eq("${out}" "0001" "${label}: checkpoint" checkpoint)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The answer for the merged project: another value of the edited resistor.
function(merged_value value)
  file(READ "${source}/answers/netlist.xml" text)
  string(REGEX REPLACE "(<comp ref=\"R[23]01\">\n      <value>)10k"
    "\\1${value}" text "${text}")
  foreach(side IN ITEMS merged ${ARGN})
    cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
  endforeach()
endfunction()

# FROM TO pairs edit the first match in one sheet of a revision.
function(edit_first file from to)
  file(READ "${file}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("${file} has no text: ${from}")
  endif()
  string(LENGTH "${from}" length)
  string(SUBSTRING "${text}" 0 ${at} head)
  math(EXPR at "${at} + ${length}")
  string(SUBSTRING "${text}" ${at} -1 tail)
  cp_write_text("${file}" "${head}${to}${tail}")
endfunction()

set(edit --edit-sheet bias.kicad_sch --edit-ref R301 --edit-value 22k)
set(from "(property \"Value\" \"10k\"")
# R301 is the last symbol of the sheet.
function(set_value file value)
  file(READ "${file}" text)
  string(FIND "${text}" "${from}" at REVERSE)
  string(LENGTH "${from}" length)
  string(SUBSTRING "${text}" 0 ${at} head)
  math(EXPR at "${at} + ${length}")
  string(SUBSTRING "${text}" ${at} -1 tail)
  cp_write_text("${file}" "${head}(property \"Value\" \"${value}\"${tail}")
endfunction()

# Options that do not fit together.
start()
set(digest "0123456789012345678901234567890123456789012345678901234567890123")
foreach(options IN ITEMS
    "none|"
    "reference|--edit-sheet;bias.kicad_sch;--edit-value;22k"
    "two edits|${edit};--fitted;no"
    "fitted|--edit-sheet;bias.kicad_sch;--edit-ref;R301;--fitted;maybe"
    "edit with scope|${edit};--scope;all"
    "edit with proposal|${edit};--baseline;${base}/before"
    "no scope|--baseline;${base}/before;--proposed;${base}/new"
    "no baseline|--proposed;${base}/new;--scope;all"
    "scope outside|--baseline;${base}/before;--proposed;${base}/new;--scope;../bias.kicad_sch"
    "decision|--baseline;${base}/before;--proposed;${base}/new;--scope;all;--keep;x"
    "two decisions|--baseline;${base}/before;--proposed;${base}/new;--scope;all;--keep;0123456789abcdef;--take;0123456789abcdef"
    "digest|--apply;0123"
    "apply with edit|--apply;${digest};--edit-value;22k"
    "no value|--apply"
    "unknown|--force;yes")
  string(FIND "${options}" "|" at)
  string(SUBSTRING "${options}" 0 ${at} label)
  math(EXPR at "${at} + 1")
  string(SUBSTRING "${options}" ${at} -1 options)
  no_preview("usage ${label}" 2 usage ${options})
endforeach()
copperline("help" 0 eval --help)
cp_assert_match("${out}" "^Usage: copperline eval" "help")

# The directory for temporary files is in one of the projects.
file(COPY "${source}/project/" DESTINATION "${base}/before")
file(COPY "${source}/project/" DESTINATION "${base}/new")
foreach(directory IN ITEMS project before new)
  refused_temporary("temporary files in ${directory}" "${base}/${directory}"
    eval "${project}" --baseline "${base}/before" --proposed "${base}/new"
    --scope all)
endforeach()
refused_temporary("temporary files at an apply" "${project}" eval "${project}"
  --apply "${digest}")

# The value of one part. Only its sheet changes.
start()
merged_value(22k)
evaluate("edit" 0 ready_for_confirmation ${edit})
cp_json_assert_on("${out}" "edit: ok" ok)
cp_json_length("${out}" count items)
cp_assert_eq("${count}" "1" "edit: items")
cp_json_assert_eq("${out}" "value" "edit" items 0 class)
cp_json_assert_eq("${out}" "\"10k\"" "edit" items 0 current)
cp_json_assert_eq("${out}" "\"22k\"" "edit" items 0 proposed)
cp_json_length("${out}" count changed_files)
cp_assert_eq("${count}" "1" "edit: changed files")
cp_json_assert_eq("${out}" "bias.kicad_sch" "edit" changed_files 0 file)
cp_json_assert_eq("${out}" "2" "edit" unchanged_files)
cp_json_assert_eq("${out}" "2" "edit: findings" findings unchanged)
cp_json_assert_eq("${out}" "0" "edit" design_changes not_requested)
cp_json_assert_eq("${out}" "2" "edit: two instances" design_changes count)
cp_json_length("${out}" count affected_approvals)
cp_assert_eq("${count}" "0" "edit: no review")
string(JSON first GET "${out}" digest)
cp_command_path(argument "${project}")
cp_json_assert_eq("${out}" "copperline eval ${argument} --apply ${first}"
  "edit: next" next)
file(COPY "${source}/project/" DESTINATION "${base}/place")
set_value("${base}/place/bias.kicad_sch" 22k)
cp_schem_same_files("${base}/place" "${preview}/project" "edit: staged")
file(READ "${preview}/report.json" report)
cp_json_assert_eq("${report}" "ready_for_confirmation" "edit: report" state)
string(FIND "${report}" "${base}" at)
cp_assert_eq("${at}" "-1" "edit: path in the stored report")

# The same request gives the same digest, and replaces the earlier preview.
evaluate("edit again" 0 ready_for_confirmation ${edit})
cp_json_assert_eq("${out}" "${first}" "edit again" digest)
merged_value(33k)
evaluate("other edit" 0 ready_for_confirmation --edit-sheet bias.kicad_sch
  --edit-ref R201 --edit-value 33k)
string(JSON second GET "${out}" digest)
if(first STREQUAL second)
  cp_fail("other edit: the same digest")
endif()
no_apply("old digest" 4 digest_mismatch "${first}")

# A change of anything that the digest covers stops the apply.
file(TOUCH "${project}/~dual-follower.kicad_sch.lck")
no_apply("open project" 2 project_open "${second}")
cp_json_assert_eq("${out}" "~dual-follower.kicad_sch.lck" "open project"
  open_file)
file(REMOVE "${project}/~dual-follower.kicad_sch.lck")
file(APPEND "${project}/dual-follower.kicad_pro" "\n")
no_apply("stale" 4 stale_preview "${second}")
file(COPY "${source}/project/" DESTINATION "${project}")
cp_write_text("${project}/note.txt" "new\n")
no_apply("stale with a new file" 4 stale_preview "${second}")
file(REMOVE "${project}/note.txt")
file(APPEND "${preview}/project/bias.kicad_sch" "\n")
no_apply("changed preview" 4 preview_changed "${second}")
no_apply("missing preview" 2 missing_preview "${second}" --preview "${base}/none")
evaluate("no replacement of a changed preview" 2 incomplete ${edit})
cp_json_assert_eq("${out}" "preview_in_use" "changed preview" error reason)
file(REMOVE_RECURSE "${preview}")
evaluate("edit before a report change" 0 ready_for_confirmation
  --edit-sheet bias.kicad_sch --edit-ref R201 --edit-value 33k)
cp_json_assert_eq("${out}" "${second}" "same digest at each time" digest)
file(APPEND "${preview}/report.json" "\n")
no_apply("changed report" 4 preview_changed "${second}")
file(REMOVE_RECURSE "${preview}")
evaluate("edit before a tool change" 0 ready_for_confirmation
  --edit-sheet bias.kicad_sch --edit-ref R201 --edit-value 33k)
set(library "${base}/stub/share/kicad/template/sym-lib-table")
cp_hold_file("${library}")
file(APPEND "${library}" "\n")
no_apply("changed libraries" 4 toolchain_changed "${second}")
cp_return_file("${library}")

# The apply, and what comes after it.
copperline("apply" 0 eval "${project}" --apply "${second}")
cp_json_assert_eq("${out}" "applied" "apply" state)
cp_json_assert_eq("${out}" "0001" "apply" checkpoint)
# A short Windows path has "~", and the command then has the path in quotes.
string(JSON undo GET "${out}" undo)
string(REPLACE "\"${project}\"" "${project}" undo "${undo}")
cp_assert_eq("${undo}" "copperline tx ${project} --checkpoint 0001"
  "apply: undo")
cp_schem_same_files("${project}" "${preview}/project" "apply")
no_apply("apply again" 4 already_applied "${second}")

# A part that KiCad does not read as changed is not a good preview.
start()
evaluate("change that KiCad does not read" 3 blocked ${edit})
cp_json_assert_eq("${out}" "requested_change_missing" "not read" blocked_by)
string(JSON digest GET "${out}" digest)
no_apply("blocked" 3 preview_blocked "${digest}")
merged_value(22k)
evaluate("nothing to change" 0 no_change --edit-sheet bias.kicad_sch
  --edit-ref R301 --edit-value 10k)
cp_json_assert_type("${out}" NULL "nothing to change" next)
cp_assert_absent("${preview}" "nothing to change: preview")

# Targets that are not good.
no_preview("unknown reference" 2 invalid_target --edit-sheet bias.kicad_sch
  --edit-ref R9 --edit-value 22k)
no_preview("sheet outside" 2 invalid_target --edit-sheet ../bias.kicad_sch
  --edit-ref R301 --edit-value 22k)

# A regeneration: baseline, current project and proposal.
set(from_plan --baseline "${base}/before" --proposed "${base}/new")
set(bias "bias.kicad_sch")
function(propose value)
  set_value("${base}/new/${bias}" "${value}")
endfunction()

start()
propose(22k)
merged_value(22k proposed)
evaluate("proposal" 0 ready_for_confirmation ${from_plan} --scope ${bias})
cp_json_length("${out}" count items)
cp_assert_eq("${count}" "1" "proposal: items")
cp_json_assert_eq("${out}" "proposed" "proposal" items 0 result)
cp_schem_same_files("${base}/new" "${preview}/project" "proposal: staged")
string(JSON whole GET "${out}" digest)
# A sheet can be on two places, so its part has two references.
foreach(reference IN ITEMS R201 R301)
  evaluate("scope ${reference}" 0 ready_for_confirmation ${from_plan}
    --scope ${bias}:${reference})
  string(JSON digest GET "${out}" digest)
  if(digest STREQUAL whole)
    cp_fail("scope ${reference}: the digest does not have the scope")
  endif()
endforeach()
file(REMOVE_RECURSE "${preview}")
no_preview("scope of another part" 4 outside_scope ${from_plan}
  --scope ${bias}:R302)
cp_json_assert_match("${out}" "^bias.kicad_sch:R[23]01$" "another part"
  outside_scope 0)
no_preview("scope of another sheet" 4 outside_scope ${from_plan}
  --scope dual-follower.kicad_sch)
cp_json_assert_eq("${out}" "${bias}" "another sheet" outside_scope 0)
# The records of the generator follow from the plan and need no scope.
cp_write_text("${base}/new/copperline-schematic.json" "{}\n")
cp_write_text("${base}/new/extra.txt" "new\n")
no_preview("new file outside" 4 outside_scope ${from_plan} --scope ${bias})
cp_json_assert_eq("${out}" "extra.txt" "new file" outside_scope 0)
file(REMOVE "${base}/new/extra.txt")
evaluate("record" 0 ready_for_confirmation ${from_plan} --scope ${bias})
cp_json_length("${out}" count changed_files)
cp_assert_eq("${count}" "2" "record: changed files")
apply("record")
cp_schem_same_files("${base}/new" "${project}" "record: applied")

# Both changed the same value. Each decision is for exactly these values.
start()
propose(22k)
set_value("${project}/${bias}" 47k)
merged_value(22k proposed)
merged_value(47k current)
evaluate("conflict" 3 needs_reconciliation ${from_plan} --scope all)
cp_json_assert_eq("${out}" "conflict" "conflict" items 0 source)
cp_json_assert_eq("${out}" "\"10k\"" "conflict" items 0 baseline)
cp_json_assert_eq("${out}" "\"47k\"" "conflict" items 0 current)
cp_json_assert_eq("${out}" "\"22k\"" "conflict" items 0 proposed)
cp_json_assert_eq("${out}" "components.value" "conflict" items 0 plan_member)
string(JSON item GET "${out}" items 0 id)
string(JSON digest GET "${out}" digest)
cp_json_assert_match("${out}" " --keep ${item}$" "conflict: next" next)
no_apply("conflict" 3 preview_blocked "${digest}")
evaluate("keep" 0 no_change ${from_plan} --scope all --keep "${item}")
cp_json_assert_eq("${out}" "keep" "keep" items 0 decision)
merged_value(22k)
evaluate("take" 0 ready_for_confirmation ${from_plan} --scope all
  --take "${item}")
cp_json_assert_eq("${out}" "proposed" "take" items 0 result)
cp_schem_same_files("${base}/new" "${preview}/project" "take: staged")
file(REMOVE_RECURSE "${preview}")
propose(22k)
file(READ "${base}/new/${bias}" text)
string(REPLACE "22k" "24k" text "${text}")
cp_write_text("${base}/new/${bias}" "${text}")
no_preview("decision for other values" 2 unknown_decision ${from_plan}
  --scope all --take "${item}")

# The person changed another part. The change stays, and it needs a decision,
# because the plan has the earlier value.
start()
edit_first("${base}/new/${bias}" "${from}" "(property \"Value\" \"11k\"")
set_value("${project}/${bias}" 47k)
merged_value(47k current)
foreach(side IN ITEMS proposed merged)
  if(NOT side STREQUAL "merged")
    file(COPY_FILE "${source}/answers/netlist.xml"
      "${base}/stub/bin/answers/${side}-netlist.xml")
  endif()
  file(READ "${base}/stub/bin/answers/${side}-netlist.xml" text)
  string(REGEX REPLACE "(<comp ref=\"R[23]02\">\n      <value>)10k" "\\111k"
    text "${text}")
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endforeach()
evaluate("change of the person" 3 needs_reconciliation ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "needs_decision" "person" items 0 result)
cp_json_assert_eq("${out}" "current" "person" items 0 source)
cp_json_assert_eq("${out}" "components.value" "person" items 0 plan_member)
cp_json_assert_off("${out}" "person" items 0 both_sources_preserved)
string(JSON item GET "${out}" items 0 id)
evaluate("change of the person kept" 0 ready_for_confirmation ${from_plan}
  --scope ${bias} --keep "${item}")
file(READ "${preview}/project/${bias}" text)
foreach(value IN ITEMS 11k 47k)
  string(FIND "${text}" "\"${value}\"" at)
  if(at EQUAL -1)
    cp_fail("kept change: no ${value}")
  endif()
endforeach()
apply("kept change")

# The plan has no member for this change.
start()
propose(22k)
merged_value(22k proposed)
edit_first("${project}/${bias}" "(in_bom yes)" "(in_bom no)")
foreach(side IN ITEMS current merged)
  file(READ "${base}/stub/bin/answers/netlist.xml" text)
  if(side STREQUAL "merged")
    file(READ "${base}/stub/bin/answers/merged-netlist.xml" text)
  endif()
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endforeach()
evaluate("change without a plan member" 3 needs_reconciliation ${from_plan}
  --scope ${bias})
cp_json_assert_type("${out}" NULL "no member" items 0 plan_member)
cp_json_assert_on("${out}" "no member" items 0 both_sources_preserved)

# A file that is not a sheet has no parts. The person decides about all of it.
start()
foreach(pair IN ITEMS "before=1" "project=2" "new=3")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 directory)
  list(GET pair 1 number)
  cp_write_text("${base}/${directory}/notes.txt" "${number}\n")
endforeach()
evaluate("file conflict" 3 needs_reconciliation ${from_plan} --scope notes.txt)
cp_json_assert_eq("${out}" "file" "file conflict" items 0 object)
string(JSON item GET "${out}" items 0 id)
evaluate("file kept" 0 no_change ${from_plan} --scope notes.txt
  --keep "${item}")
evaluate("file taken" 0 ready_for_confirmation ${from_plan} --scope notes.txt
  --take "${item}")
cp_assert_file_equal("${base}/new/notes.txt" "${preview}/project/notes.txt"
  "file taken")
file(REMOVE "${base}/new/notes.txt")
cp_write_text("${project}/notes.txt" "1\n")
evaluate("file removed" 0 ready_for_confirmation ${from_plan}
  --scope notes.txt)
cp_json_assert_eq("${out}" "delete" "file removed" changed_files 0 action)
apply("file removed")
cp_assert_absent("${project}/notes.txt" "file removed")

# The result has the line ends of the person.
start()
propose(22k)
merged_value(22k proposed)
file(READ "${project}/${bias}" text)
string(REPLACE "\n" "\r\n" text "${text}")
cp_write_text("${project}/${bias}" "${text}")
evaluate("CRLF" 0 ready_for_confirmation ${from_plan} --scope ${bias})
file(READ "${base}/new/${bias}" text)
string(REPLACE "\n" "\r\n" text "${text}")
cp_write_text("${base}/place.txt" "${text}")
cp_assert_file_equal("${base}/place.txt" "${preview}/project/${bias}" "CRLF")

# Revisions that do not belong together.
start()
propose(22k)
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/new/copperline-toolchain.json")
no_preview("other toolchain" 4 toolchain_differs ${from_plan} --scope all)
file(REMOVE "${base}/new/copperline-toolchain.json")
file(RENAME "${base}/new/dual-follower.kicad_pro" "${base}/new/other.kicad_pro")
file(RENAME "${base}/new/dual-follower.kicad_sch" "${base}/new/other.kicad_sch")
no_preview("other project" 2 other_project ${from_plan} --scope all)

# The part lost a connection in the merged project.
start()
propose(22k)
merged_value(22k proposed)
function(move_pin side)
  file(READ "${base}/stub/bin/answers/${side}-netlist.xml" text)
  set(node "      <node ref=\"R302\" pin=\"2\" pintype=\"passive\"/>\n")
  set(place "      <node ref=\"U1\" pin=\"6\"")
  string(REPLACE "${node}" "" text "${text}")
  string(REPLACE "${place}" "${node}${place}" text "${text}")
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endfunction()
move_pin(merged)
evaluate("lost connection" 3 blocked ${from_plan} --scope ${bias})
cp_json_assert_eq("${out}" "merge_breaks_connections" "lost connection"
  blocked_by)
cp_json_assert_eq("${out}" "merge_breaks_connections" "lost connection"
  connections result)
cp_json_assert_match("${out}" "R302 2" "lost connection" connections
  first_wrong_pins)
string(JSON digest GET "${out}" digest)
no_apply("lost connection" 3 preview_blocked "${digest}")

# The person made this connection. It needs the decision to keep it.
file(COPY_FILE "${source}/answers/netlist.xml"
  "${base}/stub/bin/answers/current-netlist.xml")
move_pin(current)
evaluate("connection of the person" 3 needs_reconciliation ${from_plan}
  --scope ${bias})
cp_json_assert_eq("${out}" "correct" "connection" connections result)
cp_json_assert_on("${out}" "connection" connections changed_by_person)
cp_json_assert_eq("${out}" "circuit" "connection" changed_connections 0
  plan_member)
string(JSON next GET "${out}" next)
string(REGEX MATCHALL "--keep [0-9a-f]+" keep "${next}")
string(REPLACE " " ";" keep "${keep}")
list(GET keep 1 item)
file(REMOVE_RECURSE "${preview}")
no_preview("connection taken" 2 invalid_decision ${from_plan} --scope ${bias}
  --take "${item}")
evaluate("connection kept" 0 ready_for_confirmation ${from_plan}
  --scope ${bias} ${keep})

# A new finding does not stop the apply, but the report has it.
start()
merged_value(22k)
file(READ "${source}/answers/rules.json" text)
string(REPLACE "b9c64bd3-bfac-5e24-9364-f90a4ef6929c"
  "ca63dc78-2599-52f5-92ba-17804ace6eb3" text "${text}")
string(REPLACE "\"y\": 50.8" "\"y\": 66.04" text "${text}")
cp_write_text("${base}/stub/bin/answers/merged-rules.json" "${text}")
evaluate("new finding" 3 needs_review ${edit})
cp_json_assert_eq("${out}" "1" "new finding" findings new)
cp_json_assert_eq("${out}" "1" "new finding: fixed" findings fixed)
apply("new finding")

# Another setting of the rules check can hide a finding. The answers of KiCad are
# the same.
foreach(setting IN ITEMS
    "\"erc\": {\"rule_severities\": {\"pin_not_driven\": \"ignore\"}}"
    "\"schematic\": {\"connection_grid_size\": 25.0}")
  start()
  file(READ "${base}/new/dual-follower.kicad_pro" text)
  string(REPLACE "  \"schematic\": {},\n" "  ${setting},\n" text "${text}")
  cp_write_text("${base}/new/dual-follower.kicad_pro" "${text}")
  evaluate("setting of the rules" 3 needs_review ${from_plan} --scope all)
  cp_json_assert_eq("${out}" "0" "setting of the rules" findings new)
  cp_json_assert_eq("${out}" "rule_setting_changed" "setting of the rules"
    findings items 0 kind)
  cp_json_assert_eq("${out}" "0" "setting of the rules" design_changes count)
endforeach()

# KiCad fails.
start()
file(TOUCH "${base}/stub/bin/stub-erc-fail")
no_preview("rules check fails" 5 kicad_exit ${edit})

# Places for the preview.
start()
merged_value(22k)
file(MAKE_DIRECTORY "${preview}")
cp_write_text("${preview}/mine.txt" "mine\n")
evaluate("foreign directory" 2 incomplete ${edit})
cp_json_assert_eq("${out}" "preview_exists" "foreign" error reason)
file(READ "${preview}/mine.txt" text)
cp_assert_eq("${text}" "mine\n" "foreign directory")
file(REMOVE_RECURSE "${preview}")
foreach(place IN ITEMS "${project}/preview" "${base}/new/../project/preview"
    "${base}/stub/share/kicad/preview" "${base}/no-directory/preview")
  no_preview("place ${place}" 2 invalid_preview ${edit} --preview "${place}")
  cp_assert_absent("${place}" "place ${place}")
endforeach()
no_preview("existing place" 2 preview_exists ${edit} --preview "${base}/new")
evaluate("named place" 0 ready_for_confirmation ${edit}
  --preview "${base}/place")
string(JSON digest GET "${out}" digest)
cp_command_path(argument "${base}/place")
cp_json_assert_match("${out}" " --preview ${argument}$" "named place" next)
evaluate("named place again" 2 incomplete ${edit} --preview "${base}/place")
cp_json_assert_eq("${out}" "preview_exists" "named place" error reason)
no_apply("default place" 2 missing_preview "${digest}")
copperline("named place" 0 eval "${project}" --apply "${digest}"
  --preview "${base}/place")

# An answer of KiCad for one side. FROM TO pairs change each match in it.
function(answer_of side)
  set(name "${base}/stub/bin/answers/${side}-netlist.xml")
  if(NOT EXISTS "${name}")
    set(name "${source}/answers/netlist.xml")
  endif()
  file(READ "${name}" text)
  set(pairs ${ARGN})
  while(pairs)
    list(POP_FRONT pairs from to)
    string(REPLACE "${from}" "${to}" changed "${text}")
    if(changed STREQUAL text)
      cp_fail("the answer for ${side} has no text: ${from}")
    endif()
    set(text "${changed}")
  endwhile()
  cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
endfunction()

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

# --keep for each open item and each other change of the report.
function(keep_all out_options)
  set(options "")
  foreach(list IN ITEMS items changed_connections other_changes)
    cp_json_length("${out}" count ${list})
    foreach(index RANGE ${count})
      if(index EQUAL count)
        break()
      endif()
      set(open ON)
      if(list STREQUAL "items")
        string(JSON open GET "${out}" items ${index} needs_decision)
      endif()
      if(open)
        string(JSON id GET "${out}" ${list} ${index} id)
        list(APPEND options --keep "${id}")
      endif()
    endforeach()
  endforeach()
  set(${out_options} "${options}" PARENT_SCOPE)
endfunction()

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

# Each kind of a connection change needs somebody who asked for it.
set(class_from "name=\"/BIAS_A\" class=\"Default\"")
set(class_to "name=\"/BIAS_A\" class=\"HV\"")
set(type_from "ref=\"U1\" pin=\"3\" pinfunction=\"+_3\" pintype=\"input\"")
set(type_to "ref=\"U1\" pin=\"3\" pinfunction=\"+_3\" pintype=\"passive\"")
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
function(class_change class result net out_id)
  set(found "")
  cp_json_length("${out}" count net_class_changes)
  foreach(index RANGE ${count})
    if(index LESS count)
      string(JSON item GET "${out}" net_class_changes ${index})
      string(JSON name GET "${item}" class)
      string(JSON state GET "${item}" result)
      string(JSON first GET "${item}" nets 0)
      if("${name} ${state} ${first}" STREQUAL "${class} ${result} ${net}")
        string(JSON found GET "${item}" id)
      endif()
    endif()
  endforeach()
  if(found STREQUAL "")
    cp_fail("No change: ${class} ${result} ${net}\n${out}")
  endif()
  set(${out_id} "${found}" PARENT_SCOPE)
endfunction()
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
  else()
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
  evaluate("${label}, kept" 0 ready_for_confirmation ${from_plan} --scope all
    ${keep})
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

# The sheets and answers without the unit with the first UUID.
function(without_unit directories answers)
  file(READ "${source}/project/dual-follower.kicad_sch" text)
  string(FIND "${text}" "49480d81-0193-58a2-9e05-8fd2ffe45412" at)
  string(SUBSTRING "${text}" 0 ${at} head)
  string(FIND "${head}" "\n\t(symbol\n" at REVERSE)
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  string(FIND "${tail}" "\n\t)\n" at)
  math(EXPR at "${at} + 3")
  string(SUBSTRING "${tail}" ${at} -1 tail)
  foreach(directory IN LISTS directories)
    cp_write_text("${base}/${directory}/dual-follower.kicad_sch"
      "${head}${tail}")
  endforeach()
  foreach(answer IN LISTS answers)
    answer_of(${answer} " 49480d81-0193-58a2-9e05-8fd2ffe45412" " "
      "      <node ref=\"U1\" pin=\"4\" pinfunction=\"V-_4\" pintype=\"power_in\"/>\n" " "
      "      <node ref=\"U1\" pin=\"8\" pinfunction=\"V+_8\" pintype=\"power_in\"/>\n" " ")
  endforeach()
endfunction()

# One side adds a unit to a part, and its UUID is the first one. A connection of
# the other side to this part must not be lost.
function(join_output side)
  set(nodes "      <node ref=\"U1\" pin=\"1\" pintype=\"output\"/>\n      <node ref=\"U1\" pin=\"2\" pinfunction=\"-_2\" pintype=\"input\"/>\n")
  set(net "name=\"/V5\" class=\"Default\">\n")
  answer_of(${side}
    "    <net code=\"4\" name=\"/OUT_A\" class=\"Default\">\n${nodes}    </net>\n"
    " " "${net}" "${net}${nodes}")
endfunction()
foreach(side IN ITEMS current proposed)
  start()
  if(side STREQUAL "current")
    set(small before project)
    set(small_answers baseline current)
    # The input of the added unit is one more pin on a net that has a finding.
    set(good 3 needs_review)
  else()
    set(small before new)
    set(small_answers baseline proposed)
    # The sheet of the proposal is the baseline, so only the answers differ.
    set(good 0 no_change)
  endif()
  without_unit("${small}" "${small_answers}")
  join_output(${side})
  evaluate("added unit, lost connection: ${side}" 3 blocked ${from_plan}
    --scope all)
  keep_all(keep)
  evaluate("added unit, lost connection, kept: ${side}" 3 blocked
    ${from_plan} --scope all ${keep})
  cp_json_assert_match("${out}" "U1 [12]" "added unit: ${side}" connections
    first_wrong_pins)
  join_output(merged)
  evaluate("added unit, both: ${side}" ${good} ${from_plan} --scope all
    ${keep})
endforeach()

# KiCad reads the value of a part from its first unit, but each unit has the
# statement. A decision about one unit is not enough. In the second pass, the
# person also added the unit with the first UUID, and in the third one, the
# proposal added it.
foreach(added IN ITEMS none current proposed)
  set(label "value of each unit, added ${added}")
  start()
  file(APPEND "${project}/dual-follower.kicad_pro" "\n")
  answer_of(current)
  answer_of(merged)
  answer_of(proposed "<value>LM358DR</value>" "<value>LM2904DR</value>")
  if(added STREQUAL "current")
    without_unit("before;new" "baseline;proposed")
  elseif(added STREQUAL "proposed")
    without_unit("before;project" "baseline;current")
  endif()
  file(READ "${base}/new/dual-follower.kicad_sch" text)
  string(REPLACE "\"Value\" \"LM358DR\"" "\"Value\" \"LM2904DR\"" text
    "${text}")
  cp_write_text("${base}/new/dual-follower.kicad_sch" "${text}")
  answer_of(current "<value>LM358DR</value>" "<value>LM358B</value>")
  answer_of(merged "<value>LM358DR</value>" "<value>LM2904DR</value>")
  evaluate("${label}" 3 needs_reconciliation ${from_plan} --scope all)
  cp_json_length("${out}" count other_changes)
  if(count LESS 2)
    cp_fail("${label}: ${count} entries")
  endif()
  keep_all(keep)
  list(SUBLIST keep 0 2 first)
  answer_of(merged "<value>LM2904DR</value>" "<value>LM358B</value>")
  evaluate("${label}, one unit" 3 needs_reconciliation ${from_plan} --scope all
    ${first})
  if(added STREQUAL "proposed")
    evaluate("${label}, each unit" 0 ready_for_confirmation ${from_plan}
      --scope all ${keep})
  else()
    evaluate("${label}, each unit" 0 no_change ${from_plan} --scope all ${keep})
  endif()
  # The units of one part cannot have different decisions.
  list(GET keep -3 one)
  list(GET keep -1 other)
  no_preview("${label}, two decisions" 2 invalid_decision ${from_plan}
    --scope all --keep "${one}" --take "${other}")
  answer_of(merged "<value>LM358B</value>" "<value>LM2904DR</value>")
  evaluate("${label}, one taken" 3 needs_reconciliation ${from_plan} --scope all
    --take "${one}")
  cp_json_assert_match("${out}" "--take ${one}.* --take ${other}" "${label}"
    next)
endforeach()
foreach(side IN ITEMS both current)
  start()
  answer_of(current "<value>LM358DR</value>" "<value>LM358B</value>")
  answer_of(merged "<value>LM358DR</value>" "<value>LM358B</value>")
  file(READ "${source}/project/dual-follower.kicad_sch" sheet)
  string(REPLACE "\"Value\" \"LM358DR\"" "\"Value\" \"LM358B\"" text
    "${sheet}")
  cp_write_text("${project}/dual-follower.kicad_sch" "${text}")
  if(side STREQUAL "both")
    answer_of(proposed "<value>LM358DR</value>" "<value>LM2904DR</value>")
    string(REPLACE "\"Value\" \"LM358DR\"" "\"Value\" \"LM2904DR\"" text
      "${sheet}")
    cp_write_text("${base}/new/dual-follower.kicad_sch" "${text}")
  else()
    propose(22k)
    merged_value(22k proposed)
    answer_of(merged "<value>LM358DR</value>" "<value>LM358B</value>")
  endif()
  evaluate("unit values of ${side}" 3 needs_reconciliation ${from_plan}
    --scope all)
  keep_all(keep)
  list(GET keep 1 one)
  list(GET keep 3 other)
  no_preview("unit values of ${side}, two decisions" 2 invalid_decision
    ${from_plan} --scope all --keep "${one}" --take "${other}")
endforeach()

# A sheet can be in a directory with a name of a backup. It is a design file.
start()
file(MAKE_DIRECTORY "${project}/old-backups")
file(RENAME "${project}/${bias}" "${project}/old-backups/${bias}")
file(READ "${project}/dual-follower.kicad_sch" text)
string(REPLACE "\"${bias}\"" "\"old-backups/${bias}\"" text "${text}")
cp_write_text("${project}/dual-follower.kicad_sch" "${text}")
merged_value(22k)
evaluate("sheet in old-backups" 0 ready_for_confirmation --edit-sheet
  "old-backups/${bias}" --edit-ref R301 --edit-value 22k)
string(JSON digest GET "${out}" digest)
file(APPEND "${project}/old-backups/${bias}" "\n")
no_apply("changed sheet in old-backups" 4 stale_preview "${digest}")

# A new preview does not remove its own sources.
start()
merged_value(22k)
evaluate("source for the next preview" 0 ready_for_confirmation ${edit})
foreach(options IN ITEMS
    "--baseline;${base}/before;--proposed;${preview}/project"
    "--baseline;${preview}/project;--proposed;${base}/new")
  evaluate("source in the preview" 2 incomplete ${options} --scope all)
  cp_json_assert_eq("${out}" "source_in_preview" "source in the preview"
    error reason)
  if(NOT EXISTS "${preview}/project/${bias}")
    cp_fail("the preview removed its own source")
  endif()
endforeach()

# The report names each record that replaces an edit of the person.
start()
propose(22k)
merged_value(22k proposed)
file(MAKE_DIRECTORY "${base}/new/copperline-review" "${project}/copperline-review")
cp_write_text("${project}/copperline-pins.json" "{\"mine\": 1}\n")
cp_write_text("${base}/new/copperline-pins.json" "{}\n")
cp_write_text("${base}/new/copperline-schematic.json" "{}\n")
cp_write_text("${project}/copperline-review/U1.svg" "<!-- my note -->\n")
cp_write_text("${base}/new/copperline-review/U1.svg" "<svg/>\n")
evaluate("replaced records" 0 ready_for_confirmation ${from_plan}
  --scope ${bias})
string(JSON records GET "${out}" replaced_records)
string(REGEX REPLACE "[] \n[\"]" "" records "${records}")
cp_assert_eq("${records}" "copperline-pins.json,copperline-review/U1.svg"
  "replaced records")

# A person changed the references of 260 parts. Notes do not stop the merge.
start()
propose(22k)
set(root "/9d9cc497-5188-5798-98a3-64cb51260943")
set(right "50f72d94-0d86-5b6a-b4f1-2e8265bc0383")
set(left "5e8d86dc-8e0d-511a-a522-2d98dc4be421")
set(symbols "")
set(parts "")
foreach(number RANGE 1000 1129)
  set(uuid "70000000-0000-4000-8000-00000000${number}")
  math(EXPR place_x "${number} - 900")
  string(APPEND symbols "\t(symbol\n\t\t(lib_id \"Device:R\")\n\t\t(at ${place_x} 0 0)\n\t\t(unit 1)\n\t\t(uuid \"${uuid}\")\n\t\t(property \"Reference\" \"R3${number}\"\n\t\t\t(at 0 0 0)\n\t\t)\n\t\t(property \"Value\" \"1k\"\n\t\t\t(at 0 0 0)\n\t\t)\n\t\t(instances\n\t\t\t(project \"dual-follower\"\n")
  foreach(place IN ITEMS "3 ${right}" "2 ${left}")
    string(REPLACE " " ";" place "${place}")
    list(GET place 0 digit)
    list(GET place 1 sheet)
    string(APPEND symbols "\t\t\t\t(path \"${root}/${sheet}\"\n\t\t\t\t\t(reference \"R${digit}${number}\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t)\n")
    string(APPEND parts "    <comp ref=\"R${digit}${number}\">\n      <value>1k</value>\n      <libsource lib=\"Device\" part=\"R\" description=\"\"/>\n      <sheetpath names=\"/\" tstamps=\"/${sheet}/\"/>\n      <tstamps>${uuid}</tstamps>\n    </comp>\n")
  endforeach()
  string(APPEND symbols "\t\t\t)\n\t\t)\n\t)\n")
endforeach()
foreach(directory IN ITEMS before project new)
  file(READ "${base}/${directory}/${bias}" text)
  string(REGEX REPLACE "\\)\n$" "" text "${text}")
  string(APPEND text "${symbols})\n")
  if(directory STREQUAL "project")
    string(REGEX REPLACE "\"R([23])(1[01][0-9][0-9])\"" "\"R\\15\\2\"" text
      "${text}")
  endif()
  cp_write_text("${base}/${directory}/${bias}" "${text}")
endforeach()
merged_value(22k proposed)
foreach(side IN ITEMS baseline current proposed merged)
  answer_of(${side} "  </components>\n" "${parts}  </components>\n")
  if(side STREQUAL "current" OR side STREQUAL "merged")
    file(READ "${base}/stub/bin/answers/${side}-netlist.xml" text)
    string(REGEX REPLACE "\"R([23])(1[01][0-9][0-9])\"" "\"R\\15\\2\"" text
      "${text}")
    cp_write_text("${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
  endif()
endforeach()
evaluate("many new references" 0 ready_for_confirmation ${from_plan}
  --scope ${bias}:R301)

# An interruption of the apply of two files. The next command is the recovery.
function(prepare)
  start()
  propose(22k)
  merged_value(22k proposed)
  cp_write_text("${base}/new/copperline-schematic.json" "{}\n")
  evaluate("two files" 0 ready_for_confirmation ${from_plan} --scope ${bias})
  string(JSON digest GET "${out}" digest)
  set(digest "${digest}" PARENT_SCOPE)
endfunction()

function(stopped_apply stop out_result)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad" "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_TX_STOP=${stop}" "${FAULT_CLI}" eval "${project}"
    --apply "${digest}")
  set(${out_result} "${result}" PARENT_SCOPE)
  set(apply_out "${out}" PARENT_SCOPE)
endfunction()

cp_snapshot("${source}/project" old_files)
prepare()
cp_snapshot("${base}/new" new_files)
set(waits 0)
foreach(stop RANGE 1 60)
  stopped_apply(${stop} result)
  if(result EQUAL 0)
    break()
  endif()
  cp_assert_eq("${result}" "99" "stop ${stop}: ${apply_out}")
  if(EXISTS "${base}/project.copperline/pending")
    math(EXPR waits "${waits} + 1")
    # The first time is enough: the state is one directory.
    foreach(command IN ITEMS "${edit}" "--apply;${digest}")
      if(waits EQUAL 1)
        copperline("stop ${stop}: waits" 3 eval "${project}" ${command})
        cp_json_assert_eq("${out}" "transaction_pending" "stop ${stop}"
          error reason)
      endif()
    endforeach()
    copperline("stop ${stop}: status" 0 tx "${project}")
    string(JSON recover GET "${out}" transaction digest)
    copperline("stop ${stop}: recovery" 0 tx "${project}" --recover
      "${recover}")
  endif()
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${old_files}" "${found}" "stop ${stop}")
  file(REMOVE_RECURSE "${base}/project.copperline")
endforeach()
cp_assert_eq("${result}" "0" "the last stop")
if(waits LESS 5)
  cp_fail("the apply stopped only ${waits} times in the transaction")
endif()
cp_snapshot("${project}" found)
cp_assert_unchanged("${new_files}" "${found}" "apply after the recoveries")

# The reviews next to the project. The report lists the decisions that the change
# makes obsolete. The apply adds no record, because the digests are different. The
# undo reopens each decision, so the old files do not get their decisions back.
start()
merged_value(22k)
set(reviewed "${base}/amp.review.json")
set(second "${base}/second.review.json")
file(COPY "${source}/project/" DESTINATION "${base}/elsewhere")
cp_review_place("${base}" amp project)
cp_review_place("${base}" second project)
cp_review_place("${base}" other elsewhere)
cp_review_decide("${reviewed}" approve part-u1 schematic)
cp_review_decide("${reviewed}" waive "PWR-1/worst_case/ngspice:dc-load")
cp_review_decide("${reviewed}" reject power-stage)
cp_review_decide("${second}" approve part-u1)
cp_review_decide("${base}/other.review.json" approve schematic)
evaluate("reviews" 0 ready_for_confirmation ${edit})
cp_json_length("${out}" count affected_approvals)
cp_assert_eq("${count}" "2" "reviews: ${out}")
cp_json_assert_eq("${out}" "design" "reviews" affected_approvals 0 changed_inputs
  0)
cp_review_effects(found "${out}" 0 decisions)
cp_assert_eq("${found}"
  "part-u1=unchanged;power-stage=obsolete;schematic=obsolete;PWR-1/worst_case/ngspice:dc-load=obsolete"
  "reviews: decisions")
# This project has no recorded toolchain, so its simulation results are not
# current before and after.
cp_review_effects(found "${out}" 0 results)
cp_assert_eq("${found}"
  "PWR-1/nominal/ngspice:dc-load=not_current;PWR-1/worst_case/ngspice:dc-load=not_current;POL-1/nominal/review:polarity=unchanged"
  "reviews: results")
cp_json_assert_eq("${out}" "no_decision_obsolete" "reviews" affected_approvals 1
  result)
cp_json_assert_match("${out}" "become obsolete: 3\\." "reviews" summary)
file(READ "${preview}/report.json" report)
cp_json_assert_eq("${report}" "obsolete" "reviews: stored report"
  affected_approvals 0 decisions 1 effect)
cp_review_report(report "${reviewed}")
cp_json_assert_eq("${report}" "rejected" "reviews: before" items 1 state)
apply("reviews: apply")
cp_review_report(report "${reviewed}")
cp_json_assert_eq("${report}" "superseded" "reviews: applied" items 1 state)
cp_review_records(count "${reviewed}")
cp_assert_eq("${count}" "3" "reviews: the apply adds no record")
copperline("reviews: checkpoint" 0 tx "${project}" --checkpoint 0001)
string(JSON recover GET "${out}" transaction digest)
copperline("reviews: undo" 0 tx "${project}" --checkpoint 0001 --recover
  "${recover}")
cp_snapshot("${project}" found)
cp_snapshot("${base}/before" old_files)
cp_assert_unchanged("${old_files}" "${found}" "reviews: undo")
cp_json_length("${out}" count approvals_reopened)
cp_assert_eq("${count}" "2" "reviews: ${out}")
cp_review_report(report "${reviewed}")
foreach(item RANGE 0 2)
  cp_json_assert_eq("${report}" "pending" "reviews: undone" items ${item} state)
  cp_json_assert_eq("${report}" "reopen" "reviews: undone" items ${item} decision
    action)
endforeach()
file(REMOVE_RECURSE "${preview}")
file(WRITE "${second}" "{")
evaluate("unreadable review" 0 ready_for_confirmation ${edit})
cp_json_length("${out}" count affected_approvals 0 decisions)
cp_assert_eq("${count}" "0" "unreadable review: reopened decisions")
cp_json_assert_eq("${out}" "invalid_review" "unreadable review"
  affected_approvals 1 problem)
file(GLOB found "${base}/*.review.json" "${base}/*.decisions")
file(REMOVE_RECURSE ${found} "${base}/elsewhere")

if(NOT WIN32)
  # A read-only file stops the apply before the first change.
  prepare()
  file(CHMOD "${project}/${bias}" PERMISSIONS OWNER_READ)
  no_apply("read-only file" 2 locked_file "${digest}")
  file(CHMOD "${project}/${bias}" PERMISSIONS OWNER_READ OWNER_WRITE)

  start()
  merged_value(22k)
  file(CREATE_LINK "${base}/new" "${preview}" SYMBOLIC)
  evaluate("link as preview" 2 incomplete ${edit})
  cp_json_assert_eq("${out}" "preview_exists" "link" error reason)
  file(REMOVE "${preview}")
  file(CREATE_LINK "${base}/new/${bias}" "${project}/link.txt" SYMBOLIC)
  copperline("link in the project" 2 eval "${project}" ${edit})
  cp_json_assert_eq("${out}" "path_escape" "link in the project" error reason)
  file(REMOVE "${project}/link.txt")
  evaluate("before a link" 0 ready_for_confirmation ${edit})
  string(JSON digest GET "${out}" digest)
  file(RENAME "${preview}/project/${bias}" "${base}/place.txt")
  file(CREATE_LINK "${base}/place.txt" "${preview}/project/${bias}" SYMBOLIC)
  no_apply("link in the preview" 4 preview_changed "${digest}")
endif()

message(STATUS "PASS installed_eval")
