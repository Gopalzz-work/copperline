include("${SCRIPTS}/test_helpers.cmake")
# Script mode leaves CMP0054 unset on CMake 3.x. Evaluate quoted literals as
# literals so the table-kind branch does not depend on the caller CMake version.
cmake_policy(SET CMP0054 NEW)

set(base "${WORK}/s6-unreadable-libraries")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)

cp_install_stub("${base}/stub-symbols" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(REMOVE "${base}/stub-symbols/share/kicad/symbols/Device.kicad_sym")
file(MAKE_DIRECTORY "${base}/stub-symbols/share/kicad/symbols/Device.kicad_sym")
cp_snapshot("${base}/stub-symbols" symbols_stub_before)
cp_run_stub("${base}/stub-symbols" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project")
cp_expect_error("${res}" "${out}" "7" "environment" "unreadable_library"
  "unreadable symbols")
cp_json_find_cli(idx "${out}" "/stub-symbols/bin/kicad-cli")
if(idx LESS 0)
  message(FATAL_ERROR "Expected the symbols stub candidate in available list")
endif()
cp_json_assert_eq("${out}" "unreadable" "symbols status"
  "toolchain" "available" ${idx} "libraries" "symbols" "status")
cp_json_assert_eq("${out}" "ok" "footprints status"
  "toolchain" "available" ${idx} "libraries" "footprints" "status")
cp_snapshot("${base}/stub-symbols" symbols_stub_after)
cp_assert_unchanged("${symbols_stub_before}" "${symbols_stub_after}"
  "unreadable symbols library preservation")

cp_install_stub("${base}/stub-footprints" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(REMOVE "${base}/stub-footprints/share/kicad/footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod")
file(MAKE_DIRECTORY "${base}/stub-footprints/share/kicad/footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod")
cp_snapshot("${base}/stub-footprints" footprints_stub_before)
cp_run_stub("${base}/stub-footprints" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/project")
cp_expect_error("${res2}" "${out2}" "7" "environment" "unreadable_library"
  "unreadable footprints")
cp_json_find_cli(idx2 "${out2}" "/stub-footprints/bin/kicad-cli")
if(idx2 LESS 0)
  message(FATAL_ERROR "Expected the footprints stub candidate in available list")
endif()
cp_json_assert_eq("${out2}" "ok" "symbols status"
  "toolchain" "available" ${idx2} "libraries" "symbols" "status")
cp_json_assert_eq("${out2}" "unreadable" "footprints status"
  "toolchain" "available" ${idx2} "libraries" "footprints" "status")
cp_snapshot("${base}/stub-footprints" footprints_stub_after)
cp_assert_unchanged("${footprints_stub_before}" "${footprints_stub_after}"
  "unreadable footprints library preservation")

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "unreadable library preservation")

# Empty template table reports empty_library.
cp_install_stub("${base}/stub-empty" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/stub-empty/share/kicad/template/sym-lib-table" "")
cp_snapshot("${base}/stub-empty" empty_stub_before)
cp_run_stub("${base}/stub-empty" "${base}/empty" "${base}/cwd" out_e err_e res_e
  inspect "${base}/project")
cp_expect_error("${res_e}" "${out_e}" "7" "environment" "empty_library"
  "empty symbols table")
cp_json_find_cli(idx_e "${out_e}" "/stub-empty/bin/kicad-cli")
if(idx_e LESS 0)
  message(FATAL_ERROR "Expected empty stub candidate in available list")
endif()
cp_json_assert_eq("${out_e}" "empty" "empty symbols status"
  "toolchain" "available" ${idx_e} "libraries" "symbols" "status")
cp_snapshot("${base}/stub-empty" empty_stub_after)
cp_assert_unchanged("${empty_stub_before}" "${empty_stub_after}"
  "empty library preservation")

# A wrong library table format reports format_mismatch.
cp_install_stub("${base}/stub-format" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(READ "${base}/stub-format/share/kicad/template/sym-lib-table" table)
string(REPLACE "(version 7)" "(version 8)" table "${table}")
file(WRITE "${base}/stub-format/share/kicad/template/sym-lib-table" "${table}")
cp_run_stub("${base}/stub-format" "${base}/empty" "${base}/cwd" out_f err_f res_f
  inspect "${base}/project")
cp_expect_error("${res_f}" "${out_f}" "7" "environment" "library_format"
  "format mismatch")
cp_json_find_cli(idx_f "${out_f}" "/stub-format/bin/kicad-cli")
if(idx_f LESS 0)
  message(FATAL_ERROR "Expected format stub candidate in available list")
endif()
cp_json_assert_eq("${out_f}" "format_mismatch" "format mismatch status"
  "toolchain" "available" ${idx_f} "libraries" "symbols" "status")
cp_json_assert_eq("${out_f}" "8" "format mismatch table format"
  "toolchain" "available" ${idx_f} "libraries" "symbols" "table_format")
cp_json_assert_off("${out_f}" "format mismatch not ok"
  "toolchain" "available" ${idx_f} "libraries" "symbols" "table_format_ok")

# A stock symbol without the required marker reports sample_missing.
cp_install_stub("${base}/stub-sample" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(READ "${base}/stub-sample/share/kicad/symbols/Device.kicad_sym" symbol)
string(REPLACE "(symbol \"R\"" "(symbol \"RENAMED\"" symbol "${symbol}")
file(WRITE "${base}/stub-sample/share/kicad/symbols/Device.kicad_sym" "${symbol}")
cp_run_stub("${base}/stub-sample" "${base}/empty" "${base}/cwd" out_s err_s res_s
  inspect "${base}/project")
cp_expect_error("${res_s}" "${out_s}" "7" "environment" "library_sample"
  "sample missing")
cp_json_find_cli(idx_s "${out_s}" "/stub-sample/bin/kicad-cli")
if(idx_s LESS 0)
  message(FATAL_ERROR "Expected sample stub candidate in available list")
endif()
cp_json_assert_eq("${out_s}" "sample_missing" "sample missing status"
  "toolchain" "available" ${idx_s} "libraries" "symbols" "status")
cp_json_assert_off("${out_s}" "sample missing marker"
  "toolchain" "available" ${idx_s} "libraries" "symbols" "sample_found")
cp_json_assert_type("${out_s}" "NULL" "sample missing fingerprint"
  "toolchain" "available" ${idx_s} "libraries" "symbols" "fingerprint")

# A table over the 262144-byte read budget reports limit_exceeded.
cp_install_stub("${base}/stub-table-limit" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
string(REPEAT " " 262145 padding)
file(APPEND "${base}/stub-table-limit/share/kicad/template/sym-lib-table" "${padding}")
cp_run_stub("${base}/stub-table-limit" "${base}/empty" "${base}/cwd"
  out_l err_l res_l inspect "${base}/project")
cp_expect_error("${res_l}" "${out_l}" "7" "environment" "library_limit"
  "table read limit")
cp_json_find_cli(idx_l "${out_l}" "/stub-table-limit/bin/kicad-cli")
if(idx_l LESS 0)
  message(FATAL_ERROR "Expected table-limit stub candidate in available list")
endif()
cp_json_assert_eq("${out_l}" "limit_exceeded" "table limit status"
  "toolchain" "available" ${idx_l} "libraries" "symbols" "status")

cp_snapshot("${base}/project" after_limit)
cp_assert_unchanged("${before}" "${after_limit}"
  "library status tests project preservation")

function(cp_expect_truncated name file_rel content library_key label)
  cp_install_stub("${base}/${name}" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  file(WRITE "${base}/${name}/share/kicad/${file_rel}" "${content}")
  cp_run_stub("${base}/${name}" "${base}/empty" "${base}/cwd"
    t_out t_err t_res inspect "${base}/project")
  cp_expect_error("${t_res}" "${t_out}" "7" "environment"
    "library_format" "${label}")
  cp_json_find_cli(t_idx "${t_out}" "/${name}/bin/kicad-cli")
  if(t_idx LESS 0)
    message(FATAL_ERROR "Expected truncated-library candidate: ${name}")
  endif()
  cp_json_assert_eq("${t_out}" "format_mismatch" "${label} status"
    "toolchain" "available" ${t_idx} "libraries" ${library_key} "status")
endfunction()

# Truncated S-expression documents must not pass the root/version/marker checks.
cp_expect_truncated(trunc-sym-table "template/sym-lib-table"
  "(sym_lib_table (version 7)" symbols "truncated symbol table")
cp_expect_truncated(trunc-fp-table "template/fp-lib-table"
  "(fp_lib_table (version 7)" footprints "truncated footprint table")
cp_expect_truncated(trunc-symbol "symbols/Device.kicad_sym"
  "(kicad_symbol_lib (version 20251024) (symbol \"R\"" symbols
  "truncated symbol sample")
cp_expect_truncated(trunc-footprint
  "footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod"
  "(footprint \"R_0603_1608Metric\" (version 20260206)" footprints
  "truncated footprint sample")

function(cp_expect_table_format name kind content expected_status label)
  cp_install_stub("${base}/${name}" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  if(kind STREQUAL "symbols")
    set(rel "template/sym-lib-table")
    set(lib_key "symbols")
  else()
    set(rel "template/fp-lib-table")
    set(lib_key "footprints")
  endif()
  file(WRITE "${base}/${name}/share/kicad/${rel}" "${content}")
  cp_run_stub("${base}/${name}" "${base}/empty" "${base}/cwd"
    f_out f_err f_res inspect "${base}/project")
  if(expected_status STREQUAL "ok")
    cp_assert_eq("${f_res}" "0" "${label} exit (${f_err})")
    cp_json_assert_on("${f_out}" "${label} ok" "ok")
  else()
    cp_expect_error("${f_res}" "${f_out}" "7" "environment"
      "library_format" "${label}")
  endif()
  cp_json_find_cli(f_idx "${f_out}" "/${name}/bin/kicad-cli")
  if(f_idx LESS 0)
    message(FATAL_ERROR "Expected library table candidate: ${name}")
  endif()
  cp_json_assert_eq("${f_out}" "${expected_status}" "${label} status"
    "toolchain" "available" ${f_idx} "libraries" ${lib_key} "status")
endfunction()

# The shared lexer rejects leading atoms and strings before the root, and
# repeated top-level version groups in either order. Keep whitespace and
# single-version controls.
cp_expect_table_format(lead-atom symbols
  "junk\n(sym_lib_table (version 7))\n" "format_mismatch"
  "leading atom before symbol table root")
cp_expect_table_format(lead-string footprints
  "\"junk\"\n(fp_lib_table (version 7))\n" "format_mismatch"
  "leading string before footprint table root")
cp_expect_table_format(version-8-7 symbols
  "(sym_lib_table (version 8) (version 7))\n" "format_mismatch"
  "repeated version 8 then 7")
cp_expect_table_format(version-7-8 symbols
  "(sym_lib_table (version 7) (version 8))\n" "format_mismatch"
  "repeated version 7 then 8")
cp_expect_table_format(lead-ws-ok symbols
  " \t\r\n(sym_lib_table (version 7))\n" "ok"
  "whitespace-prefixed symbol table control")
cp_expect_table_format(single-version-ok footprints
  "(fp_lib_table (version 7))\n" "ok"
  "single-version footprint table control")

# A non-regular library file must not block the probe on POSIX.
if(UNIX AND NOT WIN32)
  cp_install_stub("${base}/stub-fifo" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  set(fifo_path "${base}/stub-fifo/share/kicad/symbols/Device.kicad_sym")
  file(REMOVE "${fifo_path}")
  execute_process(COMMAND mkfifo "${fifo_path}" RESULT_VARIABLE fifo_result)
  if(fifo_result EQUAL 0)
    cp_run_stub("${base}/stub-fifo" "${base}/empty" "${base}/cwd"
      out_fifo err_fifo res_fifo inspect "${base}/project")
    cp_expect_error("${res_fifo}" "${out_fifo}" "7" "environment"
      "unreadable_library" "fifo library file")
    cp_json_find_cli(idx_fifo "${out_fifo}" "/stub-fifo/bin/kicad-cli")
    if(idx_fifo LESS 0)
      message(FATAL_ERROR "Expected fifo stub candidate in available list")
    endif()
    cp_json_assert_eq("${out_fifo}" "unreadable" "fifo symbols status"
      "toolchain" "available" ${idx_fifo} "libraries" "symbols" "status")
  else()
    message(STATUS "SKIP fifo library check: mkfifo failed with ${fifo_result}")
  endif()
endif()
message(STATUS "PASS installed_s6_unreadable_libraries")
