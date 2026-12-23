#ifndef COPPERLINE_HANDOFF_H
#define COPPERLINE_HANDOFF_H

#include <stdbool.h>
#include <stddef.h>
#include "output_stage.h"
#include "project_files.h"
#include "review.h"
#include "sink.h"

/* The package of one design revision: a copy of each file of a review with a
 * list of their digests. The review file stays the only manifest. See
 * docs/package.md. */
#define CP_HANDOFF_SCHEMA "copperline.handoff.v1"
#define CP_HANDOFF_REPORT_SCHEMA "copperline.handoff-report.v1"
#define CP_HANDOFF_LIST "handoff.json"
#define CP_HANDOFF_PAGE "HANDOFF.html"
#define CP_HANDOFF_MATRIX "requirements-matrix.csv"
#define CP_HANDOFF_DRAFT "DRAFT-NOT-APPROVED.txt"
/* The role of a file that Copperline writes to the package. */
#define CP_HANDOFF_DERIVED "derived"

enum {
    CP_HANDOFF_MAX_FILES = 1024,
    CP_HANDOFF_MAX_PROBLEMS = 64,
    CP_HANDOFF_ROLES = 12,
    CP_HANDOFF_LIST_BYTES = 2097152
};

typedef struct {
    char path[CP_SHEET_FILE_CAP];
    /* What the file is, for example "sheet", "bom" or "evidence". */
    char role[16];
    /* The input of the review, or an empty text. */
    char id[CP_REVIEW_ID_CAP];
    char hash[CP_SHA256_CAP];
    unsigned long long bytes;
} CpHandoffFile;

typedef struct {
    CpHandoffFile files[CP_HANDOFF_MAX_FILES];
    size_t count;
} CpHandoffFiles;

typedef struct {
    const char *reason;
    char subject[CP_SHEET_FILE_CAP];
} CpHandoffProblem;

/* What the list of a package states. */
typedef struct {
    char review[CP_NAME_CAP];
    char project[CP_NAME_CAP];
    char manifest[CP_SHA256_CAP];
    /* The version of Copperline that wrote the package. */
    char engine[CP_NAME_CAP];
    /* The mark of the package: approved or draft. */
    bool approved;
    bool complete;
    CpHandoffFiles files;
} CpHandoffList;

typedef struct {
    const char *input;
    /* NULL for a check. */
    const char *output;
    bool require_approved;
} CpHandoffRequest;

typedef struct {
    bool generate;
    CpReview review;
    CpProjectFiles tree;
    /* The files that the review names. */
    CpHandoffFiles files;
    CpHandoffList list;
    CpOutputStage stage;
    /* The canonical directory of the package that a check reads. */
    char root[CP_PATH_CAP];
    /* The name of the package. */
    char name[CP_NAME_CAP];
    /* The roles that no file has. */
    const char *missing[CP_HANDOFF_ROLES];
    size_t missing_count;
    CpHandoffProblem problems[CP_HANDOFF_MAX_PROBLEMS];
    /* All problems, also those without a place in the list. */
    size_t problem_count;
    /* The review was read. */
    bool judged;
    /* Each necessary file is there, and no result and no input blocks. This
     * says nothing about an approval. */
    bool complete;
    /* complete, and a person approved this exact manifest. */
    bool approved;
    /* The mark that the derived files have. A later signature in a package does
     * not change it. */
    bool mark;
    /* The package has its final name. */
    bool written;
    char text[CP_MAX_TREE_FILE_BYTES + 1];
    CpError error;
} CpHandoff;

/* Write the package to a new directory. An incomplete package is written too,
 * and the result is then CP_STATUS_GATE. */
CpStatus cp_handoff_generate(const CpHandoffRequest *request,
                             const CpAuthoritySource *source, CpHandoff *h);
/* Examine a package again. This writes nothing. */
CpStatus cp_handoff_check(const CpHandoffRequest *request,
                          const CpAuthoritySource *source, CpHandoff *h);
bool cp_handoff_report(const CpHandoff *h, CpSink *sink);
int cp_handoff_cli_run(int argc, char **argv, FILE *out);

/* Read the list of a package. An unknown member is refused, and also a second
 * one of the members that a check uses. */
bool cp_handoff_parse(const char *text, size_t length, CpHandoffList *list,
                      CpError *error);

#endif
