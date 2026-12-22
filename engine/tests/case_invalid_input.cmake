cmake_policy(SET CMP0054 NEW)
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
# The POSIX adapter passes UTF-8 paths unchanged. The Windows adapter does not.
if(WIN32)
  cp_expect_error("${res12}" "${out12}" "2" "invalid_input" "usage"
    "non-ASCII project path")
else()
  cp_assert_eq("${res12}" "0" "non-ASCII project path exit (${out12})")
  cp_json_assert_eq("${out12}" "10k" "non-ASCII project path" "selection" "value")
  string(ASCII 194 133 control_suffix)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out12 err12 res12
    inspect "${nonascii_path}${control_suffix}" --part R1)
  cp_expect_error("${res12}" "${out12}" "2" "invalid_input" "usage"
    "control character in a path")
endif()
cp_snapshot("${nonascii_path}" nonascii_after)
cp_assert_unchanged("${nonascii_before}" "${nonascii_after}"
  "non-ASCII path preservation")

cp_prepare_project("${base}/ascii-project-nonascii-file")
file(RENAME "${base}/ascii-project-nonascii-file/inspect-mini.kicad_pro"
  "${base}/ascii-project-nonascii-file/inspect-mini-${nonascii_suffix}.kicad_pro")
cp_snapshot("${base}/ascii-project-nonascii-file" nonascii_file_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out13 err13 res13
  inspect "${base}/ascii-project-nonascii-file" --part R1)
if(WIN32)
  cp_expect_error("${res13}" "${out13}" "2" "invalid_input"
    "invalid_project_path" "non-ASCII project file name")
else()
  cp_expect_error("${res13}" "${out13}" "2" "invalid_input"
    "missing_sheet" "non-ASCII project file name without its sheet")
endif()
cp_snapshot("${base}/ascii-project-nonascii-file" nonascii_file_after)
cp_assert_unchanged("${nonascii_file_before}" "${nonascii_file_after}"
  "non-ASCII file name preservation")

# UTF-8 validation applies to ignored JSON and schematic strings.
cp_prepare_project("${base}/utf8-project-invalid")
file(COPY_FILE "${FIXTURES}/encoding/project-invalid-utf8.json"
  "${base}/utf8-project-invalid/inspect-mini.kicad_pro" ONLY_IF_DIFFERENT)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u1 err_u1 res_u1
  inspect "${base}/utf8-project-invalid" --part R1)
cp_expect_error("${res_u1}" "${out_u1}" "2" "invalid_input" "malformed_project"
  "invalid utf8 ignored project string")
cp_prepare_project("${base}/utf8-project-valid")
file(COPY_FILE "${FIXTURES}/encoding/project-valid-utf8.json"
  "${base}/utf8-project-valid/inspect-mini.kicad_pro" ONLY_IF_DIFFERENT)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u2 err_u2 res_u2
  inspect "${base}/utf8-project-valid" --part R1)
cp_assert_eq("${res_u2}" "0" "valid utf8 ignored project string (${err_u2})")
cp_json_assert_on("${out_u2}" "valid utf8 ignored project ok" "ok")
cp_prepare_project("${base}/utf8-sheet-invalid")
file(COPY_FILE "${FIXTURES}/encoding/sheet-invalid-utf8.kicad_sch"
  "${base}/utf8-sheet-invalid/inspect-mini.kicad_sch" ONLY_IF_DIFFERENT)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u3 err_u3 res_u3
  inspect "${base}/utf8-sheet-invalid" --part R1)
cp_expect_error("${res_u3}" "${out_u3}" "2" "invalid_input" "malformed_sheet"
  "invalid utf8 ignored schematic string")
cp_prepare_project("${base}/utf8-sheet-valid")
file(COPY_FILE "${FIXTURES}/encoding/sheet-valid-utf8.kicad_sch"
  "${base}/utf8-sheet-valid/inspect-mini.kicad_sch" ONLY_IF_DIFFERENT)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u4 err_u4 res_u4
  inspect "${base}/utf8-sheet-valid")
