#ifndef COPPERLINE_SPICE_BENCH_H
#define COPPERLINE_SPICE_BENCH_H

#include <stdbool.h>
#include <stddef.h>
#include "json_tree.h"
#include "sim_result.h"

/* A circuit test bench: what the parts of a design are for ngspice, and the
 * stimuli, the loads, the analysis and the measurement of each test. The bench
 * never states a limit or the range of a condition. The requirement does. */
enum {
    CP_BENCH_MAX_MODELS = 32,
    CP_BENCH_MAX_PARTS = 256,
    CP_BENCH_MAX_TERMINALS = 2048,
    CP_BENCH_MAX_TESTS = CP_SIM_MAX_TESTS,
    CP_BENCH_MAX_ELEMENTS = 16,
    CP_BENCH_REFERENCE_CAP = 48,
    CP_BENCH_PIN_CAP = 32,
    CP_BENCH_MODEL_NAME_CAP = 64,
    CP_BENCH_MAX_POINTS = 100000,
    CP_BENCH_MAX_TOLERANCE = 500000,
    CP_BENCH_NONE = -1
};

/* The two ends of a connection. A pin is a reference and a physical pin
 * number, for example U1.3. Each reference is a part of the bench. */
typedef struct {
    bool ground;
    int part;
    char pin[CP_BENCH_PIN_CAP];
} CpBenchPoint;

/* A fixed value, or the name of a condition of the requirement. */
typedef struct {
    bool present;
    char condition[CP_REQ_CONDITION_CAP];
    CpQuantity value;
} CpBenchValue;

typedef struct {
    char id[CP_SIM_ID_CAP];
    char file[CP_NAME_CAP];
    char hash[CP_SIM_HASH_CAP];
    char revision[CP_NAME_CAP];
} CpBenchModel;

typedef enum {
    CP_BENCH_RESISTOR = 0,
    CP_BENCH_CAPACITOR = 1,
    CP_BENCH_INDUCTOR = 2,
    CP_BENCH_DIODE = 3,
    CP_BENCH_BJT = 4,
    CP_BENCH_SUBCIRCUIT = 5,
    /* The part is not simulated, for the stated reason. */
    CP_BENCH_OMITTED = 6
} CpBenchKind;

/* function is the name that KiCad gives for the pin, or empty if KiCad gives
 * none. terminal is empty for a pin that the model does not have. */
typedef struct {
    char pin[CP_BENCH_PIN_CAP];
    char function[CP_SIM_ID_CAP];
    char terminal[CP_BENCH_MODEL_NAME_CAP];
} CpBenchTerminal;

/* path is the path of one placed symbol of the part: the UUID of the root
 * sheet, of each sheet symbol and of the symbol. It is the identity. A part
 * whose reference has another path is refused. tolerance is in millionths, and
 * has_tolerance is true if the bench states it, also as 0. */
typedef struct {
    char reference[CP_BENCH_REFERENCE_CAP];
    char path[CP_INSTANCE_CAP];
    CpBenchKind kind;
    int model;
    char model_name[CP_BENCH_MODEL_NAME_CAP];
    unsigned tolerance;
    bool has_tolerance;
    size_t first_terminal;
    size_t terminal_count;
    char reason[CP_SIM_DETAIL_CAP];
} CpBenchPart;

typedef enum {
    CP_BENCH_VOLTAGE_SOURCE = 0,
    /* A current that leaves the net of plus and enters the net of minus. */
    CP_BENCH_CURRENT_LOAD = 1,
    CP_BENCH_LOAD_RESISTOR = 2,
    CP_BENCH_LOAD_CAPACITOR = 3
} CpBenchElementKind;

/* A source has value for all time, or with a step it changes from from to
 * value at delay, in the time rise, and back after width if width is present.
 * delay, rise and width are fixed values.
 * ac is the amplitude of a source in an AC analysis. */
typedef struct {
    char name[CP_SIM_ID_CAP];
    CpBenchElementKind kind;
    CpBenchPoint plus;
    CpBenchPoint minus;
    CpBenchValue value;
    bool step;
    CpBenchValue from;
    CpBenchValue delay;
    CpBenchValue rise;
    CpBenchValue width;
    CpBenchValue ac;
} CpBenchElement;

