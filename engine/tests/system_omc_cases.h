#ifndef COPPERLINE_SYSTEM_OMC_CASES_H
#define COPPERLINE_SYSTEM_OMC_CASES_H

#include <stdbool.h>
#include <stddef.h>
#include "../src/system_omc.h"

/* The runs of the fixture fixtures/system-simulation, with the values that a
 * calculation by hand gives. The test with the stub uses recorded values, and
 * the test with OpenModelica uses new values. Both use the same limits. */
enum {
    OMC_CASE_MAX_PARAMETERS = 4,
    OMC_CASE_FILE_CAP = 65536
};

typedef struct {
    const char *name;
    CpOmcOverride parameters[OMC_CASE_MAX_PARAMETERS];
    size_t parameter_count;
    /* Volt. Each sample from 5 ms to 14 ms, and the lowest from 14 ms. */
    double steady5;
    double lowest5;
    double steady33;
    /* Second. From 5 V rail at 4.5 V to 3.3 V rail at 3 V. */
    double delay;
} OmcCase;

extern const OmcCase omc_cases[];
extern const size_t omc_case_count;
extern const CpOmcBuild omc_case_build;

/* Compare the text of a series with the values by hand. Return the name of
 * the first check that fails, or NULL. */
const char *omc_case_compare(const OmcCase *item, const char *series);
/* Compare each number of two series. */
bool omc_case_same_series(const char *left, const char *right);
bool omc_case_read(const char *path, char *out, size_t cap, size_t *length);
bool omc_case_write(const char *path, const char *text, size_t length);

#endif
