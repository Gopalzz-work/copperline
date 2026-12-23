#ifndef COPPERLINE_SYSTEM_REPORT_H
#define COPPERLINE_SYSTEM_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include "sim_result.h"
#include "system_sim.h"

/* Copy one bound scenario to the shared report of a simulation, and copy one
 * measured value to its run. */

/* A test of the report has no test of the scenario. */
#define CP_SYSTEM_NO_TEST ((size_t)CP_SYSTEM_MAX_TESTS)

/* file and digest are those of the scenario. current has the digests of the
 * other inputs. */
typedef struct {
    const CpSystemScenario *scenario;
    const CpSystemBinding *binding;
    const CpRequirementSet *requirements;
    const CpSystemDigests *current;
    const char *file;
    const char *digest;
} CpSystemReportInput;

/* Add the inputs, the ports, the assumptions, the limits of the evidence, the
 * tests and the behaviour without a model. test_of has the index of the test
 * of the scenario for each test of the report, or CP_SYSTEM_NO_TEST. */
bool cp_system_report_fill(CpSimReport *report, const CpSystemReportInput *in,
                           size_t test_of[CP_SIM_MAX_TESTS], CpError *error);

/* A measure and its scenario, which has the names of the ports. */
typedef struct {
    const CpSystemScenario *scenario;
    const CpSystemMeasure *measure;
} CpSystemMeasured;

/* Compare the measured value with the limits of its run. The detail of the run
 * states the kind, the port, the window or the events, and the number of
 * samples. */
void cp_system_report_value(CpSimReport *report, size_t run,
                            const CpSystemMeasured *measured,
                            const CpSystemValue *value);

#endif
