# An interrupted change of several files, its recovery, and the undo of a
# finished change. The fault program makes the change, because each production
# command that makes one needs KiCad. The installed program recovers it.
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/review_helpers.cmake" NO_POLICY_SCOPE)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)

set(base "${WORK}/tx")
set(project "${base}/my project")
set(content "${base}/content")
set(state "${project}.copperline")
set(STOPPED 99)
# The smallest project that Copperline can open. A review reads its sheets.
set(project_text "{\"meta\": {\"version\": 3}}\n")
set(sheet_uuid "(uuid \"11111111-1111-4111-8111-111111111111\")")
set(old_root "(kicad_sch (version 20260306) (generator \"old\") ${sheet_uuid})\n")
set(new_root "(kicad_sch (version 20260306) (generator \"new\") ${sheet_uuid})\n")
set(amp "${base}/amp.review.json")
set(second "${base}/second.review.json")
set(other "${base}/other.review.json")

# One replaced, one deleted and one new file.
function(tx_start)
  cp_make_empty("${base}")
  file(MAKE_DIRECTORY "${project}" "${content}/power")
  foreach(directory IN ITEMS "${project}" "${content}")
    file(WRITE "${directory}/mini.kicad_pro" "${project_text}")
    file(WRITE "${directory}/notes.txt" "notes\n")
  endforeach()
  file(WRITE "${project}/mini.kicad_sch" "${old_root}")
  file(WRITE "${project}/gone.kicad_sch" "old sheet\n")
  file(WRITE "${content}/mini.kicad_sch" "${new_root}")
  file(WRITE "${content}/power/new.kicad_sch" "new sheet\n")
endfunction()

function(tx_run out_var result_var program stop)
  cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env
    "COPPERLINE_TEST_TX_STOP=${stop}" "${program}" ${ARGN})
  cp_assert_eq("${err}" "" "stderr of ${ARGN}")
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

function(tx_apply result_var stop)
  tx_run(out result "${FAULT_CLI}" "${stop}" tx-test-apply "my project" content)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

# Show the transaction and check the promises of each report.
function(tx_show json_var)
  tx_run(json result "${CLI}" 0 tx "my project" ${ARGN})
  cp_assert_eq("${result}" "0" "status: ${json}")
  cp_json_assert_on("${json}" "status" "ok")
  cp_json_assert_eq("${json}" "copperline.tx.v1" "schema" "schema")
  cp_json_assert_off("${json}" "approval" "approvals_restored")
  cp_json_assert_type("${json}" "NULL" "error" "error")
  set(${json_var} "${json}" PARENT_SCOPE)
endfunction()

# Recover with the digest of the report, and stop at a step.
function(tx_recover json_var result_var program stop)
  tx_show(json ${ARGN})
  string(JSON digest GET "${json}" "transaction" "digest")
  string(JSON next GET "${json}" "next")
  set(command "copperline tx \"my project\"")
  if(ARGN)
    string(APPEND command " --checkpoint ${ARGV5}")
  endif()
  cp_assert_eq("${next}" "${command} --recover ${digest}" "next command")
  tx_run(json result "${program}" "${stop}" tx "my project" ${ARGN}
    --recover "${digest}")
  set(${json_var} "${json}" PARENT_SCOPE)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

tx_start()
cp_snapshot("${project}" old_files)
cp_snapshot("${content}" new_files)

# A project without a transaction.
tx_show(json)
cp_json_assert_type("${json}" "NULL" "no transaction" "transaction")
cp_json_assert_type("${json}" "NULL" "no next" "next")
cp_assert_absent("${state}" "status")
tx_run(json result "${CLI}" 0 tx-test-apply "my project" content)
cp_assert_eq("${result}" "2" "the test command is not in the product")

# Stop the change at each step, and stop its recovery at each step.
set(stop 1)
set(change_done FALSE)
set(recoveries 0)
while(NOT change_done AND stop LESS 60)
  set(again 1)
  set(done FALSE)
  while(NOT done AND again LESS 60)
    tx_start()
    tx_apply(result ${stop})
    if(result EQUAL 0)
      set(change_done TRUE)
      set(done TRUE)
      break()
    endif()
    cp_assert_eq("${result}" "${STOPPED}" "stop ${stop}")
    if(NOT EXISTS "${state}/pending")
      set(done TRUE)
    else()
      # Another change waits for the recovery.
      if(again EQUAL 1)
        tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
        cp_expect_error("${result}" "${json}" 3 "open_transaction"
          "transaction_pending" "stop ${stop}")
      endif()
      tx_recover(json result "${FAULT_CLI}" ${again})
      if(result EQUAL 0)
        set(done TRUE)
      else()
        cp_assert_eq("${result}" "${STOPPED}" "stop ${stop} ${again}")
        if(EXISTS "${state}/pending")
          tx_recover(json result "${CLI}" 0)
          cp_assert_eq("${result}" "0" "recovery ${stop} ${again}: ${json}")
        endif()
      endif()
      math(EXPR recoveries "${recoveries} + 1")
    endif()
    cp_assert_absent("${state}/pending" "stop ${stop} ${again}")
    cp_snapshot("${project}" found)
    cp_assert_unchanged("${old_files}" "${found}" "stop ${stop} ${again}")
    math(EXPR again "${again} + 1")
  endwhile()
  if(NOT done)
    message(FATAL_ERROR "The recovery of stop ${stop} has no end.")
  endif()
  math(EXPR stop "${stop} + 1")
