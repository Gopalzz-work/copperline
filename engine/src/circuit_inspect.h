#ifndef COPPERLINE_CIRCUIT_INSPECT_H
#define COPPERLINE_CIRCUIT_INSPECT_H

#include <stdbool.h>
#include <stddef.h>
#include "circuit.h"

/* One offline Circuit JSON inspection request. path is required and must be a
 * printable local file path. When root is non-NULL it must be a printable
 * directory and the opened file must resolve inside that directory. */
typedef struct {
    const char *path;
    const char *root;
} CpCircuitInspectRequest;

/* Caller-owned fixed storage for one inspection. Keep it out of small thread
 * stacks because it contains the workspace, graph, error and bounded input
 * buffer. Separate concurrent inspections need separate storage. */
typedef struct {
    CpCircuitWorkspace workspace;
    CpCircuitGraph graph;
    CpError error;
    char input[CP_CIRCUIT_MAX_BYTES + 1U];
} CpCircuitInspect;

/* Clear graph, error and input state. NULL is ignored. */
void cp_circuit_inspect_init(CpCircuitInspect *inspect);

/* Inspect an in-memory Circuit JSON document within the documented byte and
 * importer limits. Returns true on success. On failure the graph is empty. */
bool cp_circuit_inspect_text(const char *text, size_t len,
                             CpCircuitInspect *inspect);

/* Read one bounded local Circuit JSON file offline and inspect it. A file
 * above CP_CIRCUIT_MAX_BYTES returns limit_exceeded. Returns true on success.
 * On every failure the graph is empty and error describes the first failure. */
bool cp_circuit_inspect_file(const CpCircuitInspectRequest *request,
                             CpCircuitInspect *inspect);

#endif
