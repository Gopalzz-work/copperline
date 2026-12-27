#ifndef COPPERLINE_TEST_SYSTEM_SIM_H
#define COPPERLINE_TEST_SYSTEM_SIM_H

#include <stdbool.h>
#include "../src/system_sim.h"

enum { TEST_TEXT_CAP = CP_SYSTEM_MAX_BYTES + 4096 };

/* The parts of the unit test of the system simulation core. */
typedef struct {
    int failures;
    int checks;
} TestState;

void check_cond(TestState *state, bool condition, const char *label);
/* A failure with this status and reason, and with a part of the message. */
void check_refusal(TestState *state, bool accepted, const CpError *error,
                   const CpError *expected);

/* One change of a text, and the refusal that it causes. */
typedef struct {
    const char *find;
    const char *with;
    const char *reason;
    const char *message;
} Edit;

/* The storage of the last scenario and the last refusal. */
extern CpSystemScenario test_scenario;
extern CpError test_error;

/* Copy base with the first occurrence of find replaced. */
bool replace_text(char *out, const char *base, const Edit *edit);
/* Check the last refusal. */
void check_edit(TestState *state, bool accepted, CpStatus status,
                const Edit *edit);
bool load_scenario(const char *text);
void test_system_scenario(TestState *state);
void test_system_series(TestState *state);

#endif