cp_assert_eq("${res_u4}" "0" "valid utf8 ignored schematic string (${err_u4})")
cp_json_assert_on("${out_u4}" "valid utf8 ignored schematic ok" "ok")
cp_json_assert_eq("${out_u4}" "1" "valid utf8 sheet count"
  "project" "sheet_count")

# JSON key boundaries, schema isolation and duplicate queried keys.
cp_prepare_project("${base}/dotted-project")
file(WRITE "${base}/dotted-project/inspect-mini.kicad_pro"
  "{\"meta.version\":3}\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_k1 err_k1 res_k1
  inspect "${base}/dotted-project")
cp_expect_error("${res_k1}" "${out_k1}" "2" "invalid_input"
  "malformed_project" "dotted project key substitute")
cp_prepare_project("${base}/project-unknown-fields")
file(WRITE "${base}/project-unknown-fields/inspect-mini.kicad_pro"
  "{\"meta\":{\"version\":3},\"schema\":123,\"build\":{\"version\":false}}\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_k2 err_k2 res_k2
  inspect "${base}/project-unknown-fields" --part R1)
cp_assert_eq("${res_k2}" "0" "project unknown fields (${err_k2})")
cp_json_assert_on("${out_k2}" "project unknown fields ok" "ok")
cp_prepare_project("${base}/dup-meta-project")
file(WRITE "${base}/dup-meta-project/inspect-mini.kicad_pro"
  "{\"meta\":{\"version\":3},\"meta\":{}}\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_k3 err_k3 res_k3
  inspect "${base}/dup-meta-project")
cp_expect_error("${res_k3}" "${out_k3}" "2" "invalid_input"
  "malformed_project" "duplicate meta container")
cp_prepare_project("${base}/dup-leaf-project")
file(WRITE "${base}/dup-leaf-project/inspect-mini.kicad_pro"
  "{\"meta\":{\"version\":3,\"version\":null}}\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_k4 err_k4 res_k4
  inspect "${base}/dup-leaf-project")
cp_expect_error("${res_k4}" "${out_k4}" "2" "invalid_input"
  "malformed_project" "duplicate meta.version null")

# Recorded profile: unknown fields ignored, dotted substitutes and mixed-case
# fingerprints rejected even with an explicit KICAD_CLI override.
cp_prepare_project("${base}/profile-unknown")
file(WRITE "${base}/profile-unknown/copperline-toolchain.json"
  "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"build\":{\"version\":\"10.0.8\",\"commit\":\"e432beac2668303194ba2040274f9e5efe773fc0\"},\"libraries\":{\"symbols\":{\"fingerprint\":\"fnv1a64:017782bc0b8fe57c\"},\"footprints\":{\"fingerprint\":\"fnv1a64:ac4e8c6b11d70a54\"}},\"meta\":{\"version\":\"note\"},\"extra\":true}\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_p1 err_p1 res_p1
  inspect "${base}/profile-unknown" --part R1)
cp_assert_eq("${res_p1}" "0" "profile unknown fields (${err_p1})")
cp_json_assert_eq("${out_p1}" "machine_setting" "profile unknown selection"
  "toolchain" "selection_reason")
cp_json_assert_eq("${out_p1}" "kicad-10" "profile unknown recorded id"
  "toolchain" "recorded" "profile_id")
cp_json_assert_eq("${out_p1}" "10.0.8" "profile unknown recorded version"
  "toolchain" "recorded" "build" "version")
cp_prepare_project("${base}/profile-dotted")
file(WRITE "${base}/profile-dotted/copperline-toolchain.json"
  "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"build.version\":\"10.0.8\",\"build.commit\":\"e432beac2668303194ba2040274f9e5efe773fc0\",\"libraries.symbols.fingerprint\":\"fnv1a64:017782bc0b8fe57c\",\"libraries.footprints.fingerprint\":\"fnv1a64:ac4e8c6b11d70a54\"}\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_p2 err_p2 res_p2
  inspect "${base}/profile-dotted")
