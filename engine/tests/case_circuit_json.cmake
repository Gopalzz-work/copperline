cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/circuit-json")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
file(MAKE_DIRECTORY "${base}/input")
file(COPY
  "${FIXTURES}/circuit-json/dual-follower.json"
  "${FIXTURES}/circuit-json/dual-follower-reordered.json"
  "${FIXTURES}/circuit-json/dual-follower-right-r2-pin1.json"
  DESTINATION "${base}/input")

set(base_fixture "${base}/input/dual-follower.json")
set(reordered_fixture "${base}/input/dual-follower-reordered.json")
set(changed_fixture "${base}/input/dual-follower-right-r2-pin1.json")

file(WRITE "${base}/input/malformed.json" "[{\"type\":")
file(WRITE "${base}/input/duplicate.json" [=[[{"type":"source_component","source_component_id":"c1","name":"R1"},{"type":"source_component","source_component_id":"c1","name":"R2"}]]=])
file(WRITE "${base}/input/missing-port.json" [=[[{"type":"source_component","source_component_id":"c1","name":"R1"}]]=])
file(WRITE "${base}/input/ambiguous-port.json" [=[[{"type":"source_component","source_component_id":"c1","name":"R1"},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1},{"type":"source_port","source_port_id":"p2","source_component_id":"c1","pin_number":1}]]=])
file(WRITE "${base}/input/unsupported.json" [=[[{"type":"source_component","source_component_id":"c1","name":"R1"},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1},{"type":"source_port","source_port_id":"p2","source_component_id":"c1","pin_number":2},{"type":"source_net","source_net_id":"n1","name":"V1"},{"type":"source_trace","source_trace_id":"t1","connected_source_port_ids":["p1","p2"],"connected_source_net_ids":["n1"]}]]=])
file(WRITE "${base}/input/internal-connection.json" [=[[{"type":"source_component","source_component_id":"c1","name":"R1","internally_connected_source_port_ids":[["p1","p2"]]},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1},{"type":"source_port","source_port_id":"p2","source_component_id":"c1","pin_number":2}]]=])
file(WRITE "${base}/input/unlisted-field.json" [=[[{"type":"source_component","source_component_id":"c1","name":"R1","source_groupid":"g1"},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1},{"type":"source_port","source_port_id":"p2","source_component_id":"c1","pin_number":2}]]=])
file(WRITE "${base}/input/subcircuit-conflict.json" [=[[{"type":"source_group","source_group_id":"gr","name":"root","subcircuit_id":"s_root"},{"type":"source_group","source_group_id":"gl","name":"LEFT","parent_source_group_id":"gr","subcircuit_id":"s_left","parent_subcircuit_id":"s_root"},{"type":"source_group","source_group_id":"gt","name":"RIGHT","parent_source_group_id":"gr","subcircuit_id":"s_right","parent_subcircuit_id":"s_root"},{"type":"source_component","source_component_id":"c1","name":"R1","source_group_id":"gl","subcircuit_id":"s_right"},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1}]]=])
file(WRITE "${base}/input/subcircuit-id-only.json" [=[[{"type":"source_group","source_group_id":"gr","name":"root","subcircuit_id":"s_root"},{"type":"source_group","source_group_id":"gl","name":"LEFT","parent_source_group_id":"gr","subcircuit_id":"s_left","parent_subcircuit_id":"s_root"},{"type":"source_group","source_group_id":"gt","name":"RIGHT","parent_source_group_id":"gr","subcircuit_id":"s_right","parent_subcircuit_id":"s_root"},{"type":"source_component","source_component_id":"c1","name":"R1","subcircuit_id":"s_left"},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1}]]=])
file(WRITE "${base}/input/subcircuit-parent-only.json" [=[[{"type":"source_group","source_group_id":"gl","name":"LEFT","parent_subcircuit_id":"s_root"},{"type":"source_component","source_component_id":"c1","name":"R1","source_group_id":"gl"},{"type":"source_port","source_port_id":"p1","source_component_id":"c1","pin_number":1}]]=])
file(WRITE "${base}/input/builder-error.json" [=[[{"type":"source_error"}]]=])
file(WRITE "${base}/input/missing-mapping.json" [=[[{"type":"source_component","source_component_id":"u1","name":"U1","unit_count":2},{"type":"source_port","source_port_id":"p1","source_component_id":"u1","pin_number":1}]]=])

