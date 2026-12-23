#ifndef COPPERLINE_SYSTEM_SIM_H
#define COPPERLINE_SYSTEM_SIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "circuit.h"
#include "json_tree.h"
#include "requirements.h"
#include "sim_decimal.h"
#include "sim_result.h"
#include "status.h"

/* The pure core of a system simulation with OpenModelica: the scenario, its
 * binding to the circuit and the requirements, the filter of the model source,
 * the variable list of the compiled model, the series of one run and the
 * measured value. It starts no process and it writes no file.
 * Callers own the storage. Keep large structures out of small stacks. */
enum {
    CP_SYSTEM_MAX_BYTES = CP_JSON_TREE_MAX_BYTES, /* One scenario file. */
    CP_SYSTEM_MODEL_MAX_BYTES = 262144,
    CP_SYSTEM_LIST_MAX_BYTES = 8388608, /* <Name>_init.xml */
    CP_SYSTEM_SERIES_MAX_BYTES = 16777216,
    CP_SYSTEM_SERIES_MAX_ROWS = 200000,
    CP_SYSTEM_SERIES_MAX_COLUMNS = 64,
    CP_SYSTEM_MAX_PORTS = 16,
    CP_SYSTEM_MAX_PINS = 8,
    CP_SYSTEM_MAX_ASSUMPTIONS = 16,
    CP_SYSTEM_MAX_GAPS = 16,
    CP_SYSTEM_MAX_TESTS = CP_SIM_MAX_TESTS,
    CP_SYSTEM_MAX_PARAMETERS = 16,
    CP_SYSTEM_MAX_INTERVALS = 100000,
    CP_SYSTEM_NAME_CAP = 64,
    CP_SYSTEM_PORT_CAP = CP_SIM_ID_CAP,
    CP_SYSTEM_FILE_CAP = CP_NAME_CAP,
    CP_SYSTEM_VARIABLE_CAP = 96,
    CP_SYSTEM_TEXT_CAP = CP_SIM_DETAIL_CAP,
    CP_SYSTEM_DIGEST_CAP = CP_SIM_HASH_CAP,
    CP_SYSTEM_TOLERANCE_CAP = 16,
    CP_SYSTEM_UNIT_CAP = 24
};

/* The names of the verification methods of this operation start with this. */
/* The start of the name of each method that this command evaluates. */
extern const char cp_system_method_prefix[];
bool cp_system_is_method(const char *name);

typedef struct {
    char component[CP_CIRCUIT_ID_CAP]; /* The source_component_id. */
    char pin[CP_CIRCUIT_PIN_TEXT_CAP]; /* The physical number. */
} CpSystemPin;

typedef struct {
    char name[CP_SYSTEM_PORT_CAP];
    char variable[CP_SYSTEM_VARIABLE_CAP];
    CpUnit unit; /* The SI unit of the dimension. */
    CpDimension dimension;
    char net[CP_CIRCUIT_NAME_CAP];
    CpSystemPin pins[CP_SYSTEM_MAX_PINS];
    size_t pin_count;
} CpSystemPort;

/* A behaviour that the model omits, and the requirement that needs it. */
typedef struct {
    char behaviour[CP_SYSTEM_TEXT_CAP];
    char requirement[CP_REQ_ID_CAP];
} CpSystemGap;

/* condition is empty for a parameter with a value. source is empty for a
 * parameter that a condition of the requirement sets. */
typedef struct {
    char name[CP_SYSTEM_VARIABLE_CAP];
    char condition[CP_REQ_CONDITION_CAP];
    CpQuantity value;
    char source[CP_SYSTEM_TEXT_CAP];
} CpSystemParameter;

typedef enum {
    CP_SYSTEM_RANGE = 0,
    CP_SYSTEM_MAXIMUM = 1,
    CP_SYSTEM_MINIMUM = 2,
    CP_SYSTEM_FINAL = 3,
    CP_SYSTEM_DELAY = 4,
    CP_SYSTEM_MEASURE_COUNT = 5
} CpSystemMeasureKind;

/* rises_to: the first time that the port is at or above the level, also when
 * this is the first sample. falls_to: the first time that the port is at or
 * below the level after an earlier sample above it. A port that never was above
 * the level, for example a rail that starts at 0 V, did not fall. */
typedef struct {
    size_t port;
    bool falls;
    CpQuantity level;
} CpSystemEvent;

/* port, after and before belong to each kind other than a delay. from and to
 * belong to a delay. Without from, the delay starts at time 0. */
typedef struct {
    CpSystemMeasureKind kind;
    size_t port;
    bool has_after;
    CpQuantity after;
    bool has_before;
    CpQuantity before;
    bool has_from;
    CpSystemEvent from;
    CpSystemEvent to;
} CpSystemMeasure;