cp_expect_error("${res_p2}" "${out_p2}" "2" "invalid_input" "invalid_profile"
  "dotted profile keys")
file(READ "${FIXTURES}/toolchain-recorded.json" recorded_json)
string(REPLACE "fnv1a64:017782bc0b8fe57c" "fnv1a64:017782bc0b8fe57C"
  mixed_symbols "${recorded_json}")
cp_prepare_project("${base}/profile-mixed-symbols")
file(WRITE "${base}/profile-mixed-symbols/copperline-toolchain.json"
  "${mixed_symbols}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_p3 err_p3 res_p3
  inspect "${base}/profile-mixed-symbols" --part R1)
cp_expect_error("${res_p3}" "${out_p3}" "2" "invalid_input" "invalid_profile"
  "mixed-case symbols fingerprint")
string(REPLACE "fnv1a64:ac4e8c6b11d70a54" "fnv1a64:ac4e8c6b11d70A54"
  mixed_footprints "${recorded_json}")
cp_prepare_project("${base}/profile-mixed-footprints")
file(WRITE "${base}/profile-mixed-footprints/copperline-toolchain.json"
  "${mixed_footprints}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_p4 err_p4 res_p4
  inspect "${base}/profile-mixed-footprints" --part R1)
cp_expect_error("${res_p4}" "${out_p4}" "2" "invalid_input" "invalid_profile"
  "mixed-case footprints fingerprint")
cp_prepare_project("${base}/profile-canonical")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/profile-canonical/copperline-toolchain.json" ONLY_IF_DIFFERENT)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_p5 err_p5 res_p5
  inspect "${base}/profile-canonical" --part R1)
cp_assert_eq("${res_p5}" "0" "canonical profile fingerprints (${err_p5})")

# Duplicate root UUIDs are rejected before full parse acceptance.
cp_prepare_project("${base}/duplicate-root-uuid")
file(WRITE "${base}/duplicate-root-uuid/inspect-mini.kicad_sch"
  "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\") (uuid \"22222222-2222-4222-8222-222222222222\") (symbol (lib_id \"Device:R\") (property \"Reference\" \"R1\") (property \"Value\" \"1k\") (uuid \"aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa\") (instances (project \"inspect-mini\" (path \"/22222222-2222-4222-8222-222222222222\" (reference \"R1\") (unit 1))))))\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_d1 err_d1 res_d1
  inspect "${base}/duplicate-root-uuid" --part R1)
cp_expect_error("${res_d1}" "${out_d1}" "2" "invalid_input" "malformed_sheet"
  "duplicate root uuid")

# Net option values starting with '-' remain valid net names.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n1 err_n1 res_n1
  inspect "${base}/usage-project" --net)
cp_expect_error("${res_n1}" "${out_n1}" "2" "invalid_input" "usage"
  "missing net value")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n2 err_n2 res_n2
  inspect "${base}/usage-project" --net VCC --net SIGNAL)
cp_expect_error("${res_n2}" "${out_n2}" "2" "invalid_input" "usage"
  "duplicate net option")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n3 err_n3 res_n3
  inspect "${base}/usage-project" --net --part R1)
cp_expect_error("${res_n3}" "${out_n3}" "2" "invalid_input" "usage"
  "missing net value before option")

# --circuit-json is a known option; --net cannot consume it as a value.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n4 err_n4 res_n4
  inspect "${base}/usage-project" --net --circuit-json)
cp_expect_error("${res_n4}" "${out_n4}" "2" "invalid_input" "usage"
  "net consumes circuit-json option")
cp_json_assert_eq("${out_n4}" "copperline.inspect.v1"
  "net circuit-json schema" "schema")
