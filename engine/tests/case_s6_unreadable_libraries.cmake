include("${SCRIPTS}/test_helpers.cmake")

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
message(STATUS "PASS installed_s6_unreadable_libraries")