endwhile()
if(NOT change_done OR recoveries LESS 30)
  message(FATAL_ERROR "The change did not stop at each step: ${stop}, ${recoveries}")
endif()

# The finished change, its undo, and a digest that is not current.
cp_snapshot("${project}" found)
cp_assert_unchanged("${new_files}" "${found}" "applied")
tx_show(json)
cp_json_assert_eq("${json}" "applied" "checkpoint" "checkpoints" 0 "state")
string(REPEAT "0" 64 zeros)
tx_run(json result "${CLI}" 0 tx "my project" --checkpoint 0001 --recover ${zeros})
cp_expect_error("${result}" "${json}" 4 "stale_preview" "stale_digest" "stale")
tx_recover(json result "${CLI}" 0 --checkpoint 0001)
cp_assert_eq("${result}" "0" "undo: ${json}")
cp_json_assert_eq("${json}" "restored" "undo" "transaction" "state")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "undo")
cp_assert_eq("$ENV{COPPERLINE_TEST_TX_STOP}" "" "environment")

foreach(list IN ITEMS approvals_reopened approvals_not_reopened)
  cp_json_length("${json}" count ${list})
  cp_assert_eq("${count}" "0" "no review: ${list}")
endforeach()

# Two reviews of the project with decisions about its old files, a review without
# a decision, and a review of another project.
function(tx_reviews)
  tx_start()
  file(COPY "${content}/" DESTINATION "${base}/other")
  cp_review_place("${base}" amp "my project")
  cp_review_place("${base}" second "my project")
  cp_review_place("${base}" empty "my project")
  cp_review_place("${base}" other other)
  cp_review_decide("${amp}" approve part-u1 power-stage schematic)
  cp_review_decide("${amp}" waive "PWR-1/worst_case/ngspice:dc-load")
  cp_review_decide("${second}" reject part-u1)
  cp_review_decide("${other}" approve part-u1)
endfunction()

# The number of the records of each review.
function(expect_records label)
  foreach(file IN ITEMS "${amp}" "${second}" "${other}")
    list(POP_FRONT ARGN wanted)
    cp_review_records(count "${file}")
    cp_assert_eq("${count}" "${wanted}" "${label}: records of ${file}")
  endforeach()
endfunction()

function(expect_open label file item)
  cp_review_report(report "${file}")
  cp_json_assert_off("${report}" "${label}: history" history damaged)
  cp_json_assert_eq("${report}" "pending" "${label}" items ${item} state)
  cp_json_assert_eq("${report}" "reopen" "${label}" items ${item} decision action)
endfunction()

tx_reviews()
tx_apply(result 0)
cp_assert_eq("${result}" "0" "change with reviews")
tx_run(json result "${CLI}" 0 tx "my project" --checkpoint 0001 --recover ${zeros})
cp_expect_error("${result}" "${json}" 4 "stale_preview" "stale_digest" "stale")
expect_records("refused recovery" 2 1 1)
tx_recover(json result "${CLI}" 0 --checkpoint 0001)
cp_assert_eq("${result}" "0" "undo with reviews: ${json}")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "undo with reviews")
cp_json_assert_off("${json}" "undo with reviews" approvals_restored)
cp_json_length("${json}" count approvals_reopened)
cp_assert_eq("${count}" "2" "undo with reviews: ${json}")
cp_json_length("${json}" count approvals_not_reopened)
cp_assert_eq("${count}" "0" "undo with reviews: ${json}")
cp_json_assert_eq("${json}" "amp.review.json" "undo" approvals_reopened 0 file)
cp_json_assert_eq("${json}" "second.review.json" "undo" approvals_reopened 1
  file)
cp_json_assert_match("${json}" "checkpoint 0001" "undo" approvals_reopened 0
  reason)
cp_json_assert_eq("${json}" "1" "undo" approvals_reopened 0 new_records)
expect_records("undo" 3 2 1)
cp_assert_absent("${base}/empty.decisions" "undo")
file(READ "${base}/amp.decisions/0003.json" text)
cp_json_assert_eq("${text}" "reopen" "record" action)
cp_json_assert_match("${text}" "checkpoint 0001" "record" reason)
cp_json_length("${text}" count targets)
cp_assert_eq("${count}" "4" "record: targets")
foreach(item RANGE 0 2)
  expect_open("undo" "${amp}" ${item})
