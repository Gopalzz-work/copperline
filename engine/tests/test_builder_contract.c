#include <stdio.h>
#include "circuit.h"
#include "circuit_internal.h"
#include "platform/platform.h"

typedef bool (*BuilderFn)(CpCircuitWorkspace *workspace,
                          CpCircuitGraph *graph, CpError *error);

static const char *const VALID_JSON =
    "[{\"type\":\"source_component\",\"source_component_id\":\"c1\","
    "\"name\":\"R1\"},{\"type\":\"source_port\","
    "\"source_port_id\":\"p1\",\"source_component_id\":\"c1\","
    "\"pin_number\":1}]";

/* text.c needs this adapter function for path splitting. This contract links
 * only the portable circuit units and never splits a path. */
bool cp_platform_is_path_separator(char c)
{
    return c == '/';
}

static bool check_contract(void)
{
    static CpCircuitWorkspace workspace;
    static CpCircuitGraph graph;
    CpError error;
    BuilderFn const builder = cp_circuit_build_graph;
    size_t len = 0U;
    while (VALID_JSON[len] != '\0') {
        len++;
    }
    if (!cp_circuit_import_json(VALID_JSON, len, &workspace, &graph, &error)) {
        return false;
    }
    if (!builder(&workspace, &graph, &error)) {
        return false;
    }
    return (bool)(graph.component_count == 1U && graph.pin_count == 1U
                  && graph.net_count == 0U && graph.net_pin_count == 0U);
}

int main(void)
{
    if (!check_contract()) {
        if (fputs("FAIL circuit_builder_contract\n", stderr) == EOF) {
            return 1;
        }
        return 1;
    }
    if (puts("PASS circuit_builder_contract") == EOF) {
        return 1;
    }
    return 0;
}
