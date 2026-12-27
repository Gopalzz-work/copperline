#ifndef COPPERLINE_BOM_H
#define COPPERLINE_BOM_H

#include <stdbool.h>
#include <stddef.h>
#include "check.h"
#include "sha256.h"

/* The bill of materials and the test points of a project, from the netlist that
 * KiCad exports. See docs/package.md. */
#define CP_BOM_REPORT_SCHEMA "copperline.bom-report.v1"
#define CP_BOM_FILE "bom.csv"
#define CP_BOM_POINTS_FILE "test-points.csv"

enum { CP_BOM_TEXT_BYTES = 2097152 };

typedef struct {
    CpCheck check;
    /* The components by reference. */
    size_t order[CP_SNAP_MAX_COMPONENTS];
    bool taken[CP_SNAP_MAX_COMPONENTS];
    char text[CP_BOM_TEXT_BYTES];
    size_t parts;
    size_t lines;
    size_t points;
    /* The fitted lines without a manufacturer or a part number. */
    size_t unidentified;
    char bom_hash[CP_SHA256_CAP];
    char points_hash[CP_SHA256_CAP];
    CpError error;
} CpBom;

/* output is a new directory outside the project. The project is not changed. */
CpStatus cp_bom_run(const char *project, const char *output,
                    CpContext *context, CpBom *bom);
bool cp_bom_report(const CpBom *bom, CpSink *sink);
int cp_bom_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
