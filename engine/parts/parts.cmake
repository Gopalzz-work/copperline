# Properties of the registration in this directory.
copperline_part(parts
  CASE unit_parts_data
    SCRIPT engine/tests/case_parts_data.cmake
    DEFINES "PROOFS=readers"
    TIMEOUT 300
  CASE unit_parts_errors
    SCRIPT engine/tests/case_parts_data.cmake
    DEFINES "PROOFS=errors"
    TIMEOUT 300
  CASE installed_parts_build
    SCRIPT engine/tests/case_parts_build.cmake
    TIMEOUT 300
)
