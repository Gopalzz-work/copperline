# Ticket #12 with the pinned KiCad 10: physical pin numbers such as A12 in a
# stock symbol and in a generated symbol. The circuit names them in
# copperline_pin_numbers records.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-numbers")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

cp_schem_input("${base}/grid" grid-numbers
  "resistor=part-evidence/records/resistor.json;receptacle=part-evidence/stock/usb-c-receptacle.json;generated=part-evidence/stock/usb-c-receptacle.json")
set(record "${base}/grid/generated.json")
cp_schem_edit("${record}" "ZQC-16" "ZQC-16X")
cp_schem_edit("${record}" "\"CC1\"" "\"CCA\"")
cp_schem_edit("${record}" "\"SBU1\"" "\"AUX1\"")
cp_schem_edit("${record}" "\"USB_C_Receptacle_USB2.0_16P\"" "")
copperline("open symbols" 3 check part "${record}")
string(JSON count GET "${out}" open_symbols count)
string(JSON digest GET "${out}" open_symbols digest)
cp_schem_edit("${record}" "\"schema\":" "\"reviewed_rejection\": {\"reviewer\": \"R. Example\", \"date\": \"2026-12-22\", \"reason\": \"No open symbol has these functions\", \"symbol_count\": ${count}, \"digest\": \"${digest}\", \"named_symbols\": []}, \"schema\":")

copperline("grid" 0 generate schematic "${base}/grid/plan.json" --output
  "${base}/grid-1")
cp_json_assert_eq("${out}" "stock" "grid" parts 0 origin)
cp_json_assert_eq("${out}" "generated" "grid" parts 1 origin)
cp_json_assert_eq("${out}" "A8" "grid: textual number" no_connects 0 pin)
electrical_rules("${base}/grid-1" grid-numbers)
kicad_nets("${base}/grid-1" grid-numbers nets components)
cp_assert_eq("${nets}" "J1.A1 J1.A12 J1.B1 J1.B12 J1.SH J2.A1 J2.A12 J2.B1 J2.B12 J2.SH R1.2 R2.2
J1.A4 J1.A9 J1.B4 J1.B9 J2.A4 J2.A9 J2.B4 J2.B9
J1.A5 R1.1
J1.A6 J1.B6 J2.A6 J2.B6
J1.A7 J1.B7 J2.A7 J2.B7
J1.A8
J1.B5 R2.1
J1.B8
J2.A5
J2.A8
J2.B5
J2.B8
" "grid: nets of the input")
file(READ "${base}/netlist.xml" text)
cp_assert_match("${text}" "name=\"/PORT/CC_A\"" "grid: a label names the pin A5")
resave("${base}/grid-1" grid-numbers "${nets}" "${components}" grid)
electrical_rules("${base}/grid-1" grid-numbers)

check_installation()
message(STATUS "PASS installed_schematic_real_numbers")
