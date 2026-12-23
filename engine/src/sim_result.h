#ifndef COPPERLINE_SIM_RESULT_H
#define COPPERLINE_SIM_RESULT_H

#include <stdbool.h>
#include <stddef.h>
#include "requirements.h"
#include "sink.h"
#include "status.h"

/* The result of a simulation, for each simulator. A test evaluates one
 * requirement with one of its verification methods. The requirement gives the
 * limits, the units and the ranges of the conditions. A test has one run for
 * each corner of each operating case. A run passes only with a measured value
 * inside the limits: a simulator that ends without an error proves nothing. */
enum {
    CP_SIM_MAX_TESTS = 32,
    CP_SIM_MAX_RUNS = 256,
    CP_SIM_MAX_RANGED = 6,
    CP_SIM_MAX_TOLERANCES = 6,
    CP_SIM_MAX_SETTINGS = CP_REQ_MAX_CONDITIONS + CP_SIM_MAX_TOLERANCES,
    CP_SIM_MAX_INPUTS = 40,
    CP_SIM_MAX_FILES = 4,
    CP_SIM_MAX_NOTES = 32,
    CP_SIM_MAX_ASSUMPTIONS = 32,
    CP_SIM_MAX_PORTS = 1024,
    CP_SIM_MESSAGES_CAP = 4096,
    CP_SIM_ID_CAP = 48,
    CP_SIM_HASH_CAP = 32,
    CP_SIM_DETAIL_CAP = 256,
    CP_SIM_ALL_POINTS = 0
};

typedef enum {
    CP_SIM_REASON_NONE = 0,
    CP_SIM_REASON_BELOW_MIN = 1,
    CP_SIM_REASON_ABOVE_MAX = 2,
    /* The event of a time measurement did not occur. This is a failure only if
     * the simulated time was long enough to prove a violation. */
    CP_SIM_REASON_EVENT_MISSING = 3,
    CP_SIM_REASON_NOT_RUN = 4,
    CP_SIM_REASON_MISSING_MODEL = 5,
    CP_SIM_REASON_COMPILE_ERROR = 6,
    CP_SIM_REASON_NOT_CONVERGED = 7,
    CP_SIM_REASON_INVALID_VALUE = 8,
    CP_SIM_REASON_UNSUPPORTED = 9,
    CP_SIM_REASON_TIMEOUT = 10,
    CP_SIM_REASON_OUTPUT_LIMIT = 11,
    CP_SIM_REASON_TOOL_FAILURE = 12,
    CP_SIM_REASON_MISSING_COVERAGE = 13,
    CP_SIM_REASON_AMBIGUOUS_LOAD_MODE = 14,
    /* A limit is inside the uncertainty of the measured value. */
    CP_SIM_REASON_INSUFFICIENT_RESOLUTION = 15,
    CP_SIM_REASON_COUNT = 16
} CpSimReason;

typedef enum {
    CP_SIM_SETTING_CONDITION = 0,
    CP_SIM_SETTING_TOLERANCE = 1,
    CP_SIM_SETTING_LOAD_MODE = 2
} CpSimSettingKind;

/* One value of a corner: a condition of the requirement, the value of a
 * component inside its tolerance, or a stated load mode without a value. */
typedef struct {
    CpSimSettingKind kind;
    char name[CP_SIM_ID_CAP];
    CpQuantity value;
    CpLoadMode load_mode;
} CpSimSetting;

/* A component value with a tolerance. The operating point nominal uses only
 * the nominal value. Each other point uses min and max. */
typedef struct {
    char name[CP_SIM_ID_CAP];
    CpQuantity nominal;
    CpQuantity min;
    CpQuantity max;
} CpSimTolerance;

/* A file of the evidence directory. */
typedef struct {
    char role[24];
    char name[CP_NAME_CAP];
    char hash[CP_SIM_HASH_CAP];
} CpSimFile;

/* An input: the design, the test bench or scenario, the requirements, or a
 * model. revision is the revision that the input states, or empty. */
typedef struct {
    char role[24];
    char name[CP_NAME_CAP];
    char hash[CP_SIM_HASH_CAP];
    char revision[CP_NAME_CAP];
} CpSimInput;

/* measured is the low end and measured_high the high end of the value. They
 * are equal if the simulator gives one value. margin is the distance of the
 * worst end to the nearest limit, and negative outside it. */
typedef struct {
    size_t test;
    CpOperatingPoint point;
    CpSimSetting settings[CP_SIM_MAX_SETTINGS];
    size_t setting_count;
    CpEvidenceState state;
    CpSimReason reason;
    char detail[CP_SIM_DETAIL_CAP];
    bool has_measured;
    CpQuantity measured;
    CpQuantity measured_high;
    bool has_margin;
    CpQuantity margin;
    CpSimFile files[CP_SIM_MAX_FILES];
    size_t file_count;
} CpSimRun;

/* id is empty for a method without a test. measured_as says in words what the
 * test measured. The caller can write it after cp_sim_add_test, or leave it
 * empty: the report then has null. */