string(REPEAT "{\"type\":\"source_board\"}," 4096 record_body)
string(APPEND record_body "{\"type\":\"source_board\"}")
file(WRITE "${base}/input/records-over.json" "[${record_body}]")
string(REPEAT " " 1048577 oversized_text)
file(WRITE "${base}/input/bytes-over.json" "${oversized_text}")

cp_snapshot("${base}/input" input_before)
cp_snapshot("${base}/cwd" cwd_before)

function(cp_run_cli)
  cp_run("${base}/cwd" out err res
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/missing-kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/missing-share"
    "COPPERLINE_KICAD_TIMEOUT_MS=invalid"
    "${CLI}" ${ARGN})
  set(out "${out}" PARENT_SCOPE)
  set(err "${err}" PARENT_SCOPE)
  set(res "${res}" PARENT_SCOPE)
endfunction()

function(cp_run_circuit)
  cp_run_cli(inspect --circuit-json ${ARGN})
  set(out "${out}" PARENT_SCOPE)
  set(err "${err}" PARENT_SCOPE)
  set(res "${res}" PARENT_SCOPE)
endfunction()

function(cp_assert_clean_stderr err label)
  if(NOT "${err}" STREQUAL "")
    message(FATAL_ERROR "${label}: stderr not empty: ${err}")
  endif()
endfunction()

function(cp_assert_circuit_schema json label)
  cp_json_assert_eq("${json}" "copperline.circuit-json.v1"
    "${label}: schema" "schema")
  cp_json_assert_on("${json}" "${label}: ok" "ok")
  cp_json_assert_eq("${json}" "inspect_circuit_json"
    "${label}: operation" "operation")
endfunction()

function(cp_expect_circuit_error result json reason label)
  cp_expect_error("${result}" "${json}" "2" "invalid_input" "${reason}"
    "${label}")
  cp_json_assert_eq("${json}" "copperline.circuit-json.v1"
    "${label}: schema" "schema")
  cp_json_assert_eq("${json}" "inspect_circuit_json"
    "${label}: operation" "operation")
  cp_json_assert_eq("${json}" "2" "${label}: error code" "error" "code")
  string(FIND "${json}" "\"graph\"" graph_pos)
  if(NOT graph_pos EQUAL -1)
    message(FATAL_ERROR "${label}: error report emitted graph")
  endif()
endfunction()

function(cp_expect_usage_error result json label)
  cp_expect_error("${result}" "${json}" "2" "invalid_input" "usage"
    "${label}")
  cp_json_assert_eq("${json}" "copperline.inspect.v1"
    "${label}: schema" "schema")
  cp_json_assert_eq("${json}" "inspect" "${label}: operation" "operation")
  string(FIND "${json}" "\"graph\"" graph_pos)
  if(NOT graph_pos EQUAL -1)
    message(FATAL_ERROR "${label}: usage error emitted graph")
  endif()
endfunction()

