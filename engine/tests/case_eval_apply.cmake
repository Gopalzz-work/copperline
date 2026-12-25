# Ticket #17 without KiCad: units of a part, sources and records of a preview, an
# interrupted apply, and the reviews next to the project.
cmake_policy(SET CMP0054 NEW)
set(eval_case "eval-apply")
include("${SCRIPTS}/eval_helpers.cmake" NO_POLICY_SCOPE)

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

message(STATUS "PASS installed_eval_apply")
