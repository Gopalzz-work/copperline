# Projects and boards of a newer KiCad (#76). The code of the upgrade is in
# CMakeLists.txt, because it is also for a project without a board. The command
# of this part adds the comparison of the board. It takes each call of the
# command, and main.c has it for a build without the parts.
copperline_part(versions
  SOURCES engine/src/upgrade_board.c engine/src/upgrade_libraries.c
  COMMAND upgrade
    HEADER engine/src/upgrade_board.h
    HANDLER cp_upgrade_board_cli_run
    ACCEPTS cp_upgrade_board_accepts
    USAGE "upgrade <project> --preview <new-directory>"
  PROGRAM copperline-upgrade-board-tests
    FILES engine/tests/test_upgrade_board.c
  CASE unit_versions_board_checks
    RUN copperline-upgrade-board-tests
    TIMEOUT 60
  CASE unit_versions_names
    SCRIPT engine/tests/case_versions_names.cmake
    TIMEOUT 60
  CASE unit_versions_records
    SCRIPT engine/tests/case_versions_records.cmake
    TIMEOUT 60
  CASE unit_versions_workflow
    SCRIPT engine/tests/case_versions_workflow.cmake
    TIMEOUT 60
  CASE installed_versions_upgrade
    SCRIPT engine/tests/case_versions_upgrade.cmake
    TIMEOUT 240
  CASE installed_versions_upgrade_gaps
    SCRIPT engine/tests/case_versions_upgrade_gaps.cmake
    TIMEOUT 240
  CASE installed_versions_upgrade_checks
    SCRIPT engine/tests/case_versions_upgrade_checks.cmake
    TIMEOUT 240
  CASE installed_versions_upgrade_real
    SCRIPT engine/tests/case_versions_upgrade_real.cmake
    REAL_KICAD
    TIMEOUT 240
  CASE installed_versions_board
    SCRIPT engine/tests/case_versions_board.cmake
    TIMEOUT 60
)
