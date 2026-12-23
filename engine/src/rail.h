#ifndef COPPERLINE_RAIL_H
#define COPPERLINE_RAIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "circuit.h"
#include "json_tree.h"
#include "part_record.h"
#include "rail_model.h"
#include "requirements.h"
#include "schem_plan.h"
#include "sink.h"
#include "status.h"

/* The rail check joins the circuit, the requirements, the part records and
 * the rail model. It examines each rail and interface for each operating
 * case. It uses integers only. Keep docs/rail-check.md in step. */
enum {
    CP_RAIL_MAX_RESULTS = 1536,
    CP_RAIL_MODEL_INPUTS = 2, /* The set of cases and the set of sequences. */
    CP_RAIL_MAX_INPUTS = CP_RAIL_MAX_DECLARATIONS + CP_RAIL_MAX_STATEMENTS
        + CP_CIRCUIT_MAX_NETS + CP_REQ_MAX_REQUIREMENTS
        + CP_CIRCUIT_MAX_COMPONENTS + CP_RAIL_MODEL_INPUTS,
    CP_RAIL_INPUT_WORDS = (CP_RAIL_MAX_INPUTS + 31) / 32,
    CP_RAIL_ID_CAP = 224,
    CP_RAIL_MAX_BLOCKERS = 8,
    CP_RAIL_MAX_FILES = CP_PLAN_MAX_PARTS + 4,
    CP_RAIL_NONE = -1
};

/* Why a result is not PASS. docs/rail-check.md explains each word. */
typedef enum {
    CP_RAIL_CODE_NONE = 0,
    /* Failures */
    CP_RAIL_CODE_OVER_CAPACITY,
    CP_RAIL_CODE_SUPPLY_LOW,
    CP_RAIL_CODE_SUPPLY_HIGH,
    CP_RAIL_CODE_DROPOUT,
    CP_RAIL_CODE_OUTSIDE_REQUIREMENT,
    CP_RAIL_CODE_CAPACITY_BELOW_REQUIREMENT,
    CP_RAIL_CODE_OUTPUT_CONTENTION,
    CP_RAIL_CODE_MISSING_PULL_UP,
    CP_RAIL_CODE_OUTPUT_ON_RAIL,
    CP_RAIL_CODE_HIGH_BELOW_THRESHOLD,
    CP_RAIL_CODE_LOW_ABOVE_THRESHOLD,
    CP_RAIL_CODE_INPUT_ABOVE_LIMIT,
    CP_RAIL_CODE_PULL_UP_DOMAIN,
    CP_RAIL_CODE_BACK_POWER,
    CP_RAIL_CODE_SEQUENCE_ORDER,
    CP_RAIL_CODE_SEQUENCE_LATE,
    CP_RAIL_CODE_WRONG_NET,
    CP_RAIL_CODE_WRONG_CONTACT_ROLE,
    CP_RAIL_CODE_SOURCE_AGAINST_SOURCE,
    CP_RAIL_CODE_MATE_ROLE,
    CP_RAIL_CODE_DUPLICATE_MATE_PIN,
    /* Blockers */
    CP_RAIL_CODE_UNREVIEWED,
    CP_RAIL_CODE_STALE_REVIEW,
    CP_RAIL_CODE_MISSING_EVIDENCE,
    CP_RAIL_CODE_MISSING_NUMBER,
    CP_RAIL_CODE_MISSING_BOUND,
    CP_RAIL_CODE_MISSING_RATING,
    CP_RAIL_CODE_ABSOLUTE_ONLY,
    CP_RAIL_CODE_CONFLICTING_SOURCES,
    CP_RAIL_CODE_INCOMPLETE_RECORD,
    CP_RAIL_CODE_PART_NUMBER,
    CP_RAIL_CODE_PIN_ROLE,
    CP_RAIL_CODE_OPEN_PIN,
    CP_RAIL_CODE_SPLIT_LOAD,
    CP_RAIL_CODE_NOT_ON_RAIL,
    CP_RAIL_CODE_UNDECLARED_LOAD,
    CP_RAIL_CODE_NO_LOAD,
    CP_RAIL_CODE_NO_SOURCE,
    CP_RAIL_CODE_MULTIPLE_SOURCES,
    CP_RAIL_CODE_SOURCE_CYCLE,
    CP_RAIL_CODE_UNDECLARED_RETURN,
    CP_RAIL_CODE_NO_RETURN_CURRENT,
    CP_RAIL_CODE_POLARITY,
    CP_RAIL_CODE_OVERFLOW,
    CP_RAIL_CODE_PEAK_BELOW_CONTINUOUS,
    CP_RAIL_CODE_CASE_NOT_STATED,
    CP_RAIL_CODE_NO_RAIL_FOR_REQUIREMENT,
    CP_RAIL_CODE_MEASUREMENT,
    CP_RAIL_CODE_AMBIGUOUS_LOAD,
    CP_RAIL_CODE_LOAD_ABOVE_REQUIREMENT,
    CP_RAIL_CODE_NO_DRIVER,
    CP_RAIL_CODE_NO_RECEIVER,
    CP_RAIL_CODE_EXCLUSIVE_DRIVE,
    CP_RAIL_CODE_MISSING_SUPPLY_PIN,
    CP_RAIL_CODE_NO_COMMON_START,
    CP_RAIL_CODE_SEQUENCE_NOT_STATED,
    CP_RAIL_CODE_UNDECLARED_RAIL,
    CP_RAIL_CODE_UNDECLARED_PORT,
    CP_RAIL_CODE_UNDECLARED_INTERFACE,
    CP_RAIL_CODE_UNDECLARED_CONNECTOR,
    CP_RAIL_CODE_UNDECLARED_CONTACT,
    CP_RAIL_CODE_UNUSED_NUMBER,
    CP_RAIL_CODE_UNUSED_DECLARATION,
    CP_RAIL_CODE_OUT_OF_SCOPE,
    CP_RAIL_CODE_SAME_DOMAIN,
    CP_RAIL_CODE_COUNT
} CpRailCode;

