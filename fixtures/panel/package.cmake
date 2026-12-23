# Make the evidence and the package of the example panel with one command:
#
#   cmake -DCLI=<copperline> -DOUTPUT=<new-directory> [-DPROJECT=<directory>]
#     [-DAS_OF=<time>] [-DSTOCK=<response.json>] -P package.cmake
#
# PROJECT is an earlier KiCad project of this example with the edits of a person.
# Without it, Copperline makes the project from the circuit. See README.md.
#
# OUTPUT gets two directories. "source" has the project, each input, each result
# and panel.review.json. "handoff" has the package of this exact revision.
# The script never approves something. It ends with an error if the package is
# not complete, and the reports show the reason.
cmake_minimum_required(VERSION 3.22)
foreach(name CLI OUTPUT)
  if(NOT DEFINED ${name} OR "${${name}}" STREQUAL "")
    message(FATAL_ERROR "Give -D${name}=...")
  endif()
endforeach()
if(NOT DEFINED AS_OF)
  # The stock data of the example is synthetic, and so is this time.
  set(AS_OF "2026-12-23T13:00:00Z")
endif()
get_filename_component(CLI "${CLI}" ABSOLUTE)
get_filename_component(OUTPUT "${OUTPUT}" ABSOLUTE)
if(EXISTS "${OUTPUT}")
  message(FATAL_ERROR "${OUTPUT} exists. Give the name of a new directory.")
endif()
set(root "${OUTPUT}/source")

string(REPEAT "0" 64 blank)

# Run copperline in ${root}. Exit 3 is a result and not an error: the report has
# the reason, and the review counts it. Each other failure stops the script.
function(copperline report)
  execute_process(COMMAND "${CLI}" ${ARGN} WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE code TIMEOUT 300)
  if(NOT code MATCHES "^(0|3)$")
    message(FATAL_ERROR "copperline ${ARGN}: ${code}\n${out}\n${err}")
  endif()
  if(report)
    file(WRITE "${root}/${report}" "${out}")
  endif()
  if(code EQUAL 3)
    message(STATUS "Not passed: copperline ${ARGN}")
  endif()
  set(out "${out}" PARENT_SCOPE)
  set(code "${code}" PARENT_SCOPE)
endfunction()

# The net classes and the custom rules of both projects. KiCad can add members to a
# class and change the format of the file, so each calculated value is compared.
# It sets rules_differ to a name, or to an empty text.
function(same_rules wanted found)
  set(rules_differ "" PARENT_SCOPE)
  if(NOT EXISTS "${found}/panel.kicad_dru")
    set(rules_differ "panel.kicad_dru" PARENT_SCOPE)
    return()
  endif()
  file(READ "${wanted}/panel.kicad_dru" left)
  file(READ "${found}/panel.kicad_dru" right)
  if(NOT left STREQUAL right)
    set(rules_differ "panel.kicad_dru" PARENT_SCOPE)
    return()
  endif()
  file(READ "${wanted}/panel.kicad_pro" left)
  file(READ "${found}/panel.kicad_pro" right)
  string(JSON a GET "${left}" net_settings netclass_patterns)
  string(JSON b ERROR_VARIABLE error GET "${right}" net_settings
    netclass_patterns)
  if(NOT a STREQUAL b)
    set(rules_differ "net_settings.netclass_patterns" PARENT_SCOPE)
    return()
  endif()
  string(JSON classes LENGTH "${left}" net_settings classes)
  string(JSON others ERROR_VARIABLE error LENGTH "${right}" net_settings classes)
  if(NOT classes STREQUAL others)
    set(rules_differ "net_settings.classes" PARENT_SCOPE)
    return()
  endif()
  math(EXPR last "${classes} - 1")
  foreach(i RANGE ${last})
    string(JSON one GET "${left}" net_settings classes ${i})
    string(JSON name GET "${one}" name)
    set(two "{}")
    foreach(k RANGE ${last})
      string(JSON got GET "${right}" net_settings classes ${k} name)
      if(got STREQUAL name)
        string(JSON two GET "${right}" net_settings classes ${k})
      endif()
    endforeach()
    string(JSON count LENGTH "${one}")
    math(EXPR end "${count} - 1")
    foreach(k RANGE ${end})
      string(JSON key MEMBER "${one}" ${k})
      string(JSON a GET "${one}" "${key}")
      string(JSON b ERROR_VARIABLE error GET "${two}" "${key}")
      if(NOT a STREQUAL b)
        set(rules_differ "net class ${name}: ${key}" PARENT_SCOPE)
        return()
      endif()
    endforeach()
  endforeach()
endfunction()