cp_json_assert_eq("${out_n4}" "inspect" "net circuit-json operation"
  "operation")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n5 err_n5 res_n5
  inspect --net --circuit-json "${base}/usage-project")
cp_expect_error("${res_n5}" "${out_n5}" "2" "invalid_input" "usage"
  "circuit-json consumed as net before project")
cp_json_assert_eq("${out_n5}" "copperline.inspect.v1"
  "net circuit-json before project schema" "schema")
cp_json_assert_eq("${out_n5}" "inspect"
  "net circuit-json before project operation" "operation")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n6 err_n6 res_n6
  inspect --net --circuit-json "${FIXTURES}/circuit-json/dual-follower.json")
cp_expect_error("${res_n6}" "${out_n6}" "2" "invalid_input" "usage"
  "circuit-json consumed as net before file")
cp_json_assert_eq("${out_n6}" "copperline.inspect.v1"
  "net circuit-json before file schema" "schema")
cp_json_assert_eq("${out_n6}" "inspect"
  "net circuit-json before file operation" "operation")

# Display names that start with '-' remain valid net values.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n7 err_n7 res_n7
  inspect "${base}/usage-project" --net -5V)
cp_assert_eq("${res_n7}" "0" "dash net query exit (${err_n7})")
cp_json_assert_eq("${out_n7}" "copperline.inspect.v1" "dash net schema"
  "schema")
cp_json_assert_on("${out_n7}" "dash net ok" "ok")
cp_json_assert_eq("${out_n7}" "-5V" "dash net query" "selection" "query")

# Windows case-sensitive sibling directories must not compare equal when
# confining sheet resolution.
if(WIN32)
  set(case_parent "${base}/case-sensitive")
  file(MAKE_DIRECTORY "${case_parent}")
  file(TO_NATIVE_PATH "${case_parent}" case_parent_native)
  execute_process(COMMAND fsutil file setCaseSensitiveInfo
      "${case_parent_native}" enable
    RESULT_VARIABLE case_enable_result OUTPUT_QUIET ERROR_VARIABLE case_enable_error)
  if(NOT case_enable_result EQUAL 0)
    message(FATAL_ERROR "Cannot enable case-sensitive test directory: ${case_enable_error}")
  endif()
  cp_prepare_project("${case_parent}/Project")
  file(MAKE_DIRECTORY "${case_parent}/project/sub")
  file(WRITE "${case_parent}/project/sub/leaf.kicad_sch" [=[(kicad_sch
	(version 20260306)
	(uuid "88888888-8888-4888-8888-888888888888")
	(label "EXTERNAL_NET"
		(at 10 10 0)
		(uuid "99999999-9999-4999-8999-999999999999")
		(effects (font (size 1.27 1.27)))
	)
)
]=])
  file(READ "${case_parent}/Project/inspect-mini.kicad_sch" case_root_sheet)
  string(REPLACE "\"power.kicad_sch\"" "\"sub/leaf.kicad_sch\""
    case_root_sheet "${case_root_sheet}")
  file(WRITE "${case_parent}/Project/inspect-mini.kicad_sch" "${case_root_sheet}")
  file(TO_NATIVE_PATH "${case_parent}/Project/sub" case_link_native)
  file(TO_NATIVE_PATH "${case_parent}/project/sub" case_target_native)
  execute_process(COMMAND cmd /c mklink /J "${case_link_native}"
      "${case_target_native}"
    RESULT_VARIABLE case_junction_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT case_junction_result EQUAL 0)
    message(FATAL_ERROR "Cannot create case-sensitive test junction")
  endif()
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd"
    out_cs err_cs res_cs inspect "${case_parent}/Project" --part R1)
  execute_process(COMMAND cmd /c rmdir "${case_link_native}"
    RESULT_VARIABLE case_remove_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT case_remove_result EQUAL 0)
    message(FATAL_ERROR "Cannot remove case-sensitive test junction")
  endif()
  cp_expect_error("${res_cs}" "${out_cs}" "2" "invalid_input" "path_escape"
    "case-sensitive sibling sheet escape")
