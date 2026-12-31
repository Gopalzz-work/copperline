# Reviews with decisions next to a project, for the cases of tx, eval and upgrade.
# The records are invented and have no proof of a person.
cmake_policy(SET CMP0054 NEW)

# Copy the review of the fixtures to DIRECTORY as NAME.review.json for PROJECT. The
# results get the digests of this project, so each result is current.
function(cp_review_place directory name project)
  file(COPY "${FIXTURES}/review/" DESTINATION "${directory}"
    PATTERN amp EXCLUDE PATTERN amp.review.json EXCLUDE PATTERN README.md EXCLUDE)
  file(READ "${FIXTURES}/review/amp.review.json" text)
  string(REPLACE "\"project\": \"amp\"" "\"project\": \"${project}\"" text
    "${text}")
  set(file "${directory}/${name}.review.json")
  file(WRITE "${file}" "${text}")
  cp_review_report(report "${file}")
  string(JSON design GET "${report}" rows 0 inputs 0 current)
  string(JSON tool GET "${report}" rows 0 inputs 2 current)
  string(REPLACE
    "521bbadb19c32cd7eb0864d938304d0596881e52b4828dc53c4e6438087bdca6"
    "${design}" text "${text}")
  string(REPLACE
    "e874afa6636851499ccfd37fce608aa6b5e40576524438946b08828150fa1a15"
    "${tool}" text "${text}")
  file(WRITE "${file}" "${text}")
endfunction()

function(cp_review_report out_var file)
  cp_run("${WORK}" out err result "${CLI}" review "${file}")
  cp_assert_eq("${result}" "0" "review of ${file}: ${out}")
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

# The number of the records of a review.
function(cp_review_records out_var file)
  string(REGEX REPLACE "\\.review\\.json$" ".decisions" directory "${file}")
  file(GLOB records "${directory}/*.json")
  list(LENGTH records count)
  set(${out_var} "${count}" PARENT_SCOPE)
endfunction()

# Add a record with ACTION for each named item or row and its digest of now.
function(cp_review_decide file action)
  cp_review_report(report "${file}")
  string(JSON manifest GET "${report}" manifest)
  string(REGEX REPLACE "\\.review\\.json$" ".decisions" directory "${file}")
  get_filename_component(review "${file}" NAME)
  file(MAKE_DIRECTORY "${directory}")
  cp_review_records(count "${file}")
  set(previous "")
  if(count GREATER 0)
    file(SHA256 "${directory}/000${count}.json" previous)
  endif()
  math(EXPR count "${count} + 1")
  set(targets "")
  foreach(id IN LISTS ARGN)
    set(digest "")
    foreach(list IN ITEMS items rows)
      set(key id)
      if(list STREQUAL "rows")
        set(key key)
      endif()
      string(JSON length LENGTH "${report}" ${list})
      math(EXPR last "${length} - 1")
      foreach(i RANGE ${last})
        string(JSON found GET "${report}" ${list} ${i} ${key})
        if(found STREQUAL id)
          string(JSON digest GET "${report}" ${list} ${i} digest)
        endif()
      endforeach()
    endforeach()
    if(digest STREQUAL "")
      cp_fail("${file} has no ${id}")
    endif()
    list(APPEND targets "{\"id\":\"${id}\",\"digest\":\"${digest}\"}")
  endforeach()
  list(JOIN targets "," targets)
  set(more ",\"original\":null,\"risk\":\"\",\"expires\":\"\"")
  if(action STREQUAL "waive")
    set(more ",\"original\":{\"state\":\"fail\",\"reason\":\"above_max\",\"expected\":\"4.75..5.25 V\",\"measured\":\"5.31 V\"},\"risk\":\"invented\",\"expires\":\"2999-12-31\"")
  endif()
  file(WRITE "${directory}/000${count}.json"
    "{\"schema\":\"copperline.decision.v1\",\"sequence\":${count},\"previous\":\"${previous}\",\"review\":\"${review}\",\"action\":\"${action}\",\"stage\":\"schematic\",\"manifest\":\"${manifest}\",\"targets\":[${targets}],\"reviewer\":\"Invented Name\",\"date\":\"2026-12-23\",\"reason\":\"invented\"${more}}")
  cp_review_report(report "${file}")
  cp_json_assert_off("${report}" "decision ${count} of ${file}: ${report}"
    history damaged)
endfunction()

# The effects of one list of the report as "id=effect" texts.
function(cp_review_effects out_var json index list)
  set(found "")
  string(JSON length LENGTH "${json}" affected_approvals ${index} ${list})
  if(length GREATER 0)
    math(EXPR last "${length} - 1")
    foreach(i RANGE ${last})
      string(JSON id GET "${json}" affected_approvals ${index} ${list} ${i} id)
      string(JSON effect GET "${json}" affected_approvals ${index} ${list} ${i}
        effect)
      list(APPEND found "${id}=${effect}")
    endforeach()
  endif()
  set(${out_var} "${found}" PARENT_SCOPE)
endfunction()