# 1. The inputs and the KiCad project.
file(MAKE_DIRECTORY "${root}/evidence")
file(GLOB files RELATIVE "${CMAKE_CURRENT_LIST_DIR}"
  "${CMAKE_CURRENT_LIST_DIR}/*.json" "${CMAKE_CURRENT_LIST_DIR}/*.md")
foreach(name IN LISTS files ITEMS parts models)
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/${name}" DESTINATION "${root}")
endforeach()
if(DEFINED STOCK)
  file(COPY_FILE "${STOCK}" "${root}/stock-response.json")
endif()
copperline("" generate schematic panel.plan.json --output new-project)
copperline("" generate constraints panel.constraints.json
  --project new-project --output new-rules)
set(rules_differ "")
if(DEFINED PROJECT)
  get_filename_component(PROJECT "${PROJECT}" ABSOLUTE)
  if(NOT EXISTS "${PROJECT}/panel.kicad_pro")
    message(FATAL_ERROR "${PROJECT} has no panel.kicad_pro.")
  endif()
  file(COPY "${PROJECT}/" DESTINATION "${root}/panel"
    PATTERN ".history" EXCLUDE PATTERN "*-backups" EXCLUDE
    PATTERN "*.lck" EXCLUDE PATTERN "*.kicad_prl" EXCLUDE
    PATTERN "fp-info-cache" EXCLUDE)
  # The rules are calculated for the new project. The project of a person must
  # have the same ones, or the report is not for this design.
  same_rules("${root}/new-rules" "${root}/panel")
else()
  file(COPY "${root}/new-project/" DESTINATION "${root}/panel")
  file(COPY "${root}/new-rules/panel.kicad_pro"
    "${root}/new-rules/panel.kicad_dru" DESTINATION "${root}/panel")
endif()
file(RENAME "${root}/new-rules/copperline-constraints.json"
  "${root}/evidence/constraints.json")
file(REMOVE_RECURSE "${root}/new-project" "${root}/new-rules")

# 2. The checks and the simulations.
copperline("" generate expectation panel.plan.json
  --output evidence/expectation.json)
copperline(evidence/schematic-check.json check schematic panel
  --expect evidence/expectation.json)
copperline(evidence/rails.json check rails panel.rails.json)
copperline(evidence/stress.json check stress panel.stress.json)
copperline(evidence/stock.json check stock stock-request.json
  --response stock-response.json --max-age-hours 2 --as-of "${AS_OF}")
copperline("" simulate circuit panel --bench panel.bench.json
  --requirements requirements.json --output evidence/circuit)
copperline("" simulate system panel.scenario.json --output evidence/system)
copperline("" generate bom panel --output bom)
copperline("" generate review panel --output drawings
  --facts panel.review-facts.json)

# 3. The review file. The first one has no result. Copperline then gives the
# digest of each input and of each operating case for the second one.
set(design "\"made_from\": [{\"id\": \"design\", \"sha256\": \"@design@\"},
      {\"id\": \"toolchain\", \"sha256\": \"@toolchain@\"}]")
# The rules of a person are not those of the report, so the report is made from
# another design, and it blocks the package.
set(other_design "${design}")
if(NOT rules_differ STREQUAL "")
  message(STATUS "The rules of the project are not the calculated ones: ${rules_differ}")
  string(REPLACE "@design@" "${blank}" other_design "${design}")
endif()
# The inputs of the calculations. Their results have no other link to the review.
set(models "\"made_from\": [")
foreach(id circuit plan parts rail-model stress-model)
  string(APPEND models "{\"id\": \"${id}\", \"sha256\": \"@${id}@\"},")
endforeach()
string(REGEX REPLACE ",$" "]" models "${models}")
set(inputs "")
# from is the name of a text with "made_from", or it is not there.
function(input id kind path)
  set(entry "\n    {\"id\": \"${id}\", \"kind\": \"${kind}\", \"path\": \"${path}\"")
  if(ARGN)
    string(APPEND entry ",\n     ${${ARGV3}}")
  endif()
  if(inputs)
    set(inputs "${inputs},")
  endif()
  set(inputs "${inputs}${entry}}" PARENT_SCOPE)
endfunction()
input(brief file brief.md)
input(readme file README.md)
input(circuit file panel.circuit.json)
input(plan file panel.plan.json)
input(parts part parts)
input(rail-model model panel.rails.json)
input(stress-model model panel.stress.json)
input(constraint-model model panel.constraints.json)
input(process profile process.profile.json)
input(amplifier-model model models/amplifier.lib)
input(rail-start-model model models/PanelRails.mo)
input(bench model panel.bench.json)
input(scenario model panel.scenario.json)
input(drawing-facts file panel.review-facts.json)
input(stock-request file stock-request.json)
input(stock-response evidence stock-response.json)
input(assumptions assumptions assumptions.md)
input(bench-procedure bench_procedure bench-procedure.md)
input(expectation file evidence/expectation.json)
input(schematic-check schematic_check evidence/schematic-check.json design)
input(rail-check check evidence/rails.json models)
input(stress-check check evidence/stress.json models)
input(constraints constraints evidence/constraints.json other_design)
input(circuit-simulation simulation evidence/circuit design)
input(system-simulation simulation evidence/system)
input(bom bom bom/bom.csv design)
input(drawings drawings drawings design)
input(test-points test_points bom/test-points.csv design)

# The digest of an input in the report of the review.
function(digest_of id)
  string(JSON count LENGTH "${review}" inputs)
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON found GET "${review}" inputs ${i} id)
    if(found STREQUAL id)
      string(JSON sha GET "${review}" inputs ${i} sha256)
      set(sha "${sha}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  message(FATAL_ERROR "The review has no input ${id}.")
endfunction()

function(write_review results)
  set(text "{
  \"schema\": \"copperline.review.v1\",
  \"project\": \"panel\",
  \"requirements\": \"requirements.json\",
  \"inputs\": [${inputs}
  ],
  \"results\": [${results}
  ],
  \"items\": [
    {\"id\": \"parts\", \"title\": \"Use these parts\",
     \"risk\": \"Each part is synthetic. No part of this list can be bought.\",
     \"inputs\": [\"parts\", \"stock-response\"], \"after\": []},
    {\"id\": \"assumptions\", \"title\": \"Accept the assumptions and the models\",
     \"risk\": \"A model shows only what its author put into it.\",
     \"inputs\": [\"assumptions\", \"rail-model\", \"stress-model\", \"amplifier-model\", \"rail-start-model\"],
     \"after\": [\"parts\"]}
  ]
}
")
  foreach(id IN LISTS made_ids)
    string(REPLACE "@${id}@" "${sha_${id}}" text "${text}")
  endforeach()
  file(WRITE "${root}/panel.review.json" "${text}")
