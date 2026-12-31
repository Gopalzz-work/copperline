# Proof of a board with the design rules check of KiCad (#55).
copperline_part(proof
  SOURCES
    engine/src/board_drc.c
    engine/src/board_drc_catalog.c
    engine/src/board_rules.c
    engine/src/board_rules_classes.c
    engine/src/board_rules_expression.c
    engine/src/board_rules_write.c
    engine/src/board_proof.c
    engine/src/board_proof_answer.c
    engine/src/board_proof_cli.c
    engine/src/board_proof_collect.c
    engine/src/board_proof_copy.c
    engine/src/board_proof_env.c
    engine/src/board_proof_files.c
    engine/src/board_proof_needs.c
    engine/src/board_proof_project.c
    engine/src/board_proof_report.c
    engine/src/board_proof_run.c

  COMMAND check
    HEADER engine/src/board_proof_cli.h
    HANDLER cp_proof_cli_run
    ACCEPTS cp_proof_cli_accepts
    USAGE
      "check board <board.kicad_pcb> [--baseline <earlier.kicad_pcb>] [--from N] [--limit N] [--report short|full]"

  TOOL prove_board
    HEADER engine/src/board_proof_cli.h
    DATA cp_tool_prove_board

  PROGRAM copperline-board-proof-tests
    FILES engine/tests/test_board_proof.c
  PROGRAM copperline-board-proof-tool
    FILES engine/tests/board_proof_tool.c
  PROGRAM copperline-board-proof-stub
    FILES engine/tests/stub_board_proof.c
  PROGRAM copperline-board-proof-race
    FILES engine/tests/board_proof_race.c

  CASE unit_board_proof
    RUN copperline-board-proof-tests
    TIMEOUT 60
  CASE installed_board_proof
    SCRIPT engine/tests/case_board_proof.cmake
    DEFINES "PROOF_STUB=$<TARGET_FILE:copperline-board-proof-stub>" "PROOF_RACE=$<TARGET_FILE:copperline-board-proof-race>"
    TIMEOUT 120
  CASE installed_board_proof_inputs
    SCRIPT engine/tests/case_board_proof_inputs.cmake
    DEFINES "PROOF_STUB=$<TARGET_FILE:copperline-board-proof-stub>"
    TIMEOUT 120
  CASE installed_board_proof_libraries
    SCRIPT engine/tests/case_board_proof_libraries.cmake
    DEFINES "PROOF_STUB=$<TARGET_FILE:copperline-board-proof-stub>"
    TIMEOUT 120
  CASE installed_board_proof_stop
    SCRIPT engine/tests/case_board_proof_stop.cmake
    DEFINES "PROOF_STUB=$<TARGET_FILE:copperline-board-proof-stub>" "PROOF_RACE=$<TARGET_FILE:copperline-board-proof-race>"
    TIMEOUT 120

  CASE installed_board_proof_command
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=command"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_texts
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=texts"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_text_variables
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=text-variables"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_variants
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=variants"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_rules_loaded
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=rules-loaded"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_same_count
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=same-count"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_broken_rules
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=broken-rules"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_ignored
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=ignored"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_strictest_limit
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=strictest-limit"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_hidden_limits
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=hidden-limits"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_changed_board
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=changed-board"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_hidden_shorts
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=hidden-shorts"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_other_limits
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=other-limits"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_one_place
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=one-place"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_not_examined
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=not-examined"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_left_out
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=left-out"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_project_limits
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=project-limits"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_board_proof_cut_list
    SCRIPT engine/tests/case_board_proof_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-board-proof-tool>" "PART=cut-list"
    REAL_KICAD
    TIMEOUT 120
)
