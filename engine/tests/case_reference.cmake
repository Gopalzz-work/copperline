# A design with two instances of the example: values, pins, blockers, edits
# and errors (ticket #11, criteria 1 to 3).
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/reference_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/reference")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")

# The shipped circuit has no review, so it cannot be used as it is.
file(COPY "${ref_example}/" DESTINATION "${base}/shipped")
cp_ref_blockers("${base}/shipped" "shipped circuit" circuit.json
  none unreviewed_reference adjustable-linear-regulator)
cp_json_assert_eq("${out}" "unreviewed" "shipped circuit" circuits 0 review
  status)
cp_ref_blockers("${base}/shipped" "shipped example" example.json
  REG1 unreviewed_reference adjustable-linear-regulator
  REG2 unreviewed_reference adjustable-linear-regulator)

# Two instances with a reviewed circuit.
set(good "${base}/good")
cp_ref_prepare("${good}")
cp_ref_check("${good}" "example" 0 example.json)
cp_json_assert_on("${out}" "example" ok)
cp_json_assert_off("${out}" "example" design_verified)
cp_json_assert_eq("${out}" "REG1" "example" instances 0 id)
cp_json_assert_eq("${out}" "REG2" "example" instances 1 id)
set(report "${out}")

# Each value names its input and its reference.
cp_part_find("${report}" "vin" instances 0 parameters -- id vin
  state pass)
cp_ref_text("${report}" "vin" "\"meaning\":\"Supply voltage at the input pin\",\"min\":11.4,\"max\":12.6,\"unit\":\"V\"")
foreach(_case IN ITEMS "place;instances[0].parameters[0]"
    "requirement;RAIL-5V" "condition;input")
  list(GET _case 0 key)
  list(GET _case 1 value)
  cp_json_assert_eq("${report}" "${value}" "vin" instances 0 parameters
    ${found_index} input ${key})
endforeach()
cp_json_assert_eq("${report}" "ds" "vin" instances 0 parameters ${found_index}
  reference source)
cp_part_find("${report}" "R2" instances 1 parts -- id R2 unit ohm
  orderable_id CPT-R0603-390R)
cp_ref_text("${report}" "R2" "\"min\":386.1,\"max\":393.9,\"unit\":\"ohm\"")
cp_json_assert_eq("${report}" "parts/resistor-390r.json" "R2" instances 1
  parts ${found_index} input record)
cp_part_find("${report}" "D1" instances 1 parts -- id D1 fitted OFF)

# 1.2 * (1 + 712.8 / 242.4) = 4.72871... and
# 1.3 * (1 + 727.2 / 237.6) + 0.0001 * 727.2 = 5.35149... The report rounds
# to nine digits, down for the minimum and up for the maximum.
cp_part_find("${report}" "vout of REG1" instances 0 calculations -- id vout
  state pass)
cp_ref_text("${report}" "vout of REG1" "\"min\":4.72871287,\"max\":5.35150788,\"unit\":\"V\"")
cp_ref_text("${report}" "vout of REG2" "\"min\":3.11138613,\"max\":3.49456677,\"unit\":\"V\"")
cp_part_find("${report}" "requirement of REG1" instances 0 requirements -- id
  RAIL-5V state pass)
cp_part_find("${report}" "requirement of REG2" instances 1 requirements -- id
  RAIL-3V3 state pass)
cp_part_find("${report}" "shared supply" shared_nets -- net +12V)
cp_part_find("${report}" "placement" instances 0 placement -- id place_c1)
cp_part_find("${report}" "verification" instances 0 verification --
  id bench_vout)

# The exact pin map. The rest of the engine reads the same map from the
# Circuit JSON output.
set(map "")
foreach(_instance IN ITEMS 0 1)
  string(JSON count LENGTH "${report}" instances ${_instance} pins)
  math(EXPR last "${count}-1")
  foreach(_pin RANGE ${last})
    string(JSON part GET "${report}" instances ${_instance} pins ${_pin} part)
    string(JSON number GET "${report}" instances ${_instance} pins ${_pin}
      number)
    string(JSON net GET "${report}" instances ${_instance} pins ${_pin} net)
    list(APPEND map "${_instance}:${part}.${number}=${net}")
  endforeach()