endif()

# Unreadable project directory is an input error, not missing_project.
if(UNIX AND NOT WIN32)
  execute_process(COMMAND id -u OUTPUT_VARIABLE unreadable_uid
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT unreadable_uid STREQUAL "0")
    cp_prepare_project("${base}/unreadable-directory")
    execute_process(COMMAND chmod 000 "${base}/unreadable-directory"
      RESULT_VARIABLE chmod_result)
    if(NOT chmod_result EQUAL 0)
      message(FATAL_ERROR "Cannot remove directory permissions for test")
    endif()
    cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_r1 err_r1 res_r1
      inspect "${base}/unreadable-directory")
    execute_process(COMMAND chmod 700 "${base}/unreadable-directory")
    cp_expect_error("${res_r1}" "${out_r1}" "2" "invalid_input"
      "unreadable_project" "unreadable project directory")
  else()
    message(STATUS "SKIP unreadable project directory as root; hosted non-root job covers it")
  endif()
endif()

# Shared error-report helper rejects an omitted recovery field.
set(recovery_test_dir "${base}/recovery-helper")
file(MAKE_DIRECTORY "${recovery_test_dir}")
set(recovery_missing "${recovery_test_dir}/missing.cmake")
file(WRITE "${recovery_missing}"
  "include(\"${SCRIPTS}/test_helpers.cmake\")\ncp_expect_error(\"2\" \"{\\\"ok\\\":false,\\\"error\\\":{\\\"category\\\":\\\"invalid_input\\\",\\\"reason\\\":\\\"usage\\\"}}\" \"2\" \"invalid_input\" \"usage\" \"missing recovery\")\n")
cp_run("${base}/cwd" out_rec1 err_rec1 res_rec1
  "${CMAKE_COMMAND}" -P "${recovery_missing}")
cp_assert_eq("${res_rec1}" "1" "cp_expect_error missing recovery exit")
cp_assert_match("${err_rec1}" "missing recovery: error.recovery lookup failed"
  "cp_expect_error missing recovery diagnostic")
set(recovery_numeric "${recovery_test_dir}/numeric.cmake")
file(WRITE "${recovery_numeric}"
  "include(\"${SCRIPTS}/test_helpers.cmake\")\ncp_expect_error(\"2\" \"{\\\"ok\\\":false,\\\"error\\\":{\\\"category\\\":\\\"invalid_input\\\",\\\"reason\\\":\\\"usage\\\",\\\"recovery\\\":42}}\" \"2\" \"invalid_input\" \"usage\" \"numeric recovery\")\n")
cp_run("${base}/cwd" out_rec3 err_rec3 res_rec3
  "${CMAKE_COMMAND}" -P "${recovery_numeric}")
cp_assert_eq("${res_rec3}" "1" "cp_expect_error numeric recovery exit")
cp_assert_match("${err_rec3}" "recovery must be a nonempty JSON string"
  "cp_expect_error numeric recovery diagnostic")
set(recovery_valid "${recovery_test_dir}/valid.cmake")
file(WRITE "${recovery_valid}"
  "include(\"${SCRIPTS}/test_helpers.cmake\")\ncp_expect_error(\"2\" \"{\\\"ok\\\":false,\\\"error\\\":{\\\"category\\\":\\\"invalid_input\\\",\\\"reason\\\":\\\"usage\\\",\\\"recovery\\\":\\\"Run inspect with a project path.\\\"}}\" \"2\" \"invalid_input\" \"usage\" \"valid recovery\")\n")
cp_run("${base}/cwd" out_rec2 err_rec2 res_rec2
  "${CMAKE_COMMAND}" -P "${recovery_valid}")
cp_assert_eq("${res_rec2}" "0" "cp_expect_error valid recovery (${err_rec2})")
message(STATUS "PASS installed_invalid_input")
