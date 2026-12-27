#ifndef COPPERLINE_CALC_COPPER_NET_H
#define COPPERLINE_CALC_COPPER_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A network of conductances: the equations of a direct current in copper and of
 * a constant heat flow are both one. The potential of the ground is 0.
 *
 *     cp_net_clear, cp_net_link for each conductance, cp_net_prepare,
 *     then cp_net_solve for each set of currents. */

enum {
    CP_NET_MAX_NODES = 262144,
    CP_NET_ALL_NODES = 458752, /* Together with the coarse levels. */
    CP_NET_MAX_LINKS = 1048576,
    CP_NET_ALL_ENTRIES = 3670016,
    CP_NET_MAX_LEVELS = 16,
    CP_NET_DIRECT = 64, /* A level of this size is solved directly. */
    CP_NET_MAX_STEPS = 400
};

/* The node with the potential 0. */
#define CP_NET_GROUND UINT32_MAX

typedef struct {
    uint32_t a;
    uint32_t b;
    float conductance;
} CpNetLink;

typedef struct {
    uint32_t to;
    float conductance;
} CpNetEntry;

/* Nodes of a level are numbered from 0. Their data starts at first_node. */
typedef struct {
    uint32_t first_node;
    uint32_t node_count;
    uint32_t first_entry;
    uint32_t entry_count;
} CpNetLevel;

typedef struct {
    CpNetLink links[CP_NET_MAX_LINKS];
    CpNetEntry entries[CP_NET_ALL_ENTRIES];
    CpNetLevel levels[CP_NET_MAX_LEVELS];
    uint32_t row[CP_NET_ALL_NODES];
    uint32_t row_size[CP_NET_ALL_NODES];
    uint32_t group[CP_NET_ALL_NODES]; /* The node in the next level. */
    uint32_t mark[CP_NET_MAX_NODES];
    double ground[CP_NET_ALL_NODES];
    double diagonal[CP_NET_ALL_NODES];
    double x[CP_NET_ALL_NODES];
    double b[CP_NET_ALL_NODES];
    double residual[CP_NET_ALL_NODES];
    double step[CP_NET_MAX_NODES]; /* Also the sums of parallel links. */
    double flow[CP_NET_MAX_NODES];
    double factor[CP_NET_DIRECT * CP_NET_DIRECT];
    uint32_t link_count;
    uint32_t used_links; /* Of the full network. */
    uint32_t level_count;
    uint32_t steps; /* Of the last solution. */
    bool direct;    /* The last level has a factor. */
    bool full;      /* A link did not fit. */
} CpNet;

void cp_net_clear(CpNet *net);
/* Add a conductance between two nodes, or between a node and CP_NET_GROUND. One
 * that is not positive has no effect. */
void cp_net_link(CpNet *net, uint32_t a, uint32_t b, double conductance);
/* False if the network is too large. */
bool cp_net_prepare(CpNet *net, uint32_t node_count);
/* True if there is a path from the node to the ground. A node without one has
 * no potential: its solution is 0. */
bool cp_net_connected(const CpNet *net, uint32_t node);
/* Find the potential of each node for the current into each node. A current into
 * a node without a path to the ground has no effect. False if the solution did
 * not converge. */
bool cp_net_solve(CpNet *net, const double *current, double *potential);

#endif
