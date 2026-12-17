include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/invalid-input")
cp_make_empty("${base}")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out1 err1 res1
  inspect "${base}/missing-project")
cp_expect_error("${res1}" "${out1}" "2" "invalid_input" "missing_project"
  "missing project")

cp_make_empty("${base}/empty-project")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/empty-project")
cp_expect_error("${res2}" "${out2}" "2" "invalid_input" "missing_project"
  "directory without project")

cp_prepare_project("${base}/bad-pro")
file(WRITE "${base}/bad-pro/inspect-mini.kicad_pro" "{ bad json\n")
cp_snapshot("${base}/bad-pro" bad_pro_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out3 err3 res3
  inspect "${base}/bad-pro")
cp_expect_error("${res3}" "${out3}" "2" "invalid_input" "malformed_project"
  "malformed project json")
cp_snapshot("${base}/bad-pro" bad_pro_after)
cp_assert_unchanged("${bad_pro_before}" "${bad_pro_after}" "malformed project preservation")

cp_prepare_project("${base}/bad-sch")
file(WRITE "${base}/bad-sch/inspect-mini.kicad_sch" "(kicad_sch (version 20260306)\n")
cp_snapshot("${base}/bad-sch" bad_sch_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out4 err4 res4
  inspect "${base}/bad-sch")
cp_expect_error("${res4}" "${out4}" "2" "invalid_input" "malformed_sheet"
  "malformed schematic")
cp_snapshot("${base}/bad-sch" bad_sch_after)
cp_assert_unchanged("${bad_sch_before}" "${bad_sch_after}" "malformed sheet preservation")

cp_prepare_project("${base}/missing-sheet")
file(REMOVE "${base}/missing-sheet/power.kicad_sch")
cp_snapshot("${base}/missing-sheet" missing_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out5 err5 res5
  inspect "${base}/missing-sheet")
cp_expect_error("${res5}" "${out5}" "2" "invalid_input" "missing_sheet"
  "missing child sheet")
cp_snapshot("${base}/missing-sheet" missing_after)
cp_assert_unchanged("${missing_before}" "${missing_after}" "missing sheet preservation")

cp_prepare_project("${base}/escape")
file(READ "${base}/escape/inspect-mini.kicad_sch" content)
string(REPLACE "\"power.kicad_sch\"" "\"../evil.kicad_sch\"" content "${content}")
file(WRITE "${base}/escape/inspect-mini.kicad_sch" "${content}")
cp_snapshot("${base}/escape" escape_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out6 err6 res6
  inspect "${base}/escape")
cp_expect_error("${res6}" "${out6}" "2" "invalid_input" "path_escape"
  "path escape")
cp_snapshot("${base}/escape" escape_after)
cp_assert_unchanged("${escape_before}" "${escape_after}" "path escape preservation")

cp_prepare_project("${base}/bad-profile")
file(WRITE "${base}/bad-profile/copperline-toolchain.json" "{ bad\n")
cp_snapshot("${base}/bad-profile" profile_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out7 err7 res7
  inspect "${base}/bad-profile")
cp_expect_error("${res7}" "${out7}" "2" "invalid_input" "invalid_profile"
  "invalid recorded profile")
cp_snapshot("${base}/bad-profile" profile_after)
cp_assert_unchanged("${profile_before}" "${profile_after}" "invalid profile preservation")

cp_prepare_project("${base}/symlink-sheet")
file(READ "${base}/symlink-sheet/power.kicad_sch" child_sheet)
file(WRITE "${base}/outside-sheet.kicad_sch" "${child_sheet}")
file(REMOVE "${base}/symlink-sheet/power.kicad_sch")
file(CREATE_LINK "${base}/outside-sheet.kicad_sch"
  "${base}/symlink-sheet/power.kicad_sch" SYMBOLIC RESULT sheet_link_result)