function(cp_assert_base_graph json label)
  cp_assert_circuit_schema("${json}" "${label}")
  cp_json_assert_eq("${json}" "5" "${label}: component_count"
    "graph" "component_count")
  cp_json_assert_eq("${json}" "16" "${label}: pin_count"
    "graph" "pin_count")
  cp_json_assert_eq("${json}" "6" "${label}: net_count"
    "graph" "net_count")
  cp_json_assert_eq("${json}" "16" "${label}: connected_pin_count"
    "graph" "connected_pin_count")
  cp_json_assert_eq("${json}"
    "Circuit JSON: 5 components, 16 pins, 6 nets, 16 connected pins."
    "${label}: summary" "summary")

  set(expected_components
    "/|c_u1|U1|3"
    "/LEFT|c_left_r1|R1|1"
    "/LEFT|c_left_r2|R2|1"
    "/RIGHT|c_right_r1|R1|1"
    "/RIGHT|c_right_r2|R2|1")
  cp_json_length("${json}" count "graph" "components")
  cp_assert_eq("${count}" "5" "${label}: component array length")
  foreach(i RANGE 0 4)
    list(GET expected_components ${i} expected)
    string(JSON path GET "${json}" "graph" "components" ${i} "instance_path")
    string(JSON id GET "${json}" "graph" "components" ${i} "source_component_id")
    string(JSON ref GET "${json}" "graph" "components" ${i} "display_reference")
    string(JSON units GET "${json}" "graph" "components" ${i} "unit_count")
    cp_assert_eq("${path}|${id}|${ref}|${units}" "${expected}"
      "${label}: component ${i}")
  endforeach()

  set(expected_pins
    "/|c_u1|1|p_u1_1|1|OUT_A"
    "/|c_u1|2|p_u1_2|1|OUT_A"
    "/|c_u1|3|p_u1_3|1|BIAS_A"
    "/|c_u1|4|p_u1_4|3|GND"
    "/|c_u1|5|p_u1_5|2|BIAS_B"
    "/|c_u1|6|p_u1_6|2|OUT_B"
    "/|c_u1|7|p_u1_7|2|OUT_B"
    "/|c_u1|8|p_u1_8|3|V5"
    "/LEFT|c_left_r1|1|p_left_r1_1|1|V5"
    "/LEFT|c_left_r1|2|p_left_r1_2|1|BIAS_A"
    "/LEFT|c_left_r2|1|p_left_r2_1|1|BIAS_A"
    "/LEFT|c_left_r2|2|p_left_r2_2|1|GND"
    "/RIGHT|c_right_r1|1|p_right_r1_1|1|V5"
    "/RIGHT|c_right_r1|2|p_right_r1_2|1|BIAS_B"
    "/RIGHT|c_right_r2|1|p_right_r2_1|1|BIAS_B"
    "/RIGHT|c_right_r2|2|p_right_r2_2|1|GND")
  cp_json_length("${json}" count "graph" "pins")
  cp_assert_eq("${count}" "16" "${label}: pin array length")
  foreach(i RANGE 0 15)
    list(GET expected_pins ${i} expected)
    string(JSON path GET "${json}" "graph" "pins" ${i} "instance_path")
    string(JSON id GET "${json}" "graph" "pins" ${i} "source_component_id")
    string(JSON pin GET "${json}" "graph" "pins" ${i} "pin_number")
    string(JSON port GET "${json}" "graph" "pins" ${i} "source_port_id")
    string(JSON unit GET "${json}" "graph" "pins" ${i} "unit")
    string(JSON net GET "${json}" "graph" "pins" ${i} "net")
    cp_assert_eq("${path}|${id}|${pin}|${port}|${unit}|${net}" "${expected}"
      "${label}: pin ${i}")
  endforeach()

  set(expected_net_ids n_bias_a n_bias_b n_gnd n_out_a n_out_b n_v5)
  set(expected_net_names BIAS_A BIAS_B GND OUT_A OUT_B V5)
  set(expected_net_counts 3 3 3 2 2 3)
  set(expected_net_pins
    "/|c_u1|3" "/LEFT|c_left_r1|2" "/LEFT|c_left_r2|1"
    "/|c_u1|5" "/RIGHT|c_right_r1|2" "/RIGHT|c_right_r2|1"
    "/|c_u1|4" "/LEFT|c_left_r2|2" "/RIGHT|c_right_r2|2"
    "/|c_u1|1" "/|c_u1|2"
    "/|c_u1|6" "/|c_u1|7"
    "/|c_u1|8" "/LEFT|c_left_r1|1" "/RIGHT|c_right_r1|1")
  cp_json_length("${json}" count "graph" "nets")
  cp_assert_eq("${count}" "6" "${label}: net array length")
  set(cursor 0)
  foreach(i RANGE 0 5)
    list(GET expected_net_ids ${i} expected_id)
    list(GET expected_net_names ${i} expected_name)
    list(GET expected_net_counts ${i} expected_count)
    cp_json_assert_eq("${json}" "${expected_id}" "${label}: net ${i} id"
      "graph" "nets" ${i} "source_net_id")
    cp_json_assert_eq("${json}" "${expected_name}" "${label}: net ${i} name"
      "graph" "nets" ${i} "name")
    cp_json_length("${json}" count "graph" "nets" ${i} "pins")
    cp_assert_eq("${count}" "${expected_count}"
      "${label}: net ${i} pin count")
    math(EXPR last "${expected_count}-1")
    foreach(j RANGE 0 ${last})
      math(EXPR index "${cursor}+${j}")
      list(GET expected_net_pins ${index} expected)
      string(JSON path GET "${json}" "graph" "nets" ${i} "pins" ${j}
        "instance_path")
      string(JSON id GET "${json}" "graph" "nets" ${i} "pins" ${j}
        "source_component_id")
      string(JSON pin GET "${json}" "graph" "nets" ${i} "pins" ${j}
        "pin_number")
      cp_assert_eq("${path}|${id}|${pin}" "${expected}"
        "${label}: net ${i} pin ${j}")
    endforeach()
    math(EXPR cursor "${cursor}+${expected_count}")
  endforeach()
