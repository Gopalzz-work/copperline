# Layout obligations, profiles and decisions (#56).
copperline_part(obligation
  SOURCES
    engine/src/layout_obligation.c
    engine/src/layout_obligation_file.c
    engine/src/layout_obligation_json.c
    engine/src/layout_obligation_judge.c
    engine/src/layout_obligation_release.c
    engine/src/layout_obligation_report.c
    engine/src/layout_obligation_rules.c
    engine/src/layout_profile.c
  FUZZ obligation
    FILES engine/tests/fuzz_layout_obligation.c
    FUNCTION cp_fuzz_layout_obligation
  PROGRAM copperline-obligation-tests
    FILES engine/tests/test_layout_obligation.c
  CASE unit_layout_obligation
    RUN copperline-obligation-tests
    ARGS "@SOURCE_DIR@/profiles/layout-starter.json"
    TIMEOUT 240
)
