# Compile the text of docs/agent-guide.md into the engine. Each line is one text
# of the header, because a C compiler can refuse a text of more than 4095 bytes.
set(_cp_guide "${CMAKE_CURRENT_SOURCE_DIR}/docs/agent-guide.md")
file(READ "${_cp_guide}" _cp_text)
if(_cp_text MATCHES "[\t\r]" OR NOT _cp_text MATCHES "\n$")
  message(FATAL_ERROR "[invalid_guide] ${_cp_guide} must have LF line ends and no tab.")
endif()
string(REPLACE "\\" "\\\\" _cp_text "${_cp_text}")
string(REPLACE "\"" "\\\"" _cp_text "${_cp_text}")
string(REGEX REPLACE "([^\n]*)\n" "    \"\\1\\\\n\",\n" _cp_text "${_cp_text}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/copperline_guide.h.tmp"
"/* Generated from docs/agent-guide.md by CopperlineGuide.cmake. */
#ifndef COPPERLINE_GUIDE_H
#define COPPERLINE_GUIDE_H

static const char *const cp_guide_lines[] = {
${_cp_text}};

#endif
")
configure_file("${CMAKE_CURRENT_BINARY_DIR}/generated/copperline_guide.h.tmp"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/copperline_guide.h" COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_cp_guide}")
