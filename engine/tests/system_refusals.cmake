# The refusals of case_system_simulation.cmake. Each of them has a new copy of
# the inputs with one change. No program of the simulator starts: the setting of
# the simulator is not valid, and no result has the reason of that setting.
cmake_policy(SET CMP0054 NEW)
set(omc "${base}/missing")
set(scenario "scenario-pass.json")

function(change label status reason name from to)
  fresh()
  edit("${name}" "${from}" "${to}")
  refused("${label}" "${status}" "${reason}" "${base}/in/${scenario}"
    --output evidence)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The same for a file with a digest. The message of the old review has the new
# digest, and the scenario gets it.
function(change_reviewed label status reason member name from to)
  change("${label}: review" 2 review_stale "${name}" "${from}" "${to}")
  approve("${scenario}" "${member}" "${name}")
  refused("${label}" "${status}" "${reason}" "${base}/in/${scenario}"
    --output evidence)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The text of the scenario
change("syntax" 2 malformed_json scenario-pass.json "\"tests\": [" "\"tests\": [[")
change("schema" 2 unsupported_schema scenario-pass.json
  "copperline.scenario/1" "copperline.scenario/2")
change("member" 2 unsupported_field scenario-pass.json
  "\"reference\"" "\"ground\"")
change("window" 2 invalid_window scenario-pass.json
  "\"before\": {\"value\": 14," "\"before\": {\"value\": 4,")
change("second port" 2 duplicate_port scenario-pass.json
  "\"name\": \"rail_3v3\"" "\"name\": \"rail_5v\"")
change("port of a measure" 2 unknown_port scenario-pass.json
  "\"kind\": \"minimum\", \"port\": \"rail_5v\""
  "\"kind\": \"minimum\", \"port\": \"rail_9v\"")

# The files
change("no circuit" 2 missing_input scenario-pass.json
  "\"rails.circuit.json\"" "\"other.circuit.json\"")
cp_json_assert_match("${out}" "circuit file other.circuit.json does not exist"
  "no circuit" error message)
fresh()
refused("no scenario" 2 missing_input "${base}/in/other.json" --output evidence)
refused("directory" 2 unreadable_input "${base}/in" --output evidence)
if(UNIX)
  # A link out of the directory of the scenario is not an input.
  fresh()
  file(MAKE_DIRECTORY "${base}/outside")
  file(RENAME "${base}/in/RailSequence.mo" "${base}/outside/RailSequence.mo")
  cp_require_symlink("${base}/outside/RailSequence.mo"
    "${base}/in/RailSequence.mo" "link")
  refused("link" 2 unreadable_input "${base}/in/scenario-pass.json"
    --output evidence)
endif()
change("other directory" 2 invalid_value scenario-pass.json
  "\"RailSequence.mo\"" "\"../RailSequence.mo\"")
fresh()
string(REPEAT "// comment\n" 24000 comment)
file(APPEND "${base}/in/RailSequence.mo" "${comment}")
refused("large model" 2 limit_exceeded "${base}/in/scenario-pass.json"
  --output evidence)

# The circuit
change("net" 2 unknown_net scenario-pass.json "\"net\": \"+3V3\"" "\"net\": \"+3V4\"")
change("reference" 2 unknown_net scenario-pass.json "\"reference\": \"GND\""
  "\"reference\": \"AGND\"")
change("component" 2 unknown_pin scenario-pass.json "\"c_u3\"" "\"c_u9\"")
change("pin of another net" 2 pin_not_in_net scenario-pass.json
  "{\"component\": \"c_j2\", \"pin\": \"1\"}"
  "{\"component\": \"c_j2\", \"pin\": \"2\"}")

# The requirements
change("requirement" 2 unknown_requirement scenario-pass.json
  "\"requirement\": \"SEQ-01\"" "\"requirement\": \"SEQ-02\"")
change("method" 2 unknown_method scenario-pass.json
  "openmodelica:load-step" "openmodelica:other")
