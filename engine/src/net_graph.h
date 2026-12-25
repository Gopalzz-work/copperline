#ifndef COPPERLINE_NET_GRAPH_H
#define COPPERLINE_NET_GRAPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "net_sheet.h"

/* The nets of all sheets. A node of the graph is a net of the netlist, or a net
 * of one use of a sheet file. The netlist, the global names and the ports join
 * them. Two nets that KiCad does not connect can be one net here. */
enum {
    CP_GRAPH_MAX_NODES = 524288,
    CP_GRAPH_MAX_NAMES = 524288
};

/* A local name joins only a global name or the member of a bus with the same text.
 * An alias is a name that is global if the project has bus aliases. */
typedef enum {
    CP_GRAPH_GLOBAL = 0,
    CP_GRAPH_ALIAS = 1,
    CP_GRAPH_LOCAL = 2
} CpGraphReach;

typedef struct {
    uint64_t hash;
    uint32_t node;
    uint32_t reach;
} CpGraphName;

typedef struct {
    uint32_t above[CP_GRAPH_MAX_NODES];
    size_t node_count;
    /* The first node of each sheet. */
    size_t base[CP_SNAP_MAX_SHEETS];
    /* The nets of one sheet file, from one. */
    uint32_t compact[CP_RV_MAX_DRIVERS];
    size_t compact_count;
    CpGraphName names[CP_GRAPH_MAX_NAMES];
    size_t name_order[CP_GRAPH_MAX_NAMES];
    size_t name_count;
    size_t component_order[CP_SNAP_MAX_COMPONENTS];
    size_t pin_order[CP_SNAP_MAX_PINS];
    /* Join also the labels of all sheets that have the text of a global name. A
     * rule of KiCad is about these labels. Join also a bus with the names of its
     * members. */
    bool locals;
    /* The project has bus aliases. */
    bool aliases;
    /* There are more nets than the limit, or a sheet cannot be read. */
    bool lost;
} CpNetGraph;

void cp_graph_start(CpNetGraph *graph, const CpSnapshot *snapshot);
/* Number the nets of a sheet file that an object of these kinds uses, after
 * cp_rv_follow. The same file gives the same numbers again. */
void cp_graph_number(CpNetGraph *graph, const CpNetSheet *x, unsigned kinds);
/* Add the nets of one use of the file. */
void cp_graph_add(CpNetGraph *graph, const CpNetSheet *x);
void cp_graph_join(CpNetGraph *graph, uint32_t left, uint32_t right);
/* Names with one hash are one net. */
void cp_graph_add_name(CpNetGraph *graph, uint64_t hash, uint32_t node,
                       CpGraphReach reach);
/* The hash of a name for all sheets. */
uint64_t cp_graph_global(const char *name);
/* Join the nets with one name, after the last sheet. */
void cp_graph_finish(CpNetGraph *graph);
/* The node of an object of a numbered kind. */
uint32_t cp_graph_node(const CpNetGraph *graph, const CpNetSheet *x,
                       size_t node);
uint32_t cp_graph_top(CpNetGraph *graph, uint32_t node);

#endif
