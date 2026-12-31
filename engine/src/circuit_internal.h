#ifndef COPPERLINE_CIRCUIT_INTERNAL_H
#define COPPERLINE_CIRCUIT_INTERNAL_H

#include "circuit.h"

/* Internal builder shared by the Circuit JSON parser and graph unit. */
bool cp_circuit_build_graph(CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error);
/* Keep the stated part numbers and values of a valid document in its graph. */
bool cp_circuit_read_values(const char *text, size_t len,
                            CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error);

#endif