typedef enum {
    CP_BENCH_OPERATING_POINT = 0,
    CP_BENCH_TRANSIENT = 1,
    CP_BENCH_AC = 2
} CpBenchAnalysis;

typedef enum {
    /* Operating point. */
    CP_BENCH_VALUE = 0,
    /* Transient, in the window from start to stop. */
    CP_BENCH_FINAL = 1,
    CP_BENCH_MIN = 2,
    CP_BENCH_MAX = 3,
    CP_BENCH_AVERAGE = 4,
    CP_BENCH_PEAK_TO_PEAK = 5,
    /* The time from start to the first crossing of level. */
    CP_BENCH_TIME_TO = 6,
    /* The time from the first crossing of level to the next one of to_level. */
    CP_BENCH_TIME_BETWEEN = 7,
    /* AC: the amplitude at a frequency, or the first frequency at which the
     * amplitude crosses level. */
    CP_BENCH_AMPLITUDE_AT = 8,
    CP_BENCH_CROSSING_FREQUENCY = 9
} CpBenchFunction;

/* A voltage between plus and minus, or the current that the voltage source
 * with the index source delivers at its plus end. */
typedef struct {
    CpBenchFunction function;
    bool current;
    int source;
    CpBenchPoint plus;
    CpBenchPoint minus;
    bool rising;
    CpBenchValue level;
    CpBenchValue to_level;
    CpBenchValue at;
    CpBenchValue start;
    CpBenchValue stop;
} CpBenchMeasure;

/* step and stop are for a transient, and start, stop and per_decade for AC. */
typedef struct {
    char id[CP_SIM_ID_CAP];
    char requirement[CP_REQ_ID_CAP];
    char method[CP_REQ_METHOD_CAP];
    unsigned points;
    CpBenchAnalysis analysis;
    CpBenchValue start;
    CpBenchValue stop;
    CpBenchValue step;
    unsigned per_decade;
    CpBenchValue temperature;
    CpBenchElement elements[CP_BENCH_MAX_ELEMENTS];
    size_t element_count;
    int tolerances[CP_SIM_MAX_TOLERANCES];
    size_t tolerance_count;
    CpBenchMeasure measure;
} CpBenchTest;

typedef struct {
    char revision[CP_NAME_CAP];
    CpBenchPoint ground;
    CpBenchModel models[CP_BENCH_MAX_MODELS];
    size_t model_count;
    CpBenchPart parts[CP_BENCH_MAX_PARTS];
    size_t part_count;
    CpBenchTerminal terminals[CP_BENCH_MAX_TERMINALS];
    size_t terminal_count;
    char assumptions[CP_SIM_MAX_ASSUMPTIONS][CP_SIM_DETAIL_CAP];
    size_t assumption_count;
    CpBenchTest tests[CP_BENCH_MAX_TESTS];
    size_t test_count;
} CpBench;

/* Read a bench with the schema copperline.circuit-bench.v1. Refuse each
 * unknown member. The error has the reason and names the member. */
bool cp_bench_read(const char *text, size_t length, CpJsonTree *tree,
                   CpBench *bench, CpError *error);
/* Check the bench against the requirements: each test names a requirement,
 * a stimulus or the temperature applies each condition with a quantity in the
 * measured time, each step ends before the measured time ends and changes its
 * source, an AC analysis has an amplitude in each run, vary is only in a test
 * with an operating point other than nominal, each dimension agrees, and the
 * measurement has the dimension of the requirement.
 * The bench must have a test for no other method than "ngspice:<name>". */
bool cp_bench_check(const CpBench *bench, const CpRequirementSet *set,
                    CpError *error);
/* True if the test covers this operating point of its requirement. */
bool cp_bench_covers(const CpBenchTest *test, const CpOperatingCase *point);
/* True if each step of the test begins at or before this time in seconds. An
 * event before a step is not an effect of the step. */
bool cp_bench_steps_begin(const CpBenchTest *test, double time);
/* The name of a function in a bench, or an empty text. */
const char *cp_bench_function_name(CpBenchFunction function);
/* The requirement of a test, or NULL. */
const CpRequirement *cp_bench_requirement(const CpRequirementSet *set,
                                          const char *id);
/* The value for a run in SI units. False if the value is not present or the
 * run does not have the condition. */
bool cp_bench_value(const CpBenchValue *value, const CpSimRun *run,
                    double *out);

#endif
