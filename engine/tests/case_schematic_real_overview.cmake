# Ticket #13 with the pinned KiCad 10: the overview of the interlock and motor
# example. KiCad must find the same nets before and after a re-save, and the pin
# index of the drawing must agree with the netlist of KiCad.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-overview")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

set(records "resistor=part-evidence/records/resistor.json")
set(misses motor-controller motor-interlock motor-driver motor-amplifier
  motor-regulator)
foreach(name IN LISTS misses ITEMS motor-terminal)
  list(APPEND records "${name}=schematic/${name}.json")
endforeach()
cp_schem_input("${base}/motor" motor-control "${records}")
foreach(name IN LISTS misses)
  set(record "${base}/motor/${name}.json")
  copperline("${name}: open symbols" 3 check part "${record}")
  string(JSON count GET "${out}" open_symbols count)
  string(JSON digest GET "${out}" open_symbols digest)
  cp_schem_edit("${record}" "\"schema\":" "\"reviewed_rejection\": {\"reviewer\": \"R. Example\", \"date\": \"2026-12-23\", \"reason\": \"No open symbol has this pinout\", \"symbol_count\": ${count}, \"digest\": \"${digest}\", \"named_symbols\": []}, \"schema\":")
endforeach()
copperline("motor" 0 generate schematic "${base}/motor/plan.json" --output
  "${base}/motor-1")

# The report names the path of each net.
cp_json_assert_eq("${out}" "motor-control.kicad_sch" "overview" overviews 0 file)
cp_json_assert_eq("${out}" "complete" "order" overviews 0 order_search)
string(JSON count LENGTH "${out}" overviews 0 paths)
set(paths "")
math(EXPR last "${count}-1")
foreach(index RANGE ${last})
  string(JSON net GET "${out}" overviews 0 paths ${index} net)
  string(JSON path GET "${out}" overviews 0 paths ${index} path)
  list(APPEND paths "${net}=${path}")
endforeach()
list(SORT paths)
cp_assert_eq("${paths}" "CURRENT=feedback_lane;DIR_CMD=straight_wire;DIR_SAFE=straight_wire;DRV_ENABLE=forward_lane;FAULT_N=feedback_lane;GND=power_lane;GUARD_OK=feedback_lane;MOTOR_A=straight_wire;MOTOR_B=straight_wire;PWM_CMD=straight_wire;PWM_SAFE=straight_wire;SHUNT=forward_lane;V5=power_lane;VIN=power_lane"
  "paths")

short_profile(Device Connector power Resistor_SMD Package_SO
  Package_TO_SOT_SMD TerminalBlock_Phoenix)
set(profile short)
set(motor_nets "J1.1 U1.3 U4.1
J1.2 R1.2 R3.2 R5.2 R6.2 U1.1 U2.14 U3.4 U4.14 U4.5 U5.2
J2.1 R2.1 U1.2 U2.1 U3.8 U4.13 U5.5
J2.2 R3.1 U3.2
J3.1 U4.2
J3.2 U4.3
R1.1 U2.13
R2.2 U2.4 U4.11
R4.1 U2.3 U5.1
R4.2 R5.1 U5.4
R6.1 U4.4 U5.3
U2.10
U2.11
U2.12
U2.2 U3.7
U2.5 U3.1
U2.6 U3.3
U2.7 U4.10
U2.8
U2.9
U3.5 U4.9
U3.6 U4.8
U4.12
U4.6
U4.7
")
kicad_nets("${base}/motor-1" motor-control nets components)
cp_assert_eq("${nets}" "${motor_nets}" "motor: nets of the input")
electrical_rules("${base}/motor-1" motor-control)
file(COPY "${base}/motor-1/" DESTINATION "${base}/saved")
resave("${base}/saved" motor-control "${nets}" "${components}" motor)
electrical_rules("${base}/saved" motor-control)

# The column with the destinations of the pins 1 through 14 of U2, as KiCad
# saved it, against the netlist of KiCad.
file(READ "${base}/saved/motor-control.kicad_sch" sheet)
string(REGEX MATCH "\\(text \"(power\\\\nU3\\.7[^\"]*)\"" found "${sheet}")
string(REPLACE ";" "," targets "${CMAKE_MATCH_1}")
string(REPLACE "\\n" ";" targets "${targets}")
list(LENGTH targets count)
cp_assert_eq("${count}" "14" "pin index: rows (${found})")
string(REPLACE "\n" ";" lines "${nets}")
foreach(pin RANGE 1 14)
  math(EXPR row "${pin}-1")
  list(GET targets ${row} target)
  set(others missing)
  foreach(line IN LISTS lines)
    string(REPLACE " " ";" nodes "${line}")
    if("U2.${pin}" IN_LIST nodes)
      list(REMOVE_ITEM nodes "U2.${pin}")
      set(others "${nodes}")
    endif()
  endforeach()
  if(target STREQUAL "power")
    if(NOT pin EQUAL 1 AND NOT pin EQUAL 14)
      message(FATAL_ERROR "pin index: ${pin} is not a supply")
    endif()
    continue()
  endif()
  string(REGEX REPLACE " p[0-9]+" "" target "${target}")
  string(REPLACE ", " ";" target "${target}")
  list(SORT target)
  cp_assert_eq("${target}" "${others}" "pin index: pin ${pin}")
endforeach()

# Ticket #15: the review reads this drawing without a finding, before and after
# the re-save. A changed line of the pin index is stale, and nothing else is.
foreach(name IN ITEMS motor-1 saved)
  copperline("review ${name}" 0 generate review "${base}/${name}" --output
    "${base}/${name}-review")
  cp_json_assert_eq("${out}" "no_errors" "review ${name}" result)
  cp_json_assert_eq("${out}" "no_findings" "review ${name}" drawing result)
  cp_json_assert_eq("${out}" "checked" "review ${name}" drawing index_check)
endforeach()
cp_schem_edit("${base}/saved/motor-control.kicad_sch" "U3.1 p" "U3.9 p")
copperline("stale index" 3 generate review "${base}/saved" --output
  "${base}/stale-review")
string(JSON count LENGTH "${out}" drawing findings)
cp_assert_eq("${count}" "1" "stale index: findings ${out}")
cp_json_assert_eq("${out}" "stale_index" "stale index" drawing findings 0 rule)
cp_json_assert_eq("${out}" "0" "stale index" electrical errors)

check_installation()
message(STATUS "PASS installed_schematic_real_overview")