endforeach()
cp_assert_eq("${map}" "0:U1.1=REG1/ADJ;0:U1.2=+5V;0:U1.3=+12V;0:R1.1=+5V;0:R1.2=REG1/ADJ;0:R2.1=REG1/ADJ;0:R2.2=GND;0:C1.1=+12V;0:C1.2=GND;0:C2.1=+5V;0:C2.2=GND;0:D1.1=+12V;0:D1.2=+5V;1:U1.1=REG2/ADJ;1:U1.2=+3V3;1:U1.3=+12V;1:R1.1=+3V3;1:R1.2=REG2/ADJ;1:R2.1=REG2/ADJ;1:R2.2=GND;1:C1.1=+12V;1:C1.2=GND" "pin map")
cp_ref_check("${good}" "circuit json" 0 example.json --circuit-json)
file(WRITE "${base}/graph.json" "${out}")
cp_run_no_cli("${base}/empty" "${base}" out err result
  inspect --circuit-json graph.json)
cp_assert_eq("${result}" "0" "graph: ${out}")
cp_json_assert_eq("${out}" "10" "graph" graph component_count)
cp_json_assert_eq("${out}" "22" "graph" graph connected_pin_count)
cp_json_assert_eq("${out}" "6" "graph" graph net_count)
foreach(_pin IN LISTS map)
  string(REGEX MATCH "^([01]):([A-Z0-9]+)\\.([0-9]+)=(.*)$" all "${_pin}")
  math(EXPR name "${CMAKE_MATCH_1}+1")
  cp_part_find("${out}" "graph" graph pins -- instance_path "/REG${name}"
    source_component_id "REG${name}.${CMAKE_MATCH_2}"
    pin_number "${CMAKE_MATCH_3}" net "${CMAKE_MATCH_4}")
endforeach()

# A local edit of one instance does not change the other one.
set(edit "${base}/edit")
file(COPY "${good}/" DESTINATION "${edit}")
cp_ref_edit("${edit}/example.json" "\"id\": \"REG1\"" "\"connections\""
  "\"edits\": [{\"part\": \"C2\", \"pin\": \"1\", \"net\": \"IN\", \"reason\": \"Bench test\"}], \"connections\"")
cp_ref_blockers("${edit}" "local edit" example.json REG1 local_edit C2.1)
cp_json_assert_off("${out}" "REG1" instances 0 accepted)
cp_json_assert_on("${out}" "REG2" instances 1 accepted)
cp_part_find("${out}" "edited pin" instances 0 pins -- part C2 number 1
  net +12V reference_node OUT edited ON)
string(JSON before GET "${report}" instances 1)
string(JSON after GET "${out}" instances 1)
cp_assert_eq("${after}" "${before}" "the other instance after a local edit")
cp_ref_check("${edit}" "circuit json of a blocked design" 3 example.json
  --circuit-json)
cp_json_assert_eq("${out}" "copperline.reference-check.v1" "blocked design"
  schema)

# Each case changes one place of the accepted design:
# LABEL FILE ANCHOR FROM TO, then the blockers.
function(cp_ref_case label file anchor from to)
  file(REMOVE_RECURSE "${base}/case")
  file(COPY "${good}/" DESTINATION "${base}/case")
  cp_ref_edit("${base}/case/${file}" "${anchor}" "${from}" "${to}")
  cp_ref_blockers("${base}/case" "${label}" example.json ${ARGN})
  set(out "${out}" PARENT_SCOPE)
endfunction()

cp_ref_case("load above the range" example.json "\"id\": \"REG2\""
  "\"max\": 50,\n          \"unit\": \"mA\"" "\"max\": 1600,\n          \"unit\": \"mA\""
  REG2 out_of_range iload REG2 limit_not_checked iout_range
  REG2 limit_not_checked tj_range)
cp_json_assert_on("${out}" "REG1" instances 0 accepted)
cp_ref_case("air that is too hot" example.json "\"id\": \"REG2\""
  "\"max\": 50,\n          \"unit\": \"degC\"" "\"max\": 100,\n          \"unit\": \"degC\""
  REG2 limit_not_checked tj_range)
cp_part_find("${out}" "bounds that can be too wide" instances 1 limits --
  id tj_range state not_checked reason conservative_bounds)
cp_ref_case("small capacitor" example.json "\"part\": \"C1\""
  "\"value\": 1," "\"value\": 0.12," REG1 limit_failed c1_min)
cp_ref_case("load below the requirement" example.json "\"id\": \"REG2\""
  "\"max\": 50," "\"max\": 40," REG2 requirement_not_covered iload
  REG2 limit_not_checked iout_range REG2 limit_not_checked tj_range)
