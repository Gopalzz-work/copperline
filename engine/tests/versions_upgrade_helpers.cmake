# The board in "copperline upgrade" (#76) with two stubs, for the cases
# installed_versions_upgrade*. Each stub answers the design rules check of the board
# of the project with a report that KiCad wrote before. A case changes one answer at
# a time. The cases are separate, because one case for all needed more than half of
# its time limit on Windows.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/versions-upgrade")
set(cli "${CLI}")
set(old_version 10.0.8)
set(old_commit e432beac2668303194ba2040274f9e5efe773fc0)
set(new_version 10.0.9)
set(new_commit dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3)
include("${SCRIPTS}/upgrade_helpers.cmake" NO_POLICY_SCOPE)
# Windows gives a new program the value of ProgramW6432 as ProgramFiles, so the
# KiCad of the host can be in the list, with the version and the commit of the new
# stub.
set(selected "${base}/new/bin/kicad-cli${EXE_SUFFIX}")
set(name dual-follower)

# KiCad ignores the first five checks by default. For each of the others its
# report does not say if it examined an object. So an upgrade is ready without a
# review only if the project itself ignores all of them.
set(silent_checks unresolved_variable lib_footprint_mismatch generic_warning
  generic_error silk_over_copper silk_edge_clearance silk_overlap text_height
  text_thickness diff_pair_gap_out_of_range mirrored_text_on_front_layer
  nonmirrored_text_on_back_layer missing_tuning_profile track_on_post_machined_layer
  connection_width microvia_drill_out_of_range)
set(default_checks missing_courtyard track_not_centered_on_via
  tuning_profile_track_geometries footprint_filters_mismatch footprint_type_mismatch)

# The project ignores these checks, and so do both builds. Each file has one change
# for all checks, because a change of a file needs much time on Windows.
function(ignore_checks)
  set(severities "")
  set(ignored "")
  foreach(check IN LISTS ARGN)
    string(PREPEND severities "\"${check}\": \"ignore\", ")
    if(NOT check IN_LIST default_checks)
      string(PREPEND ignored "{\"description\": \"off\", \"key\": \"${check}\"}, ")
    endif()
  endforeach()
  cp_schem_edit("${amp}/${name}.kicad_pro" "\"rule_severities\": {"
    "\"rule_severities\": {${severities}")
  foreach(build IN ITEMS old new)
    cp_schem_edit("${base}/${build}/bin/answers/board.json" "\"ignored_checks\": ["
      "\"ignored_checks\": [${ignored}")
  endforeach()
endfunction()

# The board of the proof fixture with one custom rule and the library of its
# footprints. The two findings are warnings of a check that examined each track.
# The project ignores each check that KiCad does not do completely, except the
# checks in the arguments.
function(fresh_board)
  fresh_all()
  file(REMOVE_RECURSE "${copy}")
  file(COPY_FILE "${FIXTURES}/board-proof/proof.kicad_pcb" "${amp}/${name}.kicad_pcb")
  file(WRITE "${amp}/${name}.kicad_dru"
    "(version 1)\n(rule wide\n\t(constraint track_width (min 0.1mm)))\n")
  file(WRITE "${amp}/fp-lib-table"
    "(fp_lib_table\n\t(version 7)\n\t(lib (name \"proof\") (type \"KiCad\") (uri \"\${KIPRJMOD}/proof.pretty\") (options \"\") (descr \"\"))\n)\n")
  file(WRITE "${amp}/proof.pretty/R.kicad_mod"
    "(footprint \"R\"\n\t(version 20260206)\n\t(generator \"pcbnew\")\n\t(generator_version \"10.0\")\n\t(layer \"F.Cu\")\n)\n")
  cp_schem_edit("${amp}/${name}.kicad_pro" "\"board\": {}"
    "\"board\": {\"design_settings\": {\"rules\": {}, \"rule_severities\": {\"clearance\": \"error\"}}}")
  foreach(build IN ITEMS old new)
    cp_schem_edit("${base}/${build}/bin/answers/board.json" "\"type\": \"lib_footprint_issues\""
      "\"type\": \"track_dangling\"")
  endforeach()
  set(checks ${default_checks} ${silent_checks})
  if(ARGN)
    list(REMOVE_ITEM checks ${ARGN})
  endif()
  ignore_checks(${checks})
endfunction()

function(edit_report build from to)
  cp_schem_edit("${base}/${build}/bin/answers/board.json" "${from}" "${to}")
endfunction()

# Add findings to the report of one build. Each one has its own object.
set(finding_type clearance)
function(add_findings build count description)
  set(items "")
  foreach(index RANGE 1 ${count})
    math(EXPR id "${index}+100")
    string(APPEND items "{\"description\": \"${description}\", \"items\": [{\"description\": \"Track\", \"pos\": {\"x\": 1.0, \"y\": 2.0}, \"uuid\": \"44444444-0000-4000-8000-000000009${id}\"}], \"severity\": \"error\", \"type\": \"${finding_type}\"}, ")
  endforeach()
  edit_report("${build}" "\"violations\": [" "\"violations\": [${items}")
endfunction()

# The numbers of the comparison: same, changed, new, resolved and unknown.
function(counts label)
  set(got "")
  foreach(kind IN ITEMS same changed new resolved unknown)
    string(JSON value GET "${out}" board findings ${kind})
    list(APPEND got "${value}")
  endforeach()
  cp_assert_eq("${got}" "${ARGN}" "${label}: findings")
endfunction()

function(summary label text)
  string(JSON value GET "${out}" summary)
  cp_assert_match("${value}" "${text}" "${label}: summary")
endfunction()

# KiCad does not examine a part of the board, for the same reason in both builds.
# The comparison is not complete, and the report names each reason. The last
# argument is another value of "change".
function(same_reason label kind check)
  set(change same)
  if(ARGN)
    set(change "${ARGN}")
  endif()
  command("${label}" 3 needs_review amp)
  cp_json_assert_off("${out}" "${label}" board complete)
  cp_json_assert_eq("${out}" "0" "${label}" board new_problems)
  cp_json_assert_off("${out}" "${label}" board differences_cut)
  summary("${label}" "comparison of the board is not complete, so a difference can be missing\\.")
  string(JSON count LENGTH "${out}" board differences)
  set(found "")
  if(count GREATER 0)
    math(EXPR last "${count}-1")
    foreach(index RANGE ${last})
      foreach(member IN ITEMS kind check change)
        string(JSON ${member}_got ERROR_VARIABLE ignored GET "${out}" board differences ${index} ${member})
      endforeach()
      list(APPEND found "${kind_got}|${check_got}|${change_got}")
    endforeach()
  endif()
  if(NOT "${kind}|${check}|${change}" IN_LIST found)
    cp_fail("${label}: the reason is not in '${found}'")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The report names a check that did not examine all objects, with the reason of
# each build.
function(unexamined label check before after)
  string(JSON count LENGTH "${out}" board unexamined_checks)
  set(found "")
  if(count GREATER 0)
    math(EXPR last "${count}-1")
    foreach(index RANGE ${last})
      string(JSON item GET "${out}" board unexamined_checks ${index})
      string(JSON key GET "${item}" check)
      if(key STREQUAL check)
        string(JSON left GET "${item}" before)
        string(JSON right GET "${item}" after)
        set(found "${left}|${right}")
      endif()
    endforeach()
  endif()
  cp_assert_eq("${found}" "${before}|${after}" "${label}: ${check}")
endfunction()