/* Bits of the statements that a result depends on but does not verify. */
typedef enum {
    CP_RAIL_ASSUME_PEAKS_COINCIDE = 1,
    CP_RAIL_ASSUME_ONE_PEAK = 2,
    CP_RAIL_ASSUME_STARTUP_COINCIDES = 4,
    CP_RAIL_ASSUME_STEADY_VOLTAGE = 8,
    CP_RAIL_ASSUME_RETURN_PATH = 16,
    CP_RAIL_ASSUME_ZERO_DROP = 32,
    CP_RAIL_ASSUME_CONDITIONS = 64,
    CP_RAIL_ASSUME_EXCLUSIVE = 128,
    CP_RAIL_ASSUME_NO_DROPOUT = 256,
    CP_RAIL_ASSUME_DRIVEN_TO_SUPPLY = 512,
    CP_RAIL_ASSUME_FLOATS = 1024,
    CP_RAIL_ASSUME_MATE = 2048,
    CP_RAIL_ASSUME_INRUSH = 4096,
    CP_RAIL_ASSUME_PIN_ROLE = 8192,
    CP_RAIL_ASSUME_NO_LOAD_ON_SIGNAL = 16384,
    CP_RAIL_ASSUME_COUNT = 15
} CpRailAssumption;

typedef enum {
    CP_RAIL_INPUT_DECLARATION = 0,
    CP_RAIL_INPUT_STATEMENT = 1,
    CP_RAIL_INPUT_NET = 2,
    CP_RAIL_INPUT_REQUIREMENT = 3,
    CP_RAIL_INPUT_COMPONENT = 4,
    CP_RAIL_INPUT_MODEL = 5,
    CP_RAIL_INPUT_KINDS = 6
} CpRailInputKind;

/* A set of the model. A result about something that the set does not have
 * depends on the set, because no other input changes with the set. */
typedef enum {
    CP_RAIL_MODEL_CASES = 0,
    CP_RAIL_MODEL_SEQUENCES = 1
} CpRailModelInput;