endfunction()

function(cp_net_signature json index out_var)
  string(JSON id GET "${json}" "graph" "nets" ${index} "source_net_id")
  string(JSON name GET "${json}" "graph" "nets" ${index} "name")
  string(JSON count LENGTH "${json}" "graph" "nets" ${index} "pins")
  set(sig "${id}|${name}|${count}")
  if(count GREATER 0)
    math(EXPR last "${count}-1")
    foreach(j RANGE 0 ${last})
      string(JSON path GET "${json}" "graph" "nets" ${index} "pins" ${j}
        "instance_path")
      string(JSON id2 GET "${json}" "graph" "nets" ${index} "pins" ${j}
        "source_component_id")
      string(JSON pin GET "${json}" "graph" "nets" ${index} "pins" ${j}
        "pin_number")
      string(APPEND sig "|${path}|${id2}|${pin}")
    endforeach()
  endif()
  set(${out_var} "${sig}" PARENT_SCOPE)
endfunction()

function(cp_assert_changed_graph base_json changed_json label)
  cp_assert_circuit_schema("${changed_json}" "${label}")
  cp_json_assert_eq("${changed_json}" "5" "${label}: component_count"
    "graph" "component_count")
  cp_json_assert_eq("${changed_json}" "16" "${label}: pin_count"
    "graph" "pin_count")
  cp_json_assert_eq("${changed_json}" "6" "${label}: net_count"
    "graph" "net_count")
  cp_json_assert_eq("${changed_json}" "16" "${label}: connected_pin_count"
    "graph" "connected_pin_count")
  foreach(i RANGE 0 4)
    foreach(field instance_path source_component_id display_reference unit_count)
      string(JSON base_val GET "${base_json}" "graph" "components" ${i}
        "${field}")
      string(JSON changed_val GET "${changed_json}" "graph" "components" ${i}
        "${field}")
      cp_assert_eq("${changed_val}" "${base_val}"
        "${label}: component ${i} ${field}")
    endforeach()
  endforeach()

  set(changed_count 0)
  foreach(i RANGE 0 15)
    foreach(field instance_path source_component_id pin_number
        source_port_id unit)
      string(JSON base_val GET "${base_json}" "graph" "pins" ${i} "${field}")
      string(JSON changed_val GET "${changed_json}" "graph" "pins" ${i}
        "${field}")
      cp_assert_eq("${changed_val}" "${base_val}"
        "${label}: pin ${i} ${field}")
    endforeach()
    string(JSON base_net GET "${base_json}" "graph" "pins" ${i} "net")
    string(JSON changed_net GET "${changed_json}" "graph" "pins" ${i} "net")
    if(NOT changed_net STREQUAL base_net)
      math(EXPR changed_count "${changed_count}+1")
      string(JSON path GET "${changed_json}" "graph" "pins" ${i}
        "instance_path")
      string(JSON id GET "${changed_json}" "graph" "pins" ${i}
        "source_component_id")
      string(JSON pin GET "${changed_json}" "graph" "pins" ${i} "pin_number")
      cp_assert_eq("${path}|${id}|${pin}" "/RIGHT|c_right_r2|1"
        "${label}: changed pin identity")
      cp_assert_eq("${base_net}" "BIAS_B" "${label}: changed base net")
      cp_assert_eq("${changed_net}" "BIAS_A" "${label}: changed new net")
    endif()
  endforeach()
  cp_assert_eq("${changed_count}" "1" "${label}: changed pin count")

  set(differing_nets "")
  foreach(i RANGE 0 5)
    cp_net_signature("${base_json}" ${i} base_sig)
    cp_net_signature("${changed_json}" ${i} changed_sig)
    if(NOT changed_sig STREQUAL base_sig)
      string(JSON net_name GET "${changed_json}" "graph" "nets" ${i} "name")
      list(APPEND differing_nets "${net_name}")
    endif()
  endforeach()
  cp_assert_eq("${differing_nets}" "BIAS_A;BIAS_B"
    "${label}: differing nets")
  cp_net_signature("${changed_json}" 0 changed_sig)
  cp_assert_eq("${changed_sig}"
    "n_bias_a|BIAS_A|4|/|c_u1|3|/LEFT|c_left_r1|2|/LEFT|c_left_r2|1|/RIGHT|c_right_r2|1"
    "${label}: changed BIAS_A pins")
  cp_net_signature("${changed_json}" 1 changed_sig)
  cp_assert_eq("${changed_sig}"
    "n_bias_b|BIAS_B|2|/|c_u1|5|/RIGHT|c_right_r1|2"
    "${label}: changed BIAS_B pins")
