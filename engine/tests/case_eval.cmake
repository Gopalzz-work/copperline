# Ticket #17 without KiCad: a preview of a change, and its apply. The stub gives
# recorded answers of KiCad 10.0.8 for each revision of the project.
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
    file(WRITE "${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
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
  file(WRITE "${file}" "${head}${to}${tail}")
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
  file(WRITE "${file}" "${head}(property \"Value\" \"${value}\"${tail}")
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
cp_json_assert_eq("${out}" "copperline eval ${project} --apply ${first}"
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
file(WRITE "${project}/note.txt" "new")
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
file(READ "${library}" table)
file(APPEND "${library}" "\n")
no_apply("changed libraries" 4 toolchain_changed "${second}")
file(WRITE "${library}" "${table}")

# The apply, and what comes after it.
copperline("apply" 0 eval "${project}" --apply "${second}")
cp_json_assert_eq("${out}" "applied" "apply" state)
cp_json_assert_eq("${out}" "0001" "apply" checkpoint)
cp_json_assert_eq("${out}" "copperline tx ${project} --checkpoint 0001"
  "apply: undo" undo)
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
file(WRITE "${base}/new/copperline-schematic.json" "{}\n")
file(WRITE "${base}/new/extra.txt" "new\n")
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
file(WRITE "${base}/new/${bias}" "${text}")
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
  file(WRITE "${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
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
  file(WRITE "${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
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
  file(WRITE "${base}/${directory}/notes.txt" "${number}\n")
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
file(WRITE "${project}/notes.txt" "1\n")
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
file(WRITE "${project}/${bias}" "${text}")
evaluate("CRLF" 0 ready_for_confirmation ${from_plan} --scope ${bias})
file(READ "${base}/new/${bias}" text)
string(REPLACE "\n" "\r\n" text "${text}")
file(WRITE "${base}/place.txt" "${text}")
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
  file(WRITE "${base}/stub/bin/answers/${side}-netlist.xml" "${text}")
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
file(WRITE "${base}/stub/bin/answers/merged-rules.json" "${text}")
evaluate("new finding" 3 needs_review ${edit})
cp_json_assert_eq("${out}" "1" "new finding" findings new)
cp_json_assert_eq("${out}" "1" "new finding: fixed" findings fixed)
apply("new finding")

# KiCad fails.
start()
file(TOUCH "${base}/stub/bin/stub-erc-fail")
no_preview("rules check fails" 5 kicad_exit ${edit})

# Places for the preview.
start()
merged_value(22k)
file(MAKE_DIRECTORY "${preview}")
file(WRITE "${preview}/mine.txt" "mine")
evaluate("foreign directory" 2 incomplete ${edit})
cp_json_assert_eq("${out}" "preview_exists" "foreign" error reason)
file(READ "${preview}/mine.txt" text)
cp_assert_eq("${text}" "mine" "foreign directory")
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
cp_json_assert_match("${out}" " --preview ${base}/place$" "named place" next)
evaluate("named place again" 2 incomplete ${edit} --preview "${base}/place")
cp_json_assert_eq("${out}" "preview_exists" "named place" error reason)
no_apply("default place" 2 missing_preview "${digest}")
copperline("named place" 0 eval "${project}" --apply "${digest}"
  --preview "${base}/place")

# An interruption of the apply of two files. The next command is the recovery.
function(prepare)
  start()
  propose(22k)
  merged_value(22k proposed)
  file(WRITE "${base}/new/copperline-schematic.json" "{}\n")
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