/* One fact that a result can depend on. The digest covers its content and its
 * review status. */
typedef struct {
    char id[CP_RAIL_ID_CAP];
    uint64_t digest;
} CpRailInput;

typedef struct {
    CpRailCode code;
    char subject[CP_RAIL_ID_CAP];
} CpRailBlocker;

/* What one value or result depends on, and what stops it. */
typedef struct {
    uint32_t used[CP_RAIL_INPUT_WORDS];
    unsigned assumptions;
    CpRailBlocker blockers[CP_RAIL_MAX_BLOCKERS];
    size_t blocker_count; /* All blockers, also those that are not stored. */
} CpRailTrace;

/* Empty texts are not known or do not apply. */
typedef struct {
    char component[CP_CIRCUIT_ID_CAP];
    char pin[CP_CIRCUIT_PIN_TEXT_CAP];
    char net[CP_RAIL_NAME_CAP];
} CpRailPlace;

/* A calculated value of a rail. place is the largest load of a demand. */
typedef struct {
    bool done;
    int64_t low;
    int64_t high;
    CpRailPlace place;
    CpRailTrace trace;
} CpRailFigure;

typedef struct {
    CpRailFigure voltage;
    CpRailFigure demand[CP_RAIL_MODE_COUNT];
} CpRailFigures;

typedef struct {
    char id[CP_RAIL_ID_CAP];
    CpEvidenceState state;
    CpRailCode reason;
    int point; /* An operating point, or CP_RAIL_NONE. */
    CpDimension dimension;
    bool measured;
    bool limit_is_minimum;
    int64_t value;
    int64_t limit;
    int64_t margin;
    CpRailPlace limiting;
    CpRailPlace counterpart;
    int requirements; /* The declaration that names them, or CP_RAIL_NONE. */
    char requirement[CP_REQ_ID_CAP];
    CpRailTrace trace;
} CpRailResult;

typedef struct {
    size_t pass;
    size_t fail;
    size_t not_checked;
    size_t not_applicable;
} CpRailCounts;

typedef struct {
    CpRailInput inputs[CP_RAIL_MAX_INPUTS];
    size_t input_count;
    size_t input_start[CP_RAIL_INPUT_KINDS];
    char rails[CP_RAIL_MAX_RAILS][CP_RAIL_NAME_CAP];
    size_t rail_count;
    CpRailFigures figures[CP_RAIL_MAX_RAILS][CP_OPERATING_COUNT];
    CpRailResult results[CP_RAIL_MAX_RESULTS];
    size_t result_count;
    CpRailCounts counts;
    /* The numbers of results and figures that were calculated, not copied. */
    size_t evaluated;
    size_t evaluated_figures;
    bool overflow;
    /* The first identifier that two results have, or an empty text. Such a
     * check is not complete, and a later check does not copy from it. */
    char repeated[CP_RAIL_ID_CAP];
    bool complete;
    bool ok;
    int map[CP_RAIL_MAX_INPUTS]; /* Previous input to this input. */
} CpRailCheck;

typedef enum {
    CP_RAIL_USE_NONE = 0,
    CP_RAIL_USE_LOAD = 1,
    CP_RAIL_USE_OUTPUT = 2, /* The output of a source. */
    CP_RAIL_USE_INPUT = 3   /* The input of a source. */
} CpRailUse;

/* The indexes of the pins are those of the graph. Each owner is a declaration
 * or CP_RAIL_NONE. first is true for the first pin of a component in one
 * declaration, so that each load is counted one time. signal_contact is true for
 * a connector contact that has a signal from or to the mating part. */
typedef struct {
    int supply_owner;
    CpRailUse use;
    bool first;
    int port;
    CpPinType type;
    bool signal_contact;
} CpRailPin;

/* Each item is a declaration or CP_RAIL_NONE. */
typedef struct {
    int rail;
    int ret;
    int interface;
    int exclusion;
} CpRailNet;

typedef struct {
    size_t part; /* An index of the plan. */
    bool planned;
    bool fitted;
    bool record_incomplete;
    bool number_conflict;
} CpRailComponent;

