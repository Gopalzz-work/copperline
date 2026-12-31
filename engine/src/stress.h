#ifndef COPPERLINE_STRESS_H
#define COPPERLINE_STRESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "rail.h"
#include "rail_math.h"
#include "sink.h"
#include "stress_model.h"

/* The stress check compares the voltage, the current, the loss and the
 * temperature of each part with its derated limits, and it follows each fault
 * to all pins that it reaches. The voltages and the currents come from the
 * rail check. It uses integers only. Keep docs/stress-check.md in step. */
enum {
    CP_STRESS_MAX_RESULTS = 3072,
    CP_STRESS_MAX_BLOCKERS = 8,
    CP_STRESS_MAX_HOPS = 16,
    CP_STRESS_USED_WORDS = (CP_STRESS_MAX_DECLARATIONS + 31) / 32,
    CP_STRESS_NONE = -1
};

/* Why a result is not PASS. docs/stress-check.md explains each word. */
typedef enum {
    CP_STRESS_CODE_NONE = 0,
    /* Failures */
    CP_STRESS_CODE_ABOVE_RATING,
    CP_STRESS_CODE_ABOVE_DERATED,
    CP_STRESS_CODE_TOO_HOT,
    CP_STRESS_CODE_TOO_COLD,
    CP_STRESS_CODE_OUTPUT_LOW,
    CP_STRESS_CODE_OUTPUT_HIGH,
    CP_STRESS_CODE_NOT_CONNECTED,
    CP_STRESS_CODE_AMBIENT,
    CP_STRESS_CODE_EXPOSED,
    CP_STRESS_CODE_BACK_POWER,
    CP_STRESS_CODE_OVERLOADED,
    CP_STRESS_CODE_NOT_BLOCKED,
    CP_STRESS_CODE_SHORT_CURRENT,
    CP_STRESS_CODE_BELOW_RATING,
    /* Blockers */
    CP_STRESS_CODE_RAIL,
    CP_STRESS_CODE_UNREVIEWED,
    CP_STRESS_CODE_STALE_REVIEW,
    CP_STRESS_CODE_MISSING_EVIDENCE,
    CP_STRESS_CODE_MISSING_NUMBER,
    CP_STRESS_CODE_MISSING_BOUND,
    CP_STRESS_CODE_MISSING_RATING,
    CP_STRESS_CODE_CONFLICTING,
    CP_STRESS_CODE_ABSOLUTE_ONLY,
    CP_STRESS_CODE_INCOMPLETE_RECORD,
    CP_STRESS_CODE_PART_NUMBER,
    CP_STRESS_CODE_MISSING_AMBIENT,
    CP_STRESS_CODE_MISSING_POLICY,
    CP_STRESS_CODE_MISSING_LIMIT,
    CP_STRESS_CODE_THERMAL_DATA,
    CP_STRESS_CODE_OUTSIDE_CURVE,
    CP_STRESS_CODE_NOT_STATED,
    CP_STRESS_CODE_MISSING_REASON,
    CP_STRESS_CODE_MISSING_RESISTANCE,
    CP_STRESS_CODE_RESISTANCE_CONFLICT,
    CP_STRESS_CODE_NET_LEVEL,
    CP_STRESS_CODE_NO_WITHSTAND,
    CP_STRESS_CODE_STANDARD,
    CP_STRESS_CODE_NO_CURRENT_LIMIT,
    CP_STRESS_CODE_NO_EFFECT_MODEL,
    CP_STRESS_CODE_OPEN_PIN,
    CP_STRESS_CODE_OVERFLOW,
    CP_STRESS_CODE_UNDECLARED_PART,
    CP_STRESS_CODE_UNDECLARED_FAULT,
    CP_STRESS_CODE_UNDECLARED_NETWORK,
    CP_STRESS_CODE_NETWORK_LOAD,
    CP_STRESS_CODE_CLAMP_LEVEL,
    CP_STRESS_CODE_SUPPLY_PIN,
    CP_STRESS_CODE_NEGATIVE_LIMIT,
    CP_STRESS_CODE_OTHER_SOURCE,
    CP_STRESS_CODE_BARRIER_INPUT,
    CP_STRESS_CODE_NO_REQUIREMENT,
    CP_STRESS_CODE_EXCLUDED_NET,
    /* Results that do not apply */
    CP_STRESS_CODE_NOT_RELEVANT,
    CP_STRESS_CODE_THERMAL_ONLY,
    CP_STRESS_CODE_EXCLUDED,
    CP_STRESS_CODE_SUPPLY_LOST,
    CP_STRESS_CODE_SIGNAL_LOST,
    CP_STRESS_CODE_NOT_EXPOSED,
    CP_STRESS_CODE_RETURN,
    CP_STRESS_CODE_COUNT
} CpStressCode;

/* Bits of the statements that a result depends on but does not verify. */
typedef enum {
    CP_STRESS_ASSUME_CONDITIONS = 1,
    CP_STRESS_ASSUME_SHORT_PEAKS = 2,
    CP_STRESS_ASSUME_THERMAL_BOARD = 4,
    CP_STRESS_ASSUME_BIAS = 8,
    CP_STRESS_ASSUME_STATIC = 16,
    CP_STRESS_ASSUME_SURGE_CURRENT = 32,
    CP_STRESS_ASSUME_CONVERTER_FAILS = 64,
    CP_STRESS_ASSUME_UNREGULATED = 128,
    CP_STRESS_ASSUME_SELF_HEATING = 256,
    CP_STRESS_ASSUME_REVERSE_PATH = 512,
    CP_STRESS_ASSUME_COUNT = 10
} CpStressAssumption;