change("subject" 2 subject_mismatch scenario-pass.json
  "\"kind\": \"minimum\", \"port\": \"rail_5v\""
  "\"kind\": \"minimum\", \"port\": \"rail_3v3\"")
change("dimension" 2 incompatible_unit scenario-pass.json
  "\"kind\": \"delay\",
        \"from\": {\"port\": \"rail_5v\", \"rises_to\": {\"value\": 4.5, \"unit\": \"V\"}},
        \"to\": {\"port\": \"rail_3v3\", \"rises_to\": {\"value\": 3, \"unit\": \"V\"}}"
  "\"kind\": \"final\", \"port\": \"rail_3v3\"")
change("one limit" 2 measure_mismatch scenario-pass.json
  "\"kind\": \"range\", \"port\": \"rail_5v\""
  "\"kind\": \"maximum\", \"port\": \"rail_5v\"")
change("one sample of a transient" 2 measure_mismatch scenario-pass.json
  "\"kind\": \"minimum\"" "\"kind\": \"final\"")
change("parameter of the solver" 2 reserved_parameter scenario-pass.json
  "\"name\": \"iStep\"" "\"name\": \"stopTime\"")
change("sign of the tolerance" 2 invalid_value scenario-pass.json
  "\"1e-8\"" "\"+1e-6\"")
change("steady state" 2 missing_information scenario-pass.json
  "\"port\": \"rail_3v3\", \"after\": {\"value\": 10, \"unit\": \"ms\"}"
  "\"port\": \"rail_3v3\"")
change("condition" 2 unknown_condition scenario-pass.json
  "\"condition\": \"load_step\"" "\"condition\": \"load_jump\"")
change("open condition" 2 unbound_condition scenario-pass.json
  "        {\"name\": \"vIn\", \"condition\": \"input\"},\n" "")
change("both" 2 contradictory_binding scenario-pass.json "\"not_modelled\": []"
  "\"not_modelled\": [{\"behaviour\": \"Text\", \"requirement\": \"SEQ-01\"}]")
change("requirements" 2 syntax requirements-modelled.json
  "\"mandatory\": true" "\"mandatory\": ")

# A file after a new review
change_reviewed("limits" 2 subject_mismatch requirements
  requirements-modelled.json
  "\"subject\": \"+5V\",\n      \"measurement\": \"voltage\""
  "\"subject\": \"+3V3\",\n      \"measurement\": \"voltage\"")
change_reviewed("circuit" 2 unknown_net circuit rails.circuit.json
  "\"+3V3\"" "\"+3V4\"")
change_reviewed("model that prints" 4 unsupported_model model RailSequence.mo
  "equation" "equation\n  when time > 1 then Modelica.Utilities.Streams.print(\"x\"); end when;")
change_reviewed("model that hides a warning" 4 unsupported_model model
  RailSequence.mo "end RailSequence;"
  "end RailSequence;\nfunction getErrorString output String s; algorithm s := \"\"; end getErrorString;")

# The arguments
fresh()
foreach(arguments IN ITEMS "" "${base}/in/scenario-pass.json" "--output;new"
    "${base}/in/scenario-pass.json;--output" "a.json;b.json;--output;new"
    "a.json;--output;new;--output;new" "a.json;--output;new;--other"
    "a.json;--output;--help2")
  refused("usage '${arguments}'" 2 usage ${arguments})
endforeach()
cp_run("${base}/out" out err result "${CLI}" simulate system --help)
cp_assert_eq("${result}" "0" "help")
cp_assert_match("${out}" "^Usage: copperline simulate system <scenario.json> --output"
  "help")
foreach(words IN ITEMS "simulate" "simulate;other" "simulate;--help2")
  cp_run("${base}/out" out err result "${CLI}" ${words})
  cp_expect_error("${result}" "${out}" 2 invalid_input usage "${words}")
endforeach()
cp_run("${base}/out" out err result "${CLI}" --help)
cp_assert_match("${out}" "copperline simulate system <scenario.json>" "main help")
