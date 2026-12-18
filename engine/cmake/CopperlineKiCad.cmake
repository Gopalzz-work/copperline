# Return TRUE when a share directory contains both library tables and both
# stock sample entries, matching cp_adapter_derive_share.
function(copperline_share_files_present share out_var)
  set(present TRUE)
  if(NOT IS_DIRECTORY "${share}")
    set(present FALSE)
  else()
    foreach(entry IN ITEMS
        "template/sym-lib-table"
        "symbols/Device.kicad_sym"
        "template/fp-lib-table"
        "footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod")
      if(NOT EXISTS "${share}/${entry}" OR IS_DIRECTORY "${share}/${entry}")
        set(present FALSE)
      endif()
    endforeach()
  endif()
  set(${out_var} "${present}" PARENT_SCOPE)
endfunction()

# Derive the KiCad share directory from an executable path without probing.
function(copperline_derive_share cli out_var)
  get_filename_component(kicad_bin_dir "${cli}" DIRECTORY)
  get_filename_component(kicad_bin_name "${kicad_bin_dir}" NAME)
  get_filename_component(kicad_root "${kicad_bin_dir}" DIRECTORY)
  if(kicad_bin_name STREQUAL "bin")
    set(share "${kicad_root}/share/kicad")
  elseif(kicad_bin_name STREQUAL "MacOS")
    set(support "${kicad_root}/SharedSupport")
    set(resources "${kicad_root}/Resources/kicad")
    copperline_share_files_present("${support}" support_usable)
    copperline_share_files_present("${resources}" resources_usable)
    if(support_usable)
      set(share "${support}")
    elseif(resources_usable)
      set(share "${resources}")
    else()
      set(share "${support}")
    endif()
  else()
    set(share "")
  endif()
  set(${out_var} "${share}" PARENT_SCOPE)
endfunction()
