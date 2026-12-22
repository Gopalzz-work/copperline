#ifndef COPPERLINE_CIRCUIT_INTERNAL_H
#define COPPERLINE_CIRCUIT_INTERNAL_H

#include "circuit.h"

/* Internal builder shared by the Circuit JSON parser and graph unit. */
bool cp_circuit_build_graph(CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error);

#endif
