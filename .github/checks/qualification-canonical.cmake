# Shared canonical text and hash inputs for qualification reports.
# The runner and gate must use the identical canonical form.

function(cp_qual_bool_bit out_var value)
  if("${value}" STREQUAL "ON" OR "${value}" STREQUAL "TRUE"
     OR "${value}" STREQUAL "true" OR "${value}" STREQUAL "1"
     OR "${value}" STREQUAL "ON;")
    set(${out_var} "1" PARENT_SCOPE)
  else()
    set(${out_var} "0" PARENT_SCOPE)
  endif()
endfunction()

function(cp_qual_json_bool out_var value)
  if("${value}" STREQUAL "ON" OR "${value}" STREQUAL "TRUE"
     OR "${value}" STREQUAL "true" OR "${value}" STREQUAL "1")
    set(${out_var} "true" PARENT_SCOPE)
  else()
    set(${out_var} "false" PARENT_SCOPE)
  endif()
endfunction()

# Build the canonical workspace text from report fields. Operations text is the
# ordered list "name:okbit:exit:result_hash" joined with semicolons.
function(cp_qual_workspace_text out_var label version commit exact_build
         installer_sha256 symbols_fp footprints_fp supported_operations
         has_unchanged has_engine has_relocation operations_text)
  list(JOIN supported_operations "," supported_text)
  set(text "CP-QUAL-WS-V1\n")
  string(APPEND text "label=${label}\n")
  string(APPEND text "build=${version}|${commit}|${exact_build}\n")
  string(APPEND text "installer=${installer_sha256}\n")
  string(APPEND text "fingerprints=${symbols_fp}|${footprints_fp}\n")
  string(APPEND text "supported=${supported_text}\n")
  string(APPEND text "operations=${operations_text}\n")
  string(APPEND text "flags=${has_unchanged}|${has_engine}|${has_relocation}\n")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(cp_qual_report_text out_var manifest_sha256 fixture_id
         required_operations current_hash candidate_hash compatible)
  list(JOIN required_operations "," required_text)
  set(text "CP-QUAL-REPORT-V1\n")
  string(APPEND text "fixture_manifest=${manifest_sha256}\n")
  string(APPEND text "fixture_id=${fixture_id}\n")
  string(APPEND text "required_operations=${required_text}\n")
  string(APPEND text "current_result_hash=${current_hash}\n")
  string(APPEND text "candidate_result_hash=${candidate_hash}\n")
  string(APPEND text "compatible=${compatible}\n")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()
