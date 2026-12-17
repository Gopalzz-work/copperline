include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/limits")
cp_make_empty("${base}")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")

cp_prepare_project("${base}/nested")
string(REPEAT "(" 40 open)
string(REPEAT ")" 40 close)
file(WRITE "${base}/nested/inspect-mini.kicad_sch"
  "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n(x ${open}${close})\n)\n")
cp_snapshot("${base}/nested" nested_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out1 err1 res1
  inspect "${base}/nested")
cp_expect_error("${res1}" "${out1}" "2" "invalid_input" "limit_exceeded"
  "excessive nesting")
cp_snapshot("${base}/nested" nested_after)
cp_assert_unchanged("${nested_before}" "${nested_after}" "nesting preservation")

cp_prepare_project("${base}/oversized")
string(REPEAT " " 140000 padding)
file(APPEND "${base}/oversized/inspect-mini.kicad_sch" "${padding}")
cp_snapshot("${base}/oversized" over_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/oversized")
cp_expect_error("${res2}" "${out2}" "2" "invalid_input" "limit_exceeded"
  "oversized sheet")
cp_snapshot("${base}/oversized" over_after)
cp_assert_unchanged("${over_before}" "${over_after}" "oversized preservation")

cp_prepare_project("${base}/many-parts")
set(content "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n")
foreach(i RANGE 1 130)
  string(APPEND content
    "(symbol (lib_id \"Device:R\") (property \"Reference\" \"R${i}\") (property \"Value\" \"1k\") (uuid \"u${i}\"))\n")
endforeach()
string(APPEND content ")\n")
file(WRITE "${base}/many-parts/inspect-mini.kicad_sch" "${content}")
cp_snapshot("${base}/many-parts" parts_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out3 err3 res3
  inspect "${base}/many-parts")
cp_expect_error("${res3}" "${out3}" "2" "invalid_input" "limit_exceeded"
  "too many parts")
cp_snapshot("${base}/many-parts" parts_after)
cp_assert_unchanged("${parts_before}" "${parts_after}" "parts limit preservation")

# JSON nesting depth 33 (root object plus 32 arrays) exceeds the 32-level budget.
cp_prepare_project("${base}/json-deep")
set(json "{\"meta\":{\"version\":3},\"x\":[")
foreach(i RANGE 1 31)
  string(APPEND json "[")
endforeach()
string(APPEND json "0")
foreach(i RANGE 1 31)
  string(APPEND json "]")
endforeach()
string(APPEND json "]}\n")
file(WRITE "${base}/json-deep/inspect-mini.kicad_pro" "${json}")
cp_snapshot("${base}/json-deep" json_deep_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out4 err4 res4
  inspect "${base}/json-deep" --part R1)
cp_expect_error("${res4}" "${out4}" "2" "invalid_input" "limit_exceeded"
  "project JSON nesting limit")
cp_snapshot("${base}/json-deep" json_deep_after)
cp_assert_unchanged("${json_deep_before}" "${json_deep_after}"
  "JSON nesting preservation")

# JSON nesting depth 32 (root object plus 31 arrays) remains valid.
cp_prepare_project("${base}/json-deep-ok")
set(json_ok "{\"meta\":{\"version\":3},\"x\":[")
foreach(i RANGE 1 30)
  string(APPEND json_ok "[")
endforeach()
string(APPEND json_ok "0")
foreach(i RANGE 1 30)
  string(APPEND json_ok "]")
endforeach()
string(APPEND json_ok "]}\n")
file(WRITE "${base}/json-deep-ok/inspect-mini.kicad_pro" "${json_ok}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out5 err5 res5
  inspect "${base}/json-deep-ok" --part R1)
cp_assert_eq("${res5}" "0" "JSON nesting 32 exit (${err5})")
cp_json_assert_on("${out5}" "JSON nesting 32 ok" "ok")

# Recorded profile JSON nesting depth 33 is also limit_exceeded.
cp_prepare_recorded_project("${base}/profile-deep")
set(profile "{\"schema\":\"copperline.toolchain.v1\",\"extra\":[")
foreach(i RANGE 1 31)
  string(APPEND profile "[")
endforeach()
string(APPEND profile "0")
foreach(i RANGE 1 31)
  string(APPEND profile "]")
endforeach()
string(APPEND profile "]}\n")
file(WRITE "${base}/profile-deep/copperline-toolchain.json" "${profile}")
cp_snapshot("${base}/profile-deep" profile_deep_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out6 err6 res6
  inspect "${base}/profile-deep" --part R1)
cp_expect_error("${res6}" "${out6}" "2" "invalid_input" "limit_exceeded"
  "recorded profile JSON nesting limit")
cp_snapshot("${base}/profile-deep" profile_deep_after)
cp_assert_unchanged("${profile_deep_before}" "${profile_deep_after}"
  "profile JSON nesting preservation")

# Exactly 128 directory entries remain inside the scan budget.
cp_prepare_project("${base}/entries-ok")
foreach(i RANGE 1 125)
  file(WRITE "${base}/entries-ok/file-${i}.txt" "x\n")
endforeach()
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_ok err_ok res_ok
  inspect "${base}/entries-ok" --part R1)
