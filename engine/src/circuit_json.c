#include "circuit.h"

/* Initial failing skeleton for the Circuit JSON importer tests. */
bool cp_circuit_import_json(const char *text, size_t len,
                            CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error)
{
    (void)text;
    (void)len;
    (void)workspace;
    if (graph != NULL) {
        cp_circuit_graph_init(graph);
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "unimplemented",
                 "The Circuit JSON importer is not implemented yet.",
                 "Wait for the implementation checkpoint.");
    return false;
}
