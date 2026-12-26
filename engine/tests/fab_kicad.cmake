# Export boards with the real KiCad. The caller sets base with cp_fab_begin.
cmake_policy(SET CMP0054 NEW)
if(NOT DEFINED REAL_KICAD_CLI OR NOT EXISTS "${REAL_KICAD_CLI}")
  message(FATAL_ERROR "REAL_KICAD_CLI is required")
endif()
set(fab_two_layers "F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts")

function(cp_fab_kicad)
  set(home "${base}/home")
  cp_make_empty("${home}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "HOME=${home}" "XDG_CONFIG_HOME=${home}"
      "KICAD_CONFIG_HOME=${home}" "TMPDIR=${home}" "LC_ALL=C" "${REAL_KICAD_CLI}" ${ARGN}
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "KiCad failed: ${ARGN}\n${output}${error}")
  endif()
endfunction()

# Export all files that KiCad makes soon. name is the start of the other files, for example
# "/package/board". The options are for the Gerber files.
function(cp_fab_kicad_export board name layers)
  get_filename_component(package "${name}" DIRECTORY)
  set(drill)
  set(place)
  if("--use-drill-file-origin" IN_LIST ARGN)
    set(drill --drill-origin plot)
    set(place --use-drill-file-origin)
  endif()
  cp_fab_kicad(pcb export gerbers -l "${layers}" ${ARGN} -o "${package}/" "${board}")
  cp_fab_kicad(pcb export drill --excellon-separate-th ${drill} -o "${package}/" "${board}")
  cp_fab_kicad(pcb export pos --format csv --units mm ${place} -o "${name}-pos.csv" "${board}")
  cp_fab_kicad(pcb export ipcd356 -o "${name}.d356" "${board}")
endfunction()