cp_ref_case("missing parameter" example.json "\"name\": \"iload\""
  "\"name\": \"iload\",\n          \"min\": 10,\n          \"max\": 100,\n          \"unit\": \"mA\",\n          \"requirement\": \"RAIL-5V\",\n          \"condition\": \"load\"\n        },\n        {\n          \"name\": \"ambient\""
  "\"name\": \"ambient\""
  REG1 missing_parameter iload REG1 limit_not_checked iout_range
  REG1 limit_not_checked tj_range)
cp_ref_case("missing mandatory part" example.json "\"part\": \"C1\""
  "\"part\": \"C1\",\n          \"record\": \"parts/capacitor-1u.json\",\n          \"value\": 1,\n          \"unit\": \"uF\",\n          \"tolerance_percent\": 20"
  "\"part\": \"C1\", \"fitted\": false, \"reason\": \"No space\""
  REG1 missing_part C1 REG1 limit_not_checked c1_min)
cp_ref_case("optional part without a statement" example.json
  "The load has its own"
  "\n        },\n        {\n          \"part\": \"D1\",\n          \"fitted\": false,\n          \"reason\": \"There is no output capacitor in this instance.\""
  ""
  REG2 part_not_stated D1)
cp_ref_case("wrong pin function" parts/lm317dcyr.json "\"pins\""
  "\"function\": \"OUTPUT\"" "\"function\": \"INPUT\""
  REG1 pin_function_differs U1.2 REG2 pin_function_differs U1.2)
cp_ref_case("part that the circuit does not cover" parts/lm317dcyr.json "{"
  "\"LM317DCYR\"" "\"LM317KCT\"" REG1 part_not_covered U1
  REG2 part_not_covered U1)
cp_ref_case("ports on one net" example.json "\"connections\"" "\"+5V\""
  "\"+12V\"" REG1 ports_joined OUT)
cp_ref_case("port without a net" example.json "\"connections\""
  "\"port\": \"OUT\",\n          \"net\": \"+5V\"\n        },\n        {" ""
  REG1 unconnected_port OUT)
cp_ref_case("value outside the requirement" example.json "\"part\": \"R2\""
  "\"value\": 720" "\"value\": 820" REG1 requirement_failed RAIL-5V)
cp_ref_case("changed reference" circuit.json "\"id\": \"vref\""
  "\"max\": 1.3" "\"max\": 1.31"
  REG1 stale_reference_review adjustable-linear-regulator
  REG2 stale_reference_review adjustable-linear-regulator)
cp_ref_case("other revision" circuit.json "{"
  "\"revision\": \"1\"" "\"revision\": \"2\""
  REG1 stale_reference_review adjustable-linear-regulator
  REG2 stale_reference_review adjustable-linear-regulator)

cp_ref_blockers("${base}/case" "circuit file with a stale review" circuit.json
  none stale_reference_review adjustable-linear-regulator)

# Errors of the input
file(COPY "${good}/" DESTINATION "${base}/bad")
cp_ref_error("${base}/bad" "missing file" missing_file none.json)
cp_ref_error("${base}/bad" "part record as a design" unsupported_schema
  parts/diode.json)
file(WRITE "${base}/bad/text.json" "{")
cp_ref_error("${base}/bad" "not JSON" invalid_json text.json)
string(REPEAT " " 1048577 large)
file(WRITE "${base}/bad/large.json" "${large}")
cp_ref_error("${base}/bad" "too large" limit_exceeded large.json)
cp_ref_edit("${base}/bad/example.json" "{" "parts/diode.json"
  "../good/parts/diode.json")
cp_ref_error("${base}/bad" "path outside the directory" path_escape
  example.json)
cp_ref_edit("${base}/bad/example.json" "{" "../good/parts/diode.json"
  "parts/none.json")
cp_ref_error("${base}/bad" "missing record" missing_file example.json)
cp_json_assert_eq("${out}" "parts/none.json" "missing record" error file)
cp_ref_edit("${base}/bad/example.json" "{" "parts/none.json" "circuit.json")
cp_ref_error("${base}/bad" "circuit file as a record" unsupported_schema
  example.json)
foreach(_args IN ITEMS "" "a.json;b.json" "a.json;--reviewed"
    "a.json;--circuit-json;--circuit-json" "a.json;--other")
  cp_ref_error("${base}/bad" "usage ${_args}" usage ${_args})
endforeach()
message(STATUS "PASS installed_reference")