endforeach()
# A rejection has an effect without a proof, and it does not come back.
expect_open("undo" "${second}" 0)
tx_show(json --checkpoint 0001)
string(JSON digest GET "${json}" transaction digest)
tx_run(json result "${CLI}" 0 tx "my project" --checkpoint 0001 --recover
  ${digest})
cp_expect_error("${result}" "${json}" 2 "invalid_input" "nothing_to_recover"
  "undo again")
expect_records("undo again" 3 2 1)

# The old files, and the decisions about them that tx_reviews made.
function(tx_reset)
  file(REMOVE_RECURSE "${project}" "${state}" "${base}/amp.decisions"
    "${base}/second.decisions")
  file(COPY "${base}/kept/" DESTINATION "${base}")
  file(MAKE_DIRECTORY "${project}")
  file(WRITE "${project}/mini.kicad_pro" "${project_text}")
  file(WRITE "${project}/notes.txt" "notes\n")
  file(WRITE "${project}/mini.kicad_sch" "${old_root}")
  file(WRITE "${project}/gone.kicad_sch" "old sheet\n")
endfunction()

# A recovery that stops at each step and runs again adds one record only.
tx_reviews()
file(COPY "${base}/amp.decisions" "${base}/second.decisions" DESTINATION
  "${base}/kept")
math(EXPR late "${stop} - 4")
set(again 1)
set(done FALSE)
set(earlier 0)
while(NOT done AND again LESS 80)
  tx_reset()
  tx_apply(result ${late})
  cp_assert_eq("${result}" "${STOPPED}" "reviews: late stop")
  cp_snapshot("${project}" after_change)
  tx_recover(json result "${FAULT_CLI}" ${again})
  if(result EQUAL 0)
    set(done TRUE)
  else()
    cp_assert_eq("${result}" "${STOPPED}" "reviews: stop ${again}")
    if(EXISTS "${state}/pending")
      cp_review_records(count "${second}")
      cp_snapshot("${project}" found)
      if(NOT "${found}" STREQUAL "${after_change}" AND earlier EQUAL 0)
        # The first file moved, so each decision is open already.
        cp_assert_eq("${count}" "2" "reviews: before the first move")
        set(earlier ${again})
      endif()
      tx_recover(json result "${CLI}" 0)
      cp_assert_eq("${result}" "0" "reviews: second run ${again}: ${json}")
      cp_json_length("${json}" count approvals_reopened)
      cp_assert_eq("${count}" "2" "reviews: second run ${again}: ${json}")
      cp_json_assert_match("${json}" "interrupted transaction" "second run"
        approvals_reopened 1 reason)
    endif()
  endif()
  expect_records("reviews: stop ${again}" 3 2 1)
  math(EXPR again "${again} + 1")
endwhile()
if(NOT done OR again LESS 20 OR earlier EQUAL 0)
  cp_fail("the recovery with reviews did not stop at each step: ${again}")
endif()
expect_open("reviews: last" "${amp}" 2)

# The same for the undo of a finished change. It becomes an open transaction after
# its reviews are open. After each stop, the next run completes it.
set(again 1)
set(done FALSE)
set(earlier 0)
set(before_start 0)
while(NOT done AND again LESS 80)
  tx_reset()
  tx_apply(result 0)
  cp_assert_eq("${result}" "0" "undo: change")
  tx_recover(json result "${FAULT_CLI}" ${again} --checkpoint 0001)
  if(result EQUAL 0)
    set(done TRUE)
  else()
    cp_assert_eq("${result}" "${STOPPED}" "undo: stop ${again}")
    cp_snapshot("${project}" found)
    if(EXISTS "${state}/pending")
      cp_review_records(count "${second}")
      cp_assert_eq("${count}" "2" "undo: open reviews at ${again}")
      tx_recover(json result "${CLI}" 0)
      cp_assert_eq("${result}" "0" "undo: second run ${again}: ${json}")
      math(EXPR earlier "${earlier} + 1")
    elseif("${found}" STREQUAL "${new_files}")
      tx_recover(json result "${CLI}" 0 --checkpoint 0001)
      cp_assert_eq("${result}" "0" "undo: again ${again}: ${json}")
      math(EXPR before_start "${before_start} + 1")
    endif()
  endif()
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${old_files}" "${found}" "undo: stop ${again}")
  expect_records("undo: stop ${again}" 3 2 1)
  expect_open("undo: stop ${again}" "${second}" 0)
  math(EXPR again "${again} + 1")
