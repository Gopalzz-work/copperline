#ifndef COPPERLINE_SIMULATE_H
#define COPPERLINE_SIMULATE_H

#include <stdbool.h>
#include <stddef.h>
#include "check.h"
#include "sim_result.h"
#include "sim_tool.h"
#include "spice_bench.h"
#include "spice_deck.h"
#include "spice_model.h"
#include "spice_raw.h"

/* The simulation of a circuit: the netlist that KiCad exports from a private
 * copy of the project, a reviewed test bench, and ngspice. */
enum {
    CP_SIMULATE_LOG_CAP = 262144,
    /* The ngspice that the tests of Copperline use. */
    CP_SIMULATE_TESTED_NGSPICE = 42
};

typedef struct {
    const char *project;
    const char *bench;
    const char *requirements;
    /* A directory that does not exist, outside the project. */
    const char *output;
} CpSimulateRequest;

typedef struct {
    CpSimReport report;
    CpBench bench;
    CpJsonTree tree;
    CpRequirementsDocument document;
    CpRequirementReport diagnostics;
    CpSpiceLibrary library;
    CpDeckCircuit circuit;
    CpSpiceWave wave;
    CpSimStage stage;
    CpSimEnv environment;
    CpSimTool tool;
    CpStatus status;
    /* Work storage of the caller. Its text also holds a result file. */
    CpCheck *check;
    char bench_root[CP_PATH_CAP];
    char project_root[CP_PATH_CAP];
    char text[CP_JSON_TREE_MAX_BYTES + 1];
    char deck[CP_DECK_CAP];
    char log[CP_SIMULATE_LOG_CAP];
} CpSimulation;

/* Run each test. context and simulation->check are work storage. The status is OK only if each run
 * passes and no operating point of an ngspice method is without a test. The
 * output directory gets the evidence, also if a run fails. After an error, it
 * does not exist. */
CpStatus cp_simulate_circuit(const CpSimulateRequest *request,
                             CpContext *context, CpSimulation *simulation);

/* The steps of cp_simulate_circuit, for a caller that runs more than the
 * corners with the same inputs. After cp_simulate_open, the report has each
 * test and each run, and no run has started. Always call cp_simulate_close,
 * also after a failure: good is false if a step failed. It publishes the
 * evidence, restores the environment and gives the status. */
bool cp_simulate_open(const CpSimulateRequest *request, CpContext *context,
                      CpSimulation *simulation);
/* False only for an error of Copperline. */
bool cp_simulate_corners(CpSimulation *simulation);
CpStatus cp_simulate_close(const CpSimulateRequest *request,
                           CpSimulation *simulation, bool good);

/* The steps with ngspice, in simulate_run.c. */
bool cp_simulate_solver(CpSimulation *simulation);
/* Set the variables of ngspice. KiCad must not get them. */
bool cp_simulate_environment(CpSimulation *simulation);
/* False only for an error of Copperline. Each result of ngspice, also a
 * failure, is the state of the run. */
bool cp_simulate_run(CpSimulation *simulation, size_t run);

#endif
