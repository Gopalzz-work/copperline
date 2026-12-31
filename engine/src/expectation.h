#ifndef COPPERLINE_EXPECTATION_H
#define COPPERLINE_EXPECTATION_H

#include <stdbool.h>
#include <stddef.h>
#include "json_pull.h"
#include "sink.h"
#include "snapshot.h"
#include "status.h"

#define CP_EXPECTATION_SCHEMA "copperline.expectation.v1"

/* The file copperline.expectation.v1: a statement of a design intent that a
 * person can review. The digest is the hash of the bytes of the member
 * content. It finds a change of the file. It is not a signature, and it does
 * not prove a review. See docs/schematic-check.md. */
enum {
    CP_EXPECT_MAX_BYTES = CP_JSON_PULL_BYTES,
    CP_EXPECT_MAX_INPUTS = 1280
};

typedef struct {
    char name[CP_SHEET_FILE_CAP];
    char hash[32];
} CpExpectInput;

/* The origin of the statement. design: the plan and the circuit of a generated
 * schematic. project: an accepted project that KiCad read. toolchain is the
 * KiCad that read it, and version is empty without one. */
typedef struct {
    char kind[16];
    char project[CP_NAME_CAP];
    char version[CP_VERSION_CAP];
    char commit[CP_COMMIT_CAP];
    char symbols[32];
    char footprints[32];
    CpExpectInput inputs[CP_EXPECT_MAX_INPUTS];
    size_t input_count;
    char digest[32];
} CpExpectation;

typedef struct {
    CpJsonPull pull;
    size_t order[CP_SNAP_MAX_COMPONENTS];
    size_t pins[CP_SNAP_MAX_PINS];
} CpExpectWork;

void cp_expect_reset(CpExpectation *expectation);
bool cp_expect_add_input(CpExpectation *expectation, const char *name,
                         const char *hash);
/* Write the file to buffer and set the digest. */
bool cp_expect_write(const CpSnapshot *snapshot, CpExpectation *expectation,
                     CpExpectWork *work, char *buffer, size_t cap,
                     size_t *length);
/* Read the file. A file with another digest than its content is refused. */
bool cp_expect_read(const char *text, size_t length, CpSnapshot *snapshot,
                    CpExpectation *expectation, CpExpectWork *work,
                    CpError *error);

#endif