endwhile()
if(NOT done OR earlier LESS 5 OR before_start LESS 5)
  cp_fail("the undo did not stop at each step: ${again}, ${earlier}, ${before_start}")
endif()
expect_open("undo: last" "${amp}" 2)

# The history of the second review takes no record, also for the user root: each
# temporary name is in use. An undo of a finished change does not start. The
# recovery of an interrupted change continues, and names the review.
function(tx_block)
  foreach(slot RANGE 0 9)
    file(WRITE "${base}/second.decisions/0002.new-${slot}" "x")
  endforeach()
endfunction()
tx_reset()
tx_apply(result 0)
tx_block()
tx_recover(json result "${CLI}" 0 --checkpoint 0001)
cp_expect_error("${result}" "${json}" 3 "gate" "approval_not_reopened"
  "blocked undo")
cp_json_assert_match("${json}" "\\(write_failed\\)\\. Name: second.review.json$"
  "blocked undo" summary)
cp_json_assert_eq("${json}" "second.review.json" "blocked undo"
  approvals_not_reopened 0 file)
cp_snapshot("${project}" found)
cp_assert_unchanged("${new_files}" "${found}" "blocked undo")
cp_assert_absent("${state}/pending" "blocked undo")
expect_records("blocked undo" 3 1 1)
file(GLOB found "${base}/second.decisions/*.new-*")
file(REMOVE ${found})
tx_recover(json result "${CLI}" 0 --checkpoint 0001)
cp_assert_eq("${result}" "0" "undo after the next step: ${json}")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "undo after the next step")
expect_records("undo after the next step" 3 2 1)
tx_reset()
tx_apply(result ${late})
cp_assert_eq("${result}" "${STOPPED}" "blocked recovery: late stop")
tx_block()
tx_recover(json result "${CLI}" 0)
cp_assert_eq("${result}" "0" "blocked recovery: ${json}")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "blocked recovery")
cp_json_assert_eq("${json}" "write_failed" "blocked recovery"
  approvals_not_reopened 0 reason)
cp_json_assert_match("${json}" "A person must examine.*Reviews: 1\\.$"
  "blocked recovery" summary)

# A step of the recovery fails. The summary of the failure also names the review
# with a damaged history.
function(tx_damage)
  file(RENAME "${base}/second.decisions/0001.json"
    "${base}/second.decisions/0002.json")
endfunction()
set(at 1)
set(reason "")
while(NOT "${reason}" STREQUAL "recovery_required" AND at LESS 60)
  tx_reset()
  tx_apply(result ${late})
  tx_damage()
  tx_show(json)
  string(JSON digest GET "${json}" transaction digest)
  cp_run("${base}" json err result "${CMAKE_COMMAND}" -E env
    "COPPERLINE_TEST_TX_FAIL=${at}" "${FAULT_CLI}" tx "my project"
    --recover ${digest})
  string(JSON reason ERROR_VARIABLE none GET "${json}" error reason)
  math(EXPR at "${at} + 1")
endwhile()
cp_expect_error("${result}" "${json}" 1 "io_error" "recovery_required"
  "failed recovery")
cp_json_assert_match("${json}"
  "Not all files could go back.*A person must examine.*Reviews: 1\\.$"
  "failed recovery" summary)
cp_json_assert_eq("${json}" "history_damaged" "failed recovery"
  approvals_not_reopened 0 reason)

# A damaged history and a broken review with a history stop the undo of a finished
# change, because a repair would give the old approval back with no trace of the
# undo. After the repair, the undo works and each decision is open. The recovery
# of an interrupted change continues.
function(tx_break kind)
  if(kind STREQUAL "history_damaged")
    tx_damage()
  else()
    file(READ "${second}" text)
    file(WRITE "${base}/second.kept" "${text}")
    file(WRITE "${second}" "{${text}")
  endif()
endfunction()
function(tx_repair kind)
  if(kind STREQUAL "history_damaged")
    file(RENAME "${base}/second.decisions/0002.json"
      "${base}/second.decisions/0001.json")
  else()
    file(RENAME "${base}/second.kept" "${second}")
  endif()