endfunction()

set(made_ids design toolchain circuit plan parts rail-model stress-model)
foreach(id IN LISTS made_ids)
  set(sha_${id} "${blank}")
endforeach()
write_review("")
copperline("" review panel.review.json)
set(review "${out}")
foreach(id IN LISTS made_ids)
  digest_of(${id})
  set(sha_${id} "${sha}")
endforeach()

# 4. One result for each row that has a measured value.
function(result requirement case method value unit tool evidence)
  string(JSON count LENGTH "${review}" rows)
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON key GET "${review}" rows ${i} key)
    if(key STREQUAL "${requirement}/${case}/${method}")
      string(JSON conditions GET "${review}" rows ${i} requirement_sha256)
    endif()
  endforeach()
  file(SHA256 "${root}/${evidence}" hash)
  set(uses "")
  foreach(id IN LISTS ARGN)
    digest_of(${id})
    string(APPEND uses ",\n       {\"id\": \"${id}\", \"sha256\": \"${sha}\"}")
  endforeach()
  string(SUBSTRING "${uses}" 9 -1 uses)
  if(results)
    set(results "${results},")
  endif()
  set(results "${results}
    {\"requirement\": \"${requirement}\", \"case\": \"${case}\", \"method\": \"${method}\",
     \"measured\": {\"value\": \"${value}\", \"unit\": \"${unit}\"}, \"tool\": \"${tool}\",
     \"requirement_sha256\": \"${conditions}\",
     \"evidence\": {\"path\": \"${evidence}\", \"sha256\": \"${hash}\"},
     \"inputs\": [
       ${uses}]}" PARENT_SCOPE)
endfunction()

# A number of a report: a count of 1e-6 in "number", and the text of it in
# "decimal". CMake reads 2.4989 as 2.4988999999999999, so the text is rounded.
function(micro value)
  if(NOT value MATCHES "^(-?)([0-9]+)([.]([0-9]+))?$")
    message(FATAL_ERROR "This is not a decimal number: ${value}")
  endif()
  set(sign "${CMAKE_MATCH_1}")
  set(whole "${CMAKE_MATCH_2}")
  string(SUBSTRING "${CMAKE_MATCH_4}0000000" 0 7 part)
  # The digit 1 in front keeps the zeros at the start of the part.
  math(EXPR part "(1${part} + 5) / 10")
  math(EXPR number "${sign}1 * (${whole} * 1000000 + ${part} - 1000000)")
  math(EXPR whole "${whole} + ${part} / 1000000 - 1")
  math(EXPR part "${part} % 1000000 + 1000000")
  string(SUBSTRING "${part}" 1 6 part)
  string(REGEX REPLACE "0+$" "" part "${part}")
  set(decimal "${sign}${whole}")
  if(NOT part STREQUAL "")
    string(APPEND decimal ".${part}")
  endif()
  set(number "${number}" PARENT_SCOPE)
  set(decimal "${decimal}" PARENT_SCOPE)