typedef struct {
    char requirement[CP_REQ_ID_CAP];
    char method[CP_REQ_METHOD_CAP];
    CpSystemParameter parameters[CP_SYSTEM_MAX_PARAMETERS];
    size_t parameter_count;
    bool has_mode;
    char mode_condition[CP_REQ_CONDITION_CAP];
    CpLoadMode mode;
    CpSystemMeasure measure;
} CpSystemTest;

/* Digest texts are fnv1a64: and 16 lower-case hexadecimal digits. */
typedef struct {
    char circuit[CP_SYSTEM_DIGEST_CAP];
    char requirements[CP_SYSTEM_DIGEST_CAP];
    char model[CP_SYSTEM_DIGEST_CAP];
} CpSystemDigests;

/* tolerance keeps the text of the scenario. See cp_system_is_tolerance. */
typedef struct {
    CpQuantity stop;
    int64_t stop_steps;
    unsigned intervals;
    char tolerance[CP_SYSTEM_TOLERANCE_CAP];
} CpSystemSolver;

typedef struct {
    char name[CP_SYSTEM_NAME_CAP];
    char circuit[CP_SYSTEM_FILE_CAP];
    char requirements[CP_SYSTEM_FILE_CAP];
    char model_file[CP_SYSTEM_FILE_CAP];
    char model_name[CP_SYSTEM_NAME_CAP];
    char model_revision[CP_SYSTEM_NAME_CAP];
    char reviewer[CP_SYSTEM_TEXT_CAP]; /* Stated, not verified. */
    CpSystemDigests reviewed;
    char reference[CP_CIRCUIT_NAME_CAP]; /* Empty when it is not stated. */
    CpSystemPort ports[CP_SYSTEM_MAX_PORTS];
    size_t port_count;
    char assumptions[CP_SYSTEM_MAX_ASSUMPTIONS][CP_SYSTEM_TEXT_CAP];
    size_t assumption_count;
    CpSystemGap gaps[CP_SYSTEM_MAX_GAPS];
    size_t gap_count;
    CpSystemSolver solver;
    CpSystemTest tests[CP_SYSTEM_MAX_TESTS];
    size_t test_count;
} CpSystemScenario;

/* The refusal of one input. The message is the parts up to the first NULL. */
enum { CP_SYSTEM_REFUSAL_PARTS = 8 };
typedef struct {
    CpStatus status;
    const char *category;
    const char *reason;
    const char *recovery;
    const char *parts[CP_SYSTEM_REFUSAL_PARTS];
} CpSystemRefusal;

/* Set the error and return false. */
bool cp_system_refuse(CpError *error, const CpSystemRefusal *refusal);
/* A component path such as a.b[2].c of ASCII letters, digits and _. */
bool cp_system_is_variable(const char *text);
/* The text of a solver tolerance: a decimal without a sign, from 1e-12 to
 * 1e-3. The loader and the build script use this one rule. */
bool cp_system_is_tolerance(const char *text);
/* One Modelica name without a point. */
bool cp_system_is_identifier(const char *text);

/* Load one scenario. tree is work storage. On failure the error names the
 * member, and the scenario is not usable. The relations that need only the
 * scenario are checked here: unique names, the ports of the measures, units
 * and time windows. */
bool cp_system_scenario_load(const char *text, size_t len, CpJsonTree *tree,
                             CpSystemScenario *scenario, CpError *error);

/* The items that one test names. points is the set of the operating points that
 * the test covers, for CpSimTestRequest. A point is not in the set in these
 * cases:
 * - The requirement states another load mode for the point than the test.
 * - The point does not state a condition that the test binds.
 * - The point states a condition that this test leaves open.
 * A test with a load mode must have a point in the set that has this condition
 * with this mode or with an open mode. If not, the reason is no_operating_point.
 * If no point stays, cp_system_bind refuses the scenario, also when another
 * test covers the points: unbound_condition or no_operating_point. So no test
 * goes away without a message.
 * Two tests of one requirement and method have no point together. A point with
 * an open load mode is in the set of the first such test, because its runs then
 * have the reason ambiguous_load_mode. A later test can lose its only point in
 * this way. Then covers is false and points is 0. Do not add such a test to the
 * report: there, 0 means all points. The result is incomplete in each case.
 * cp_sim_add_missing reports what is not covered. */
typedef struct {
    size_t requirement;
    size_t verification;
    bool covers;
    unsigned points;
    bool steady; /* The requirement is for a steady state. */
    CpDimension dimension; /* The dimension of the result. */
    CpDimension parameters[CP_SYSTEM_MAX_PARAMETERS];
} CpSystemBoundTest;

typedef struct {
    CpSystemBoundTest tests[CP_SYSTEM_MAX_TESTS];
    size_t gaps[CP_SYSTEM_MAX_GAPS]; /* Requirement indexes. */
} CpSystemBinding;

/* requirements is a document that cp_requirements_load accepted. current has
 * the digests of the files as they are now. */