endfunction()
foreach(kind IN ITEMS history_damaged invalid_review)
  tx_reset()
  tx_apply(result 0)
  tx_break(${kind})
  tx_recover(json result "${CLI}" 0 --checkpoint 0001)
  cp_expect_error("${result}" "${json}" 3 "gate" "approval_not_reopened"
    "undo: ${kind}")
  cp_json_assert_match("${json}" "\\(${kind}\\)\\. Name: second.review.json$"
    "undo: ${kind}" summary)
  cp_json_assert_match("${json}" "move the review file and its" "undo: ${kind}"
    error recovery)
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${new_files}" "${found}" "undo: ${kind}")
  tx_repair(${kind})
  expect_records("undo: ${kind}" 2 1 1)
  tx_recover(json result "${CLI}" 0 --checkpoint 0001)
  cp_assert_eq("${result}" "0" "undo after a repair: ${json}")
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${old_files}" "${found}" "undo after a repair")
  expect_records("undo after a repair: ${kind}" 3 2 1)
  expect_open("undo after a repair: ${kind}" "${second}" 0)
  tx_reset()
  tx_apply(result ${late})
  tx_break(${kind})
  tx_recover(json result "${CLI}" 0)
  cp_assert_eq("${result}" "0" "recovery: ${kind}: ${json}")
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${old_files}" "${found}" "recovery: ${kind}")
  cp_json_assert_eq("${json}" "${kind}" "recovery" approvals_not_reopened 0
    reason)
  cp_json_assert_match("${json}" "A person must examine.*Reviews: 1\\.$"
    "recovery: ${kind}" summary)
  tx_repair(${kind})
endforeach()

# The directory of the project has a new name, so its reviews name no project. The
# undo does not start until they have the new name too.
tx_reset()
tx_apply(result 0)
set(renamed "${base}/new name")
file(RENAME "${project}" "${renamed}")
file(RENAME "${state}" "${base}/new name.copperline")
function(tx_undo_renamed json_var result_var)
  tx_run(json result "${CLI}" 0 tx "new name" --checkpoint 0001)
  string(JSON digest GET "${json}" transaction digest)
  tx_run(json result "${CLI}" 0 tx "new name" --checkpoint 0001 --recover
    ${digest})
  set(${json_var} "${json}" PARENT_SCOPE)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()
tx_undo_renamed(json result)
cp_expect_error("${result}" "${json}" 3 "gate" "approval_not_reopened"
  "renamed project")
cp_json_assert_match("${json}" "\\(invalid_review\\)\\. Name: amp.review.json$"
  "renamed project" summary)
cp_snapshot("${renamed}" found)
cp_assert_unchanged("${new_files}" "${found}" "renamed project")
foreach(file IN ITEMS "${amp}" "${second}" "${base}/empty.review.json")
  file(READ "${file}" text)
  file(WRITE "${file}.kept" "${text}")
  string(REPLACE "\"my project\"" "\"new name\"" text "${text}")
  file(WRITE "${file}" "${text}")
endforeach()
tx_undo_renamed(json result)
cp_assert_eq("${result}" "0" "renamed project: ${json}")
expect_records("renamed project" 3 2 1)
foreach(file IN ITEMS "${amp}" "${second}" "${base}/empty.review.json")
  file(RENAME "${file}.kept" "${file}")
endforeach()
file(REMOVE_RECURSE "${renamed}" "${base}/new name.copperline")

# A review that names the project through a link is a review of the project.
if(NOT WIN32)
  tx_reset()
  tx_apply(result 0)
  cp_require_symlink("${project}" "${base}/link" "link")
  file(READ "${second}" text)
  file(WRITE "${base}/second.kept" "${text}")
  string(REPLACE "\"my project\"" "\"link\"" text "${text}")
  file(WRITE "${second}" "${text}")
  tx_recover(json result "${CLI}" 0 --checkpoint 0001)
  cp_assert_eq("${result}" "0" "link: ${json}")
  expect_records("link" 3 2 1)
  file(RENAME "${base}/second.kept" "${second}")
  file(REMOVE "${base}/link")
endif()

# A file that is not a review and has no history does not stop an undo. The report
# and the summary name it.
tx_reviews()
file(WRITE "${base}/bad.review.json" "{\"project\":")
tx_apply(result 0)
tx_recover(json result "${CLI}" 0 --checkpoint 0001)
cp_assert_eq("${result}" "0" "bad review: ${json}")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "bad review")
cp_json_length("${json}" count approvals_reopened)
cp_assert_eq("${count}" "2" "bad review: ${json}")
cp_json_length("${json}" count approvals_not_reopened)
cp_assert_eq("${count}" "1" "bad review: ${json}")
cp_json_assert_eq("${json}" "bad.review.json" "bad review"
  approvals_not_reopened 0 file)
cp_json_assert_eq("${json}" "invalid_review" "bad review"
  approvals_not_reopened 0 reason)
cp_json_assert_match("${json}" "A person must examine.*Reviews: 1\\.$"
  "bad review" summary)
expect_records("bad review" 3 2 1)

# A person changes a file after the interruption. It stays and is reported, and
# the other files go back. The last stop before the marker has all new files.
tx_start()
math(EXPR late "${stop} - 4")
tx_apply(result ${late})
cp_assert_eq("${result}" "${STOPPED}" "late stop")
file(WRITE "${project}/mini.kicad_sch" "work of a person\n")
tx_show(json)
cp_json_assert_eq("${json}" "1" "unknown" "transaction" "unknown")
cp_json_assert_eq("${json}" "leave_for_review" "file" "transaction" "files" 1
  "recovery")
