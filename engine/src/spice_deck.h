#ifndef COPPERLINE_SPICE_DECK_H
#define COPPERLINE_SPICE_DECK_H

#include <stdbool.h>
#include <stddef.h>
#include "snapshot.h"
#include "spice_bench.h"
#include "spice_model.h"
#include "spice_raw.h"

/* The circuit of a bench: the parts of the netlist that KiCad exported, with
 * the models of the bench, as the input of ngspice for one run. */
enum {
    CP_DECK_CAP = 2097152,
    CP_DECK_MAX_NODES = 4096,
    CP_DECK_NODE_CAP = 24
};

/* component is the index in the snapshot. nets has the net of each terminal
 * of the model, in the order of the model. value is the nominal value of a
 * resistor, capacitor or inductor. used is false for a part that is not
 * fitted or that the bench omits. */
typedef struct {
    size_t component;
    bool used;
    CpQuantity value;
    size_t first_net;
    size_t net_count;
} CpDeckPart;

/* problem is not empty if the circuit has a part without a usable model. Then
 * no test can run, and its reason is missing_model or unsupported. */
typedef struct {
    CpDeckPart parts[CP_BENCH_MAX_PARTS];
    size_t nets[CP_DECK_MAX_NODES];
    size_t net_count;
    size_t ground;
    CpSimReason reason;
    char problem[CP_SIM_DETAIL_CAP];
    size_t pin_order[CP_SNAP_MAX_PINS];
    size_t unit_order[CP_SNAP_MAX_UNITS];
    bool touched[CP_SNAP_MAX_NETS];
} CpDeckCircuit;

/* Bind the bench to the netlist, and add the ports, the notes and the
 * assumptions to the report. False is for a bench that does not agree with the
 * design: an unknown pin, another path, another pin function, a pin without a
 * statement, or terminals that are not those of the model. */
bool cp_deck_bind(const CpBench *bench, const CpSnapshot *snapshot,
                  const CpSpiceLibrary *library, CpDeckCircuit *circuit,
                  CpSimReport *report, CpError *error);
/* The tolerance of a part, for the corners of a test. */
bool cp_deck_tolerance(const CpBench *bench, const CpDeckCircuit *circuit,
                       int part, CpSimTolerance *out);
/* Write the input of ngspice. It has no .control block and no file name. */
bool cp_deck_write(const CpBench *bench, const CpDeckCircuit *circuit,
                   const CpSpiceLibrary *library, const CpBenchTest *test,
                   const CpSimRun *run, char *out, size_t cap, size_t *length,
                   CpError *error);
/* The names of the saved variables in the result file, and the measurement. */
typedef struct {
    char plus[CP_DECK_NODE_CAP];
    char minus[CP_DECK_NODE_CAP];
    bool has_minus;
} CpDeckNames;

bool cp_deck_names(const CpBench *bench, const CpDeckCircuit *circuit,
                   const CpBenchTest *test, CpDeckNames *names,
                   CpError *error);

#endif
