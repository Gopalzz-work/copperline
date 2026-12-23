#ifndef COPPERLINE_VARY_STUDY_H
#define COPPERLINE_VARY_STUDY_H

#include <stdbool.h>
#include <stddef.h>
#include "json_tree.h"
#include "spice_deck.h"
#include "vary.h"

enum {
    /* A smaller range of a parameter has too few steps of a millionth. */
    CP_VARY_MIN_STEPS = 1000,
    CP_VARY_PAIR_MICRO = 1000000 /* The coefficient 1. */
};

/* Read a study with the schema copperline.variation-study.v1. Refuse each
 * unknown, repeated or missing member, and each value that the study alone
 * shows to be wrong. The error has the reason and names the member. The study
 * gets its digest and the state of its review. */
bool cp_vary_study_read(const char *text, size_t length, CpJsonTree *tree,
                        CpVaryStudy *study, CpError *error);

/* What a study is about. bench_hash is the hash of the bench file. requirements
 * is changed during the check, and it is restored. */
typedef struct {
    const CpBench *bench;
    const char *bench_hash;
    CpRequirementSet *requirements;
    const CpDeckCircuit *circuit;
} CpVaryBasis;

/* Check the study against the bench, the requirements and the design. If the
 * circuit has a problem, no sample can run, and the values of the parts are not
 * compared. test gets the index of the test of the bench. */
bool cp_vary_study_check(const CpVaryStudy *study, const CpVaryBasis *basis,
                         size_t *test, CpError *error);
/* The limits in the smaller one of their two units, so that no value of the
 * study is rounded in the larger one. The conversion is exact, or false. */
bool cp_vary_limits(const CpLimit *limits, CpLimit *out);
/* The operating case of the study, or NULL. */
const CpOperatingCase *cp_vary_case(const CpRequirement *requirement,
                                    CpOperatingPoint point);
/* The index of a part of the bench with this reference, or CP_BENCH_NONE. */
int cp_vary_part(const CpBench *bench, const char *reference);
/* The index of a parameter of the study, or CP_VARY_MAX_PARAMETERS. */
size_t cp_vary_parameter(const CpVaryStudy *study, const char *component);

#endif