tx_recover(json result "${CLI}" 0)
cp_assert_eq("${result}" "3" "review: ${json}")
cp_json_assert_off("${json}" "review" "ok")
cp_json_assert_eq("${json}" "review" "review" "transaction" "state")
cp_json_assert_eq("${json}" "mini.kicad_sch" "review" "transaction" "files" 1
  "path")
cp_json_assert_eq("${json}" "0001" "review" "transaction" "files" 1 "stored_as")
cp_json_assert_eq("${json}"
  "copperline tx \"my project\" --checkpoint 0001" "review" "next")
file(READ "${project}/mini.kicad_sch" text)
cp_assert_eq("${text}" "work of a person\n" "the file of a person")
file(READ "${state}/0001/before/0001" text)
cp_assert_eq("${text}" "${old_root}" "the old file")
file(READ "${project}/gone.kicad_sch" text)
cp_assert_eq("${text}" "old sheet\n" "the deleted file")
cp_assert_absent("${project}/power" "the new directory")

# The command finds the project when the interruption took the named file.
tx_start()
file(WRITE "${content}/mini.kicad_pro" "{\"new\":1}\n")
set(found FALSE)
foreach(at RANGE 1 40)
  tx_start()
  file(WRITE "${content}/mini.kicad_pro" "{\"new\":1}\n")
  tx_apply(result ${at})
  if(NOT EXISTS "${project}/mini.kicad_pro")
    set(found TRUE)
    break()
  endif()
endforeach()
cp_assert_eq("${found}" "TRUE" "missing project file")
foreach(path IN ITEMS "my project" "my project/mini.kicad_pro"
    "my project/mini.kicad_sch")
  tx_run(json result "${CLI}" 0 tx "${path}")
  cp_assert_eq("${result}" "0" "${path}: ${json}")
  cp_json_assert_eq("${json}" "pending" "${path}" "transaction" "name")
endforeach()
cp_run("${project}" json err result "${CLI}" tx mini.kicad_pro)
cp_assert_eq("${result}" "0" "relative name: ${json}")
tx_recover(json result "${CLI}" 0)
cp_assert_eq("${result}" "0" "missing project file: ${json}")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "missing project file")

# Refused commands.
file(WRITE "${project}/~mini.kicad_sch.lck" "{}")
tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
cp_expect_error("${result}" "${json}" 2 "invalid_input" "project_open" "lock")
file(REMOVE "${project}/~mini.kicad_sch.lck")
foreach(arguments IN ITEMS "tx" "tx;my project;my project"
    "tx;my project;--recover" "tx;my project;--force"
    "tx;my project;--checkpoint;0001;--checkpoint;0001")
  tx_run(json result "${CLI}" 0 ${arguments})
  cp_expect_error("${result}" "${json}" 2 "invalid_input" "usage"
    "${arguments}")
endforeach()
tx_run(json result "${CLI}" 0 tx missing)
cp_expect_error("${result}" "${json}" 2 "invalid_input" "missing_project"
  "missing")
tx_run(json result "${CLI}" 0 tx "my project" --checkpoint ../content)
cp_expect_error("${result}" "${json}" 2 "invalid_input" "invalid_checkpoint"
  "checkpoint")
tx_run(json result "${CLI}" 0 tx "my project" --recover ${zeros})
cp_expect_error("${result}" "${json}" 2 "invalid_input" "no_transaction"
  "no transaction")
tx_run(json result "${CLI}" 0 tx --help)
cp_assert_eq("${result}" "0" "help")
cp_assert_match("${json}" "does not" "help")

# Nine preparations stay from earlier interruptions, so there are more steps.
function(tx_start_meeting)
  tx_start()
  foreach(number RANGE 1 9)
    file(MAKE_DIRECTORY "${state}/prepare-${number}/before")
  endforeach()
endfunction()

