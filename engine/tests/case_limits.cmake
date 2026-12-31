cmake_policy(SET CMP0054 NEW)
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
# The schematic generator writes a sheet of up to 16 MiB.
file(SIZE "${base}/oversized/inspect-mini.kicad_sch" sheet_size)
math(EXPR sheet_rest "16777216-${sheet_size}")
string(REPEAT " " ${sheet_rest} padding)
file(APPEND "${base}/oversized/inspect-mini.kicad_sch" "${padding}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_max err_max res_max
  inspect "${base}/oversized" --part R1)
cp_assert_eq("${res_max}" "0" "16 MiB sheet exit (${out_max}${err_max})")
set(padding " ")
file(APPEND "${base}/oversized/inspect-mini.kicad_sch" "${padding}")
cp_snapshot("${base}/oversized" over_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/oversized")
cp_expect_error("${res2}" "${out2}" "2" "invalid_input" "limit_exceeded"
  "oversized sheet")
cp_snapshot("${base}/oversized" over_after)
cp_assert_unchanged("${over_before}" "${over_after}" "oversized preservation")

# 2,048 parts are the graphical units that the generator can place.
function(cp_write_many destination count kind)
  cp_prepare_project("${destination}")
  set(content "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n")
  foreach(i RANGE 1 ${count})
    if(kind STREQUAL "part")
      string(APPEND content
        "(symbol (lib_id \"Device:R\") (property \"Reference\" \"R${i}\") (property \"Value\" \"1k\") (uuid \"u${i}\"))\n")
    elseif(kind STREQUAL "net")
      string(APPEND content "(global_label \"N${i}\")\n")
    else()
      string(APPEND content "(sheet (uuid \"s${i}\") (property \"Sheetname\" \"S${i}\") (property \"Sheetfile\" \"child.kicad_sch\"))\n")
    endif()
  endforeach()
  file(WRITE "${destination}/inspect-mini.kicad_sch" "${content})\n")
  file(WRITE "${destination}/child.kicad_sch"
    "(kicad_sch (version 20260306) (uuid \"22222222-2222-4222-8222-222222222222\"))\n")
endfunction()
foreach(row "part|2048|parts_count" "net|1024|nets_count" "sheet|255|sheet_count")
  string(REPLACE "|" ";" fields "${row}")
  list(GET fields 0 kind)
  list(GET fields 1 most)
  list(GET fields 2 counter)
  cp_write_many("${base}/most-${kind}" ${most} ${kind})
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_most err_most
    res_most inspect "${base}/most-${kind}")
  cp_assert_eq("${res_most}" "0" "most ${kind} exit (${out_most}${err_most})")
  if(kind STREQUAL "sheet")
    math(EXPR most "${most}+1")
  endif()
  cp_json_assert_eq("${out_most}" "${most}" "most ${kind}" "project" "${counter}")
  math(EXPR over "${most}+1")
  cp_write_many("${base}/over-${kind}" ${over} ${kind})
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_over err_over
    res_over inspect "${base}/over-${kind}")
  cp_expect_error("${res_over}" "${out_over}" "2" "invalid_input"
    "limit_exceeded" "too many ${kind}")
endforeach()
cp_write_many("${base}/many-parts" 2049 part)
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

# These budgets are for discovery, so a KiCad of the host stays a candidate.
cp_show_host_kicad()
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

