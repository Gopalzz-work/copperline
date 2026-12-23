#ifndef COPPERLINE_VARY_RUN_H
#define COPPERLINE_VARY_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "simulate.h"
#include "vary.h"
#include "vary_study.h"

enum {
    CP_VARY_JSON_CAP = 524288,
    CP_VARY_MAX_NOTES = 16
};

/* vary_judge.c: conclusions that depend only on the results. */

/* Each sample is in one count. A violation without a value is in violated. */
typedef struct {
    size_t passed;
    size_t violated;
    size_t without_value;
    size_t not_run;
} CpVaryCounts;
void cp_vary_count(const CpVaryRun *run, CpVaryCounts *out);
/* Set the change and the rank of each parameter. */
void cp_vary_rank(CpVaryRun *run);
/* True if each corner and each simulation of the study has a result, and an
 * earlier study was completely compared. The review has no effect. */
bool cp_vary_complete(const CpVaryRun *run);
/* FAIL for each violation, also if other results are missing. PASS only if
 * everything passed, the review is current and a replay is equal. If not, it is
 * NOT_CHECKED. */
CpEvidenceState cp_vary_verdict(const CpVaryRun *run);
/* In millionths. reason is NULL if there is a yield. */
typedef struct {
    const char *reason;
    int64_t estimate;
    int64_t low;
    int64_t high;
} CpVaryYield;
bool cp_vary_yield(const CpVaryRun *run, CpVaryYield *out);

/* vary_run.c */

/* True if the study must stop. corners is true before the study, and done is
 * the number of simulations that ended in this part. */
typedef bool (*CpVaryStop)(bool corners, size_t done);

/* Called with true immediately before the first corner, and with false after
 * the last file is stored. The programs before the first corner, such as
 * KiCad, then have the protection of the platform against a signal. */
typedef void (*CpVaryWatch)(bool on);

typedef struct {
    CpSimulateRequest simulation;
    const char *study;
    const char *replay; /* The directory of an earlier study, or NULL. */
    CpVaryStop stop;
    CpVaryWatch watch; /* Or NULL. */
} CpVaryRequest;

/* All storage of the command. The caller sets only simulation.check. */
typedef struct {
    CpSimulation simulation;
    CpVaryRun run;
    CpVaryEarlier earlier;
    CpVaryFactor factor;
    CpVaryStop stop;
    CpVaryWatch watch;
    bool watching;
    bool has_study;
    char study_file[CP_NAME_CAP];
    size_t test;       /* The test of the study in the bench and the report. */
    size_t slot;       /* The run of the report that each sample uses. */
    CpLimit limits;    /* The limits of the test in one unit. */
    CpUnit unit;       /* This unit. Each measured value has it. */
    size_t done;       /* The simulations of the study that ended. */
    CpSimRun sample;   /* A run with the settings of the study. */
    CpSimRun kept_run;
    CpSimStage kept_stage;
    double values[CP_VARY_MAX_RUNS];
    char text[CP_VARY_CSV_CAP + 1];
    char json[CP_VARY_JSON_CAP];
    size_t json_length;
} CpVariation;

/* Run the corners of the bench and the study. json has the report, also after
 * an error. The status is OK only for the verdict pass. The output directory
 * exists only if there was no error. */
CpStatus cp_vary_simulate(const CpVaryRequest *request, CpContext *context,
                          CpVariation *v);

/* vary_report.c */
bool cp_vary_report_write(CpVariation *v, CpSink *sink);
/* vary_notes.c: what the study does not show. False without room. */
bool cp_vary_notes(const CpVariation *v, CpSimNote notes[CP_VARY_MAX_NOTES],
                   size_t *count);

#endif
