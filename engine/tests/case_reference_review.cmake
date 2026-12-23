# Compare a design with its reviewed binding: which items need a new review
# after a change of an instance or of the reference (ticket #11, criterion 4).
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/reference_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/reference-review")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
set(good "${base}/good")
cp_ref_prepare("${good}")
cp_ref_check("${good}" "first check" 0 example.json)
string(JSON binding GET "${out}" binding)
file(WRITE "${good}/binding.json" "${binding}")
cp_ref_check("${good}" "same design" 0 example.json --reviewed binding.json)
cp_json_assert_eq("${out}" "current" "same design" review status)
cp_json_assert_eq("${out}" "0" "same design" review open_count)

# Compare a changed copy. The report must name exactly the given items:
# LABEL, then INSTANCE|ITEM|CHANGE...
function(cp_ref_changed label)
  cp_ref_check("${base}/case" "${label}" 3 example.json
    --reviewed binding.json)
  cp_json_assert_eq("${out}" "stale" "${label}" review status)
  cp_json_assert_type("${out}" "NULL" "${label}: binding" binding)
  cp_part_find("${out}" "${label}" blockers -- code stale_review)
  cp_ref_open("${out}" open)
  cp_assert_eq("${open}" "${ARGN}" "${label}: open reviews")
  list(LENGTH open count)
  cp_json_assert_eq("${out}" "${count}" "${label}: count" review open_count)
  set(out "${out}" PARENT_SCOPE)
endfunction()
function(cp_ref_copy)
  file(REMOVE_RECURSE "${base}/case")
  file(COPY "${good}/" DESTINATION "${base}/case")
endfunction()

# Make a list of INSTANCE|KIND:NAME|affected.
function(cp_ref_affected out_var instance kind)
  set(rows ${${out_var}})
  foreach(name IN LISTS ARGN)
    list(APPEND rows "${instance}|${kind}:${name}|affected")
  endforeach()
  set(${out_var} "${rows}" PARENT_SCOPE)
endfunction()

# Another resistor in REG2: only the items that use R2, and nothing of REG1.
# The output current and the input capacitor do not depend on R2.
set(expected "REG2|part:R2|changed")
cp_ref_affected(expected REG2 calculation ratio v_set v_adj v_r2 vout headroom
  p_pass p_total t_rise t_junction i_r2 p_r2)
cp_ref_affected(expected REG2 limit vout_range headroom_range tj_range)
cp_ref_affected(expected REG2 requirement RAIL-3V3)
cp_ref_affected(expected REG2 verification insp_diode insp_power sim_load_step bench_vout
  bench_heat)
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "\"id\": \"REG2\"" "\"value\": 390"
  "\"value\": 400")
cp_ref_changed("changed value" ${expected})
cp_json_assert_eq("${out}" "instance" "origin of a changed value" review
  needs_review 0 origin 0)
cp_part_find("${out}" "cause of an affected test" review needs_review --
  item verification:bench_vout)
cp_json_assert_eq("${out}" "part:R2" "cause of an affected test" review
  needs_review ${found_index} causes 0)

# Another value of the output capacitor
set(expected "REG1|part:C2|changed")
cp_ref_affected(expected REG1 verification insp_diode sim_load_step)
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "\"part\": \"C2\"" "\"value\": 1"
  "\"value\": 1000")
cp_ref_changed("changed output capacitor" ${expected})

# One other operating condition: PARAMETER, FROM, TO and the calculations,
# limits and tests that must open. All of them belong to REG2.
function(cp_ref_condition name from to calculations limits tests)
  set(expected "REG2|parameter:${name}|changed")
  cp_ref_affected(expected REG2 calculation ${calculations})
  cp_ref_affected(expected REG2 limit ${limits})
  cp_ref_affected(expected REG2 requirement RAIL-3V3)
  cp_ref_affected(expected REG2 verification ${tests})
  cp_ref_copy()
  file(READ "${base}/case/example.json" text)
  string(FIND "${text}" "\"id\": \"REG2\"" at)
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  file(WRITE "${base}/case/example.json" "${tail}")
  cp_ref_edit("${base}/case/example.json" "\"name\": \"${name}\""
    "\"max\": ${from}" "\"max\": ${to}")
  file(READ "${base}/case/example.json" tail)
  file(WRITE "${base}/case/example.json" "${head}${tail}")
  cp_ref_changed("changed ${name}" ${expected})
