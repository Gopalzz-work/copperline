# Check of fabrication packages (#71).
copperline_part(fab
  SOURCES
    engine/src/drill_read.c
    engine/src/fab_access.c
    engine/src/fab_arc.c
    engine/src/fab_board.c
    engine/src/fab_board_holes.c
    engine/src/fab_board_outline.c
    engine/src/fab_check.c
    engine/src/fab_cli.c
    engine/src/fab_connect.c
    engine/src/fab_copper.c
    engine/src/fab_custom.c
    engine/src/fab_field.c
    engine/src/fab_files.c
    engine/src/fab_align.c
    engine/src/fab_holes.c
    engine/src/fab_json.c
    engine/src/fab_limits.c
    engine/src/fab_margins.c
    engine/src/fab_netlist.c
    engine/src/fab_outline.c
    engine/src/fab_openings.c
    engine/src/fab_package.c
    engine/src/fab_pads.c
    engine/src/fab_pieces.c
    engine/src/fab_parts.c
    engine/src/fab_pins.c
    engine/src/fab_place.c
    engine/src/fab_placement.c
    engine/src/fab_profile.c
    engine/src/fab_report.c
    engine/src/fab_result.c
    engine/src/fab_rotation.c
    engine/src/fab_same.c
    engine/src/fab_spacing.c
    engine/src/fab_sweep.c
    engine/src/fab_table.c
    engine/src/fab_ties.c
    engine/src/gerber_form.c
    engine/src/gerber_grid.c
    engine/src/gerber_macro.c
    engine/src/gerber_read.c
    engine/src/gerber_store.c

  COMMAND check
    HEADER engine/src/fab_cli.h
    HANDLER cp_fab_cli_run
    ACCEPTS cp_fab_cli_accepts
    USAGE "check package <directory> --profile <profile.json> [--board <board.kicad_pcb>] [--rotations <records.json>] [--access <plan.json>]"
          "check same-package <directory> <directory>"
          "check fab-profile <profile.json>"
          "check rotations <records.json>"
  COMMAND export
    HEADER engine/src/fab_cli.h
    HANDLER cp_fab_cli_run
    ACCEPTS cp_fab_cli_accepts
    USAGE "export placement <placement.csv> --rotations <records.json> --output <new.csv>"

  FUZZ fab-gerber
    FILES engine/tests/fuzz_fab.c
    FUNCTION cp_fuzz_fab_gerber
  FUZZ fab-drill
    FILES engine/tests/fuzz_fab.c
    FUNCTION cp_fuzz_fab_drill
  FUZZ fab-netlist
    FILES engine/tests/fuzz_fab.c
    FUNCTION cp_fuzz_fab_netlist
  FUZZ fab-table
    FILES engine/tests/fuzz_fab.c
    FUNCTION cp_fuzz_fab_table
  FUZZ fab-profile
    FILES engine/tests/fuzz_fab.c
    FUNCTION cp_fuzz_fab_profile

  PROGRAM copperline-fab-tests
    FILES engine/tests/test_fab.c
  PROGRAM copperline-fab-check-tests
    FILES engine/tests/test_fab_check.c
  PROGRAM copperline-fab-sweep-tests
    FILES engine/tests/test_fab_sweep.c
  PROGRAM copperline-fab-random
    FILES engine/tests/fab_random_board.c
  PROGRAM copperline-fab-mutate
    FILES engine/tests/fab_mutate.c

  CASE unit_fab
    RUN copperline-fab-tests
    ARGS "@SOURCE_DIR@/fixtures/fab"
    TIMEOUT 60
  CASE unit_fab_check
    RUN copperline-fab-check-tests
    ARGS "@SOURCE_DIR@/fixtures/fab" "@SOURCE_DIR@/profiles" "origins"
    TIMEOUT 120
  CASE unit_fab_check_grid
    RUN copperline-fab-check-tests
    ARGS "@SOURCE_DIR@/fixtures/fab" "@SOURCE_DIR@/profiles" "grid"
    TIMEOUT 120
  CASE unit_fab_check_limits
    RUN copperline-fab-check-tests
    ARGS "@SOURCE_DIR@/fixtures/fab" "@SOURCE_DIR@/profiles" "limits"
    TIMEOUT 120
  CASE unit_fab_check_seams
    RUN copperline-fab-check-tests
    ARGS "@SOURCE_DIR@/fixtures/fab" "@SOURCE_DIR@/profiles" "seams"
    TIMEOUT 120
  CASE unit_fab_sweep
    RUN copperline-fab-sweep-tests
    TIMEOUT 60
  CASE installed_fab_package
    SCRIPT engine/tests/case_fab_package.cmake
    TIMEOUT 120
  CASE installed_fab_board
    SCRIPT engine/tests/case_fab_board.cmake
    TIMEOUT 60
  CASE installed_fab_margins
    SCRIPT engine/tests/case_fab_margins.cmake
    TIMEOUT 60
  CASE installed_fab_pad_shapes
    SCRIPT engine/tests/case_fab_pad_shapes.cmake
    TIMEOUT 60
  CASE installed_fab_pads
    SCRIPT engine/tests/case_fab_pads.cmake
    TIMEOUT 60
  CASE installed_fab_pins
    SCRIPT engine/tests/case_fab_pins.cmake
    TIMEOUT 60
  CASE installed_fab_pin_rows
    SCRIPT engine/tests/case_fab_pin_rows.cmake
    TIMEOUT 60
  CASE installed_fab_faults
    SCRIPT engine/tests/case_fab_faults.cmake
    TIMEOUT 120
  CASE installed_fab_time
    SCRIPT engine/tests/case_fab_time.cmake
    TIMEOUT 300
  CASE installed_fab_near
    SCRIPT engine/tests/case_fab_near.cmake
    TIMEOUT 120
  CASE installed_fab_shapes
    SCRIPT engine/tests/case_fab_shapes.cmake
    TIMEOUT 120
  CASE installed_fab_points
    SCRIPT engine/tests/case_fab_points.cmake
    TIMEOUT 200
  CASE installed_fab_documents
    SCRIPT engine/tests/case_fab_documents.cmake
    TIMEOUT 60
  CASE installed_fab_profile
    SCRIPT engine/tests/case_fab_profile.cmake
    TIMEOUT 60
  CASE installed_fab_rotation
    SCRIPT engine/tests/case_fab_rotation.cmake
    TIMEOUT 60
  CASE installed_fab_arcs
    SCRIPT engine/tests/case_fab_arcs.cmake
    TIMEOUT 60
  CASE installed_fab_round
    SCRIPT engine/tests/case_fab_round.cmake
    TIMEOUT 60
  CASE installed_fab_usage
    SCRIPT engine/tests/case_fab_usage.cmake
    TIMEOUT 60
  CASE installed_fab_random
    SCRIPT engine/tests/case_fab_random.cmake
    TIMEOUT 60
  CASE installed_fab_random_parts
    SCRIPT engine/tests/case_fab_random_parts.cmake
    TIMEOUT 60
  CASE installed_fab_forms
    SCRIPT engine/tests/case_fab_forms.cmake
    TIMEOUT 60
  CASE installed_fab_limits
    SCRIPT engine/tests/case_fab_limits.cmake
    TIMEOUT 60
  CASE installed_fab_pieces
    SCRIPT engine/tests/case_fab_pieces.cmake
    TIMEOUT 60
  CASE installed_fab_mutations
    SCRIPT engine/tests/case_fab_mutations.cmake
    DEFINES "FAB_MUTATE=$<TARGET_FILE:copperline-fab-mutate>" "FAB_KINDS=draws"
    TIMEOUT 120
  CASE installed_fab_mutations_shapes
    SCRIPT engine/tests/case_fab_mutations.cmake
    DEFINES "FAB_MUTATE=$<TARGET_FILE:copperline-fab-mutate>" "FAB_KINDS=shapes"
    TIMEOUT 120
  CASE installed_fab_mutations_moves
    SCRIPT engine/tests/case_fab_mutations.cmake
    DEFINES "FAB_MUTATE=$<TARGET_FILE:copperline-fab-mutate>" "FAB_KINDS=moves"
    TIMEOUT 120
  CASE installed_fab_mutations_cuts
    SCRIPT engine/tests/case_fab_mutations.cmake
    DEFINES "FAB_MUTATE=$<TARGET_FILE:copperline-fab-mutate>" "FAB_KINDS=cuts"
    TIMEOUT 120
  CASE installed_fab_random_kicad
    SCRIPT engine/tests/case_fab_random_kicad.cmake
    DEFINES "FAB_RANDOM=$<TARGET_FILE:copperline-fab-random>"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_fab_limits_kicad
    SCRIPT engine/tests/case_fab_limits_kicad.cmake
    DEFINES "FAB_RANDOM=$<TARGET_FILE:copperline-fab-random>" "FAB_MUTATE=$<TARGET_FILE:copperline-fab-mutate>"
            "FAB_NEAR=35-em 99-em 167-em 128-e 171-em 2-ea 9-a"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_fab_pins_kicad
    SCRIPT engine/tests/case_fab_pins_kicad.cmake
    REAL_KICAD
    TIMEOUT 120
  CASE installed_fab_real_kicad
    SCRIPT engine/tests/case_fab_real_kicad.cmake
    REAL_KICAD
    TIMEOUT 120
)