endfunction()

# Each test of a simulation: the run with the smallest margin of each case.
function(simulation path tool)
  file(READ "${root}/${path}" report)
  string(JSON tests LENGTH "${report}" tests)
  math(EXPR last_test "${tests} - 1")
  foreach(t RANGE ${last_test})
    string(JSON requirement GET "${report}" tests ${t} requirement)
    string(JSON method GET "${report}" tests ${t} method)
    string(JSON runs LENGTH "${report}" tests ${t} runs)
    math(EXPR last_run "${runs} - 1")
    set(cases "")
    set(incomplete "")
    foreach(r RANGE ${last_run})
      string(JSON case GET "${report}" tests ${t} runs ${r} operating_point)
      string(JSON type TYPE "${report}" tests ${t} runs ${r} measured)
      if(NOT type STREQUAL "OBJECT")
        # One run without a value: the case has no result.
        list(APPEND incomplete "${case}")
        continue()
      endif()
      string(JSON value GET "${report}" tests ${t} runs ${r} measured value)
      string(JSON unit GET "${report}" tests ${t} runs ${r} measured unit)
      string(JSON margin GET "${report}" tests ${t} runs ${r} margin value)
      micro("${value}")
      set(value "${decimal}")
      micro("${margin}")
      if(NOT case IN_LIST cases OR number LESS least_${case})
        list(APPEND cases "${case}")
        set(least_${case} "${number}")
        set(value_${case} "${value}")
      endif()
    endforeach()
    list(REMOVE_DUPLICATES cases)
    foreach(case IN LISTS cases)
      if(NOT case IN_LIST incomplete)
        result("${requirement}" "${case}" "${method}" "${value_${case}}"
          "${unit}" "${tool}" "${path}" ${ARGN})
      endif()
    endforeach()
  endforeach()
  set(results "${results}" PARENT_SCOPE)
endfunction()

# One value of a calculation. id is the name of the result in the report.
function(calculation path id requirement case method unit)
  file(READ "${root}/${path}" report)
  string(JSON count LENGTH "${report}" results)
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON found GET "${report}" results ${i} id)
    if(NOT found STREQUAL id)
      continue()
    endif()
    string(JSON state GET "${report}" results ${i} state)
    string(JSON value GET "${report}" results ${i} value)
    if(state MATCHES "^(pass|fail)$" AND value MATCHES "^(-?[0-9.]+) ${unit}$")
      result("${requirement}" "${case}" "${method}" "${CMAKE_MATCH_1}"
        "${unit}" "copperline" "${path}" ${ARGN})
      set(results "${results}" PARENT_SCOPE)
    endif()
    return()
  endforeach()
endfunction()

set(results "")
set(calculated design toolchain circuit plan parts rail-model)
foreach(case nominal worst_case)
  calculation(evidence/rails.json "requirement:PWR-01/${case}"
    PWR-01 ${case} copperline:check-rails V ${calculated})
endforeach()
calculation(evidence/stress.json "temperature:regulator/c_u1/worst_case"
  THM-01 worst_case copperline:check-stress degC ${calculated} stress-model)
foreach(fault "FLT-01|input-reversed/c_u1.4" "FLT-02|input-surge/c_u1.4"
    "FLT-03|host-esd/c_u2.2")
  string(REPLACE "|" ";" fault "${fault}")
  list(GET fault 0 requirement)
  list(GET fault 1 id)
  calculation(evidence/stress.json "fault:${id}/worst_case" ${requirement}
    worst_case copperline:check-stress V ${calculated} stress-model)
endforeach()
simulation(evidence/circuit/report.json "ngspice" design toolchain bench
  amplifier-model)
simulation(evidence/system/report.json "OpenModelica" design toolchain circuit
  scenario rail-start-model)
file(READ "${root}/evidence/stock.json" stock)
string(JSON freshness GET "${stock}" response freshness)
string(JSON outcome GET "${stock}" outcome)
if(outcome STREQUAL "sufficient" OR freshness STREQUAL "stale")
  string(JSON age GET "${stock}" response age_s)
  result(SUP-01 nominal copperline:check-stock "${age}" s "copperline"
    evidence/stock.json stock-request stock-response parts)
endif()
write_review("${results}")
copperline("" review panel.review.json)
file(WRITE "${OUTPUT}/review.json" "${out}")

# 5. The package.
copperline("" generate handoff panel.review.json --output "${OUTPUT}/handoff")
file(WRITE "${OUTPUT}/handoff.json" "${out}")
if(NOT code EQUAL 0)
  message(FATAL_ERROR "The package is not complete: ${out}")
endif()
message(STATUS "The package is complete. It is a draft until a person signs it.")
