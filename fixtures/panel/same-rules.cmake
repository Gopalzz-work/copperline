# Compare the rules of a KiCad project with the calculated ones. KiCad can add members
# to the project file and change its format, so each calculated value is compared.

# Copy a project without the files that KiCad keeps for one computer.
function(copy_project from to)
  file(COPY "${from}/" DESTINATION "${to}"
    PATTERN ".history" EXCLUDE PATTERN "*-backups" EXCLUDE
    PATTERN "*.lck" EXCLUDE PATTERN "*.kicad_prl" EXCLUDE
    PATTERN "fp-info-cache" EXCLUDE)
endfunction()

# Set out to an empty text if the object right has each member of the object left,
# or to the name of a member that differs. Both are JSON texts.
function(same_members out left right)
  set(${out} "" PARENT_SCOPE)
  string(JSON count LENGTH "${left}")
  if(count EQUAL 0)
    return()
  endif()
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON key MEMBER "${left}" ${i})
    string(JSON wanted GET "${left}" "${key}")
    string(JSON found ERROR_VARIABLE error GET "${right}" "${key}")
    if(NOT wanted STREQUAL found)
      set(${out} "${key}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Set out to the text of a member of the project file. Nothing, null and an empty
# list or object are the same.
function(rules_member out text)
  string(JSON value ERROR_VARIABLE error GET "${text}" ${ARGN})
  if(NOT error STREQUAL "NOTFOUND" OR value MATCHES "^[ \t\r\n]*({[ \t\r\n]*}|\\[[ \t\r\n]*])?$")
    set(value "")
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# Set rules_differ to the first difference of both project directories, or to an
# empty text.
function(same_rules wanted found)
  set(rules_differ "panel.kicad_dru" PARENT_SCOPE)
  if(NOT EXISTS "${found}/panel.kicad_dru")
    return()
  endif()
  file(READ "${wanted}/panel.kicad_dru" left)
  file(READ "${found}/panel.kicad_dru" right)
  if(NOT left STREQUAL right)
    return()
  endif()
  file(READ "${wanted}/panel.kicad_pro" left)
  file(READ "${found}/panel.kicad_pro" right)

  rules_member(a "${left}" board design_settings rules)
  rules_member(b "${right}" board design_settings rules)
  same_members(name "${a}" "${b}")
  if(NOT name STREQUAL "")
    set(rules_differ "board limit ${name}" PARENT_SCOPE)
    return()
  endif()
  foreach(member IN ITEMS netclass_patterns netclass_assignments)
    rules_member(a "${left}" net_settings ${member})
    rules_member(b "${right}" net_settings ${member})
    if(NOT a STREQUAL b)
      set(rules_differ "${member}" PARENT_SCOPE)
      return()
    endif()
  endforeach()

  set(rules_differ "classes" PARENT_SCOPE)
  string(JSON count LENGTH "${left}" net_settings classes)
  string(JSON others ERROR_VARIABLE error LENGTH "${right}" net_settings classes)
  if(NOT count STREQUAL others)
    return()
  endif()
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON one GET "${left}" net_settings classes ${i})
    string(JSON class GET "${one}" name)
    set(two "{}")
    foreach(k RANGE ${last})
      string(JSON name GET "${right}" net_settings classes ${k} name)
      if(name STREQUAL class)
        string(JSON two GET "${right}" net_settings classes ${k})
      endif()
    endforeach()
    same_members(name "${one}" "${two}")
    if(NOT name STREQUAL "")
      set(rules_differ "net class ${class}: ${name}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(rules_differ "" PARENT_SCOPE)
endfunction()

# Calculate the rules again for the sheets of a person, because the class of a net
# depends on its name and on the fields in the sheets. generated is the project as
# Copperline made it. output is a new directory. Set rules_differ as same_rules
# does, and rules_report to the report. The report of a refused project is not ok.
function(rules_of_sheets cli model generated project output)
  copy_project("${project}" "${output}-project")
  file(REMOVE "${output}-project/panel.kicad_dru")
  file(COPY_FILE "${generated}/panel.kicad_pro" "${output}-project/panel.kicad_pro")
  execute_process(COMMAND "${cli}" generate constraints "${model}"
    --project "${output}-project" --output "${output}"
    OUTPUT_VARIABLE report ERROR_VARIABLE err RESULT_VARIABLE code TIMEOUT 300)
  file(REMOVE_RECURSE "${output}-project")
  if(code EQUAL 0)
    file(READ "${output}/copperline-constraints.json" report)
    same_rules("${output}" "${project}")
  else()
    string(JSON rules_differ ERROR_VARIABLE error GET "${report}" error reason)
    if(NOT error STREQUAL "NOTFOUND")
      message(FATAL_ERROR "generate constraints: ${code}\n${report}\n${err}")
    endif()
  endif()
  set(rules_differ "${rules_differ}" PARENT_SCOPE)
  set(rules_report "${report}" PARENT_SCOPE)
endfunction()