endfunction()
cp_ref_condition(iload 50 100 "iout;p_pass;p_total;t_rise;t_junction"
  "iout_range;tj_range" "sim_load_step;bench_vout;bench_heat")
cp_ref_condition(ambient 50 60 "t_junction" "tj_range"
  "insp_power;bench_vout;bench_heat")
cp_ref_condition(vin 12.6 13 "headroom;p_pass;p_adj;p_total;t_rise;t_junction"
  "headroom_range;tj_range" "sim_load_step;bench_vout;bench_heat")

# Another revision of the reference with a higher reference voltage: the same
# items of both instances. A review of the new revision does not close them.
set(expected "")
foreach(_name IN ITEMS "REG1;RAIL-5V" "REG2;RAIL-3V3")
  list(GET _name 0 instance)
  list(GET _name 1 requirement)
  list(APPEND expected
    "${instance}|circuit:adjustable-linear-regulator|changed"
    "${instance}|constant:vref|changed")
  cp_ref_affected(expected ${instance} calculation v_set v_r2 vout headroom
    i_divider iout p_pass p_total t_rise t_junction p_r1 i_r2 p_r2)
  cp_ref_affected(expected ${instance} limit vout_range headroom_range
    iout_range tj_range)
  cp_ref_affected(expected ${instance} requirement ${requirement})
  cp_ref_affected(expected ${instance} verification insp_diode insp_power sim_load_step
    bench_vout bench_heat)
endforeach()
cp_ref_copy()
cp_ref_edit("${base}/case/circuit.json" "\"id\": \"vref\"" "\"max\": 1.3"
  "\"max\": 1.31")
cp_ref_edit("${base}/case/circuit.json" "\"revision\"" "\"1\"" "\"2\"")
cp_ref_changed("another revision" ${expected})
cp_part_find("${out}" "another revision" blockers -- code
  stale_reference_review instance REG1)
cp_json_assert_eq("${out}" "reference" "origin of a changed reference" review
  needs_review 1 origin 0)
cp_ref_edit("${base}/case/circuit.json" "{" "{\"review\"" "{\"old\"")
file(READ "${base}/case/circuit.json" text)
string(REGEX REPLACE "^{\"old\": {[^}]*}," "{" text "${text}")
file(WRITE "${base}/case/circuit.json" "${text}")
cp_ref_review("${base}/case" circuit.json)
cp_ref_changed("reviewed revision" ${expected})

# Another connection opens each condition, calculation, requirement and test of
# the instance: INSTANCE, then the changed parts. A value that depends only on
# one part, such as c1_min, stays closed if the part did not change.
function(cp_ref_topology out_var instance requirement)
  set(rows ${${out_var}})
  cp_ref_affected(rows ${instance} parameter vin iload ambient)
  cp_ref_affected(rows ${instance} calculation ratio v_set v_adj v_r2 vout
    headroom i_divider iout p_pass p_adj p_total t_rise t_junction p_r1 i_r2
    p_r2)
  cp_ref_affected(rows ${instance} limit vout_range headroom_range iout_range
    tj_range ${ARGV3})
  if(NOT "${ARGV4}" STREQUAL "")
    cp_ref_affected(rows ${instance} placement ${ARGV4})
  endif()
  cp_ref_affected(rows ${instance} requirement ${requirement})
  cp_ref_affected(rows ${instance} verification insp_diode insp_power
    sim_load_step bench_vout bench_heat)
  set(${out_var} "${rows}" PARENT_SCOPE)
endfunction()

# A local edit of REG1
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "\"id\": \"REG1\"" "\"connections\""
  "\"edits\": [{\"part\": \"D1\", \"pin\": \"1\", \"net\": \"ADJ\", \"reason\": \"Test\"}], \"connections\"")
set(expected "REG1|connections:pins|changed" "REG1|part:D1|changed")
cp_ref_topology(expected REG1 RAIL-5V)
cp_ref_changed("local edit" ${expected})

# An optional part that is not fitted any more
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "\"part\": \"D1\""
  "\"record\": \"parts/diode.json\""
  "\"fitted\": false, \"reason\": \"Test\"")
cp_ref_changed("part that is not fitted" ${expected})

