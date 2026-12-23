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
    /* The most elements of a circuit, with those in its models. */
    CP_DECK_MAX_ELEMENTS = 100000,
    CP_DECK_NODE_CAP = 24,
    CP_DECK_SEVERAL = 0x7FFFFFFF
};

/* component is the index in the snapshot. nets has the net of each terminal
 * of the model, in the order of the model. value is the nominal value of a
 * resistor, capacitor or inductor, if has_value is true. used is false for a
 * part that is not fitted or that the bench omits. */
typedef struct {
    size_t component;
    bool used;
    bool has_value;
    CpQuantity value;
    size_t first_net;
    size_t net_count;
} CpDeckPart;

/* The nets of the two ends of each stimulus and of the measurement of a test.
 * The ends of a measured current are those of its source. */
typedef struct {
    size_t plus[CP_BENCH_MAX_ELEMENTS];
    size_t minus[CP_BENCH_MAX_ELEMENTS];
    size_t measure_plus;
    size_t measure_minus;
} CpDeckEnds;

/* problem is not empty if the circuit has a part without a usable model. Then
 * no test can run, and its reason is missing_model or unsupported.
 * simulated has the nets of the terminals of the simulated parts. touched has
 * the nets of all their pins without the ground: a pin without a terminal of
 * the model has no effect in the simulation, but it has one in the design.
 * owner is the part of a net: 0, the index of a component plus one, or
 * CP_DECK_SEVERAL. */
typedef struct {
    CpDeckPart parts[CP_BENCH_MAX_PARTS];
    size_t nets[CP_DECK_MAX_NODES];
    size_t net_count;
    size_t ground;
    CpDeckEnds ends[CP_BENCH_MAX_TESTS];
    CpSimReason reason;
    char problem[CP_SIM_DETAIL_CAP];
    size_t pin_order[CP_SNAP_MAX_PINS];
    size_t unit_order[CP_SNAP_MAX_UNITS];
    bool simulated[CP_SNAP_MAX_NETS];
    bool touched[CP_SNAP_MAX_NETS];
    size_t owner[CP_SNAP_MAX_NETS];
} CpDeckCircuit;

/* Bind the bench to the netlist, and add the ports, the notes and the
 * assumptions to the report. False is for a bench that does not agree with the
 * design: an unknown pin, another path, another pin function, a pin without a
 * statement, terminals that are not those of the model, or a ground, a stimulus
 * or a measurement on a net that is not in the simulated circuit. */
bool cp_deck_bind(const CpBench *bench, const CpSnapshot *snapshot,
                  const CpSpiceLibrary *library, CpDeckCircuit *circuit,
                  CpSimReport *report, CpError *error);
/* Add the notes that follow from the pins: pins that the netlist cannot tell
 * apart, pins whose function is not the name of their terminal, pins without a
 * terminal, and parts that are not fitted. cp_deck_bind calls it. False if the
 * report has no room. */
bool cp_deck_note_pins(const CpBench *bench, const CpSnapshot *snapshot,
                       CpDeckCircuit *circuit, CpSimReport *report);
/* Add the note that follows from the model files: initial conditions that the
 * analyses do not use. cp_deck_bind calls it. False if the report has no room. */
bool cp_deck_note_models(const CpBench *bench, const CpSpiceLibrary *library,
                         CpSimReport *report);
/* Add the notes that follow from the operating points of the tests: a load
 * mode, and parts without a tolerance. False if the report has no room. */
bool cp_deck_note_requirements(const CpBench *bench,
                               const CpDeckCircuit *circuit,
                               const CpRequirementSet *set,
                               CpSimReport *report);
/* What a test measures, in words: the function, the nets of the voltage or the
 * source of the current, and the net of the ground. test is an index of
 * bench->tests, and cp_deck_bind was successful. */
bool cp_deck_measured(const CpBench *bench, const CpSnapshot *snapshot,
                      const CpDeckCircuit *circuit, size_t test,
                      char out[CP_SIM_DETAIL_CAP]);
/* The function of a pin in the form that a bench states it: without the number
 * that KiCad adds, and empty for ~. The result is out or found. */
const char *cp_deck_function(const char *found, const char *number, // NOLINT(bugprone-easily-swappable-parameters)
                             char out[CP_ERROR_CAP]);
/* True for the same name of a terminal. The case has no effect. */
bool cp_deck_same_name(const char *left, const char *right);
/* The tolerance of a part, for the corners of a test. False for a part without
 * a value: call this only if the circuit has no problem. It is also false for
 * a resistor of 0 ohm, which has the same value in each corner, and for a value
 * of more than about 9.2 Mohm, 9.2 F or 9.2 MH, which the comparison
 * of quantities cannot hold. */
bool cp_deck_tolerance(const CpBench *bench, const CpDeckCircuit *circuit,
                       int part, CpSimTolerance *out);
/* Write the input of ngspice. It has no .control block and no file name. test
 * is an item of bench->tests. */
bool cp_deck_write(const CpBench *bench, const CpDeckCircuit *circuit,
                   const CpSpiceLibrary *library, const CpBenchTest *test,
                   const CpSimRun *run, char *out, size_t cap, size_t *length,
                   CpError *error);
/* The names of the saved variables in the result file. A voltage is plus minus
 * minus. The current of a source is positive if the source delivers it at its
 * plus end: the deck writes each voltage source with its ends exchanged and
 * its value negated, so the sign in the result file is already correct. */
typedef struct {
    char plus[CP_DECK_NODE_CAP];
    char minus[CP_DECK_NODE_CAP];
    bool has_minus;
} CpDeckNames;

bool cp_deck_names(const CpBench *bench, const CpDeckCircuit *circuit,
                   const CpBenchTest *test, CpDeckNames *names,
                   CpError *error);

#endif
