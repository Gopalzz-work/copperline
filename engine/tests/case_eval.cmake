# Ticket #17 without KiCad: a preview of a change, and its apply. The cases
# installed_eval_merge, installed_eval_parts and installed_eval_apply have the other
# parts of this test.
cmake_policy(SET CMP0054 NEW)
set(eval_case "eval")
include("${SCRIPTS}/eval_helpers.cmake" NO_POLICY_SCOPE)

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
# An installation that an incomplete search did not find is protected too. The
# command does not know its libraries, so it refuses each destination.
set(workdir "${base}/cwd")
set(temporary "${base}/hidden-kicad-tmp")
file(MAKE_DIRECTORY "${temporary}")
cp_install_stub("${base}/hidden-kicad" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_unread_searches("${base}" "${base}/hidden-kicad/bin")
set(unread_cli "${base}/stub/bin/kicad-cli${EXE_SUFFIX}")
cp_snapshot("${base}/hidden-kicad" unread_before)
list(REMOVE_ITEM UNREAD_NAMES entry_512 bytes_first installation_first)
foreach(name IN LISTS UNREAD_NAMES)
  foreach(output "${base}/hidden-kicad/share/kicad/new" "${base}/hidden-kicad-new")
    if(output MATCHES "hidden-kicad-new$" AND NOT name STREQUAL "entry_1025")
      continue()
    endif()
    cp_refuse_search("incomplete search ${name}, ${output}" "${UNREAD_${name}}"
      "${unread_cli}" eval "${project}"
      ${edit} --preview "${output}")
    cp_assert_absent("${output}" "incomplete search ${name}")
    cp_assert_absent("${output}.copperline-stage" "incomplete search ${name}")
  endforeach()
  if(NOT name STREQUAL "entry_1025")
    continue()
  endif()
  # These commands make private copies of the project, with the same guard.
  foreach(command "check;upgrade" "generate;review")
    set(end "")
    if(command STREQUAL "generate;review")
      set(end --output "${base}/hidden-kicad-new")
    endif()
    cp_refuse_search("${command} with search ${name}" "${UNREAD_${name}}"
      "${unread_cli}" ${command} "${project}" ${end})
    cp_assert_absent("${base}/hidden-kicad-new" "${command}")
  endforeach()
endforeach()
# A complete search finds the libraries.
cp_run_search("${base}/hidden-kicad/bin" "${unread_cli}" eval "${project}"
      ${edit} --preview
  "${base}/hidden-kicad/share/kicad/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input" "invalid_preview"
  "complete search")
cp_snapshot("${base}/hidden-kicad" unread_after)
cp_assert_unchanged("${unread_before}" "${unread_after}"
  "libraries of the other installation")
cp_protect_installations("${base}" "${base}/stub" invalid_preview
  eval "${project}" ${edit} --preview OUTPUT)
cp_in_user_directory("${base}" "${base}/stub" "${project}" invalid_preview
  eval PROJECT ${edit} --preview OUTPUT)
set(temporary "${base}/tmp")
start()
merged_value(22k)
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
# An apply writes only into the project, so it does not need each installation.
start()
merged_value(22k)
evaluate("preview" 0 ready_for_confirmation ${edit})
string(JSON digest GET "${out}" digest)
cp_run_search("${UNREAD_entry_1025}" "${unread_cli}" eval "${project}"
  --apply "${digest}")
cp_assert_eq("${result}" "0" "apply with an incomplete search (${out})")
cp_json_assert_eq("${out}" "applied" "apply with an incomplete search" state)

message(STATUS "PASS installed_eval")