cp_assert_eq("${res_ok}" "0" "128 directory entries exit (${err_ok})")
cp_json_assert_on("${out_ok}" "128 directory entries ok" "ok")

# More than 128 directory entries exceed the documented scan budget.
cp_prepare_project("${base}/many-entries")
file(REMOVE "${base}/many-entries/inspect-mini.kicad_pro")
foreach(i RANGE 1 130)
  file(WRITE "${base}/many-entries/file-${i}.txt" "x\n")
endforeach()
file(COPY_FILE "${FIXTURES}/inspect-mini/inspect-mini.kicad_pro"
  "${base}/many-entries/inspect-mini.kicad_pro")
cp_snapshot("${base}/many-entries" many_entries_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out7 err7 res7
  inspect "${base}/many-entries" --part R1)
cp_expect_error("${res7}" "${out7}" "2" "invalid_input" "limit_exceeded"
  "directory scan budget")
cp_snapshot("${base}/many-entries" many_entries_after)
cp_assert_unchanged("${many_entries_before}" "${many_entries_after}"
  "directory scan preservation")

# Symbol instance nesting above 15 levels exceeds the S-expression budget.
cp_prepare_project("${base}/instance-deep")
set(deep_sheet "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n")
string(APPEND deep_sheet "(symbol (lib_id \"Device:R\") (property \"Reference\" \"R1\") (instances ")
foreach(i RANGE 1 16)
  string(APPEND deep_sheet "(")
endforeach()
string(APPEND deep_sheet "0")
foreach(i RANGE 1 16)
  string(APPEND deep_sheet ")")
endforeach()
string(APPEND deep_sheet ")))\n)\n")
file(WRITE "${base}/instance-deep/inspect-mini.kicad_sch" "${deep_sheet}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out8 err8 res8
  inspect "${base}/instance-deep" --part R1)
cp_expect_error("${res8}" "${out8}" "2" "invalid_input" "limit_exceeded"
  "instance nesting limit")

# More than 8 candidate installations stop at the candidate budget.
cp_prepare_recorded_project("${base}/many-installs")
set(many_path "")
foreach(i RANGE 1 8)
  cp_install_stub("${base}/install-${i}" "11.0.0"
    "0123456789abcdef0123456789abcdef01234567")
  if(NOT "${many_path}" STREQUAL "")
    string(APPEND many_path "${CP_PATH_SEP}")
  endif()
  string(APPEND many_path "${base}/install-${i}/bin")
