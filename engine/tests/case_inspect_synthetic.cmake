cmake_policy(SET CMP0054 NEW)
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

# Net names that start with '-' are still option values.
cp_prepare_project("${base}/dash-net")
file(READ "${base}/dash-net/inspect-mini.kicad_sch" dash_sch)
string(REPLACE "\t(sheet_instances"
  "\t(label \"-5V\"\n\t\t(at 80 60 0)\n\t\t(uuid \"99999999-9999-4999-8999-999999999999\")\n\t\t(effects (font (size 1.27 1.27)))\n\t)\n\t(sheet_instances"
  dash_sch "${dash_sch}")
file(WRITE "${base}/dash-net/inspect-mini.kicad_sch" "${dash_sch}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_d err_d res_d
  inspect "${base}/dash-net" --net -5V)
cp_assert_eq("${res_d}" "0" "dash net query exit (${err_d})")
cp_json_assert_on("${out_d}" "dash net found" "selection" "found")
cp_json_assert_eq("${out_d}" "-5V" "dash net query text"
  "selection" "query")
cp_json_assert_eq("${out_d}" "1" "dash net occurrence count"
  "selection" "occurrence_count")
cp_json_assert_eq("${out_d}" "local_label" "dash net occurrence kind"
  "selection" "occurrences" 0 "kind")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_d2 err_d2 res_d2
  inspect "${base}/dash-net" --net VCC)
cp_assert_eq("${res_d2}" "0" "dash fixture VCC query exit (${err_d2})")
cp_json_assert_on("${out_d2}" "dash fixture VCC found" "selection" "found")

# Power symbols become power net labels; PWR_FLAG is skipped and regular
# symbols with power_in pins remain parts.
cp_prepare_project("${base}/power-project")
file(WRITE "${base}/power-project/inspect-mini.kicad_sch" [=[(kicad_sch
	(version 20260306)
	(generator "eeschema")
	(generator_version "10.0")
	(uuid "11111111-1111-4111-8111-111111111111")
	(paper "A4")
	(lib_symbols
		(symbol "power:GND"
			(power)
			(pin_names (offset 0))
			(symbol "GND_0_1"
				(pin power_in line (at 0 0 270) (length 0)
					(name "GND" (effects (font (size 1.27 1.27))))
					(number "1" (effects (font (size 1.27 1.27))))
				)
			)
		)
		(symbol "power:PWR_FLAG"
			(power)
			(pin_names (offset 0))
			(symbol "PWR_FLAG_0_1"
				(pin power_out line (at 0 0 90) (length 0)
					(name "pwr" (effects (font (size 1.27 1.27))))
					(number "1" (effects (font (size 1.27 1.27))))
				)
			)
		)
		(symbol "power:+3V3"
			(power)
			(pin_names (offset 0))
			(symbol "+3V3_0_1"
				(pin power_in line (at 0 0 90) (length 0)
					(name "+3V3" (effects (font (size 1.27 1.27))))
					(number "1" (effects (font (size 1.27 1.27))))
				)
			)
		)
		(symbol "Custom:IC"
			(pin_names (offset 1.016))
			(pin power_in line (at 0 0 90) (length 1.27)
				(name "VDD" (effects (font (size 1.27 1.27))))
				(number "1" (effects (font (size 1.27 1.27))))
			)
		)
		(symbol "Acme:VPP"
			(power)
			(pin_names (offset 0))
			(symbol "VPP_0_1"
				(pin power_in line (at 0 0 90) (length 0)
					(name "VPP" (effects (font (size 1.27 1.27))))
					(number "1" (effects (font (size 1.27 1.27))))
				)
			)
		)
	)
	(symbol
		(lib_id "power:GND")
		(at 10 10 0)
		(unit 1)
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa1")
		(property "Reference" "#PWR01" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Value" "GND" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27))))
	)
	(symbol
		(lib_id "power:PWR_FLAG")
		(at 20 10 0)
		(unit 1)
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa2")
		(property "Reference" "#FLG01" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Value" "PWR_FLAG" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27))))
	)
	(symbol
		(lib_id "power:+3V3")
		(at 30 10 0)
		(unit 1)
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa3")
		(property "Reference" "#PWR02" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Value" "+3V3" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27))))
	)
	(symbol
		(lib_id "Custom:IC")
		(at 40 10 0)
		(unit 1)
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa4")
		(property "Reference" "U1" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Value" "IC" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Footprint" "Package:SOIC" (at 0 0 0) (effects (font (size 1.27 1.27))))
	)
	(symbol
		(lib_id "Acme:VPP")
		(at 50 10 0)
		(unit 1)
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa5")
		(property "Reference" "#PWR03" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Value" "VPP" (at 0 0 0) (effects (font (size 1.27 1.27))))
		(property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27))))
	)
)
]=])
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_pow err_pow res_pow
  inspect "${base}/power-project" --net GND)