# Another net of a pin in the reference, with a new review of the circuit
function(cp_ref_new_review)
  file(READ "${base}/case/circuit.json" text)
  string(REGEX REPLACE "^{\"review\": {[^}]*}," "{" text "${text}")
  file(WRITE "${base}/case/circuit.json" "${text}")
  cp_ref_review("${base}/case" circuit.json)
endfunction()
cp_ref_copy()
cp_ref_edit("${base}/case/circuit.json" "\"id\": \"C1\"" "\"net\": \"GND\""
  "\"net\": \"ADJ\"")
cp_ref_new_review()
set(expected "")
foreach(_name IN ITEMS "REG1;RAIL-5V" "REG2;RAIL-3V3")
  list(GET _name 0 instance)
  list(GET _name 1 requirement)
  list(APPEND expected "${instance}|connections:pins|changed"
    "${instance}|part:C1|changed")
  cp_ref_topology(expected ${instance} ${requirement} c1_min place_c1)
endforeach()
cp_ref_changed("another net of a pin" ${expected})

# A new mandatory part in a new revision
cp_ref_copy()
cp_ref_edit("${base}/case/circuit.json" "\"revision\"" "\"1\"" "\"2\"")
cp_ref_edit("${base}/case/circuit.json" "\"parts\": [" "\"parts\": ["
  "\"parts\": [{\"id\": \"R3\", \"meaning\": \"Load\", \"mandatory\": true, \"unit\": \"ohm\", \"symbols\": [\"Device:R\"], \"pins\": [{\"number\": \"1\", \"function\": \"1\", \"net\": \"OUT\"}, {\"number\": \"2\", \"function\": \"2\", \"net\": \"GND\"}], \"source\": \"ds\", \"place\": \"Test\"},")
cp_ref_new_review()
foreach(_id IN ITEMS REG1 REG2)
  cp_ref_edit("${base}/case/example.json" "\"id\": \"${_id}\"" "\"parts\": ["
    "\"parts\": [{\"part\": \"R3\", \"record\": \"parts/resistor-240r.json\", \"value\": 240, \"unit\": \"ohm\", \"tolerance_percent\": 1},")
endforeach()
set(expected "")
foreach(_name IN ITEMS "REG1;RAIL-5V" "REG2;RAIL-3V3")
  list(GET _name 0 instance)
  list(GET _name 1 requirement)
  list(APPEND expected
    "${instance}|circuit:adjustable-linear-regulator|changed"
    "${instance}|connections:pins|changed" "${instance}|part:R3|added")
  cp_ref_topology(expected ${instance} ${requirement})
endforeach()
cp_ref_changed("new mandatory part" ${expected})

# A changed requirement opens the conditions that cite it and their results.
set(expected "REG2|parameter:vin|changed" "REG2|parameter:iload|changed"
  "REG2|parameter:ambient|changed")
cp_ref_affected(expected REG2 calculation headroom iout p_pass p_adj p_total
  t_rise t_junction)
cp_ref_affected(expected REG2 limit headroom_range iout_range tj_range)
list(APPEND expected "REG2|requirement:RAIL-3V3|changed")
cp_ref_affected(expected REG2 verification insp_power sim_load_step bench_vout
  bench_heat)
cp_ref_copy()
cp_ref_edit("${base}/case/requirements.json" "RAIL-3V3" "\"value\": 3.6"
  "\"value\": 3.7")
cp_ref_changed("changed requirement" ${expected})

# Another net of a port can bring another load, so it opens the operating
# conditions and all that depends on them.
set(expected "REG1|port:OUT|changed")
cp_ref_affected(expected REG1 parameter vin iload ambient)
cp_ref_affected(expected REG1 calculation headroom iout p_pass p_adj p_total
  t_rise t_junction)
cp_ref_affected(expected REG1 limit headroom_range iout_range tj_range)
cp_ref_affected(expected REG1 requirement RAIL-5V)
cp_ref_affected(expected REG1 verification insp_power sim_load_step bench_vout
  bench_heat)
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "\"connections\"" "\"+5V\""
  "\"+5V_A\"")
cp_ref_changed("changed net" ${expected})

# A requirement that only a test proves: a change of a part that the test
# covers, and a change of the test, open the requirement.
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "\"RAIL-5V\",\n          \"calculation\""
  "\"calculation\": \"vout\"," "")