# Two processes. The first one waits at a step with the lock. The second one is
# refused, also at a step where a directory "prepare-1" or "pending" is there, and
# the first one then completes. A preparation of the first one stays.
function(tx_meet wait finish text_var)
  # The transaction is open at these steps.
  set(open FALSE)
  if("${wait}" MATCHES "^(28|32)$")
    set(open TRUE)
  endif()
  # The first process has no such step, so it never waits.
  set(free FALSE)
  if("${wait}" STREQUAL "${no_step}")
    set(free TRUE)
  endif()
  tx_start_meeting()
  file(REMOVE "${base}/go")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCLI=${CLI}" "-DFAULT_CLI=${FAULT_CLI}"
      "-DBASE=${base}" "-DSTATE=${state}" "-DFINISH=${finish}"
      "-DOPEN=${open}" "-DFREE=${free}"
      -P "${CMAKE_CURRENT_LIST_DIR}/tx_second.cmake"
    COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_WAIT=${wait}"
      "COPPERLINE_TEST_TX_GO=${base}/go" "${FAULT_CLI}" tx-test-apply
      "my project" content
    WORKING_DIRECTORY "${base}" RESULTS_VARIABLE results
    OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${results}" "0;0" "two processes at ${wait}: ${output}${error}")
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${new_files}" "${found}" "two processes at ${wait}")
  tx_show(json)
  cp_json_assert_type("${json}" "NULL" "two processes" "transaction")
  cp_json_assert_eq("${json}" "applied" "two processes" "checkpoints" 0 "state")
  file(READ "${base}/second.txt" text)
  set(${text_var} "${text}" PARENT_SCOPE)
endfunction()

set(no_step 36)
tx_start_meeting()
tx_apply(result ${no_step})
cp_assert_eq("${result}" "0" "the change has a step ${no_step}")

set(busy 0)
set(recovery_busy 0)
# The start of a process can be slow, so one meeting of each type is sufficient.
foreach(wait RANGE 4 ${no_step} 4)
  tx_meet(${wait} "" text)
  if("${text}" MATCHES "^transaction_busy")
    math(EXPR busy "${busy} + 1")
  elseif("${text}" MATCHES "transaction_busy")
    math(EXPR recovery_busy "${recovery_busy} + 1")
  endif()
endforeach()
if(busy LESS 1 OR recovery_busy LESS 1)
  message(FATAL_ERROR "The processes did not meet: ${busy}, ${recovery_busy}")
endif()

# The first process completes while the second one prepares a recovery.
tx_meet(28 show text)
cp_assert_match("${text}" "\nnothing_to_show\n$" "completed before the report")
# It completes during the report. Without a new look, the report calls the good
# transaction damaged, because the name goes away before the open (#159).
foreach(look IN ITEMS look1 look2 look3 look4)
  tx_meet(28 ${look} text)
  cp_assert_match("${text}" "\nnothing_to_show\n$" "completed at ${look}")
endforeach()
# The undo of a checkpoint starts during the report. It waits before the rename to
# "pending", and it stops before the first move. The checkpoint is in the list or
# it is the open transaction, never both or none of them. The moments: 1 is before
# the first list, 6 is in the first list of the report, 10 is after the look for
# "pending", 11 is in the second list, and 15 is after the last read.
foreach(look IN ITEMS 1 6 10 11 15)
  tx_start()
  tx_apply(result 0)
  tx_show(json --checkpoint 0001)
  string(JSON digest GET "${json}" transaction digest)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env COPPERLINE_TEST_TX_WAIT=2
      COPPERLINE_TEST_TX_STOP=3 "COPPERLINE_TEST_TX_GO=${base}/go"
      "${FAULT_CLI}" tx "my project" --checkpoint 0001 --recover "${digest}"
    COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_LOOK=${look}"
      "COPPERLINE_TEST_TX_GO=${base}/go" "${FAULT_CLI}" tx "my project"
    WORKING_DIRECTORY "${base}" RESULTS_VARIABLE results
    OUTPUT_VARIABLE json ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${results}" "${STOPPED};0" "undo at ${look}: ${json}${error}")
  if(look EQUAL 15)
    cp_json_assert_type("${json}" "NULL" "undo at ${look}" "transaction")
    cp_json_assert_eq("${json}" "0001" "undo at ${look}" "checkpoints" 0 "name")
  else()
    cp_json_assert_eq("${json}" "pending" "undo at ${look}" "transaction" "name")
    string(JSON length LENGTH "${json}" checkpoints)
    cp_assert_eq("${length}" "0" "undo at ${look}: ${json}")
  endif()
endforeach()
tx_meet(28 recover text)
cp_assert_match("${text}" "\nno_transaction\n$" "completed before the recovery")

