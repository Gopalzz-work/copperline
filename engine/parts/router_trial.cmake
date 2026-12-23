# Comparison of the tscircuit autorouter with Freerouting (#69). It is for
# developers: the engine does not contain or start the second router.
copperline_part(router_trial
  HOSTED .github/checks/router-trial.sh
  PROGRAM copperline-router-trial
    FILES engine/tests/router_trial.c engine/tests/router_trial_board.c
      engine/tests/router_trial_kicad.c
  CASE installed_router_trial
    SCRIPT engine/tests/case_router_trial.cmake
    DEFINES "TRIAL=$<TARGET_FILE:copperline-router-trial>"
    TIMEOUT 60
)