typedef struct {
    char id[CP_SIM_ID_CAP];
    char requirement[CP_REQ_ID_CAP];
    char method[CP_REQ_METHOD_CAP];
    char subject[CP_REQ_SUBJECT_CAP];
    CpMeasurement measurement;
    char measured_as[CP_SIM_DETAIL_CAP];
    CpLimit limits;
    CpEvidenceState state;
    size_t first_run;
    size_t run_count;
} CpSimTest;

/* A limit of the evidence that the reader must know. */
typedef struct {
    char code[40];
    char text[CP_SIM_DETAIL_CAP];
} CpSimNote;

/* The binding of a model to the design: a terminal or a variable of a model,
 * and the net and the physical pins that it represents. */
typedef struct {
    char name[CP_SIM_ID_CAP];
    char model[CP_NAME_CAP];
    char variable[CP_NAME_CAP];
    char unit[24];
    char net[CP_SIM_DETAIL_CAP];
    char pins[CP_SIM_DETAIL_CAP];
} CpSimPort;

typedef struct {
    char operation[32];
    char solver[24];
    char solver_version[CP_NAME_CAP];
    char solver_path[CP_PATH_CAP];
    char output[CP_PATH_CAP];
    CpSimInput inputs[CP_SIM_MAX_INPUTS];
    size_t input_count;
    CpSimTest tests[CP_SIM_MAX_TESTS];
    size_t test_count;
    CpSimRun runs[CP_SIM_MAX_RUNS];
    size_t run_count;
    CpSimNote notes[CP_SIM_MAX_NOTES];
    size_t note_count;
    CpSimPort ports[CP_SIM_MAX_PORTS];
    size_t port_count;
    char assumptions[CP_SIM_MAX_ASSUMPTIONS][CP_SIM_DETAIL_CAP];
    size_t assumption_count;
    /* What the simulator or its compiler said, without private paths. */
    char messages[CP_SIM_MESSAGES_CAP];
    bool complete;
    bool passed;
    char summary[CP_SUMMARY_CAP];
    CpError error;
} CpSimReport;

/* points is a set of bits 1 << CpOperatingPoint, or CP_SIM_ALL_POINTS. */
typedef struct {
    const char *id;
    const CpRequirement *requirement;
    const char *method;
    unsigned points;
    const CpSimTolerance *tolerances;
    size_t tolerance_count;
} CpSimTestRequest;

void cp_sim_report_reset(CpSimReport *report, const char *operation,
                         const char *solver);
bool cp_sim_add_input(CpSimReport *report, const CpSimInput *input);
/* A note with a code that the report has already is not added again. */
bool cp_sim_add_note(CpSimReport *report, const char *code, const char *text);
bool cp_sim_add_port(CpSimReport *report, const CpSimPort *port);
bool cp_sim_add_assumption(CpSimReport *report, const char *text);
/* Add a test and each of its runs, with the state not_checked. The requirement
 * must state the method, with the kind simulation. */
bool cp_sim_add_test(CpSimReport *report, const CpSimTestRequest *request,
                     CpError *error);
/* Add an entry for each requirement with a simulation method with this prefix,
 * for example "ngspice:", and an operating point that no test evaluates. */
bool cp_sim_add_missing(CpSimReport *report, const CpRequirementSet *set,
                        const char *prefix, CpError *error);
bool cp_sim_add_file(CpSimRun *run, const CpSimFile *file);
/* The value of a condition or a tolerance in this run, or NULL. */
const CpQuantity *cp_sim_setting(const CpSimRun *run, CpSimSettingKind kind,
                                 const char *name);

/* The value in SI units: V, A, W, ohm, F, H, Hz, s, and degC. */
bool cp_sim_to_si(const CpQuantity *quantity, double *value);
/* Round to a millionth of the unit. Return false for a value that is not
 * finite or too large. */
bool cp_sim_from_si(double value, CpUnit unit, CpQuantity *out);

/* Compare a measured value in SI units with the limits of the test. */
void cp_sim_judge(CpSimReport *report, size_t run, double value);
/* The same for a value that is known only as a range. The run passes if both
 * ends are inside the limits, and fails if both ends violate the same limit.
 * If not, the reason is insufficient_resolution. */
void cp_sim_judge_range(CpSimReport *report, size_t run, double low,
                        double high);
/* observed is the simulated time in seconds in which the event was expected. */
void cp_sim_event_missing(CpSimReport *report, size_t run, double observed);
/* State why a run has no result. detail can be empty. */
void cp_sim_stop(CpSimReport *report, size_t run, CpSimReason reason,
                 const char *detail);
/* Set the states, the summary and the exit status. The status is OK only for a
 * complete report in which each run passes. */
CpStatus cp_sim_conclude(CpSimReport *report);

const char *cp_sim_reason_name(CpSimReason reason);
bool cp_sim_report_write(const CpSimReport *report, CpSink *sink);

#endif