if(sheet_link_result STREQUAL "0")
  cp_snapshot("${base}/symlink-sheet" symlink_before)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_link err_link res_link
    inspect "${base}/symlink-sheet")
  cp_expect_error("${res_link}" "${out_link}" "2" "invalid_input" "path_escape"
    "symlink sheet escape")
  cp_snapshot("${base}/symlink-sheet" symlink_after)
  cp_assert_unchanged("${symlink_before}" "${symlink_after}" "symlink sheet preservation")
else()
  message(STATUS "SKIP symlink sheet escape: file(CREATE_LINK SYMBOLIC) result '${sheet_link_result}' on this host")
endif()

cp_prepare_project("${base}/symlink-profile")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/outside-profile.json" ONLY_IF_DIFFERENT)
file(CREATE_LINK "${base}/outside-profile.json"
  "${base}/symlink-profile/copperline-toolchain.json" SYMBOLIC RESULT profile_link_result)
if(profile_link_result STREQUAL "0")
  cp_snapshot("${base}/symlink-profile" symlink_profile_before)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_profile err_profile res_profile
    inspect "${base}/symlink-profile")
  cp_expect_error("${res_profile}" "${out_profile}" "2" "invalid_input" "path_escape"
    "symlink profile escape")
  cp_snapshot("${base}/symlink-profile" symlink_profile_after)
  cp_assert_unchanged("${symlink_profile_before}" "${symlink_profile_after}"
    "symlink profile preservation")
else()
  message(STATUS "SKIP symlink profile escape: file(CREATE_LINK SYMBOLIC) result '${profile_link_result}' on this host")
endif()

cp_prepare_project("${base}/usage-project")
cp_snapshot("${base}/usage-project" usage_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out8 err8 res8 inspect)
cp_expect_error("${res8}" "${out8}" "2" "invalid_input" "usage" "missing path")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out9 err9 res9
  inspect "${base}/usage-project" --bogus)
cp_expect_error("${res9}" "${out9}" "2" "invalid_input" "usage" "unknown option")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out10 err10 res10
  inspect "${base}/usage-project" --part R1 --net VCC)
cp_expect_error("${res10}" "${out10}" "2" "invalid_input" "usage" "both selections")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out11 err11 res11
  inspect "${base}/usage-project" --part --net VCC)
cp_expect_error("${res11}" "${out11}" "2" "invalid_input" "usage" "missing part value")
cp_snapshot("${base}/usage-project" usage_after)
cp_assert_unchanged("${usage_before}" "${usage_after}" "usage preservation")

string(ASCII 195 169 nonascii_suffix)
set(nonascii_path "${base}/nonascii-${nonascii_suffix}")
cp_prepare_project("${nonascii_path}")
cp_snapshot("${nonascii_path}" nonascii_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out12 err12 res12
  inspect "${nonascii_path}" --part R1)
cp_expect_error("${res12}" "${out12}" "2" "invalid_input" "usage"
  "non-ASCII project path")
cp_snapshot("${nonascii_path}" nonascii_after)
cp_assert_unchanged("${nonascii_before}" "${nonascii_after}"
  "non-ASCII path preservation")

cp_prepare_project("${base}/ascii-project-nonascii-file")
file(RENAME "${base}/ascii-project-nonascii-file/inspect-mini.kicad_pro"
  "${base}/ascii-project-nonascii-file/inspect-mini-${nonascii_suffix}.kicad_pro")
cp_snapshot("${base}/ascii-project-nonascii-file" nonascii_file_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out13 err13 res13
  inspect "${base}/ascii-project-nonascii-file" --part R1)
cp_expect_error("${res13}" "${out13}" "2" "invalid_input"
  "invalid_project_path" "non-ASCII project file name")
cp_snapshot("${base}/ascii-project-nonascii-file" nonascii_file_after)
cp_assert_unchanged("${nonascii_file_before}" "${nonascii_file_after}"
  "non-ASCII file name preservation")
message(STATUS "PASS installed_invalid_input")
