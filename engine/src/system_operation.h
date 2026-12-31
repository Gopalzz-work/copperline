#ifndef COPPERLINE_SYSTEM_OPERATION_H
#define COPPERLINE_SYSTEM_OPERATION_H

#include <stdbool.h>
#include <stddef.h>
#include "circuit_inspect.h"
#include "sim_result.h"
#include "sim_tool.h"
#include "system_omc.h"
#include "system_sim.h"
#include "toolchain.h"

/* copperline simulate system: compile a reviewed model one time, run it for
 * each corner of each operating point and compare the measured values with the
 * requirements. The evidence is a new directory with report.json and one CSV
 * file for each run. It is complete, or it does not exist. */
enum {
    /* The series of all runs. */
    CP_SYSTEM_MAX_EVIDENCE_BYTES = 268435456
};

/* The names of the operation and of the solver in the report. */
extern const char cp_system_operation[];
extern const char cp_system_solver[];

typedef struct {
    const char *scenario;
    const char *output;
} CpSystemRequest;

/* The state of one operation. It is too large for a stack. text holds one
 * file at a time: an input, the list of variables, a series or the report. */
typedef struct {
    CpSystemScenario scenario;
    CpSystemBinding binding;
    CpRequirementsDocument requirements;
    CpJsonTree tree;
    CpCircuitInspect circuit;
    CpSystemDigests current;
    char root[CP_PATH_CAP];
    char file[CP_NAME_CAP];
    char digest[CP_SYSTEM_DIGEST_CAP];
    char model[CP_SYSTEM_MODEL_MAX_BYTES + 1];
    size_t model_length;
    size_t test_of[CP_SIM_MAX_TESTS];
    CpOmc omc;
    CpOmcResult step;
    CpSimStage output;
    /* The installations of KiCad whose libraries get no file. */
    CpToolchain tools;
    CpSystemSeries series;
    CpSystemValue value;
    unsigned long long stored;
    char text[CP_SYSTEM_SERIES_MAX_BYTES + 1];
} CpSystemWork;

/* Run the operation and fill the report. The result is the exit status. OK
 * means that each requirement in scope passed in each corner and that the
 * evidence directory has its final name. cp_sim_report_write gives the bytes of
 * report.json for the same report. */
CpStatus cp_system_simulate(const CpSystemRequest *request, CpSystemWork *work,
                            CpSimReport *report);

/* Read and check the inputs of the scenario. No program starts, and no file is
 * written. */
bool cp_system_inputs(const char *scenario, CpSystemWork *work,
                      CpError *error);

#endif