# Exactly 8 candidate installations stay inside the candidate budget.
cp_prepare_recorded_project("${base}/eight-installs")
set(standard_candidates 0)
if(NOT WIN32)
  if(NOT EXISTS "${DISCOVERY_PROBE}")
    message(FATAL_ERROR "Missing POSIX discovery probe executable: ${DISCOVERY_PROBE}")
  endif()
  cp_run("${base}/cwd" out_std err_std res_std
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" --discover)
  cp_assert_eq("${res_std}" "0"
    "standard discovery count exit (${err_std})")
  if(NOT "${out_std}" MATCHES "discovered=([0-9]+)")
    message(FATAL_ERROR "Standard discovery count missing: ${out_std}")
  endif()
  set(standard_candidates "${CMAKE_MATCH_1}")
endif()
if(standard_candidates GREATER 7)
  message(FATAL_ERROR "Unexpected standard KiCad candidate count: ${standard_candidates}")
endif()
math(EXPR path_candidates "8 - ${standard_candidates}")
if(path_candidates LESS 1)
  message(FATAL_ERROR "No PATH candidate budget remains: ${path_candidates}")
endif()
set(eight_path "")
foreach(i RANGE 1 ${path_candidates})
  if(i EQUAL path_candidates)
    cp_install_stub("${base}/eight-${i}" "10.0.8"
      "e432beac2668303194ba2040274f9e5efe773fc0")
  else()
    cp_install_stub("${base}/eight-${i}" "11.0.0"
      "0123456789abcdef0123456789abcdef01234567")
  endif()
  if(NOT "${eight_path}" STREQUAL "")
    string(APPEND eight_path "${CP_PATH_SEP}")
  endif()
  string(APPEND eight_path "${base}/eight-${i}/bin")
endforeach()
string(REPLACE ";" "\\;" eight_env "PATH=${eight_path}")
if(WIN32)
  if(NOT EXISTS "${DISCOVERY_PROBE}")
    message(FATAL_ERROR "Missing Windows discovery probe executable: ${DISCOVERY_PROBE}")
  endif()
  cp_run("${base}/cwd" out_eight err_eight res_eight
    "${CMAKE_COMMAND}" -E env
    "${eight_env}"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${base}/empty" "${base}/eight-installs")
  cp_assert_eq("${res_eight}" "0" "eight candidate installations exit (${err_eight})")
  cp_assert_match("${out_eight}" "available=8"
    "eight candidate installations reported")
  cp_assert_match("${out_eight}" "reason=single_available"
    "eight candidate selection reason")
  cp_assert_match("${out_eight}" "selected=.*eight-${path_candidates}/bin/kicad-cli"
    "eight candidate selected stub")
else()
  cp_run("${base}/cwd" out_eight err_eight res_eight
    "${CMAKE_COMMAND}" -E env
    "${eight_env}"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/eight-installs" --part R1)
  cp_assert_eq("${res_eight}" "0" "eight candidate installations exit (${err_eight})")
  cp_json_assert_on("${out_eight}" "eight candidate installations ok" "ok")
  cp_json_length("${out_eight}" eight_avail "toolchain" "available")
  cp_assert_eq("${eight_avail}" "8" "eight candidate installations reported")
  cp_json_assert_eq("${out_eight}" "recorded_profile"
    "eight candidate selection reason" "toolchain" "selection_reason")
  cp_json_assert_match("${out_eight}" "eight-${path_candidates}/bin/kicad-cli"
    "eight candidate selected stub" "toolchain" "selected" "cli")
endif()

# Two PATH aliases to one canonical installation count as one candidate.
if(UNIX AND NOT WIN32)
  set(alias_base "${base}/alias-dedup")
  cp_install_stub("${alias_base}/target" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  file(MAKE_DIRECTORY "${alias_base}/a/bin" "${alias_base}/b/bin")
  file(COPY_FILE "${alias_base}/target/bin/stub-version.txt"
    "${alias_base}/a/bin/stub-version.txt" ONLY_IF_DIFFERENT)
  file(COPY_FILE "${alias_base}/target/bin/stub-commit.txt"
    "${alias_base}/a/bin/stub-commit.txt" ONLY_IF_DIFFERENT)
  file(COPY_FILE "${alias_base}/target/bin/stub-version.txt"
    "${alias_base}/b/bin/stub-version.txt" ONLY_IF_DIFFERENT)
  file(COPY_FILE "${alias_base}/target/bin/stub-commit.txt"
    "${alias_base}/b/bin/stub-commit.txt" ONLY_IF_DIFFERENT)
  cp_require_symlink("${alias_base}/target/bin/kicad-cli"
    "${alias_base}/a/bin/kicad-cli" "alias dedup first link")
  cp_require_symlink("${alias_base}/target/bin/kicad-cli"
    "${alias_base}/b/bin/kicad-cli" "alias dedup second link")
  cp_prepare_recorded_project("${alias_base}/project")
  set(alias_path "${alias_base}/a/bin${CP_PATH_SEP}${alias_base}/b/bin")
  string(REPLACE ";" "\\;" alias_env "PATH=${alias_path}")
  cp_run("${base}/cwd" out_alias err_alias res_alias
    "${CMAKE_COMMAND}" -E env
    "${alias_env}"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${alias_base}/project" --part R1)
  cp_assert_eq("${res_alias}" "0" "alias dedup exit (${err_alias})")
  cp_json_assert_eq("${out_alias}" "recorded_profile"
    "alias dedup selection reason" "toolchain" "selection_reason")
  cp_json_length("${out_alias}" avail_alias "toolchain" "available")
  set(target_count 0)
  if(avail_alias GREATER 0)
    math(EXPR last_alias "${avail_alias}-1")
    foreach(i RANGE 0 ${last_alias})
      string(JSON cli GET "${out_alias}" "toolchain" "available" ${i} "cli")
      if(cli MATCHES "/alias-dedup/target/bin/kicad-cli$")
        math(EXPR target_count "${target_count}+1")
      endif()
    endforeach()
  endif()
  cp_assert_eq("${target_count}" "1" "canonical alias deduplicated")
endif()

cp_hide_host_kicad()

# --- The PATH budget ---
# The search reads 1024 entries and 32766 bytes. A PATH above one of these
# limits stops the command, because an entry that is not read can have another
# KiCad. A valid KICAD_CLI selects the KiCad, so no PATH stops the command then.
set(path_most 1024)
math(EXPR path_over "${path_most}+1")
set(path_root "/")
if(WIN32)
  set(path_root "C:/")
endif()
cp_install_stub("${base}/stub-explicit" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
set(path_cli "${base}/stub-explicit/bin/kicad-cli${EXE_SUFFIX}")
cp_prepare_recorded_project("${base}/path-recorded")
cp_prepare_project("${base}/path-plain")

# count entries that do not exist, and entry at place. Place 1 is the first one.
function(cp_path_entries out_var count place entry)
  set(text "")
  foreach(i RANGE 1 ${count})
    if(i GREATER 1)
      string(APPEND text "${CP_PATH_SEP}")
    endif()
    if(i EQUAL place)
      string(APPEND text "${entry}")
    else()
      string(APPEND text "${path_root}cp-none-${i}")
    endif()
  endforeach()
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(cp_path_run path cli)
  string(REPLACE ";" "\\;" path_env "PATH=${path}")
  cp_run("${base}/cwd" out err result
    "${CMAKE_COMMAND}" -E env
    "${path_env}"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${cli}"
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" ${ARGN})
  set(out "${out}" PARENT_SCOPE)
  set(err "${err}" PARENT_SCOPE)
  set(result "${result}" PARENT_SCOPE)
endfunction()

function(cp_path_accept label path cli reason selected)
  cp_path_run("${path}" "${cli}" inspect "${base}/path-recorded" --part R1)
  cp_assert_eq("${result}" "0" "${label}: exit (${err}) ${out}")
  cp_json_assert_on("${out}" "${label}: ok" "ok")
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason"
    "toolchain" "selection_reason")
  cp_json_assert_match("${out}" "/limits/${selected}/bin/kicad-cli"
    "${label}: selected" "toolchain" "selected" "cli")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The recovery text names the settings that remove the limit.
function(cp_path_refuse label path)
  cp_path_run("${path}" "" inspect "${base}/path-recorded" --part R1)
  cp_expect_error("${result}" "${out}" "2" "invalid_input" "limit_exceeded"
    "${label}")
  cp_json_assert_match("${out}" "PATH" "${label}: message" "error" "message")
  cp_json_assert_match("${out}" "^Set KICAD_CLI .*1024 .*32766 "
    "${label}: recovery" "error" "recovery")
endfunction()

cp_snapshot("${base}/path-recorded" path_before)
foreach(count 64 65 85 ${path_most} ${path_over})
  math(EXPR middle "(${count}+1)/2")
  foreach(place 1 ${middle} ${count})
    set(label "${count} PATH entries, KiCad in entry ${place}")
    cp_path_entries(path ${count} ${place} "${base}/stub/bin")
    if(count GREATER path_most)
      cp_path_refuse("${label}" "${path}")
    else()
      cp_path_accept("${label}" "${path}" "" "recorded_profile" "stub")
    endif()
    cp_path_accept("${label}, with KICAD_CLI" "${path}" "${path_cli}"
      "machine_setting" "stub-explicit")
  endforeach()
endforeach()

# Two installations stay ambiguous, also in the first and the last entry.
cp_path_entries(path ${path_most} ${path_most} "${base}/stub/bin")
string(REPLACE "${path_root}cp-none-1${CP_PATH_SEP}"
  "${base}/stub-explicit/bin${CP_PATH_SEP}" path "${path}")
cp_path_run("${path}" "" inspect "${base}/path-plain" --part R1)
cp_expect_error("${result}" "${out}" "7" "environment" "ambiguous_toolchain"
  "two installations in ${path_most} PATH entries")
# A recorded build stays binding. The last entry does not have it.
cp_install_stub("${base}/stub-other" "10.0.9"
  "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
cp_path_entries(path ${path_most} ${path_most} "${base}/stub-other/bin")
cp_path_run("${path}" "" inspect "${base}/path-recorded" --part R1)
cp_expect_error("${result}" "${out}" "7" "environment" "recorded_missing"
  "recorded build absent in ${path_most} PATH entries")

# A KICAD_CLI that names no file does not become a limit error.
cp_path_entries(path ${path_over} 1 "${base}/stub/bin")
cp_path_run("${path}" "${base}/missing-bin/kicad-cli${EXE_SUFFIX}"
  inspect "${base}/path-recorded" --part R1)
cp_expect_error("${result}" "${out}" "7" "environment" "missing_cli"
  "missing KICAD_CLI above the PATH limit")
# An upgrade compares all installations, so KICAD_CLI does not remove its limit.
cp_path_run("${path}" "${path_cli}" upgrade "${base}/path-recorded")
cp_expect_error("${result}" "${out}" "2" "invalid_input" "limit_exceeded"
  "upgrade above the PATH limit")
cp_json_assert_match("${out}" "^Keep PATH .*1024 .*32766 "
  "upgrade above the PATH limit: recovery" "error" "recovery")
cp_assert_absent("${base}/path-recorded.copperline-upgrade"
  "upgrade above the PATH limit")

# More than 8 installations do not stop a command with KICAD_CLI.
cp_path_accept("nine installations with KICAD_CLI" "${many_path}"
  "${path_cli}" "machine_setting" "stub-explicit")

# Empty entries do not count. A relative, a missing, a too long and an equal
# entry count, and they do not stop the search. Windows permits quotes.
string(REPEAT "${CP_PATH_SEP}" 1100 path)
string(REPEAT "a" 5000 long_tail)
set(entry "${base}/stub/bin")
if(WIN32)
  set(entry "\"${base}/stub/bin\"")
endif()
string(APPEND path "bin${CP_PATH_SEP}${path_root}cp-none${CP_PATH_SEP}"
  "${path_root}${long_tail}${CP_PATH_SEP}${base}/empty${CP_PATH_SEP}"
  "${base}/empty${CP_PATH_SEP}${entry}${CP_PATH_SEP}${entry}")
cp_path_accept("unusual PATH entries" "${path}" "" "recorded_profile" "stub")
string(REGEX MATCHALL "\"cli\":\"[^\"]*/limits/stub/bin/" found "${out}")
list(LENGTH found count)
cp_assert_eq("${count}" "2" "an equal entry gives no second candidate")
string(REPEAT "${base}/stub/bin${CP_PATH_SEP}" 200 path)
cp_path_accept("200 equal PATH entries" "${path}" "" "recorded_profile" "stub")
string(REPEAT "/a${CP_PATH_SEP}" ${path_over} path)
cp_path_refuse("${path_over} equal PATH entries" "${path}")

# The length of PATH. The command line of Windows has a limit too, so a test there
# gives a longer PATH in another way, below.
set(path_lengths 8191 8192 32766 32767)
if(WIN32)
  set(path_lengths 8191 8192 30000)
endif()
foreach(length IN LISTS path_lengths)
  set(tail "${CP_PATH_SEP}${base}/stub/bin")
  string(LENGTH "${tail}" rest)
  math(EXPR rest "${length}-${rest}")
  string(REPEAT "p" 499 unit)
  string(REPEAT "${unit}${CP_PATH_SEP}" 70 path)
  string(SUBSTRING "${path}" 0 ${rest} path)
  string(APPEND path "${tail}")
  string(LENGTH "${path}" observed_len)
  cp_assert_eq("${observed_len}" "${length}" "PATH length")
  if(length GREATER 32766)
    cp_path_refuse("PATH of ${length} bytes" "${path}")
  else()
    cp_path_accept("PATH of ${length} bytes" "${path}" "" "recorded_profile"
      "stub")
  endif()
  cp_path_accept("PATH of ${length} bytes with KICAD_CLI" "${path}"
    "${path_cli}" "machine_setting" "stub-explicit")
endforeach()
# A program can start another one with a longer PATH than the 32766 characters
# that Windows can read. A program that needs a runtime library from PATH does not
# start then (0xc0000017), so only a build with a static runtime can do this test.
set(long_path "${WIN32}")
if(WIN32)
  file(STRINGS "${CLI}" runtime LIMIT_COUNT 1
    REGEX "([Vv][Cc][Rr][Uu][Nn][Tt][Ii][Mm][Ee]140|ucrtbase)[Dd]?[.]dll")
  if(NOT runtime STREQUAL "")
    message(STATUS "No test of a long PATH: the runtime is not static")
    set(long_path OFF)
  endif()
endif()
if(long_path)
  file(MAKE_DIRECTORY "${base}/long-path")
  foreach(length 32766 32767 32768 65536)
    foreach(cli "" "${path_cli}")
      set(label "PATH of ${length} characters, KICAD_CLI '${cli}'")
      set(start "${CMAKE_COMMAND}" -E env "ProgramFiles=${base}/empty"
        "KICAD_CLI=${cli}" "KICAD_SHARE=" "COPPERLINE_KICAD_TIMEOUT_MS="
        "${STUB_EXE}" --with-path ${length} "${base}/stub/bin" "${CLI}")
      set(output "${base}/stub/share/kicad/new")
      cp_run("${base}/cwd" out err result ${start} inspect
        "${base}/path-recorded")
      if(length GREATER 32766 AND cli STREQUAL "")
        cp_expect_error("${result}" "${out}" "2" "invalid_input"
          "limit_exceeded" "${label}")
      else()
        cp_assert_eq("${result}" "0" "${label}: exit (${err}) ${out}")
      endif()
      set(reason invalid_destination)
      if(length GREATER 32766)
        set(reason limit_exceeded)
      endif()
      cp_run("${base}/cwd" out err result ${start} roundtrip
        "${base}/path-recorded" --copy "${output}")
      cp_expect_error("${result}" "${out}" "2" "invalid_input" "${reason}"
        "${label}: copy")
      cp_assert_absent("${output}" "${label}")
    endforeach()
  endforeach()
endif()
cp_snapshot("${base}/path-recorded" path_after)
cp_assert_unchanged("${path_before}" "${path_after}" "PATH budget preservation")

# Windows standard-root discovery honors the 128-entry directory budget.
if(WIN32)
  if(NOT EXISTS "${DISCOVERY_PROBE}")
    message(FATAL_ERROR "Missing Windows discovery probe executable: ${DISCOVERY_PROBE}")
  endif()
  set(icacls_exe "$ENV{SystemRoot}/System32/icacls.exe")
  set(whoami_exe "$ENV{SystemRoot}/System32/whoami.exe")
  cp_install_stub("${base}/denied-explicit" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  set(denied_root "${base}/progfiles-denied/KiCad")
  file(MAKE_DIRECTORY "${denied_root}")
  execute_process(COMMAND "${whoami_exe}"
    RESULT_VARIABLE whoami_result OUTPUT_VARIABLE denied_user
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(NOT whoami_result EQUAL 0 OR denied_user STREQUAL "")
    message(FATAL_ERROR "Cannot resolve current Windows user for denied-directory fixture")
  endif()
  execute_process(COMMAND "${icacls_exe}" "${denied_root}" /deny
      "${denied_user}:(OI)(CI)(RD)"
    RESULT_VARIABLE deny_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT deny_result EQUAL 0)
    message(FATAL_ERROR "Cannot deny directory listing on ${denied_root}")
  endif()
  cp_prepare_project("${base}/denied-project")
  cp_run("${base}/cwd" out_deny_explicit err_deny_explicit res_deny_explicit
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI=${base}/denied-explicit/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/denied-explicit/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${base}/progfiles-denied" "${base}/denied-project")
  cp_run("${base}/cwd" out_deny_auto err_deny_auto res_deny_auto
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${base}/progfiles-denied" "${base}/denied-project")
  execute_process(COMMAND "${icacls_exe}" "${denied_root}" /remove:d "${denied_user}"
    RESULT_VARIABLE undeny_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT undeny_result EQUAL 0)
    message(FATAL_ERROR "Cannot restore directory permissions on ${denied_root}")
  endif()
  cp_assert_eq("${res_deny_explicit}" "0"
    "explicit override bypasses denied discovery (${err_deny_explicit})")
  cp_assert_match("${out_deny_explicit}" "reason=machine_setting"
    "explicit override denied discovery selection reason")
  cp_assert_eq("${res_deny_auto}" "7"
    "denied discovery without override exit (${err_deny_auto})")
  cp_assert_match("${out_deny_auto}" "category=environment"
    "denied discovery category")
  cp_assert_match("${out_deny_auto}" "reason=unreadable_directory"
    "denied discovery reason")

  cp_prepare_project("${base}/win-discovery")
  set(win_kicad "${base}/progfiles/KiCad")
  file(MAKE_DIRECTORY "${win_kicad}")
  foreach(i RANGE 1 40)
    file(MAKE_DIRECTORY "${win_kicad}/a${i}")
  endforeach()
  cp_install_stub("${win_kicad}/zz-kicad" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  if(NOT EXISTS "${DISCOVERY_PROBE}")
    message(FATAL_ERROR "Missing Windows discovery probe executable: ${DISCOVERY_PROBE}")
  endif()
  cp_run("${base}/cwd" out_win err_win res_win
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${base}/progfiles" "${base}/win-discovery")
  cp_assert_eq("${res_win}" "0"
    "Windows discovery after 32 entries exit (${err_win})")
  cp_assert_match("${out_win}" "selected=.*zz-kicad/bin/kicad-cli"
    "Windows discovery selected candidate")
  cp_assert_match("${out_win}" "reason=single_available"
    "Windows discovery selection reason")

  cp_prepare_project("${base}/win-discovery-many")
  set(win_many_kicad "${base}/progfiles-many/KiCad")
  file(MAKE_DIRECTORY "${win_many_kicad}")
  foreach(i RANGE 1 130)
    file(MAKE_DIRECTORY "${win_many_kicad}/a${i}")
  endforeach()
  cp_install_stub("${win_many_kicad}/zz-kicad" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  cp_run("${base}/cwd" out_win_many err_win_many res_win_many
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${base}/progfiles-many" "${base}/win-discovery-many")
  cp_assert_eq("${res_win_many}" "2"
    "Windows discovery directory budget exit (${err_win_many})")
  cp_assert_match("${out_win_many}" "category=invalid_input"
    "Windows discovery directory budget category")
  cp_assert_match("${out_win_many}" "reason=limit_exceeded"
    "Windows discovery directory budget reason")

  # Windows ProgramFiles/KiCad entry names honor the 127-byte and 128-byte limits.
  # The other directories have short names, so that the paths have less than 260
  # characters.
  string(REPEAT "n" 127 win_pf_name_ok)
  string(REPEAT "m" 128 win_pf_name_over)
  cp_prepare_project("${base}/win-name-discovery")
  set(win_pf_ok "${WORK}/o/KiCad")
  file(MAKE_DIRECTORY "${win_pf_ok}/${win_pf_name_ok}/bin")
  configure_file("${STUB_EXE}"
    "${win_pf_ok}/${win_pf_name_ok}/bin/kicad-cli${EXE_SUFFIX}" COPYONLY)
  file(WRITE "${win_pf_ok}/${win_pf_name_ok}/bin/stub-version.txt" "10.0.8\n")
  file(WRITE "${win_pf_ok}/${win_pf_name_ok}/bin/stub-commit.txt"
    "e432beac2668303194ba2040274f9e5efe773fc0\n")
  cp_run("${base}/cwd" out_pf_ok err_pf_ok res_pf_ok
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${WORK}/o" "${base}/win-name-discovery")
  cp_assert_eq("${res_pf_ok}" "0"
    "Windows ProgramFiles 127-byte entry exit (${err_pf_ok})")
  cp_assert_match("${out_pf_ok}" "ok=true"
    "Windows ProgramFiles 127-byte entry ok")
  cp_assert_match("${out_pf_ok}" "reason=single_available"
    "Windows ProgramFiles 127-byte entry reason")
  cp_assert_match("${out_pf_ok}" "selected=.*/o/KiCad/"
    "Windows ProgramFiles 127-byte entry selected candidate")

  set(win_pf_over "${WORK}/m/KiCad")
  file(MAKE_DIRECTORY "${win_pf_over}/${win_pf_name_over}/bin")
  configure_file("${STUB_EXE}"
    "${win_pf_over}/${win_pf_name_over}/bin/kicad-cli${EXE_SUFFIX}" COPYONLY)
  file(WRITE "${win_pf_over}/${win_pf_name_over}/bin/stub-version.txt" "10.0.8\n")
  file(WRITE "${win_pf_over}/${win_pf_name_over}/bin/stub-commit.txt"
    "e432beac2668303194ba2040274f9e5efe773fc0\n")
  cp_run("${base}/cwd" out_pf_over err_pf_over res_pf_over
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI="
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${DISCOVERY_PROBE}" "${WORK}/m" "${base}/win-name-discovery")
  cp_assert_eq("${res_pf_over}" "2"
    "Windows ProgramFiles 128-byte entry exit (${err_pf_over})")
  cp_assert_match("${out_pf_over}" "category=invalid_input"
    "Windows ProgramFiles 128-byte entry category")
  cp_assert_match("${out_pf_over}" "reason=limit_exceeded"
    "Windows ProgramFiles 128-byte entry reason")
endif()

# Field lengths at the accepted maximum succeed and one byte over is a limit.
function(cp_write_limit_sheet name lib_id reference value footprint inst_path sheet_file)
  cp_prepare_project("${base}/${name}")
  set(content "(kicad_sch\n\t(version 20260306)\n\t(uuid \"11111111-1111-4111-8111-111111111111\")\n")
  if(NOT "${lib_id}" STREQUAL "")
    string(APPEND content "\t(symbol\n\t\t(lib_id \"${lib_id}\")\n\t\t(property \"Reference\" \"${reference}\")\n\t\t(property \"Value\" \"${value}\")\n\t\t(property \"Footprint\" \"${footprint}\")\n\t\t(uuid \"aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa\")\n")
    if(NOT "${inst_path}" STREQUAL "")
      string(APPEND content "\t\t(instances\n\t\t\t(project \"inspect-mini\"\n\t\t\t\t(path \"${inst_path}\"\n\t\t\t\t\t(reference \"R1\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n")
    endif()
    string(APPEND content "\t)\n")
  endif()
  if(NOT "${sheet_file}" STREQUAL "")
    string(APPEND content "\t(sheet\n\t\t(uuid \"22222222-2222-4222-8222-222222222222\")\n\t\t(property \"Sheetname\" \"Power\")\n\t\t(property \"Sheetfile\" \"${sheet_file}\")\n\t)\n")
  endif()
  string(APPEND content ")\n")
  file(WRITE "${base}/${name}/inspect-mini.kicad_sch" "${content}")
endfunction()

string(REPEAT "R" 511 ref_ok)
string(REPEAT "R" 512 ref_over)
string(REPEAT "V" 511 value_ok)
string(REPEAT "V" 512 value_over)
string(REPEAT "L" 248 lib_tail_ok)
string(REPEAT "L" 249 lib_tail_over)
set(lib_ok "Device:${lib_tail_ok}")
set(lib_over "Device:${lib_tail_over}")
string(REPEAT "F" 191 footprint_ok)
string(REPEAT "F" 192 footprint_over)
string(REPEAT "P" 510 path_tail_ok)
string(REPEAT "P" 511 path_tail_over)
set(path_ok "/${path_tail_ok}")
set(path_over "/${path_tail_over}")
string(REPEAT "S" 511 sheet_ok)
string(REPEAT "S" 512 sheet_over)
string(LENGTH "${ref_ok}" ref_ok_len)
string(LENGTH "${lib_ok}" lib_ok_len)
string(LENGTH "${footprint_ok}" footprint_ok_len)
string(LENGTH "${path_ok}" path_ok_len)
string(LENGTH "${sheet_ok}" sheet_ok_len)
cp_assert_eq("${ref_ok_len}" "511" "reference accepted length")
cp_assert_eq("${lib_ok_len}" "255" "lib_id accepted length")
cp_assert_eq("${footprint_ok_len}" "191" "footprint accepted length")
cp_assert_eq("${path_ok_len}" "511" "instance path accepted length")
cp_assert_eq("${sheet_ok_len}" "511" "sheet file accepted length")

cp_write_limit_sheet("field-ref-ok" "Device:R" "${ref_ok}" "1k" "FP" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f1 err_f1 res_f1
  inspect "${base}/field-ref-ok" --part "${ref_ok}")
cp_assert_eq("${res_f1}" "0" "reference at max exit (${err_f1})")
cp_json_assert_eq("${out_f1}" "${ref_ok}" "reference at max value"
  "selection" "reference")

cp_write_limit_sheet("field-value-ok" "Device:R" "R1" "${value_ok}" "FP" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f2 err_f2 res_f2
  inspect "${base}/field-value-ok" --part R1)
cp_assert_eq("${res_f2}" "0" "value at max exit (${err_f2})")
cp_json_assert_eq("${out_f2}" "${value_ok}" "value at max value"
  "selection" "value")

cp_write_limit_sheet("field-footprint-ok" "Device:R" "R1" "1k" "${footprint_ok}" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f3 err_f3 res_f3
  inspect "${base}/field-footprint-ok" --part R1)
cp_assert_eq("${res_f3}" "0" "footprint at max exit (${err_f3})")
cp_json_assert_eq("${out_f3}" "${footprint_ok}" "footprint at max value"
  "selection" "footprint")

cp_write_limit_sheet("field-lib-ok" "${lib_ok}" "R1" "1k" "FP" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f4 err_f4 res_f4
  inspect "${base}/field-lib-ok" --part R1)
cp_assert_eq("${res_f4}" "0" "lib_id at max exit (${err_f4})")
cp_json_assert_eq("${out_f4}" "${lib_ok}" "lib_id at max value"
  "selection" "library_id")

cp_write_limit_sheet("field-path-ok" "Device:R" "R1" "1k" "FP" "${path_ok}" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f5 err_f5 res_f5
  inspect "${base}/field-path-ok" --part R1)
cp_assert_eq("${res_f5}" "0" "instance path at max exit (${err_f5})")
cp_json_assert_on("${out_f5}" "instance path at max ok" "ok")

cp_write_limit_sheet("field-ref-over" "Device:R" "${ref_over}" "1k" "FP" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f6 err_f6 res_f6
  inspect "${base}/field-ref-over" --part R1)
cp_expect_error("${res_f6}" "${out_f6}" "2" "invalid_input" "limit_exceeded"
  "reference over max")

cp_write_limit_sheet("field-value-over" "Device:R" "R1" "${value_over}" "FP" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f7 err_f7 res_f7
  inspect "${base}/field-value-over" --part R1)
cp_expect_error("${res_f7}" "${out_f7}" "2" "invalid_input" "limit_exceeded"
  "value over max")

cp_write_limit_sheet("field-footprint-over" "Device:R" "R1" "1k" "${footprint_over}" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f8 err_f8 res_f8
  inspect "${base}/field-footprint-over" --part R1)
cp_expect_error("${res_f8}" "${out_f8}" "2" "invalid_input" "limit_exceeded"
  "footprint over max")

cp_write_limit_sheet("field-lib-over" "${lib_over}" "R1" "1k" "FP" "" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f9 err_f9 res_f9
  inspect "${base}/field-lib-over" --part R1)
cp_expect_error("${res_f9}" "${out_f9}" "2" "invalid_input" "limit_exceeded"
  "lib_id over max")

cp_write_limit_sheet("field-path-over" "Device:R" "R1" "1k" "FP" "${path_over}" "")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f10 err_f10 res_f10
  inspect "${base}/field-path-over" --part R1)
cp_expect_error("${res_f10}" "${out_f10}" "2" "invalid_input" "limit_exceeded"
  "instance path over max")

cp_write_limit_sheet("field-sheet-over" "" "" "" "" "" "${sheet_over}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f11 err_f11 res_f11
  inspect "${base}/field-sheet-over" --part R1)
cp_expect_error("${res_f11}" "${out_f11}" "2" "invalid_input" "limit_exceeded"
  "sheet file over max")

# Project file and directory entry names: 127 bytes accepted, 128 bytes limit.
string(REPEAT "a" 117 proj_stem_ok)
set(proj_file_ok "${proj_stem_ok}.kicad_pro")
set(sheet_root_ok "${proj_stem_ok}.kicad_sch")
string(REPEAT "b" 118 proj_stem_over)
set(proj_file_over "${proj_stem_over}.kicad_pro")
set(sheet_root_over "${proj_stem_over}.kicad_sch")
string(LENGTH "${proj_file_ok}" proj_file_ok_len)
string(LENGTH "${proj_file_over}" proj_file_over_len)
cp_assert_eq("${proj_file_ok_len}" "127" "accepted project file name length")
cp_assert_eq("${proj_file_over_len}" "128" "overlong project file name length")

cp_prepare_project("${base}/project-name-ok")
file(RENAME "${base}/project-name-ok/inspect-mini.kicad_pro"
  "${base}/project-name-ok/${proj_file_ok}")
file(RENAME "${base}/project-name-ok/inspect-mini.kicad_sch"
  "${base}/project-name-ok/${sheet_root_ok}")
cp_snapshot("${base}/project-name-ok" project_name_ok_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n1 err_n1 res_n1
  inspect "${base}/project-name-ok" --part R1)
cp_assert_eq("${res_n1}" "0"
  "127-byte project file directory exit (${err_n1})")
cp_json_assert_on("${out_n1}" "127-byte project file directory ok" "ok")
cp_json_assert_eq("${out_n1}" "${proj_stem_ok}"
  "127-byte project file directory name" "project" "name")
cp_json_assert_eq("${out_n1}" "${proj_file_ok}"
  "127-byte project file directory file" "project" "project_file")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n2 err_n2 res_n2
  inspect "${base}/project-name-ok/${proj_file_ok}" --part R1)
cp_assert_eq("${res_n2}" "0" "127-byte project file path exit (${err_n2})")
cp_json_assert_on("${out_n2}" "127-byte project file path ok" "ok")
cp_snapshot("${base}/project-name-ok" project_name_ok_after)
cp_assert_unchanged("${project_name_ok_before}" "${project_name_ok_after}"
  "127-byte project name preservation")

cp_prepare_project("${base}/project-name-over")
file(RENAME "${base}/project-name-over/inspect-mini.kicad_pro"
  "${base}/project-name-over/${proj_file_over}")
file(RENAME "${base}/project-name-over/inspect-mini.kicad_sch"
  "${base}/project-name-over/${sheet_root_over}")
cp_snapshot("${base}/project-name-over" project_name_over_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n3 err_n3 res_n3
  inspect "${base}/project-name-over" --part R1)
cp_expect_error("${res_n3}" "${out_n3}" "2" "invalid_input" "limit_exceeded"
  "128-byte project file directory")
cp_snapshot("${base}/project-name-over" project_name_over_after)
cp_assert_unchanged("${project_name_over_before}" "${project_name_over_after}"
  "128-byte project name preservation")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n4 err_n4 res_n4
  inspect "${base}/project-name-over/${proj_file_over}" --part R1)
cp_expect_error("${res_n4}" "${out_n4}" "2" "invalid_input" "limit_exceeded"
  "128-byte project file path")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n5 err_n5 res_n5
  inspect "${base}/project-name-over/${sheet_root_over}" --part R1)
cp_expect_error("${res_n5}" "${out_n5}" "2" "invalid_input" "limit_exceeded"
  "128-byte project sheet path")

string(REPEAT "d" 127 long_dir_ok)
string(REPEAT "d" 128 long_dir_over)
cp_prepare_project("${base}/project-dir-ok")
file(MAKE_DIRECTORY "${base}/project-dir-ok/${long_dir_ok}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n6 err_n6 res_n6
  inspect "${base}/project-dir-ok" --part R1)
cp_assert_eq("${res_n6}" "0" "127-byte directory entry exit (${err_n6})")
cp_json_assert_on("${out_n6}" "127-byte directory entry ok" "ok")
cp_prepare_project("${base}/project-dir-over")
file(MAKE_DIRECTORY "${base}/project-dir-over/${long_dir_over}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_n7 err_n7 res_n7
  inspect "${base}/project-dir-over" --part R1)
cp_expect_error("${res_n7}" "${out_n7}" "2" "invalid_input" "limit_exceeded"
  "128-byte directory entry")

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

# Create a canonical 1023-character directory where the host permits it. On
# hosts with PATH_MAX=1024, files inside it must use relative paths.
function(cp_long_dir_sha256 directory name out_var)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E chdir "${directory}"
      "${CMAKE_COMMAND}" -E sha256sum "${name}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT result EQUAL 0 OR NOT output MATCHES "^([0-9a-fA-F]+)")
    message(FATAL_ERROR "Cannot hash ${name} inside canonical 1023 directory: ${error}")
  endif()
  set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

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
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${long_dir}"
      RESULT_VARIABLE make_result OUTPUT_VARIABLE make_out
      ERROR_VARIABLE make_err)
    if(NOT make_result EQUAL 0)
      message(STATUS "Cannot create canonical 1023 directory on this host: ${make_err}")
      set(long_dir "")
    endif()
  else()
    set(long_dir "")
  endif()
endif()
if(UNIX AND NOT "${long_dir}" STREQUAL "" AND IS_DIRECTORY "${long_dir}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E chdir "${long_dir}"
      "${CMAKE_COMMAND}" -E copy
      "${FIXTURES}/inspect-mini/inspect-mini.kicad_pro" "inspect-mini.kicad_pro"
    RESULT_VARIABLE copy_result OUTPUT_VARIABLE copy_out
    ERROR_VARIABLE copy_err)
  if(NOT copy_result EQUAL 0)
    message(FATAL_ERROR "Cannot place fixture in canonical 1023 directory: ${copy_err}")
  endif()
  cp_long_dir_sha256("${long_dir}" "inspect-mini.kicad_pro" long_project_before)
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
  cp_long_dir_sha256("${long_dir}" "inspect-mini.kicad_pro" long_project_after)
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
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E chdir "${long_dir}"
      "${CMAKE_COMMAND}" -E rm "inspect-mini.kicad_pro"
    RESULT_VARIABLE remove_result OUTPUT_VARIABLE remove_out
    ERROR_VARIABLE remove_err)
  if(NOT remove_result EQUAL 0)
    message(FATAL_ERROR "Cannot remove fixture from canonical 1023 directory: ${remove_err}")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E rm -r "${long_dir}"
    RESULT_VARIABLE rmdir_result OUTPUT_VARIABLE rmdir_out
    ERROR_VARIABLE rmdir_err)
  if(NOT rmdir_result EQUAL 0)
    message(FATAL_ERROR "Cannot remove canonical 1023 directory: ${rmdir_err}")
  endif()
else()
  message(STATUS "SKIP canonical 1023 directory checks on this platform or host; unit_path_join covers the boundary with guard bytes")
endif()

message(STATUS "PASS installed_limits")