/* A rail blocker has the code of the rail check. */
typedef struct {
    CpStressCode code;
    CpRailCode rail;
    char subject[CP_RAIL_ID_CAP];
} CpStressBlocker;

/* What one result depends on, and what stops it. */
typedef struct {
    uint32_t used[CP_STRESS_USED_WORDS];
    uint32_t rail_used[CP_RAIL_INPUT_WORDS];
    unsigned assumptions;
    unsigned rail_assumptions;
    CpStressBlocker blockers[CP_STRESS_MAX_BLOCKERS];
    size_t blocker_count; /* Above the size of the table: there are more. */
} CpStressTrace;

/* One result. number, curve and policy cite the limit, and each of them is an
 * index or CP_STRESS_NONE. nominal is the limit before the curve and the
 * policy. hops has net and component indexes by turns, from the start of the
 * fault to the pin. */
typedef struct {
    char id[CP_RAIL_ID_CAP];
    CpEvidenceState state;
    CpStressCode reason;
    int point;
    CpDimension dimension;
    bool measured;
    bool limit_is_minimum;
    int64_t value;
    int64_t limit;
    int64_t margin;
    bool has_nominal;
    int64_t nominal;
    CpRailPlace limiting;
    int number;
    int curve;
    int policy;
    int fault;
    int protection;
    int hops[CP_STRESS_MAX_HOPS];
    size_t hop_count;
    bool path_cut; /* The path has more steps. */
    CpStressTrace trace;
} CpStressResult;

/* The state of one net during a fault. The levels apply to a stressed net. The
 * raw levels are those before a clamp limits them. */
typedef struct {
    bool affected;
    bool stressed;
    bool lost;    /* The net has no supply. */
    bool shorted; /* The net is connected to a return. */
    bool struck;  /* The fault starts on this net. */
    int64_t low;
    int64_t high;
    int64_t raw_low;
    int64_t raw_high;
    int from;     /* The net before this one, or CP_STRESS_NONE. */
    int via;      /* The component between them. */
    int protection;
    CpStressTrace trace;
} CpStressNet;

typedef struct {
    CpStressResult results[CP_STRESS_MAX_RESULTS];
    size_t result_count;
    CpStressNet nets[CP_CIRCUIT_MAX_NETS]; /* The fault that is examined. */
    CpRailCounts counts;
    char repeated[CP_RAIL_ID_CAP]; /* The first identifier of two results. */
    bool overflow;
    bool complete;
    bool ok;
} CpStressCheck;

/* The model after the join. Each item is a declaration or CP_STRESS_NONE. */
typedef struct {
    CpStressModel model;
    int part_of[CP_CIRCUIT_MAX_COMPONENTS];
    int withstand_of[CP_CIRCUIT_MAX_PINS];
    bool resistance_conflict[CP_CIRCUIT_MAX_COMPONENTS];
    /* The nets of a component with two pins on two nets. coupled is true when
     * a voltage on one net can reach the other net. */
    int ends[CP_CIRCUIT_MAX_COMPONENTS][2];
    bool coupled[CP_CIRCUIT_MAX_COMPONENTS];
    int supply_net[CP_CIRCUIT_MAX_PINS]; /* Of the port on the pin. */
    char hash[32]; /* Of the model file. */
} CpStressFacts;

typedef struct {
    CpRailRun rails;
    CpStressFacts facts;
    CpStressCheck check;
    CpRailError error;
} CpStressRun;

/* Join the model to the circuit and to the rail model. */
bool cp_stress_bind(const CpRailFacts *rails, CpStressFacts *facts,
                    CpRailError *error);
void cp_stress_apply_record(const CpRailFacts *rails, CpStressFacts *facts,
                            const CpPartRecord *record, size_t part);
void cp_stress_bind_finish(const CpRailFacts *rails, CpStressFacts *facts);
/* Read a model text and its sources. root is the canonical directory of the
 * model, and all paths of the model are inside it. */
bool cp_stress_load(const char *root, const char *text, size_t len,
                    CpStressRun *run);
/* The rail check of the run must be evaluated. */
void cp_stress_evaluate(CpStressRun *run);
/* Read one file and evaluate it. root is NULL, or the canonical directory that
 * must hold the model. */
CpStatus cp_stress_check_run(const char *path, const char *root,
                             CpStressRun *run);

const char *cp_stress_code_name(CpStressCode code);
const char *cp_stress_code_message(CpStressCode code);
const char *cp_stress_assumption_name(unsigned index);
const char *cp_stress_assumption_message(unsigned index);
const char *cp_stress_summary(const CpStressCheck *check);
/* Write the exact value with its unit. */
bool cp_stress_format(int64_t value, CpDimension dimension,
                      char out[CP_RAIL_VALUE_CAP]);

bool cp_stress_report_write_sink(const CpStressRun *run, CpSink *sink);
bool cp_stress_report_write(const CpStressRun *run, FILE *out);
int cp_stress_cli_run(int argc, char **argv, FILE *out);

#endif