typedef struct {
    char role[16];
    char path[CP_PLAN_FILE_CAP];
    char hash[32];
} CpRailFile;

/* All sources after the join. */
typedef struct {
    CpRailModel model;
    CpSchemPlan plan;
    CpCircuitGraph graph;
    CpRequirementsDocument requirements;
    CpRailPin pins[CP_CIRCUIT_MAX_PINS];
    CpRailNet nets[CP_CIRCUIT_MAX_NETS];
    CpRailComponent components[CP_CIRCUIT_MAX_COMPONENTS];
    /* The declaration that names the requirement, and its exclusion. */
    int requirement_owner[CP_REQ_MAX_REQUIREMENTS];
    int requirement_exclusion[CP_REQ_MAX_REQUIREMENTS];
    CpRailFile files[CP_RAIL_MAX_FILES];
    size_t file_count;
} CpRailFacts;

typedef struct {
    CpJsonTree tree;
    CpCircuitWorkspace circuit;
    CpPartRecord record;
    CpPartIssues issues;
    CpRequirementReport report;
    char text[CP_CIRCUIT_MAX_BYTES + 1];
} CpRailWork;

/* path names the object of the input that has the error. */
typedef struct {
    CpError error;
    char file[CP_PLAN_FILE_CAP];
    char path[CP_RAIL_ID_CAP];
} CpRailError;

typedef struct {
    CpRailWork work;
    CpRailFacts facts;
    CpRailCheck check;
    CpRailError error;
} CpRailRun;

/* Read the sources of a model text. root is the canonical directory of the
 * model, and all paths of the model are inside it. */
bool cp_rail_load(const char *root, const char *text, size_t len,
                  CpRailWork *work, CpRailFacts *facts, CpRailError *error);
/* Join the declarations to the circuit. cp_rail_load calls these steps. */
bool cp_rail_bind(CpRailFacts *facts, CpRailError *error);
void cp_rail_apply_record(CpRailFacts *facts, const CpPartRecord *record,
                          bool incomplete, size_t part);
bool cp_rail_apply_pins(CpRailFacts *facts, const CpPartRecord *record,
                        size_t part, CpRailError *error);
void cp_rail_bind_finish(CpRailFacts *facts);
bool cp_rail_refuse(CpRailError *error, const char *reason, const char *path,
                    const char *message);

/* Evaluate all results. With previous, copy each result of which no input
 * changed and evaluate the others. The result is the same in both cases. */
void cp_rail_evaluate(const CpRailFacts *facts, const CpRailCheck *previous,
                      CpRailCheck *check);
/* Read one file and evaluate it. root is NULL, or the canonical directory that
 * must hold the model. */
CpStatus cp_rail_check_run(const char *path, const char *root, CpRailRun *run);

const char *cp_rail_code_name(CpRailCode code);
const char *cp_rail_code_message(CpRailCode code);
const char *cp_rail_assumption_name(unsigned index);
const char *cp_rail_assumption_message(unsigned index);
const char *cp_rail_summary(const CpRailCheck *check);
/* The graph component with this identifier, or CP_RAIL_NONE. */
int cp_rail_component(const CpRailFacts *facts, const char *id);
/* The graph pin with this physical number, or CP_RAIL_NONE. */
int cp_rail_pin(const CpRailFacts *facts, int component, const char *number);
/* The rail declaration of the net of a pin, or CP_RAIL_NONE. */
int cp_rail_of_pin(const CpRailFacts *facts, int pin);
const char *cp_rail_name(const CpRailFacts *facts, const CpRailSpan *span,
                         size_t index);

/* What the check does not examine. The report names each of them. */
typedef struct {
    const char *code;
    const char *message;
} CpRailLimit;

const CpRailLimit *cp_rail_report_limits(size_t *count);
bool cp_rail_report_write(const CpRailRun *run, FILE *out);
bool cp_rail_report_write_sink(const CpRailRun *run, CpSink *sink);
int cp_rail_cli_run(int argc, char **argv, FILE *out);

#endif
