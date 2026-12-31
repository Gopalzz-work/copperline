#ifndef COPPERLINE_SCHEM_OVERVIEW_H
#define COPPERLINE_SCHEM_OVERVIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "schem.h"

/* The functional blocks of one overview sheet, the connections between them and
 * their order. This part has no coordinates. A block is a child sheet, or the
 * ports of the overview sheet itself. The directions come from the pin types of
 * the part records only. */
enum {
    CP_OVERVIEW_MAX_BLOCKS = CP_SCHEM_MAX_SHEETS + 2,
    CP_OVERVIEW_MAX_PINS = 4096,
    /* The number of edges that one search for an order examines. */
    CP_OVERVIEW_ORDER_BUDGET = 40000000
};

typedef enum {
    CP_BLOCK_SHEET = 0,
    CP_BLOCK_PORTS_IN = 1,
    CP_BLOCK_PORTS_OUT = 2
} CpOverviewBlockKind;

/* instance is the child sheet. column is the place in the order. */
typedef struct {
    CpOverviewBlockKind kind;
    size_t instance;
    unsigned stated;
    size_t column;
    size_t pin_start;
    size_t pin_count;
} CpOverviewBlock;

/* How an end of a net can be its source. The sources of a net are the ends with
 * the highest rank. An end with inputs only is never a source. */
typedef enum {
    /* No pin. */
    CP_RANK_NONE = 0,
    CP_RANK_INPUT,
    /* A pin that is not an input, together with an input. */
    CP_RANK_MIXED,
    /* No input and no pin that drives. */
    CP_RANK_PASSIVE,
    CP_RANK_DRIVER
} CpOverviewRank;

/* One pin of a block. index is the position for cp_layout_sheet_pin, or 0 for
 * a port of the overview. net is a local net of the overview, and name is the
 * local net that has the name of the pin. source is true if the signal leaves
 * the block here. next is the next pin of the same net. */
typedef struct {
    size_t block;
    size_t index;
    size_t net;
    size_t name;
    CpOverviewRank rank;
    bool source;
    int next;
} CpOverviewPin;

/* The ends of a net on the overview: pins of blocks, and part_pins pins of the
 * parts of the overview itself. rank is the highest rank of an end.
 * known is true if at least one end is a source and one is not. */
typedef struct {
    int first;
    size_t pin_count;
    bool power;
    CpOverviewRank rank;
    bool known;
    size_t part_pins;
} CpOverviewNet;

typedef struct {
    const CpSchematic *design;
    size_t sheet;
    CpOverviewBlock blocks[CP_OVERVIEW_MAX_BLOCKS];
    size_t block_count;
    CpOverviewPin pins[CP_OVERVIEW_MAX_PINS];
    size_t pin_count;
    /* The index is a local net of the sheet, less its first net. */
    CpOverviewNet nets[CP_CIRCUIT_MAX_NETS];
    /* The block in each column. */
    size_t order[CP_OVERVIEW_MAX_BLOCKS];
    bool order_complete;
} CpOverview;

/* How the drawing shows a net between two or more ends. A lane is a wire above
 * or below the blocks. The last four are labels at each end, with the reason:
 * a part of the overview has the net, the blocks are in more than one row, too
 * many lanes, or no paper that is large enough. */
typedef enum {
    CP_ROUTE_NONE = 0,
    CP_ROUTE_STRAIGHT = 1,
    CP_ROUTE_POWER = 2,
    CP_ROUTE_FORWARD = 3,
    CP_ROUTE_FEEDBACK = 4,
    CP_ROUTE_PART = 5,
    CP_ROUTE_ROWS = 6,
    CP_ROUTE_LANES = 7,
    CP_ROUTE_PAPER = 8
} CpOverviewRoute;

/* True if the sheet has a child sheet. */
bool cp_overview_wanted(const CpSchematic *design, size_t sheet);
/* The part that the pin index describes: the one of the plan, or else the part
 * with the most connected pins and at least one pin that is not passive. NONE
 * without such a part. stated is true for the one of the plan. */
int cp_overview_controller(const CpSchematic *design, bool *stated);
/* Collect the blocks and connections, and select the order. */
bool cp_overview_build(const CpSchematic *design, size_t sheet,
                       CpOverview *overview, CpSchemError *error);
/* Set the order and the columns. order_complete is false if the search stopped
 * at its budget. */
void cp_overview_select_order(CpOverview *overview);
/* True if the component is in this instance or below it. */
bool cp_overview_inside(const CpSchematic *design, size_t component,
                        size_t instance);
/* The type that the part record gives to a pin of the graph. */
CpPinType cp_overview_pin_type(const CpSchematic *design, size_t pin);
/* True if this pin of a part on the overview sheet is a source of the net. */
bool cp_overview_part_source(const CpSchematic *design,
                             const CpOverviewNet *net, size_t pin);
/* True if a pin of the net is a supply pin, or if the net has a power flag. */
bool cp_overview_power_net(const CpSchematic *design, size_t net);

/* How the last layout of its sheet shows a local net. NONE for a net that has
 * no path between two ends. */
CpOverviewRoute cp_overview_route(size_t net);
/* False if the search for the order of this sheet stopped at its budget. */
bool cp_overview_order_complete(size_t sheet);

#endif
