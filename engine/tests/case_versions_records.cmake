# Each file name in the sources has a decision: does KiCad read this file, and can it
# be in a project? A record in a project that KiCad never reads must be in the list
# of project_files.c, so that a change of it makes no finding of KiCad new (#162). A
# new name fails here until somebody decides. Comments do not count.
#
# The check sees a full text with a known type, a text that starts with a point, and
# a text that starts with "copperline-". It cannot see a name that a person gives, or
# a new type of file without a point at its start.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
foreach(required SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

# Records in a project that KiCad never reads. The list of project_files.c must have
# each one.
set(records copperline-schematic.json copperline-pins.json copperline-toolchain.json
  copperline-upgrade.json copperline-constraints.json copperline-review
  copperline-review/ .obligations.jsonl .layout-profile.json .routes.json .requests .review.json
  .decisions .copperline-stage)
# A part of the name of such a record.
set(parts .json .new .new- .sig .svg)
# KiCad reads the file or can read it, or it is a file of the KiCad window.
set(kicad .kicad_dru .kicad_mod .kicad_pcb .kicad_prl .kicad_pro .kicad_sch .kicad_sym
  .lib .pretty .zip .lck .history copperline-generated.kicad_sym)
# The file is never in a project: it is beside it, in a private directory, in an
# output directory or in an installation.
set(outside
  # Beside the project.
  .copperline .copperline-adopt .copperline-evidence.json .copperline-preview
  .copperline-upgrade
  # In one of these directories, or in a private directory.
  README.txt preview.json report.json evidence.json journal.json
  converted.copperline-stage project.copperline-stage .copperline-kept
  -board.json -earlier.json .xml _init.xml netlist.xml keep.txt kicad_common.json
  Copperline_Local.kicad_sym copperline-check- copperline-input copperline-out-XXXXXX
  copperline-simulation- copperline-route.stage freerouting.json result.json
  # In an output directory. Copperline refuses one in the project.
  .cir .raw .log .csv .txt .html /index.html index.html drawings.json bom.csv
  test-points.csv samples.csv variation.json handoff.json HANDOFF.html
  requirements-matrix.csv DRAFT-NOT-APPROVED.txt
  # In the directory of a fabrication package. The engine only reads it. When a command
  # writes it in a project, it must become a record.
  copperline-package.json
  # In an installation, or of the person.
  .exe .pub .git symbols/Device.kicad_sym)
# Not a name of a file.
set(words .Cu .cu .crtyd .endl .ends .func .inc .incl .include .model .param .subckt
  .temp .tran copperline-decision copperline-fitted-state datasheets.md)

set(types "json|jsonl|sig|svg|png|csv|html|txt|log|md|pdf|xml|yaml|new|lock|zip|stage|copperline-stage|kicad_[a-z]+")
function(list_files text out)
  string(REGEX REPLACE "[][;]" " " text "${text}")
  string(REGEX MATCHALL "\"([^\"\\\\]|\\\\.)*\"|'([^'\\\\]|\\\\.)+'|/[*]([^*]|[*]+[^*/])*[*]+/|//[^\n]*|[^\"'/]+|[\"'/]"
    tokens "${text}")
  list(FILTER tokens INCLUDE REGEX
    "^\"([.][A-Za-z][A-Za-z0-9_./-]*|copperline-[A-Za-z0-9_./-]*|[A-Za-z0-9_~/-]*[.](${types}))\"$")
  list(TRANSFORM tokens REPLACE "\"" "")
  list(REMOVE_DUPLICATES tokens)
  set(${out} "${tokens}" PARENT_SCOPE)
endfunction()

# Return the first problem of the sources in a directory.
function(check_directory directory out)
  set(${out} "" PARENT_SCOPE)
  file(GLOB_RECURSE sources RELATIVE "${directory}" "${directory}/*.c" "${directory}/*.h")
  set(seen "")
  set(new "")
  foreach(source IN LISTS sources)
    file(READ "${directory}/${source}" text)
    list_files("${text}" names)
    foreach(name IN LISTS names)
      if(NOT name IN_LIST known)
        list(APPEND new "${source}: ${name}")
      endif()
    endforeach()
    list(APPEND seen ${names})
  endforeach()
  if(NOT new STREQUAL "")
    list(JOIN new ", " new)
    set(${out} "new file names: ${new}. Decide for each one if KiCad reads the file, and add it to a list of this script. A record in a project that KiCad never reads must also be in the list of project_files.c." PARENT_SCOPE)
    return()
  endif()
  foreach(name IN LISTS known)
    if(NOT name IN_LIST seen)
      set(${out} "no source has the name ${name}, so remove it from the list" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Return the first record that is not in the list of project_files.c.
function(check_records text out)
  set(${out} "" PARENT_SCOPE)
  foreach(record IN LISTS records)
    string(REGEX REPLACE "/$" "" pattern "${record}")
    string(REPLACE "." "[.]" pattern "${pattern}")
    if(NOT "${text}" MATCHES "\"([*][^\"/]*)?${pattern}(/[^\"]*)?\"")
      set(${out} "project_files.c does not know the record ${record}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

set(known ${records} ${parts} ${kicad} ${outside} ${words})
check_directory("${SOURCE_DIR}/engine/src" problem)
if(NOT problem STREQUAL "")
  message(FATAL_ERROR "${problem}")
endif()
file(READ "${SOURCE_DIR}/engine/src/project_files.c" list)
check_records("${list}" problem)
if(NOT problem STREQUAL "")
  message(FATAL_ERROR "${problem}")
endif()

# The check finds a new name, an old name and a record that the list does not have.
set(base "${WORK}/versions-records")
file(REMOVE_RECURSE "${base}")
function(expect label pattern)
  if(NOT "${problem}" MATCHES "${pattern}" OR (pattern STREQUAL "" AND NOT problem STREQUAL ""))
    message(FATAL_ERROR "${label}: '${problem}'")
  endif()
endfunction()
file(WRITE "${base}/a.c" "/* \"b.json\" */ x = \".new-record\"; // \"c.svg\"\n")
file(WRITE "${base}/platform/b.c" "y = \"copperline-new\"; z = \"a new.json\"; w = \"a.value\";\n")
set(known .new-record copperline-new)
check_directory("${base}" problem)
expect("the known names" "")
foreach(name IN LISTS known)
  set(known .new-record copperline-new)
  list(REMOVE_ITEM known "${name}")
  check_directory("${base}" problem)
  expect("a new name" "new file names: .*: ${name}[.] Decide")
endforeach()
file(WRITE "${base}/c.c" "\"board-notes.json\"\n")
set(known .new-record copperline-new)
check_directory("${base}" problem)
expect("a new type of record" "new file names: c.c: board-notes.json[.]")
set(known .new-record copperline-new board-notes.json gone.json)
check_directory("${base}" problem)
expect("a name that is gone" "no source has the name gone.json")
foreach(record IN LISTS records)
  string(REPLACE "${record}" "x" other "${list}")
  check_records("${other}" problem)
  expect("a record that is not in the list" "does not know the record")
endforeach()
message(STATUS "PASS unit_versions_records")