cp_assert_eq("${res_pow}" "0" "power project exit (${err_pow})")
cp_json_assert_eq("${out_pow}" "1" "power project parts count"
  "project" "parts_count")
cp_json_assert_eq("${out_pow}" "3" "power project nets count"
  "project" "nets_count")
cp_json_assert_on("${out_pow}" "power GND found" "selection" "found")
cp_json_assert_eq("${out_pow}" "power" "power GND kind"
  "selection" "occurrences" 0 "kind")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_pow5 err_pow5 res_pow5
  inspect "${base}/power-project" --net VPP)
cp_assert_eq("${res_pow5}" "0" "custom power net query exit (${err_pow5})")
cp_json_assert_on("${out_pow5}" "custom library power net found"
  "selection" "found")
cp_json_assert_eq("${out_pow5}" "power" "custom library power net kind"
  "selection" "occurrences" 0 "kind")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_pow2 err_pow2 res_pow2
  inspect "${base}/power-project" --net PWR_FLAG)
cp_assert_eq("${res_pow2}" "0" "PWR_FLAG query exit (${err_pow2})")
cp_json_assert_off("${out_pow2}" "PWR_FLAG not a net" "selection" "found")
cp_json_assert_eq("${out_pow2}" "0" "PWR_FLAG occurrence count"
  "selection" "occurrence_count")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_pow3 err_pow3 res_pow3
  inspect "${base}/power-project" --net VDD)
cp_assert_eq("${res_pow3}" "0" "VDD net query exit (${err_pow3})")
cp_json_assert_off("${out_pow3}" "regular power_in pin is not a net"
  "selection" "found")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_pow4 err_pow4 res_pow4
  inspect "${base}/power-project" --part U1)
cp_assert_eq("${res_pow4}" "0" "power project part exit (${err_pow4})")
cp_json_assert_on("${out_pow4}" "regular power_in symbol stays part"
  "selection" "found")
cp_json_assert_eq("${out_pow4}" "U1" "regular power_in part reference"
  "selection" "reference")

# A power symbol placed before lib_symbols is still a power net label.
cp_prepare_project("${base}/power-before-lib")
file(WRITE "${base}/power-before-lib/inspect-mini.kicad_sch" [=[(kicad_sch
	(version 20260306)
	(uuid "11111111-1111-4111-8111-111111111111")
	(symbol
		(lib_id "power:GND")
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa1")
		(property "Reference" "#PWR01")
		(property "Value" "GND")
	)
	(lib_symbols
		(symbol "power:GND"
			(power)
			(symbol "GND_0_1"
				(pin power_in line (at 0 0 270) (length 0)
					(name "GND") (number "1"))
			)
		)
	)
	(symbol
		(lib_id "Device:R")
		(uuid "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa2")
		(property "Reference" "R1")
		(property "Value" "1k")
	)
)
]=])
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd"
  out_powb err_powb res_powb inspect "${base}/power-before-lib" --net GND)
cp_assert_eq("${res_powb}" "0"
  "power placement before lib_symbols exit (${err_powb})")
cp_json_assert_eq("${out_powb}" "1"
  "power placement before lib_symbols parts count" "project" "parts_count")
cp_json_assert_eq("${out_powb}" "1"
  "power placement before lib_symbols nets count" "project" "nets_count")
cp_json_assert_on("${out_powb}" "power placement before lib_symbols GND found"
  "selection" "found")
cp_json_assert_eq("${out_powb}" "power" "power placement before lib_symbols kind"
  "selection" "occurrences" 0 "kind")

# Child sheet paths resolve relative to the parent sheet directory.
cp_prepare_project("${base}/nested")
file(READ "${base}/nested/inspect-mini.kicad_sch" nested_root)
string(REPLACE "\"power.kicad_sch\"" "\"sub/child.kicad_sch\""
  nested_root "${nested_root}")
