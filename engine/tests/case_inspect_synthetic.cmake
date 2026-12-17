include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/inspect-synthetic")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project" --part R1)
cp_assert_eq("${res}" "0" "synthetic inspect exit")
if(NOT "${err}" STREQUAL "")
  message(FATAL_ERROR "synthetic inspect stderr not empty: ${err}")
endif()

cp_json_assert_eq("${out}" "copperline.inspect.v1" "schema" "schema")
cp_json_assert_on("${out}" "ok" "ok")
cp_json_assert_eq("${out}" "inspect" "operation" "operation")
cp_json_assert_eq("${out}" "inspect-mini" "project name" "project" "name")
cp_json_assert_eq("${out}" "3" "project version" "project" "project_version")
cp_json_assert_eq("${out}" "20260306" "schematic format" "project" "schematic_format")
cp_json_assert_eq("${out}" "2" "sheet count" "project" "sheet_count")
cp_json_assert_eq("${out}" "2" "parts count" "project" "parts_count")
cp_json_assert_eq("${out}" "3" "nets count" "project" "nets_count")

cp_json_length("${out}" sheet_len "sheets")
cp_assert_eq("${sheet_len}" "2" "sheets length")
cp_json_assert_eq("${out}" "inspect-mini" "root sheet name" "sheets" 0 "name")
cp_json_assert_eq("${out}" "inspect-mini.kicad_sch" "root sheet file" "sheets" 0 "file")
cp_json_assert_eq("${out}" "1" "root page" "sheets" 0 "page")
cp_json_assert_eq("${out}" "-1" "root parent" "sheets" 0 "parent_index")
cp_json_assert_eq("${out}" "Power" "child sheet name" "sheets" 1 "name")
cp_json_assert_eq("${out}" "power.kicad_sch" "child sheet file" "sheets" 1 "file")
cp_json_assert_eq("${out}" "2" "child page" "sheets" 1 "page")
cp_json_assert_eq("${out}" "0" "child parent" "sheets" 1 "parent_index")
cp_json_assert_eq("${out}" "20260306" "child format" "sheets" 1 "format_version")

cp_json_assert_eq("${out}" "part" "selection kind" "selection" "kind")
cp_json_assert_on("${out}" "selection found" "selection" "found")
cp_json_assert_eq("${out}" "R1" "selected reference" "selection" "reference")
cp_json_assert_eq("${out}" "10k" "selected value" "selection" "value")
cp_json_assert_eq("${out}" "Device:R" "selected library" "selection" "library_id")
cp_json_assert_eq("${out}" "Resistor_SMD:R_0603_1608Metric" "selected footprint"
  "selection" "footprint")
cp_json_assert_eq("${out}" "1" "selected unit" "selection" "unit")
cp_json_assert_eq("${out}" "inspect-mini.kicad_sch" "selected sheet file"
  "selection" "sheet_file")

cp_json_assert_eq("${out}" "kicad" "adapter" "toolchain" "adapter")
cp_json_assert_eq("${out}" "kicad-10" "profile" "toolchain" "profile_id")
cp_json_assert_type("${out}" "NULL" "recorded profile" "toolchain" "recorded")
cp_json_assert_eq("${out}" "10.0.8" "selected version" "toolchain" "selected" "version")
cp_json_assert_eq("${out}" "e432beac2668303194ba2040274f9e5efe773fc0"
  "selected commit" "toolchain" "selected" "commit")
cp_json_assert_eq("${out}" "10.0.8+e432beac2668303194ba2040274f9e5efe773fc0"
  "selected exact build" "toolchain" "selected" "exact_build")
cp_json_assert_eq("${out}" "supported" "selected compatibility"
  "toolchain" "selected" "compatibility")
cp_json_assert_on("${out}" "selected supported" "toolchain" "selected" "supported")
cp_json_assert_match("${out}" "bin/kicad-cli" "selected cli path"
  "toolchain" "selected" "cli")
cp_json_assert_match("${out}" "share/kicad" "selected library root"
  "toolchain" "selected" "library_root")
cp_json_assert_eq("${out}" "machine_setting" "selected source"
  "toolchain" "selected" "source")
cp_json_assert_eq("${out}" "ok" "symbols status"
  "toolchain" "selected" "libraries" "symbols" "status")
cp_json_assert_eq("${out}" "Device:R" "symbol sample"
  "toolchain" "selected" "libraries" "symbols" "sample_id")
cp_json_assert_eq("${out}" "20251024" "symbol format"
  "toolchain" "selected" "libraries" "symbols" "sample_format")
cp_json_assert_eq("${out}" "7" "symbol table format"
  "toolchain" "selected" "libraries" "symbols" "table_format")
cp_json_assert_on("${out}" "symbol table ok"
  "toolchain" "selected" "libraries" "symbols" "table_format_ok")
cp_json_assert_on("${out}" "symbol sample ok"
  "toolchain" "selected" "libraries" "symbols" "sample_format_ok")
cp_json_assert_on("${out}" "symbol found"
  "toolchain" "selected" "libraries" "symbols" "sample_found")
cp_json_assert_eq("${out}" "fnv1a64:017782bc0b8fe57c" "symbol fingerprint"
  "toolchain" "selected" "libraries" "symbols" "fingerprint")