endfunction()

cp_run_cli(--help)
cp_assert_eq("${res}" "0" "--help exit (${err})")
cp_assert_clean_stderr("${err}" "--help")
if(NOT "${out}" MATCHES "Usage: copperline inspect <project-dir-or-file> \\[--part REF\\] \\[--net NAME\\]")
  message(FATAL_ERROR "--help lost the existing inspect usage: ${out}")
endif()
if(NOT "${out}" MATCHES "copperline inspect --circuit-json <file>")
  message(FATAL_ERROR "--help lacks the Circuit JSON usage: ${out}")
endif()

cp_run_cli(--version)
cp_assert_eq("${res}" "0" "--version exit (${err})")
cp_assert_clean_stderr("${err}" "--version")
# VERSION is that of project() in CMakeLists.txt. The program has its own one in
# copperline.h. A person decides about a package by the version, so both agree.
if(NOT VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
  message(FATAL_ERROR "The project has no version of three numbers: ${VERSION}")
endif()
cp_assert_eq("${out}" "copperline ${VERSION}\n"
  "--version against the version in CMakeLists.txt")

cp_run_circuit("${base_fixture}")
cp_assert_clean_stderr("${err}" "base fixture")
cp_assert_eq("${res}" "0" "base fixture exit (${err})")
set(base_out "${out}")
cp_assert_base_graph("${base_out}" "base fixture")

cp_run_circuit("${base_fixture}")
cp_assert_eq("${res}" "0" "repeat base exit (${err})")
cp_assert_eq("${out}" "${base_out}" "base deterministic output")

cp_run_circuit("${reordered_fixture}")
cp_assert_clean_stderr("${err}" "reordered fixture")
cp_assert_eq("${res}" "0" "reordered fixture exit (${err})")
cp_assert_eq("${out}" "${base_out}" "reordered output matches base")

cp_run_circuit("${changed_fixture}")
cp_assert_clean_stderr("${err}" "changed fixture")
cp_assert_eq("${res}" "0" "changed fixture exit (${err})")
if("${out}" STREQUAL "${base_out}")
  message(FATAL_ERROR "changed fixture report did not change")
endif()
cp_assert_changed_graph("${base_out}" "${out}" "changed fixture")

cp_run_circuit("${base}/input/missing-mapping.json")
cp_assert_clean_stderr("${err}" "missing mapping")
cp_expect_circuit_error("${res}" "${out}" "missing_unit_mapping" "missing mapping")

foreach(case IN ITEMS
    "malformed.json|invalid_json|malformed json"
    "duplicate.json|duplicate_identity|duplicate identity"
    "missing-port.json|missing_port|missing port"
    "ambiguous-port.json|ambiguous_port|ambiguous port"
    "unsupported.json|unsupported_construct|unsupported construct"
    "internal-connection.json|unsupported_construct|internal connection"
    "unlisted-field.json|unsupported_construct|unlisted field"
    "subcircuit-conflict.json|ambiguous_group|subcircuit conflict"
    "subcircuit-id-only.json|unsupported_construct|subcircuit ID only"
    "subcircuit-parent-only.json|unsupported_construct|subcircuit parent only"
    "builder-error.json|builder_error|builder error"
    "records-over.json|limit_exceeded|record limit"
    "bytes-over.json|limit_exceeded|byte limit")
  string(REPLACE "|" ";" parts "${case}")
  list(GET parts 0 file)
  list(GET parts 1 reason)
  list(GET parts 2 label)
  cp_run_circuit("${base}/input/${file}")
  cp_assert_clean_stderr("${err}" "${label}")
  cp_expect_circuit_error("${res}" "${out}" "${reason}" "${label}")
endforeach()

cp_run_circuit("${base}/input/missing.json")
cp_assert_clean_stderr("${err}" "missing input")
cp_expect_circuit_error("${res}" "${out}" "missing_input" "missing input")

cp_run_circuit("${base}/input")
cp_assert_clean_stderr("${err}" "directory input")
cp_expect_circuit_error("${res}" "${out}" "unreadable_input" "directory input")

cp_run_cli(inspect --circuit-json)
cp_assert_clean_stderr("${err}" "missing circuit value")
cp_expect_usage_error("${res}" "${out}" "missing circuit value")

cp_run_cli(inspect --circuit-json --part R1)
cp_assert_clean_stderr("${err}" "circuit value before option")
cp_expect_usage_error("${res}" "${out}" "circuit value before option")

cp_run_cli(inspect --circuit-json "${base_fixture}" --part R1)
cp_assert_clean_stderr("${err}" "circuit with part")
cp_expect_usage_error("${res}" "${out}" "circuit with part")

cp_run_cli(inspect --part R1 --circuit-json "${base_fixture}")
cp_assert_clean_stderr("${err}" "part before circuit")
cp_expect_usage_error("${res}" "${out}" "part before circuit")

cp_run_cli(inspect --circuit-json "${base_fixture}" extra)
cp_assert_clean_stderr("${err}" "circuit with extra path")
cp_expect_usage_error("${res}" "${out}" "circuit with extra path")

cp_run_cli(inspect "${FIXTURES}/inspect-mini" --net --circuit-json)
cp_assert_clean_stderr("${err}" "net before circuit-json option")
cp_expect_usage_error("${res}" "${out}" "net consumes circuit-json option")

cp_run_cli(inspect --net --circuit-json "${base_fixture}")
cp_assert_clean_stderr("${err}" "circuit-json after net option")
cp_expect_usage_error("${res}" "${out}" "net consumes circuit-json before file")

cp_run_cli(inspect --net --circuit-json "${FIXTURES}/inspect-mini")
cp_assert_clean_stderr("${err}" "circuit-json project after net option")
cp_expect_usage_error("${res}" "${out}" "net consumes circuit-json before project")

cp_run_cli(inspect --net --circuit-json)
cp_assert_clean_stderr("${err}" "circuit-json with no trailing path")
cp_expect_usage_error("${res}" "${out}" "net consumes circuit-json alone")

cp_run_cli(inspect --circuit-json "${base_fixture}" --net VCC)
cp_assert_clean_stderr("${err}" "circuit-json with net after")
cp_expect_usage_error("${res}" "${out}" "circuit-json with net after")

cp_run_cli(inspect --net VCC --circuit-json "${base_fixture}")
cp_assert_clean_stderr("${err}" "circuit-json with net before")
cp_expect_usage_error("${res}" "${out}" "circuit-json with net before")

cp_run_cli(inspect --net --help)
cp_assert_clean_stderr("${err}" "net before help option")
cp_expect_usage_error("${res}" "${out}" "net consumes help option")

cp_run_cli(inspect --net -h)
cp_assert_clean_stderr("${err}" "net before short help option")
cp_expect_usage_error("${res}" "${out}" "net consumes short help option")

cp_run_cli(inspect --net --part R1)
cp_assert_clean_stderr("${err}" "net before part option")
cp_expect_usage_error("${res}" "${out}" "net consumes part option")

cp_run_cli(inspect --part --circuit-json "${base_fixture}")
cp_assert_clean_stderr("${err}" "part before circuit-json option")
cp_expect_usage_error("${res}" "${out}" "part consumes circuit-json option")

cp_snapshot("${base}/input" input_after)
cp_assert_unchanged("${input_before}" "${input_after}"
  "circuit input byte preservation")
cp_snapshot("${base}/cwd" cwd_after)
cp_assert_unchanged("${cwd_before}" "${cwd_after}"
  "circuit working directory preservation")
message(STATUS "PASS installed_circuit_json")