file(WRITE "${base}/nested/inspect-mini.kicad_sch" "${nested_root}")
file(MAKE_DIRECTORY "${base}/nested/sub")
file(WRITE "${base}/nested/sub/child.kicad_sch" [=[(kicad_sch
	(version 20260306)
	(generator "eeschema")
	(generator_version "10.0")
	(uuid "44444444-4444-4444-8444-444444444444")
	(paper "A4")
	(sheet
		(at 20 20)
		(size 20 20)
		(uuid "55555555-5555-4555-8555-555555555555")
		(property "Sheetname" "Leaf" (at 20 19 0) (effects (font (size 1.27 1.27))))
		(property "Sheetfile" "leaf.kicad_sch" (at 20 40 0) (effects (font (size 1.27 1.27))))
		(instances (project "inspect-mini" (path "/11111111-1111-4111-8111-111111111111/22222222-2222-4222-8222-222222222222" (page "3"))))
	)
)
]=])
file(WRITE "${base}/nested/sub/leaf.kicad_sch" [=[(kicad_sch
	(version 20260306)
	(generator "eeschema")
	(generator_version "10.0")
	(uuid "66666666-6666-4666-8666-666666666666")
	(paper "A4")
	(label "SUB_NET"
		(at 10 10 0)
		(uuid "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb")
		(effects (font (size 1.27 1.27)))
	)
)
]=])
file(WRITE "${base}/nested/leaf.kicad_sch" [=[(kicad_sch
	(version 20260306)
	(generator "eeschema")
	(generator_version "10.0")
	(uuid "77777777-7777-4777-8777-777777777777")
	(paper "A4")
	(label "ROOT_NET"
		(at 10 10 0)
		(uuid "cccccccc-cccc-4ccc-8ccc-ccccccccccc1")
		(effects (font (size 1.27 1.27)))
	)
)
]=])
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_nest err_nest res_nest
  inspect "${base}/nested" --net SUB_NET)
cp_assert_eq("${res_nest}" "0" "nested sheet inspect exit (${err_nest})")
cp_json_assert_eq("${out_nest}" "3" "nested sheet count"
  "project" "sheet_count")
cp_json_assert_eq("${out_nest}" "sub/child.kicad_sch" "nested child file"
  "sheets" 1 "file")
cp_json_assert_eq("${out_nest}" "sub/leaf.kicad_sch" "nested leaf file"
  "sheets" 2 "file")
cp_json_assert_on("${out_nest}" "nested SUB_NET found" "selection" "found")
cp_json_assert_eq("${out_nest}" "sub/leaf.kicad_sch"
  "nested SUB_NET occurrence file" "selection" "occurrences" 0 "file")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_nest2 err_nest2 res_nest2
  inspect "${base}/nested" --net ROOT_NET)
cp_assert_eq("${res_nest2}" "0" "nested root leaf query exit (${err_nest2})")
cp_json_assert_off("${out_nest2}" "root-level leaf not loaded"
  "selection" "found")
file(REMOVE "${base}/nested/sub/leaf.kicad_sch")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_nest3 err_nest3 res_nest3
  inspect "${base}/nested")
cp_expect_error("${res_nest3}" "${out_nest3}" "2" "invalid_input"
  "missing_sheet" "nested missing leaf must not use root leaf")

# macOS app-bundle share layout: prefer usable SharedSupport, fall back to
# Resources/kicad when SharedSupport is empty or absent.
set(bundle_shared "${base}/bundle-shared")
file(MAKE_DIRECTORY "${bundle_shared}/Contents/MacOS"
  "${bundle_shared}/Contents/SharedSupport" "${bundle_shared}/Contents/Resources/kicad")
configure_file("${STUB_EXE}"
  "${bundle_shared}/Contents/MacOS/kicad-cli${EXE_SUFFIX}" COPYONLY)