typedef struct {
    const CpSystemScenario *scenario;
    const CpCircuitGraph *circuit;
    const CpRequirementsDocument *requirements;
    const CpSystemDigests *current;
} CpSystemBindInput;

bool cp_system_bind(const CpSystemBindInput *input, CpSystemBinding *binding,
                    CpError *error);

/* Check the text of a model against the permitted part of the language. This
 * limits the language. It is not a sandbox of the operating system. */
bool cp_system_source_check(const char *text, size_t len, CpError *error);

typedef enum {
    CP_SYSTEM_ITEM = 0,
    CP_SYSTEM_DONE = 1,
    CP_SYSTEM_INVALID = 2
} CpSystemStep;

/* One variable of <Name>_init.xml. name or unit is empty when the text is too
 * long to match. */
typedef struct {
    char name[CP_SYSTEM_VARIABLE_CAP];
    char unit[CP_SYSTEM_UNIT_CAP];
    bool is_real;
    bool is_parameter;
    bool is_constant;
    bool changeable;
} CpSystemVariable;

typedef struct {
    const char *text;
    size_t len;
    size_t at;
    bool closed; /* The end tag of the document was read. */
} CpSystemVariables;

bool cp_system_variables_open(CpSystemVariables *list, const char *text,
                              size_t len);
CpSystemStep cp_system_variables_next(CpSystemVariables *list,
                                      CpSystemVariable *variable);

typedef struct {
    const CpSystemScenario *scenario;
    const CpSystemBinding *binding;
    const char *text;
    size_t len;
} CpSystemVariablesInput;

/* Check each port and each parameter against the variable list. */
bool cp_system_variables_check(const CpSystemVariablesInput *input,
                               CpError *error);

/* The reader of one CSV series. It keeps one row, and not the series. */
typedef struct {
    const CpSystemPort *ports;
    size_t port_count;
    int64_t stop_steps;
    const char *text;
    size_t len;
} CpSystemSeriesInput;

typedef struct {
    CpSystemSeriesInput input;
    size_t at;
    size_t line;
    size_t rows;
    int64_t last_time;
    int columns[CP_SYSTEM_SERIES_MAX_COLUMNS];
    size_t column_count;
    char detail[CP_SIM_DETAIL_CAP]; /* Why the series is not valid. */
} CpSystemSeries;

/* values has one entry per port, in steps of the dimension of the port. */
typedef struct {
    int64_t time;
    int64_t values[CP_SYSTEM_MAX_PORTS];
} CpSystemRow;

bool cp_system_series_open(CpSystemSeries *series,
                           const CpSystemSeriesInput *input);
/* CP_SYSTEM_DONE means that each row is valid and that the last row is at the
 * stop time. */
CpSystemStep cp_system_series_next(CpSystemSeries *series, CpSystemRow *row);
/* A time in a series is a rounded text. Two times are the same if their
 * difference is not above this margin. time is not negative. */
int64_t cp_system_time_margin(int64_t time);

typedef enum {
    CP_SYSTEM_NO_RESULT = 0, /* reason and detail tell why. */
    CP_SYSTEM_MEASURED = 1, /* low and high are known. */
    CP_SYSTEM_EVENT_MISSING = 2 /* The event `to` did not occur. */
} CpSystemOutcome;

/* An event happened after before and not later than at. */
typedef struct {
    bool seen;
    bool at_start; /* The first sample is at or above the level of a rise. */
    int64_t before;
    int64_t at;
} CpSystemMoment;

/* The measured value of one run, in steps of its dimension.
 * both_ends_occur: low and high are two samples of a range, so one end outside
 * the limits is a failure. If it is false, low and high are the bounds of one
 * value, which can be anywhere between them. */
typedef struct {
    CpSystemOutcome outcome;
    CpDimension dimension;
    int64_t low;
    int64_t high;
    bool both_ends_occur;
    int64_t observed; /* EVENT_MISSING: the time after `from`, at the least. */
    size_t samples; /* The samples in the window. */
    CpSystemMoment from;
    CpSystemMoment to;
    CpSimReason reason;
    char detail[CP_SIM_DETAIL_CAP];
} CpSystemValue;

/* Read the complete series one time and measure. The measure, the ports and
 * the stop time come from one loaded scenario. series is work storage. A range,
 * and each measure of a steady state other than a delay, needs samples of two
 * different times in its window. See cp_system_time_margin. */
void cp_system_measure(const CpSystemMeasure *measure, bool steady,
                       const CpSystemSeriesInput *input,
                       CpSystemSeries *series, CpSystemValue *value);

/* The ends of a measured value in the SI unit. */
typedef struct {
    double low;
    double high;
} CpSystemEnds;

/* Return false for a value that is not measured. */
bool cp_system_ends(const CpSystemValue *value, CpSystemEnds *ends);

#endif
