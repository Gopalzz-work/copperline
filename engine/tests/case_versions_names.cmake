# U6 of #76: only the KiCad adapter and its profile data name a KiCad version or
# file format. Comments do not count. The list has the names that were there
# before this check, and it must be exact, so a removed name cannot come back.
# Do not add a name for new code: read the version from kicad_adapter.h or from
# the board format data.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
foreach(required SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

# <file>|<each name>*<number>,...|<reason>
set(known
  "authority_ssh.c|8.2*1|the version of another program"
  "bom_cli.c|KiCad 10*1|help text"
  "calc_return.c|10.6*2|a chapter of a book"
  "check_cli.c|KiCad 10*1|help text"
  "drawings_cli.c|KiCad 10*1|help text"
  "drawings_run.c|KiCad 10*1|error text"
  "erc_report.c|KiCad 10*1|error text"
  "freerouting_run.c|127.0.0*1|a network address"
  "freerouting_run.h|2.6.0*1|the version of another program"
  "guide_cli.c|KiCad 10*1|text for the client"
  "inspect.c|kicad-10*1|error text"
  "kicad_library.c|KICAD10*2|the variables of the libraries in a library table"
  "kicad_run.c|10.0*2,KICAD10*5,KiCad 10*1|the environment and the settings directory of the private KiCad, and an error text"
  "main.c|KiCad 10*3|help text"
  "mcp_result.c|KiCad 10*1|text for the client"
  "mcp_tools.c|KiCad 10*6|texts for the client"
  "native_cli.c|KiCad 10*1|help text"
  "obligation_cli.c|KiCad 10*1|text for the client"
  "part_cli.c|KiCad 10*1|help text"
  "part_resolve.c|KiCad 10*1|error text"
  "part_search.c|KiCad 10*1|error text"
  "pcb_cli.c|KiCad 10*1|help text"
  "relayout_blocks.h|20320000*1|a length in nanometres"
  "relayout_cli.c|KiCad 10*1|help text"
  "relayout_run.c|KiCad 10*1|error text"
  "roundtrip.c|KiCad 10*5,kicad-10*4|error texts"
  "schem_cli.c|KiCad 10*1|help text"
  "schem_generate.c|10.0*1|the generator version in a new symbol library"
  "schem_write.c|10.0*1|the generator version in a new sheet"
  "ses_read.c|10*1|the resolution in a file of the router"
  "session.c|KiCad 10*1|error text"
  "sheet_read.c|KiCad 10*1|error text"
  "spice_model.c|12*2,13*1|the levels of the models of ngspice"
  "tool_server.c|KiCad 10*1|text for the client"
  "tool_table.c|KiCad 10*2|texts for the client"
  "toolchain.c|kicad-10*1|error text"
  "upgrade_report.c|KiCad 10*2|summary of an older project"
  "upgrade_tools.c|10.0.9*2|an example in an error text")

# A KiCad version with its name, and a file format, anywhere in the code. One word
# can be before the version, and more versions can follow: "KiCad 10 or 11".
set(name_pattern "[Kk][Ii][Cc][Aa][Dd]([ _-]*[Vv]?[0-9]+|[ _-]?[A-Za-z]+[ _-]+[Vv]?([89]|[1-9][0-9]))([.][0-9]+)*([ ,/&-]+(or |and |to )?[Vv]?[0-9]+([.][0-9]+)*)*|(^|[^0-9A-Za-z.])20[0-9][0-9][01][0-9][0-3][0-9]")
# A version alone, only in a text: 10.0.9, 10.99, and "11" or "11." as the full
# text. In C, 10.0 is also a normal number.
set(version_pattern "[0-9]+[.][0-9]+[.][0-9]+|(^|[^0-9.])([89]|[1-9][0-9])[.][0-9]+([.][0-9]+)?|\"([89]|1[0-9])[.]?\"")

# List the names in C text without its comments, as "<name>*<number>,...".
function(list_names text out)
  # A CMake list cannot have these characters. A number with more digits is not a
  # format.
  string(REGEX REPLACE "[][;]" " " text "${text}")
  string(REGEX REPLACE "[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]+" "0" text "${text}")
  # Divide the code, so that a text with the start of a comment stays.
  string(REGEX MATCHALL "\"([^\"\\\\]|\\\\.)*\"|'([^'\\\\]|\\\\.)+'|/[*]([^*]|[*]+[^*/])*[*]+/|//[^\n]*|[^\"'/]+|[\"'/]"
    tokens "${text}")
  list(FILTER tokens EXCLUDE REGEX "^/[*/]")
  list(JOIN tokens "" text)
  string(REGEX MATCHALL "${name_pattern}" names "${text}")
  string(REGEX MATCHALL "\"([^\"\\\\]|\\\\.)*\"" texts "${text}")
  string(REGEX REPLACE "${name_pattern}" " " texts "${texts}")
  string(REGEX MATCHALL "${version_pattern}" versions "${texts}")
  list(APPEND names ${versions})
  # A pattern can start with the character before the number.
  list(TRANSFORM names REPLACE "^[^0-9Kk]+" "")
  list(TRANSFORM names REPLACE "\"$" "")
  # A comma divides the names of a row.
  list(TRANSFORM names REPLACE "," "+")
  list(SORT names)
  set(unique "${names}")
  list(REMOVE_DUPLICATES unique)
  set(result "")
  foreach(name IN LISTS unique)
    set(others "${names}")
    list(LENGTH others all)
    list(REMOVE_ITEM others "${name}")
    list(LENGTH others left)
    math(EXPR number "${all}-${left}")
    list(APPEND result "${name}*${number}")
  endforeach()
  list(JOIN result "," result)
  set(${out} "${result}" PARENT_SCOPE)
endfunction()

# Check one directory of sources against a list. Return the first problem.
function(check_directory directory known out)
  set(${out} "" PARENT_SCOPE)
  file(GLOB_RECURSE sources RELATIVE "${directory}" "${directory}/*.c" "${directory}/*.h")
  list(LENGTH sources source_count)
  set(${out}_count "${source_count}" PARENT_SCOPE)
  set(rows "")
  foreach(row IN LISTS known)
    if(NOT row MATCHES "^([^|]+)[|]([^|]+)[|]." OR CMAKE_MATCH_1 IN_LIST rows
        OR NOT CMAKE_MATCH_1 IN_LIST sources)
      set(${out} "invalid row, or a row without a source file: ${row}" PARENT_SCOPE)
      return()
    endif()
    list(APPEND rows "${CMAKE_MATCH_1}")
    set("limit_${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
  endforeach()
  list(REMOVE_ITEM sources kicad_adapter.c kicad_adapter.h)
  foreach(source IN LISTS sources)
    file(READ "${directory}/${source}" text)
    list_names("${text}" names)
    if(NOT "${names}" STREQUAL "${limit_${source}}")
      set(${out} "${source} has the version names '${names}', and the list has '${limit_${source}}'. Remove a new name. If you removed an old one, correct the row." PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# The check finds each form of a name, and nothing in a comment.
function(expect_names sample expected)
  list_names("${sample}" names)
  if(NOT "${names}" STREQUAL "${expected}")
    message(FATAL_ERROR "Expected '${expected}' and found '${names}' in: ${sample}")
  endif()
endfunction()
expect_names("x = 20260206;" "20260206*1")
expect_names("\"(version 20261031)\"" "20261031*1")
expect_names("\"KiCad 10 or KiCad 10\"" "KiCad 10*2")
expect_names("\"kicad-11\"" "kicad-11*1")
expect_names("\"\${KICAD11_SYMBOL_DIR}/\"" "KICAD11*1")
expect_names("enum { CP_KICAD_11 = 1 };" "KICAD_11*1")
expect_names("\"KiCad version 11, KiCad v12\"" "KiCad v12*1,KiCad version 11*1")
expect_names("\"KiCad 10.0.9\"" "KiCad 10.0.9*1")
expect_names("\"KiCad 10 or 11\"" "KiCad 10 or 11*1")
expect_names("\"KiCad 10, 11 and 12\"" "KiCad 10+ 11 and 12*1")
expect_names("\"KiCad release 11\"" "KiCad release 11*1")
expect_names("\"10.99\" \"at 11.1\"" "10.99*1,11.1*1")
expect_names("\"11.\" \"11\"" "11*1,11.*1")
expect_names("\"10.0\" \"10.0.8\"" "10.0*1,10.0.8*1")
expect_names("\"11.0.0-rc1\" \"kicad/10.0\"" "10.0*1,11.0.0*1")
expect_names("\"a \\\"10.0\\\" b\"" "10.0*1")
expect_names("\"https://a.b\", \"KiCad 12\"" "KiCad 12*1")
expect_names("'\"' /* \" */ + \"KiCad 12\"" "KiCad 12*1")
expect_names("// a\n\"KiCad 12\"" "KiCad 12*1")
expect_names("/* a **/ \"KiCad_12\"" "KiCad_12*1")
foreach(sample "/* KiCad 10 */ x" "// KiCad 10\nx" "/* \"10.0\" *\n * 20260206 **/"
    "x * 10.0 + 8.0" "120260206" "\"KiCad\" 10" "\"SHA-256\"" "\"0.10 and 5.0\"" "\"90\""
    "\"11 parts\"")
  expect_names("${sample}" "")
endforeach()

set(base "${WORK}/versions-names")
file(REMOVE_RECURSE "${base}")
file(WRITE "${base}/good.c" "/* KiCad 10 */ int a;\n")
file(WRITE "${base}/platform/old.c" "const char *a = \"KiCad 10\";\n")
function(expect label known pattern)
  check_directory("${base}" "${known}" problem)
  if(NOT "${problem}" MATCHES "${pattern}" OR ("${pattern}" STREQUAL "" AND NOT "${problem}" STREQUAL ""))
    message(FATAL_ERROR "${label}: '${problem}'")
  endif()
endfunction()
expect("a known name" "platform/old.c|KiCad 10*1|text" "")
expect("a new name" "" "platform/old.c has the version names")
expect("a removed name" "platform/old.c|KiCad 10*2|text" "platform/old.c has the version names")
expect("another name" "platform/old.c|KiCad 11*1|text" "platform/old.c has the version names")
expect("a file without a name" "platform/old.c|KiCad 10*1|text;good.c|KiCad 10*1|text"
  "good.c has the version names ''")
expect("a missing file" "platform/old.c|KiCad 10*1|text;gone.c|x*1|text" "invalid row.*gone.c")
expect("a row without a reason" "platform/old.c|KiCad 10*1|" "invalid row")
expect("two rows" "platform/old.c|KiCad 10*1|text;platform/old.c|KiCad 10*1|text" "invalid row")

check_directory("${SOURCE_DIR}/engine/src" "${known}" problem)
if(NOT "${problem}" STREQUAL "")
  message(FATAL_ERROR "${problem}")
endif()
if(problem_count LESS 200)
  message(FATAL_ERROR "Only ${problem_count} source files were found")
endif()
message(STATUS "PASS unit_versions_names: ${problem_count} files")