cp_json_assert_eq("${out}" "ok" "footprints status"
  "toolchain" "selected" "libraries" "footprints" "status")
cp_json_assert_eq("${out}" "Resistor_SMD:R_0603_1608Metric" "footprint sample"
  "toolchain" "selected" "libraries" "footprints" "sample_id")
cp_json_assert_eq("${out}" "20260206" "footprint format"
  "toolchain" "selected" "libraries" "footprints" "sample_format")
cp_json_assert_on("${out}" "footprint found"
  "toolchain" "selected" "libraries" "footprints" "sample_found")
cp_json_assert_eq("${out}" "fnv1a64:ac4e8c6b11d70a54" "footprint fingerprint"
  "toolchain" "selected" "libraries" "footprints" "fingerprint")
cp_json_length("${out}" op_len "toolchain" "supported_operations")
cp_assert_eq("${op_len}" "4" "operations count")
cp_json_assert_eq("${out}" "inspect_project" "first operation"
  "toolchain" "supported_operations" 0)
cp_json_assert_eq("${out}" "20260306" "adapter schematic format"
  "toolchain" "formats" "schematic")
cp_json_assert_match("${out}" "Project inspect-mini version 3" "summary" "summary")

cp_json_length("${out}" avail_len "toolchain" "available")
if(avail_len LESS 1)
  message(FATAL_ERROR "available toolchain list must not be empty")
endif()
cp_json_assert_eq("${out}" "10.0.8" "available version"
  "toolchain" "available" 0 "version")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/project" --net VCC)
cp_assert_eq("${res2}" "0" "synthetic net exit")
cp_json_assert_eq("${out2}" "net" "net selection kind" "selection" "kind")
cp_json_assert_on("${out2}" "net selection found" "selection" "found")
cp_json_assert_eq("${out2}" "VCC" "net name" "selection" "query")
cp_json_assert_eq("${out2}" "2" "net occurrences" "selection" "occurrence_count")
cp_json_length("${out2}" occ_len "selection" "occurrences")
cp_assert_eq("${occ_len}" "2" "net occurrence array")
cp_json_assert_eq("${out2}" "global_label" "first occurrence kind"
  "selection" "occurrences" 0 "kind")
cp_json_assert_eq("${out2}" "power.kicad_sch" "second occurrence file"
  "selection" "occurrences" 1 "file")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out3 err3 res3
  inspect "${base}/project")
cp_assert_eq("${res3}" "0" "inspect without query exit (${err3})")
cp_json_assert_on("${out3}" "inspect without query ok" "ok")
cp_json_assert_type("${out3}" "NULL" "selection null without query" "selection")
cp_json_assert_match("${out3}" "Project inspect-mini version 3" "no query summary"
  "summary")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out4 err4 res4
  inspect "${base}/project" --part MISSING)
cp_assert_eq("${res4}" "0" "missing part query exit (${err4})")
cp_json_assert_on("${out4}" "missing part query ok" "ok")
cp_json_assert_eq("${out4}" "part" "missing part kind" "selection" "kind")
cp_json_assert_eq("${out4}" "MISSING" "missing part query" "selection" "query")
cp_json_assert_off("${out4}" "missing part found" "selection" "found")
cp_json_assert_match("${out4}" "Part not found: MISSING" "missing part summary"
  "summary")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out5 err5 res5
  inspect "${base}/project" --net MISSING)
cp_assert_eq("${res5}" "0" "missing net query exit (${err5})")
cp_json_assert_on("${out5}" "missing net query ok" "ok")
cp_json_assert_eq("${out5}" "net" "missing net kind" "selection" "kind")
cp_json_assert_eq("${out5}" "MISSING" "missing net query" "selection" "query")
cp_json_assert_off("${out5}" "missing net found" "selection" "found")
cp_json_assert_eq("${out5}" "0" "missing net occurrence count"
  "selection" "occurrence_count")
cp_json_length("${out5}" missing_occ_len "selection" "occurrences")
cp_assert_eq("${missing_occ_len}" "0" "missing net occurrences")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out6 err6 res6
  inspect "${base}/project/inspect-mini.kicad_pro" --part R1)
cp_assert_eq("${res6}" "0" "direct .kicad_pro exit (${err6})")
cp_json_assert_on("${out6}" "direct .kicad_pro ok" "ok")
cp_json_assert_eq("${out6}" "inspect-mini" "direct .kicad_pro project" "project" "name")
cp_json_assert_eq("${out6}" "R1" "direct .kicad_pro selection" "selection" "reference")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out7 err7 res7
  inspect "${base}/project/inspect-mini.kicad_sch" --part R1)
cp_assert_eq("${res7}" "0" "direct .kicad_sch exit (${err7})")
cp_json_assert_on("${out7}" "direct .kicad_sch ok" "ok")
cp_json_assert_eq("${out7}" "inspect-mini" "direct .kicad_sch project" "project" "name")
cp_json_assert_eq("${out7}" "R1" "direct .kicad_sch selection" "selection" "reference")

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "synthetic inspection")
message(STATUS "PASS installed_inspect_synthetic")