endforeach()
cp_install_stub("${base}/install-9" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
string(APPEND many_path "${CP_PATH_SEP}${base}/install-9/bin")
string(REPLACE ";" "\\;" many_path_env "PATH=${many_path}")
cp_snapshot("${base}/many-installs" many_installs_before)
cp_run("${base}/cwd" out_many err_many res_many
  "${CMAKE_COMMAND}" -E env
  "${many_path_env}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/many-installs" --part R1)
cp_expect_error("${res_many}" "${out_many}" "2" "invalid_input" "limit_exceeded"
  "candidate installation limit")
cp_snapshot("${base}/many-installs" many_installs_after)
cp_assert_unchanged("${many_installs_before}" "${many_installs_after}"
  "candidate installation preservation")

# Long PATH entries of 1022 and 1023 characters stay bounded in discovery.
if(WIN32)
  set(long_abs "C:/")
else()
  set(long_abs "/")
endif()
foreach(entry_len 1022 1023)
  if(WIN32)
    math(EXPR tail_len "${entry_len} - 3")
  else()
    math(EXPR tail_len "${entry_len} - 1")
  endif()
  string(REPEAT "a" ${tail_len} long_tail)
  set(long_path "${long_abs}${long_tail}")
  string(LENGTH "${long_path}" observed_len)
  cp_assert_eq("${observed_len}" "${entry_len}" "long PATH length")
  cp_run("${base}/cwd" out9 err9 res9
    "${CMAKE_COMMAND}" -E env
    "PATH=${long_path}"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/json-deep-ok" --part R1)
  cp_assert_eq("${res9}" "0" "long PATH entry ${entry_len} exit (${err9})")
  cp_json_assert_on("${out9}" "long PATH entry ${entry_len} ok" "ok")
  cp_json_assert_match("${out9}" "stub/bin/kicad-cli"
    "long PATH entry ${entry_len} selected stub"
    "toolchain" "selected" "cli")
endforeach()
# Keep a 1023-character path for the KICAD_SHARE boundary checks.

cp_run("${base}/cwd" out10 err10 res10
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${long_path}"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/json-deep-ok" --part R1)
cp_assert_eq("${res10}" "7" "long KICAD_SHARE exit")
cp_json_assert_eq("${out10}" "environment" "long KICAD_SHARE category"
  "error" "category")

# Create a canonical 1023-character directory where the host permits it.
set(long_dir "")
if(UNIX)
  file(REAL_PATH "${base}" real_base)
  set(long_dir "${real_base}/L")
  string(LENGTH "${long_dir}" current_len)
  while(current_len LESS 1023)
    math(EXPR left "1023 - ${current_len}")
    if(left GREATER 241)
      set(piece_len 200)
    else()
      math(EXPR piece_len "${left} - 1")
    endif()
    if(piece_len LESS 1)
      set(piece_len 1)
    endif()
    string(REPEAT "d" ${piece_len} piece)
    set(long_dir "${long_dir}/${piece}")
    string(LENGTH "${long_dir}" current_len)
  endwhile()
  if(current_len EQUAL 1023)
    file(MAKE_DIRECTORY "${long_dir}")
  else()
    set(long_dir "")
  endif()
endif()
if(UNIX AND NOT "${long_dir}" STREQUAL "" AND IS_DIRECTORY "${long_dir}")
  file(COPY_FILE "${FIXTURES}/inspect-mini/inspect-mini.kicad_pro"
    "${long_dir}/inspect-mini.kicad_pro")
  file(SHA256 "${long_dir}/inspect-mini.kicad_pro" long_project_before)
  cp_run("${base}/cwd" out11 err11 res11
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${long_dir}" --part R1)
  cp_expect_error("${res11}" "${out11}" "2" "invalid_input"
    "invalid_project_path" "canonical 1023 directory")
  file(SHA256 "${long_dir}/inspect-mini.kicad_pro" long_project_after)
  cp_assert_eq("${long_project_after}" "${long_project_before}"
    "canonical 1023 directory preservation")
  cp_run("${base}/cwd" out12 err12 res12
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${long_dir}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/json-deep-ok" --part R1)
  cp_expect_error("${res12}" "${out12}" "7" "environment" "unreadable_library"
    "existing 1023 KICAD_SHARE")
else()
  message(STATUS "SKIP canonical 1023 directory checks on this platform; unit_path_join covers the boundary with guard bytes")
endif()

message(STATUS "PASS installed_limits")