cp_ref_check("${base}/case" "test only" 0 example.json)
string(JSON binding GET "${out}" binding)
file(WRITE "${base}/case/binding.json" "${binding}")
cp_ref_edit("${base}/case/example.json" "\"part\": \"R2\"" "\"value\": 720"
  "\"value\": 715")
cp_ref_check("${base}/case" "part of a test" 3 example.json
  --reviewed binding.json)
cp_part_find("${out}" "part of a test" review needs_review -- instance REG1
  item requirement:RAIL-5V change affected)
cp_ref_edit("${base}/case/example.json" "\"part\": \"R2\"" "\"value\": 715"
  "\"value\": 720")
cp_ref_edit("${base}/case/circuit.json" "\"id\": \"bench_vout\""
  "\"meaning\": \"" "\"meaning\": \"New. ")
cp_ref_check("${base}/case" "changed test" 3 example.json
  --reviewed binding.json)
cp_part_find("${out}" "changed test" review needs_review -- instance REG1
  item requirement:RAIL-5V change changed)

# A changed part record with the same value
cp_ref_copy()
cp_ref_edit("${base}/case/parts/diode.json" "{" "\"evidence\": \""
  "\"evidence\": \"New ")
cp_ref_changed("changed record" "REG1|part:D1|changed"
  "REG1|verification:insp_diode|affected")

# Removed and added instances
cp_ref_copy()
cp_ref_edit("${base}/case/example.json" "{" "\"id\": \"REG2\""
  "\"id\": \"REG3\"")
cp_ref_check("${base}/case" "renamed instance" 3 example.json
  --reviewed binding.json)
cp_json_assert_eq("${out}" "stale" "renamed instance" review status)
cp_json_assert_eq("${out}" "REG3" "renamed instance" review added_instances 0)
cp_json_assert_eq("${out}" "REG2" "renamed instance" review removed_instances
  0)

# A requirement that the instance names for the first time is an added item,
# and the binding of the new design has one more item than the new check.
cp_ref_copy()
string(CONCAT link "\"requirements\": [\n        {\n"
  "          \"id\": \"RAIL-5V\"")
cp_ref_edit("${base}/case/example.json" "{" "${link}"
  "\"requirements\": [{\"id\": \"RAIL-3V3\", \"verification\": [\"bench_vout\"]}, {\"id\": \"RAIL-5V\"")
cp_ref_changed("added requirement" "REG1|requirement:RAIL-3V3|added"
  "REG1|verification:bench_vout|affected")
cp_ref_check("${base}/case" "added requirement" 0 example.json)
string(JSON binding GET "${out}" binding)
file(COPY "${good}/example.json" DESTINATION "${base}/case")
file(WRITE "${base}/case/binding.json" "${binding}")
cp_ref_check("${base}/case" "removed requirement" 3 example.json
  --reviewed binding.json)
cp_part_find("${out}" "removed requirement" review needs_review --
  item requirement:RAIL-3V3 change removed)

# A binding with a changed text, another schema or a circuit file
cp_ref_copy()
cp_ref_edit("${base}/case/binding.json" "{" "part:R2" "part:R3")
cp_ref_error("${base}/case" "changed binding" digest_mismatch example.json
  --reviewed binding.json)
cp_ref_error("${base}/case" "a design as a binding" unsupported_schema
  example.json --reviewed example.json)
cp_ref_error("${base}/case" "binding for a circuit" unexpected_review
  circuit.json --reviewed binding.json)
cp_ref_error("${base}/case" "missing binding" unreadable_file example.json
  --reviewed none.json)
file(READ "${good}/binding.json" text)
string(REPLACE "\"REG2\"" "\"REG1\"" text "${text}")
file(WRITE "${base}/case/binding.json" "${text}")
cp_ref_error("${base}/case" "repeated instance" duplicate_item example.json
  --reviewed binding.json)
file(READ "${good}/binding.json" text)
string(REPLACE "port:OUT" "port:IN" text "${text}")
file(WRITE "${base}/case/binding.json" "${text}")
cp_ref_error("${base}/case" "repeated item" duplicate_item example.json
  --reviewed binding.json)
file(READ "${good}/binding.json" text)
string(REPLACE "\"fnv1a64:" "\"fnv1a64:g" text "${text}")
file(WRITE "${base}/case/binding.json" "${text}")
cp_ref_error("${base}/case" "damaged digest" invalid_value example.json
  --reviewed binding.json)
message(STATUS "PASS installed_reference_review")
