#ifndef COPPERLINE_PCB_H
#define COPPERLINE_PCB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "pcb_model.h"
#include "rail.h"
#include "schem.h"
#include "sheet_read.h"
#include "sink.h"

/* PCB constraints: the join of the constraint model, the process profile and
 * the rail check, the derived limits, and the KiCad project settings and rules
 * for them. Keep docs/pcb-constraints.md in step. */
enum {
    CP_PCB_MAX_RESULTS = 1536,
    CP_PCB_ITEM_WORDS = (CP_PCB_MAX_ITEMS + 31) / 32,
    CP_PCB_ID_CAP = CP_RAIL_ID_CAP,
    CP_PCB_MAX_BLOCKERS = 8,
    CP_PCB_RULE_CAP = 96,
    CP_PCB_KICAD_NAME_CAP = CP_INSTANCE_CAP + CP_NAME_CAP,
    CP_PCB_TEXT_CAP = 1048576,
    CP_PCB_REPORT_CAP = 4194304
};

/* Why a result is not PASS. docs/pcb-constraints.md explains each word. */
typedef enum {
    CP_PCB_CODE_NONE = 0,
    /* Failures */
    CP_PCB_CODE_CONFLICTING_BOUNDS,
    CP_PCB_CODE_PREFERRED_BELOW_MINIMUM,
    CP_PCB_CODE_PREFERRED_ABOVE_MAXIMUM,
    CP_PCB_CODE_PREFERENCE_OUTSIDE_PROCESS,
    CP_PCB_CODE_VIA_CONFLICT,
    /* Blockers */
    CP_PCB_CODE_UNREVIEWED,
    CP_PCB_CODE_STALE_REVIEW,
    CP_PCB_CODE_MISSING_EVIDENCE,
    CP_PCB_CODE_UNCLASSIFIED_NET,
    CP_PCB_CODE_RAIL_NOT_VERIFIED,
    CP_PCB_CODE_MISSING_CURRENT,
    CP_PCB_CODE_MISSING_VOLTAGE,
    CP_PCB_CODE_MISSING_REFERENCE,
    CP_PCB_CODE_CONNECTED_RETURNS,
    CP_PCB_CODE_MISSING_RISE,
    CP_PCB_CODE_MISSING_LENGTH,
    CP_PCB_CODE_MISSING_DROP,
    CP_PCB_CODE_MISSING_AMBIENT,
    CP_PCB_CODE_MISSING_METHOD,
    CP_PCB_CODE_OUTSIDE_METHOD,
    CP_PCB_CODE_MISSING_THICKNESS,
    CP_PCB_CODE_MISSING_TABLE,
    CP_PCB_CODE_OTHER_CONDITION,
    CP_PCB_CODE_OUTSIDE_TABLE,
    CP_PCB_CODE_MISSING_PROCESS_LIMIT,
    CP_PCB_CODE_OVERFLOW,
    CP_PCB_CODE_COUNT
} CpPcbCode;

/* Statements that a result uses and does not verify. */
typedef enum {
    CP_PCB_ASSUME_ONE_TRACK = 1,
    CP_PCB_ASSUME_LARGEST_CURRENT = 2,
    CP_PCB_ASSUME_LENGTH = 4,
    CP_PCB_ASSUME_OWN_BUDGET = 8,
    CP_PCB_ASSUME_RETURN_ZERO = 16,
    CP_PCB_ASSUME_INDEPENDENT = 32,
    CP_PCB_ASSUME_CONDITION = 64,
    CP_PCB_ASSUME_NO_CREEPAGE = 128,
    CP_PCB_ASSUME_NO_DROP = 256,
    CP_PCB_ASSUME_CONVERTER = 512,
    CP_PCB_ASSUME_ISOLATED = 1024,
    CP_PCB_ASSUME_COUNT = 11
} CpPcbAssumption;

