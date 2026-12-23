# U6 of #76: only the KiCad adapter and its profile data name a KiCad version or
# file format. Comments do not count. The list has the names that were there
# before this check. A count can only become smaller. Do not add a line for new
# code: read the version from kicad_adapter.h or from the board format data.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
foreach(required SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

# <file>|<largest number of names>|<reason>
set(known
  "check_cli.c|1|help text"
  "erc_report.c|1|error text"
  "inspect.c|1|error text"
  "kicad_run.c|3|an error text, and the settings directory 10.0 of the private KiCad home"
  "main.c|2|help text"
  "mcp_result.c|1|text for the client"
  "mcp_tools.c|6|texts for the client"
  "native_cli.c|1|help text"
  "part_cli.c|1|help text"
  "part_resolve.c|1|error text"
  "part_search.c|1|error text"
  "relayout_cli.c|1|help text"
  "relayout_run.c|1|error text"
  "roundtrip.c|9|error texts"
  "schem_cli.c|1|help text"
  "schem_generate.c|1|the generator version in a new symbol library"
  "schem_write.c|1|the generator version in a new sheet"
  "session.c|1|error text"
  "sheet_read.c|1|error text"
  "toolchain.c|1|error text"
  "upgrade_report.c|2|summary of an older project")

set(name_pattern "(^|[^0-9A-Fa-f])20[0-9][0-9][01][0-9][0-3][0-9]([^0-9]|$)|[Kk]i[Cc]ad[ _-]?[0-9]|\"[0-9]+[.][0-9]+([.][0-9]+)?\"")

# Count the names in C text without its comments.
function(count_names text out)
  # A list cannot have these characters.
  string(REGEX REPLACE "[][;]" " " text "${text}")
  string(REPLACE "\\\"" "\"" text "${text}")
  string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" " " text "${text}")
  string(REGEX REPLACE "//[^\n]*" "" text "${text}")
  string(REGEX MATCHALL "${name_pattern}" names "${text}")
  list(LENGTH names count)
  set(${out} "${count}" PARENT_SCOPE)
  list(JOIN names ", " names)
  set(${out}_text "${names}" PARENT_SCOPE)
endfunction()

# Check one directory of sources against a list. Return the first problem.
function(check_directory directory known out)
  set(${out} "" PARENT_SCOPE)
  file(GLOB_RECURSE sources RELATIVE "${directory}" "${directory}/*.c" "${directory}/*.h")
  list(LENGTH sources source_count)
  set(${out}_count "${source_count}" PARENT_SCOPE)
  # The adapter, and versions of other programs and protocols.
  list(REMOVE_ITEM sources kicad_adapter.c kicad_adapter.h freerouting_run.h
    mcp_message.c)
  set(used "")
  foreach(source IN LISTS sources)
    file(READ "${directory}/${source}" text)
    # The protocol of the MCP server.
    if(source STREQUAL "mcp_result.c")
      string(REPLACE "\"jsonrpc\", \"2.0\"" "" text "${text}")
    elseif(source STREQUAL "relayout_blocks.h")
      # A length in nanometres.
      string(REPLACE "20320000" "" text "${text}")
    endif()
    count_names("${text}" count)
    set(limit 0)
    foreach(row IN LISTS known)
      string(REGEX MATCH "^([^|]+)[|]([0-9]+)[|]." matched "${row}")
      if(matched STREQUAL "")
        set(${out} "invalid row: ${row}" PARENT_SCOPE)
        return()
      endif()
      if(CMAKE_MATCH_1 STREQUAL source)
        set(limit "${CMAKE_MATCH_2}")
        list(APPEND used "${row}")
      endif()
    endforeach()
    if(count GREATER limit)
      set(${out} "${source} names a KiCad version or format ${count} times and not ${limit} times: ${count_text}" PARENT_SCOPE)
      return()
    endif()
    if(count EQUAL 0 AND limit GREATER 0)
      set(${out} "${source} names no KiCad version now. Remove its row." PARENT_SCOPE)
      return()
    endif()
  endforeach()
  foreach(row IN LISTS known)
    if(NOT row IN_LIST used)
      set(${out} "a row has no source file: ${row}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# The check finds each form of a name, and nothing in a comment.
foreach(sample "x = 20260206;" "\"KiCad 10 \"" "\"kicad-11\"" "\"10.0\"" "\"10.0.8\""
    "(version 20261031)" "\"a \\\"10.0\\\" b\"" "// a\n\"KiCad 12\"" "/* a **/ \"KiCad_12\"")
  count_names("${sample}" count)
  if(NOT count EQUAL 1)
    message(FATAL_ERROR "The pattern finds ${count} names in: ${sample}")
  endif()
endforeach()
foreach(sample "/* KiCad 10 */ x" "// KiCad 10\nx" "/* \"10.0\" *\n * 20260206 **/" "0xA20260206"
    "120260206" "\"KiCad\" 10" "10.0" "\"SHA-256\"")
  count_names("${sample}" count)
  if(NOT count EQUAL 0)
    message(FATAL_ERROR "The pattern finds a name in: ${sample}: ${count_text}")
  endif()
endforeach()

set(base "${WORK}/versions-names")
file(REMOVE_RECURSE "${base}")
file(WRITE "${base}/good.c" "/* KiCad 10 */ int a;\n")
file(WRITE "${base}/platform/old.c" "const char *a = \"KiCad 10\";\n")
function(expect label known pattern)
  check_directory("${base}" "${known}" problem)
  if(NOT "${problem}" MATCHES "${pattern}" OR ("${pattern}" STREQUAL "^$" AND NOT "${problem}" STREQUAL ""))
    message(FATAL_ERROR "${label}: '${problem}'")
  endif()
endfunction()
expect("a known name" "platform/old.c|1|text" "^$")
expect("a new name" "" "platform/old.c names a KiCad version or format 1 times and not 0")
expect("a file without a name" "platform/old.c|1|text;good.c|1|text" "good.c names no KiCad version")
expect("a missing file" "platform/old.c|1|text;gone.c|1|text" "no source file: gone.c")
expect("a row without a reason" "platform/old.c|1|" "invalid row")
file(APPEND "${base}/platform/old.c" "const int b = 20261031;\n")
expect("one more name" "platform/old.c|1|text" "2 times and not 1")

check_directory("${SOURCE_DIR}/engine/src" "${known}" problem)
if(NOT "${problem}" STREQUAL "")
  message(FATAL_ERROR "${problem}")
endif()
if(problem_count LESS 200)
  message(FATAL_ERROR "Only ${problem_count} source files were found")
endif()
message(STATUS "PASS unit_versions_names: ${problem_count} files")
