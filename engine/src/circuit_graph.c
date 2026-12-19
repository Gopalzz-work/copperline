#include "circuit.h"
#include "text.h"

void cp_circuit_graph_init(CpCircuitGraph *graph)
{
    if (graph == NULL) {
        return;
    }
    graph->component_count = 0U;
    graph->pin_count = 0U;
    graph->net_count = 0U;
    graph->net_pin_count = 0U;
}

void cp_circuit_workspace_init(CpCircuitWorkspace *workspace)
{
    if (workspace == NULL) {
        return;
    }
    workspace->group_count = 0U;
    workspace->component_count = 0U;
    workspace->port_count = 0U;
    workspace->net_count = 0U;
    workspace->trace_count = 0U;
    workspace->unit_pin_count = 0U;
    workspace->mapping_count = 0U;
}

int cp_circuit_find_component(const CpCircuitGraph *graph,
                              const char *instance_path,
                              const char *component_id)
{
    (void)graph;
    (void)instance_path;
    (void)component_id;
    return -1;
}

int cp_circuit_find_component_id(const CpCircuitGraph *graph,
                                 const char *component_id)
{
    (void)graph;
    (void)component_id;
    return -1;
}

int cp_circuit_find_pin(const CpCircuitGraph *graph,
                        const char *instance_path,
                        const char *component_id,
                        unsigned pin_number)
{
    (void)graph;
    (void)instance_path;
    (void)component_id;
    (void)pin_number;
    return -1;
}

int cp_circuit_find_port(const CpCircuitGraph *graph,
                         const char *source_port_id)
{
    (void)graph;
    (void)source_port_id;
    return -1;
}

int cp_circuit_find_net(const CpCircuitGraph *graph, const char *name)
{
    (void)graph;
    (void)name;
    return -1;
}

int cp_circuit_net_pin(const CpCircuitGraph *graph, size_t net_index,
                       size_t position)
{
    (void)graph;
    (void)net_index;
    (void)position;
    return -1;
}