typedef enum {
    CP_PCB_RESULT_LIMIT = 0,
    CP_PCB_RESULT_PREFERENCE = 1,
    CP_PCB_RESULT_VIA = 2,
    CP_PCB_RESULT_WIDTH = 3,
    CP_PCB_RESULT_LAYER = 4, /* A layer that the class does not use. */
    CP_PCB_RESULT_CLEARANCE = 5,
    CP_PCB_RESULT_CREEPAGE = 6,
    CP_PCB_RESULT_NET = 7,
    CP_PCB_RESULT_OBLIGATION = 8
} CpPcbResultKind;

/* What gives the minimum. */
typedef enum {
    CP_PCB_BASIS_NONE = 0,
    CP_PCB_BASIS_HEATING = 1,
    CP_PCB_BASIS_DROP = 2,
    CP_PCB_BASIS_VOLTAGE = 3,
    CP_PCB_BASIS_PROCESS = 4
} CpPcbBasis;

typedef struct {
    CpPcbCode code;
    char subject[CP_PCB_ID_CAP];
} CpPcbBlocker;

/* used has one bit for each item of the model. digest covers these items and
 * the used values of the rail check. */
typedef struct {
    uint32_t used[CP_PCB_ITEM_WORDS];
    unsigned assumptions;
    CpPcbBlocker blockers[CP_PCB_MAX_BLOCKERS];
    size_t blocker_count;
    uint64_t digest;
} CpPcbTrace;

/* A number that is not known has the value CP_PCB_NONE. index and other are
 * classes, a layer, a limit, a net or an obligation. */
typedef struct {
    CpPcbResultKind kind;
    char id[CP_PCB_ID_CAP];
    int index;
    int other;
    CpEvidenceState state;
    CpPcbCode reason;
    int64_t minimum;
    int64_t maximum;
    int64_t preferred;
    int64_t by_heating;
    int64_t by_drop;
    int64_t by_voltage;
    int64_t by_process;
    CpPcbBasis basis;
    int64_t current;    /* The largest current. */
    int64_t difference; /* The largest voltage difference. */
    int net;            /* The nets that set the limit. */
    int other_net;
    char source[CP_PCB_ID_CAP]; /* The result of the rail check. */
    CpPcbTrace trace;
} CpPcbResult;

typedef struct {
    size_t pass;
    size_t fail;
    size_t not_checked;
    size_t obligations; /* Recorded obligations. They stay open. */
} CpPcbCounts;

/* The range of the voltage of one net to its return, or what stops it. ret is
 * the position of that return in the rail model. */
typedef struct {
    bool known;
    int ret;
    int64_t low;
    int64_t high;
    CpPcbTrace trace;
} CpPcbVoltage;

typedef struct {
    int class_of[CP_CIRCUIT_MAX_NETS];
    CpPcbVoltage voltages[CP_CIRCUIT_MAX_NETS];
    CpPcbVoltage returns[CP_RAIL_MAX_RETURNS]; /* To the common 0 V. */
    CpPcbResult results[CP_PCB_MAX_RESULTS];
    size_t result_count;
    CpPcbCounts counts;
    bool overflow;
    bool complete;
    bool ok;
} CpPcbCheck;

typedef struct {
    char name[CP_PCB_KICAD_NAME_CAP];
} CpPcbKicadNet;

/* A port and a sheet pin do not give a clear name. */
typedef enum {
    CP_PCB_RANK_NONE = 0,
    CP_PCB_RANK_PORT = 1,
    CP_PCB_RANK_LABEL = 2
} CpPcbRank;

/* A circuit net in the sheets. node is its group of connected points. */
typedef struct {
    bool found;
    unsigned node;
    size_t pins;
    bool global;
    bool ambiguous;
    CpPcbRank rank;
    size_t depth;
} CpPcbFound;

/* A file of the output directory. */
typedef struct {
    char name[CP_NAME_CAP];
    char hash[32];
} CpPcbFile;