if(UNIX)
  file(CHMOD "${bundle_shared}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
file(COPY_FILE "${base}/stub/bin/stub-version.txt"
  "${bundle_shared}/Contents/MacOS/stub-version.txt" ONLY_IF_DIFFERENT)
file(COPY_FILE "${base}/stub/bin/stub-commit.txt"
  "${bundle_shared}/Contents/MacOS/stub-commit.txt" ONLY_IF_DIFFERENT)
file(COPY "${FIXTURES}/synthetic-kicad/share/kicad/template"
  "${FIXTURES}/synthetic-kicad/share/kicad/symbols"
  "${FIXTURES}/synthetic-kicad/share/kicad/footprints"
  DESTINATION "${bundle_shared}/Contents/SharedSupport")
file(COPY "${FIXTURES}/synthetic-kicad/share/kicad/template"
  "${FIXTURES}/synthetic-kicad/share/kicad/symbols"
  "${FIXTURES}/synthetic-kicad/share/kicad/footprints"
  DESTINATION "${bundle_shared}/Contents/Resources/kicad")
cp_run("${base}/cwd" out_mac err_mac res_mac
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${bundle_shared}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_assert_eq("${res_mac}" "0" "macOS SharedSupport exit (${err_mac})")
cp_json_assert_eq("${out_mac}" "10.0.8" "macOS SharedSupport version"
  "toolchain" "selected" "version")
cp_json_assert_match("${out_mac}" "Contents/SharedSupport$"
  "macOS prefers SharedSupport" "toolchain" "selected" "library_root")

set(bundle_res "${base}/bundle-resources")
file(MAKE_DIRECTORY "${bundle_res}/Contents/MacOS"
  "${bundle_res}/Contents/SharedSupport" "${bundle_res}/Contents/Resources/kicad")
configure_file("${STUB_EXE}"
  "${bundle_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}" COPYONLY)
if(UNIX)
  file(CHMOD "${bundle_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
file(COPY_FILE "${base}/stub/bin/stub-version.txt"
  "${bundle_res}/Contents/MacOS/stub-version.txt" ONLY_IF_DIFFERENT)
file(COPY_FILE "${base}/stub/bin/stub-commit.txt"
  "${bundle_res}/Contents/MacOS/stub-commit.txt" ONLY_IF_DIFFERENT)
file(COPY "${FIXTURES}/synthetic-kicad/share/kicad/template"
  "${FIXTURES}/synthetic-kicad/share/kicad/symbols"
  "${FIXTURES}/synthetic-kicad/share/kicad/footprints"
  DESTINATION "${bundle_res}/Contents/Resources/kicad")
cp_run("${base}/cwd" out_mac2 err_mac2 res_mac2
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${bundle_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_assert_eq("${res_mac2}" "0" "macOS empty SharedSupport fallback exit (${err_mac2})")
cp_json_assert_match("${out_mac2}" "Contents/Resources/kicad$"
  "macOS empty SharedSupport uses Resources/kicad"
  "toolchain" "selected" "library_root")
file(REMOVE_RECURSE "${bundle_res}/Contents/SharedSupport")
cp_run("${base}/cwd" out_mac3 err_mac3 res_mac3
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${bundle_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_assert_eq("${res_mac3}" "0" "macOS absent SharedSupport fallback exit (${err_mac3})")
cp_json_assert_match("${out_mac3}" "Contents/Resources/kicad$"
  "macOS absent SharedSupport uses Resources/kicad"
  "toolchain" "selected" "library_root")

set(bundle_empty_res "${base}/bundle-empty-resources")
file(MAKE_DIRECTORY "${bundle_empty_res}/Contents/MacOS"
  "${bundle_empty_res}/Contents/Resources/kicad")
configure_file("${STUB_EXE}"
  "${bundle_empty_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}" COPYONLY)
if(UNIX)
  file(CHMOD "${bundle_empty_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
file(COPY_FILE "${base}/stub/bin/stub-version.txt"
  "${bundle_empty_res}/Contents/MacOS/stub-version.txt" ONLY_IF_DIFFERENT)
file(COPY_FILE "${base}/stub/bin/stub-commit.txt"
  "${bundle_empty_res}/Contents/MacOS/stub-commit.txt" ONLY_IF_DIFFERENT)
cp_run("${base}/cwd" out_mac4 err_mac4 res_mac4
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${bundle_empty_res}/Contents/MacOS/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_expect_error("${res_mac4}" "${out_mac4}" "7" "environment"
  "missing_library" "macOS empty Resources without SharedSupport")
cp_json_find_cli(empty_res_idx "${out_mac4}" "/bundle-empty-resources/")
if(empty_res_idx LESS 0)
  message(FATAL_ERROR "Expected empty-resources bundle candidate")
endif()
cp_json_assert_match("${out_mac4}" "Contents/SharedSupport$"
  "empty Resources without SharedSupport keeps SharedSupport"
  "toolchain" "available" ${empty_res_idx} "library_root")

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "synthetic inspection")
message(STATUS "PASS installed_inspect_synthetic")
