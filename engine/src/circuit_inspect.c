#include "circuit_inspect.h"
#include "status.h"

void cp_circuit_inspect_init(CpCircuitInspect *inspect)
{
    if (inspect == NULL) {
        return;
    }
    cp_circuit_workspace_init(&inspect->workspace);
    cp_circuit_graph_init(&inspect->graph);
    cp_error_clear(&inspect->error);
    inspect->input[0] = '\0';
}

bool cp_circuit_inspect_text(const char *text, size_t len, // NOLINT(bugprone-easily-swappable-parameters)
                             CpCircuitInspect *inspect)
{
    (void)text;
    (void)len;
    if (inspect == NULL) {
        return false;
    }
    cp_circuit_inspect_init(inspect);
    cp_error_set(&inspect->error, CP_STATUS_INPUT, "invalid_input",
        "unimplemented", "The Circuit JSON inspection operation is not implemented yet.",
        "Implement the offline Circuit JSON inspection operation.");
    return false;
}

bool cp_circuit_inspect_file(const CpCircuitInspectRequest *request,
                             CpCircuitInspect *inspect)
{
    (void)request;
    if (inspect == NULL) {
        return false;
    }
    cp_circuit_inspect_init(inspect);
    cp_error_set(&inspect->error, CP_STATUS_INPUT, "invalid_input",
        "unimplemented", "The Circuit JSON inspection operation is not implemented yet.",
        "Implement the offline Circuit JSON inspection operation.");
    return false;
}