typedef struct {
    CpRailRun rail;
    CpPcbModel model;
    CpPcbCheck check;
    CpError error;
    char file[CP_PLAN_FILE_CAP];
    char path[CP_PCB_ID_CAP];
    char model_hash[32];
    char profile_hash[32];
    /* The rest is for the generation only. */
    bool generate;
    CpReadProject project;
    CpSchemError project_error;
    char manifest_hash[32];
    CpPcbKicadNet nets[CP_CIRCUIT_MAX_NETS];
    CpPcbFound found[CP_CIRCUIT_MAX_NETS];
    bool seen[CP_CIRCUIT_MAX_PINS];
    char references[CP_CIRCUIT_MAX_COMPONENTS][CP_NAME_CAP];
    CpPcbFile files[2];
    size_t file_count;
    char text[CP_PCB_TEXT_CAP];
    char report[CP_PCB_REPORT_CAP];
    char readback[CP_PCB_REPORT_CAP];
} CpPcbRun;

typedef struct {
    const char *model;
    /* NULL for a check, or the schematic project and the new directory. */
    const char *project;
    const char *output;
} CpPcbRequest;

bool cp_pcb_refuse(CpPcbRun *run, const char *reason, const char *path,
                   const char *message);

/* Load the model, the profile and the rail check, and join the names. */
bool cp_pcb_load(const char *path, CpPcbRun *run);
/* Compare the names of the model with the circuit. */
bool cp_pcb_bind(CpPcbRun *run);
/* Derive all limits. run->rail has the finished rail check. */
void cp_pcb_evaluate(CpPcbRun *run);
CpStatus cp_pcb_run(const CpPcbRequest *request, CpPcbRun *run);

/* The defaults of the router. They are never limits. */
int64_t cp_pcb_default_width(const CpPcbRun *run, size_t class_index);
int64_t cp_pcb_default_clearance(const CpPcbRun *run, size_t class_index);
int64_t cp_pcb_via_hole(const CpPcbModel *model);
int64_t cp_pcb_via_diameter(const CpPcbRun *run);

/* Read the schematic project and find the KiCad name of each net from its
 * pins. root is the canonical directory of the project. */
bool cp_pcb_nets_find(const char *root, CpPcbRun *run);
/* A pattern of a net class that matches only this name. */
bool cp_pcb_net_pattern(const char *name, CpText *out);

/* The contents of the two KiCad files. */
bool cp_pcb_write_rules(const CpPcbRun *run, CpText *out);
bool cp_pcb_write_project(const CpPcbRun *run, CpText *out);
/* The name of the KiCad rule that enforces a result, or an empty text. */
bool cp_pcb_rule_name(const CpPcbRun *run, const CpPcbResult *result,
                      char out[CP_PCB_RULE_CAP]);
bool cp_pcb_limit_rule_name(const CpPcbRun *run, size_t obligation, // NOLINT(bugprone-easily-swappable-parameters)
                            size_t limit, char out[CP_PCB_RULE_CAP]);

/* Write the files to a new directory in one step. */
bool cp_pcb_publish(const CpPcbRequest *request, const char *project_root,
                    CpPcbRun *run);

const CpPcbResult *cp_pcb_find(const CpPcbCheck *check, CpPcbResultKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                               int index, int other);
const char *cp_pcb_code_name(CpPcbCode code);
const char *cp_pcb_code_message(CpPcbCode code);
const char *cp_pcb_assumption_name(unsigned index);
const char *cp_pcb_assumption_message(unsigned index);
const char *cp_pcb_basis_name(CpPcbBasis basis);
const char *cp_pcb_method_name(const CpPcbResult *result);

bool cp_pcb_report_write_sink(const CpPcbRun *run, CpSink *sink);
bool cp_pcb_report_write(const CpPcbRun *run, FILE *out);
int cp_pcb_cli_run(int argc, char **argv, FILE *out);

#endif
