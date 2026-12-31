#ifndef COPPERLINE_SCHEM_HARNESS_H
#define COPPERLINE_SCHEM_HARNESS_H

#include <stdbool.h>
#include <stddef.h>
#include "../src/schem_layout.h"
#include "../src/schem_plan.h"
#include "../src/schem_symbol.h"
#include "../src/schem_verify.h"
#include "../src/schem_write.h"

/* The complete generation without KiCad and without an output directory. Each
 * part becomes a confirmed miss, so each symbol comes from its record. */

enum {
    HARNESS_TEXT_CAP = 1048576,
    HARNESS_STORE_CAP = 16777216,
    HARNESS_MAX_FILES = 160
};

typedef struct {
    char name[CP_SCHEM_FILE_CAP];
    size_t start;
    size_t length;
} HarnessFile;

typedef struct {
    char plan_text[HARNESS_TEXT_CAP];
    char circuit_text[HARNESS_TEXT_CAP];
    char store[HARNESS_STORE_CAP];
    size_t store_used;
    HarnessFile files[HARNESS_MAX_FILES];
    size_t file_count;
    CpCircuitWorkspace circuit;
    CpSchemPlan plan;
    CpPlanError plan_error;
    CpPartWork work;
    CpPartCheck check;
    CpSchematic design;
    CpLayout layout;
    CpReadProject project;
    CpSchemProof proof;
    CpSchemError error;
} Harness;

extern Harness harness;
/* The switch gets textual pin numbers such as A10. */
extern bool harness_grid;
/* The resistor and the capacitor get a stock symbol with vertical pins. */
extern bool harness_vertical;

/* Read one file of the repository into out. */
bool harness_load(const char *path, char *out, size_t cap);
/* Replace each occurrence of from in the text. Return false without one. */
bool harness_edit(char *text, size_t cap, const char *from, const char *to);
/* Load both texts from the fixtures. */
bool harness_fixture(const char *plan, const char *circuit);
/* Import the texts and build the design. */
bool harness_model(void);
/* Write all sheets to the store. */
bool harness_write(void);
/* Read the store back and find the nets. */
bool harness_read(void);
bool harness_verify(void);
/* All steps. The result is an empty text, or the reason of the refusal. */
const char *harness_run(void);
/* Read one file of the store, and change it. */
HarnessFile *harness_file(const char *name);
bool harness_change(const char *name, const char *from, const char *to);

#endif
