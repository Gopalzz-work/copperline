# A project with texts that real projects have: a double quote, a backslash, a
# tab, signs and letters outside ASCII, line breaks and invisible characters.
# Each row is REFERENCE|VALUE|FILE TEXT|JSON TEXT. The file text is what KiCad
# 10.0.8 writes for the value.
cmake_policy(SET CMP0011 NEW)
cmake_policy(SET CMP0054 NEW)

string(ASCII 206 169 omega)            # U+03A9
string(ASCII 194 181 micro)            # U+00B5
string(ASCII 194 177 plus_minus)       # U+00B1
string(ASCII 194 176 degree)           # U+00B0
string(ASCII 195 164 a_umlaut)         # U+00E4
string(ASCII 195 169 e_acute)          # U+00E9
string(ASCII 101 204 129 e_combined)   # U+0065 U+0301
string(ASCII 208 159 pe)               # U+041F
string(ASCII 230 184 169 warm)         # U+6E29
string(ASCII 226 128 174 rlo)          # U+202E
string(ASCII 226 128 139 zero_width)   # U+200B
string(ASCII 194 160 no_break)         # U+00A0

set(TEXT_REFERENCES TP1 TP2 TP3 TP4 TP5 "${pe}6")
set(TEXT_VALUE_0 "4k7 \"1%\" ${omega}")
set(TEXT_FILE_0 "4k7 \\\"1%\\\" ${omega}")
set(TEXT_JSON_0 "4k7 \\\"1%\\\" ${omega}")
set(TEXT_VALUE_1 "10${micro}F ${plus_minus}5${degree} ${warm}")
set(TEXT_FILE_1 "${TEXT_VALUE_1}")
set(TEXT_JSON_1 "${TEXT_VALUE_1}")
set(TEXT_VALUE_2 "a\\b\tc")
set(TEXT_FILE_2 "a\\\\b\tc")
set(TEXT_JSON_2 "a\\\\b\\u0009c")
set(TEXT_VALUE_3 "one\ntwo")
set(TEXT_FILE_3 "one\\ntwo")
set(TEXT_JSON_3 "one\\u000atwo")
set(TEXT_VALUE_4 "x${rlo}y${zero_width}z${no_break}")
set(TEXT_FILE_4 "${TEXT_VALUE_4}")
set(TEXT_JSON_4 "x\\u202ey\\u200bz\\u00a0")
set(TEXT_VALUE_5 "\\\"${omega}\\")
set(TEXT_FILE_5 "\\\\\\\"${omega}\\\\")
set(TEXT_JSON_5 "\\\\\\\"${omega}\\\\")
# Two forms of one letter: different names, because the bytes are different.
set(TEXT_NET_0 "${omega} \"T\" ${e_acute}")
set(TEXT_NET_FILE_0 "${omega} \\\"T\\\" ${e_acute}")
set(TEXT_NET_1 "${omega} \"T\" ${e_combined}")
set(TEXT_NET_FILE_1 "${omega} \\\"T\\\" ${e_combined}")
set(TEXT_SHEET_NAME "Kanal ${a_umlaut} \"A\"")
set(TEXT_SHEET_NAME_FILE "Kanal ${a_umlaut} \\\"A\\\"")
if(WIN32)
  set(TEXT_SHEET_FILE "channel.kicad_sch")
else()
  set(TEXT_SHEET_FILE "kan${a_umlaut}l.kicad_sch")
endif()

function(cp_text_replace variable old new)
  string(FIND "${${variable}}" "${old}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "the fixture has no ${old}")
  endif()
  string(REPLACE "${old}" "${new}" text "${${variable}}")
  set(${variable} "${text}" PARENT_SCOPE)
endfunction()

function(cp_text_project destination)
  file(REMOVE_RECURSE "${destination}")
  file(COPY "${FIXTURES}/connectivity-mini/" DESTINATION "${destination}")
  file(READ "${destination}/connectivity-mini.kicad_sch" text)
  foreach(i RANGE 0 5)
    math(EXPR number "${i}+1")
    cp_text_replace(text "\"Value\" \"P${number}\"" "\"Value\" \"${TEXT_FILE_${i}}\"")
  endforeach()
  cp_text_replace(text "\"TP6\"" "\"${pe}6\"")
  cp_text_replace(text "(label \"TEE\"" "(label \"${TEXT_NET_FILE_0}\"")
  cp_text_replace(text "(label \"CROSS\"" "(label \"${TEXT_NET_FILE_1}\"")
  cp_text_replace(text "\"Channel A\"" "\"${TEXT_SHEET_NAME_FILE}\"")
  cp_text_replace(text "\"channel.kicad_sch\"" "\"${TEXT_SHEET_FILE}\"")
  if(NOT TEXT_SHEET_FILE STREQUAL "channel.kicad_sch")
    file(RENAME "${destination}/channel.kicad_sch" "${destination}/${TEXT_SHEET_FILE}")
  endif()
  file(WRITE "${destination}/connectivity-mini.kicad_sch" "${text}")
endfunction()

# The report text of the selected part must have the exact JSON escapes, so a
# reader of the report can see an invisible character.
function(cp_text_check_report json index reference label)
  cp_json_assert_eq("${json}" "${reference}" "${label} reference" "selection" "reference")
  cp_json_assert_eq("${json}" "${TEXT_VALUE_${index}}" "${label} value" "selection" "value")
  string(FIND "${json}" "\"value\":\"${TEXT_JSON_${index}}\"" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${label}: the report does not show the escapes: ${json}")
  endif()
endfunction()

function(cp_text_check_value path file_text label)
  file(READ "${path}" text)
  string(FIND "${text}" "(property \"Value\" \"${file_text}\"" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${label}: ${path} does not have the text ${file_text}")
  endif()
endfunction()