# Another process completes a change of another file before the first one has the
# lock. The first one then changes nothing, because no preview shows the result.
# A stopped one leaves an open transaction.
foreach(wait RANGE 1 2)
  foreach(stop IN ITEMS 0 9)
    tx_start()
    file(COPY "${project}/" DESTINATION "${base}/other")
    file(WRITE "${base}/other/notes.txt" "other notes\n")
    cp_snapshot("${base}/other" other_files)
    execute_process(
      COMMAND "${CMAKE_COMMAND}" "-DFAULT_CLI=${FAULT_CLI}" "-DBASE=${base}"
        "-DSTOP=${stop}" -P "${CMAKE_CURRENT_LIST_DIR}/tx_other.cmake"
      COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_WAIT=${wait}"
        "COPPERLINE_TEST_TX_GO=${base}/go" "${FAULT_CLI}" tx-test-apply
        "my project" content
      WORKING_DIRECTORY "${base}" RESULTS_VARIABLE results
      OUTPUT_VARIABLE json ERROR_VARIABLE error TIMEOUT 60)
    if("${stop}" STREQUAL "0")
      cp_assert_eq("${results}" "0;4" "other change at ${wait}: ${error}")
      cp_expect_error(4 "${json}" 4 "stale_preview" "project_changed"
        "other change at ${wait}")
      cp_snapshot("${project}" found)
      cp_assert_unchanged("${other_files}" "${found}" "other change at ${wait}")
    else()
      cp_assert_eq("${results}" "0;3" "other stop at ${wait}: ${error}")
      cp_expect_error(3 "${json}" 3 "open_transaction" "transaction_pending"
        "other stop at ${wait}")
      tx_recover(json result "${CLI}" 0)
      cp_snapshot("${project}" found)
      cp_assert_unchanged("${old_files}" "${found}" "other stop at ${wait}")
    endif()
  endforeach()
endforeach()

# KiCad and Git write their history at each time: before a change, while it is
# open, and before its undo. It is no part of the project.
foreach(stop IN ITEMS 0 14)
  tx_start()
  cp_write_history("${project}" one)
  tx_apply(result ${stop})
  if("${stop}" STREQUAL "0")
    cp_assert_eq("${result}" "0" "history")
    tx_show(json)
  else()
    cp_assert_eq("${result}" "${STOPPED}" "history")
  endif()
  file(REMOVE_RECURSE "${project}/.history")
  cp_write_history("${project}" two)
  if("${stop}" STREQUAL "0")
    tx_recover(json result "${CLI}" 0 --checkpoint 0001)
  else()
    tx_recover(json result "${CLI}" 0)
  endif()
  cp_assert_eq("${result}" "0" "history: ${json}")
  file(READ "${project}/.history/objects/20/x.kicad_sch" text)
  cp_assert_eq("${text}" "two\n" "history")
  file(REMOVE_RECURSE "${project}/.history" "${project}/.git")
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${old_files}" "${found}" "history")
endforeach()

# A damaged open transaction blocks each change. The text says how to go on.
tx_start()
file(MAKE_DIRECTORY "${state}/pending")
tx_run(json result "${CLI}" 0 tx "my project")
cp_expect_error("${result}" "${json}" 2 "invalid_input" "damaged_transaction"
  "damaged")
cp_assert_match("${json}" "move the directory of the transaction out" "damaged")
tx_apply(result 0)
cp_assert_eq("${result}" "3" "change with a damaged transaction")
file(RENAME "${state}/pending" "${base}/kept")
tx_apply(result 0)
cp_assert_eq("${result}" "0" "change after the removal")

if(UNIX)
  # A read-only file is refused before the first change.
  tx_start()
  file(CHMOD "${project}/gone.kicad_sch" PERMISSIONS OWNER_READ)
  tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
  cp_expect_error("${result}" "${json}" 2 "invalid_input" "locked_file"
    "read-only")
  cp_assert_absent("${state}" "read-only")

  # The new file has the permission bits of the old one.
  file(CHMOD "${project}/gone.kicad_sch" PERMISSIONS OWNER_READ OWNER_WRITE)
  file(CHMOD "${project}/mini.kicad_sch" PERMISSIONS OWNER_READ OWNER_WRITE
    GROUP_READ GROUP_WRITE)
  tx_apply(result 0)
  cp_assert_eq("${result}" "0" "permission bits")
  execute_process(COMMAND find "${project}/mini.kicad_sch" -perm 660
    OUTPUT_VARIABLE found)
  cp_assert_eq("${found}" "${project}/mini.kicad_sch\n" "permission bits")

  # A link is never followed: the state directory, and the place of a file.
  tx_start()
  file(MAKE_DIRECTORY "${base}/elsewhere")
  cp_require_symlink("${base}/elsewhere" "${state}" "state link")
  tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
  cp_expect_error("${result}" "${json}" 2 "invalid_input"
    "unreadable_transaction" "state link")
  cp_snapshot("${base}/elsewhere" found)
  cp_assert_eq("${found}" "" "state link")
  tx_start()
  tx_apply(result ${late})
  file(REMOVE "${project}/mini.kicad_sch")
  file(WRITE "${base}/elsewhere.txt" "${new_root}")
  cp_require_symlink("${base}/elsewhere.txt" "${project}/mini.kicad_sch"
    "file link")
  tx_show(json)
  cp_json_assert_eq("${json}" "unknown" "file link" "transaction" "files" 1
    "place")
endif()
file(REMOVE_RECURSE "${base}")
message(STATUS "installed_tx: ${recoveries} recoveries")
