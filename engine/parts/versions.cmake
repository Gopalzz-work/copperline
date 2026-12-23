# Projects and boards of a newer KiCad (#76). The code of the upgrade is in
# CMakeLists.txt, because it is also for a project without a board.
copperline_part(versions
  CASE unit_versions_names
    SCRIPT engine/tests/case_versions_names.cmake
    TIMEOUT 60
  CASE unit_versions_workflow
    SCRIPT engine/tests/case_versions_workflow.cmake
    TIMEOUT 60
  CASE installed_versions_board
    SCRIPT engine/tests/case_versions_board.cmake
    TIMEOUT 60
)
