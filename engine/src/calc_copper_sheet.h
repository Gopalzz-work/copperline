#ifndef COPPERLINE_CALC_COPPER_SHEET_H
#define COPPERLINE_CALC_COPPER_SHEET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "calc_copper_net.h"
#include "calc_copper_shape.h"
#include "calc_copper_tree.h"

/* A flow in a stack of thin sheets: the current in the copper of a net, or the
 * heat in a board. Two networks enclose the exact solution:
 *
 * - CP_SHEET_BEST conducts at least as well as the board. Its potentials are
 *   linear in each triangle, and each square that touches copper is copper.
 * - CP_SHEET_WORST conducts at most as well. Its flow has no gaps, and only a
 *   square that is fully copper is copper.
 *
 * So the power, and with it each resistance, is between the two. The squares
 * become smaller where the two differ until the range is small enough. */

typedef enum {
    CP_SHEET_BEST = 0,
    CP_SHEET_WORST = 1,
    CP_SHEET_KINDS = 2
} CpSheetKind;

enum {
    CP_SHEET_MAX_TERMINALS = 64,
    CP_SHEET_MAX_CONTACTS = 16384,
    CP_SHEET_MAX_JOINTS = 65536, /* One for each contact and layer. */
    CP_SHEET_BEST_SLOTS = CP_TREE_POINTS,
    CP_SHEET_WORST_SLOTS = 8,
    CP_SHEET_MAX_ROUNDS = 64,
    CP_SHEET_SPOTS = 4,
    CP_SHEET_MIN_WINDOW_NM = 1000,
    CP_LOCAL_BANDS = 4096,
    CP_LOCAL_ENTRIES = 1 << 20
};

#define CP_SHEET_NO_TERMINAL UINT32_MAX

/* Each pair has the value for CP_SHEET_BEST and then for CP_SHEET_WORST. */
typedef struct {
    double copper[CP_SHEET_KINDS];  /* Sheet conductance of the copper. */
    double base[CP_SHEET_KINDS];    /* Sheet conductance of the board material. */
    double down[CP_SHEET_KINDS];    /* To the next layer, for each m2. */
    double surface[CP_SHEET_KINDS]; /* To the ground, for each m2. */
    double gap[CP_SHEET_KINDS];     /* Distance to the next layer, in m. */
} CpSheetLayer;

/* An area with one potential: a pad with its solder, or a plated hole. */
typedef struct {
    CpCopperShape area; /* Its layer has no meaning. */
    uint8_t top;
    uint8_t bottom;
    uint32_t terminal; /* Or CP_SHEET_NO_TERMINAL for a via, which is a disc. */
    double barrel[CP_SHEET_KINDS]; /* Conductance of the hole for a length of
                                      1 m. A terminal joins its layers fully. */
} CpSheetContact;

typedef struct {
    double flow; /* Into the sheets. */
    bool ground; /* The potential is 0. */
} CpSheetTerminal;

/* A square with the same source everywhere. */
typedef struct {
    CpBoardPoint at; /* The corner with the lower coordinates. */
    int32_t size;
    uint32_t layer;
    double flow;
} CpSheetPatch;

typedef struct {
    CpCopperDrawing drawing;
    const CpSheetLayer *layers;
    uint32_t layer_count;
    const CpSheetContact *contacts;
    uint32_t contact_count;
    const CpSheetTerminal *terminals;
    uint32_t terminal_count;
    const CpSheetPatch *patches;
    uint32_t patch_count;
    CpSheetPatch *losses; /* Receives the power in each square, or NULL. */
    uint32_t loss_capacity;
    bool board;         /* All layers fill the area of the board. */
    int32_t edge_nm;    /* Largest distance to the drawn edge. */
    int32_t window_nm;  /* The side of the squares for the mean density. */
    double target;      /* Stop at this relative range of the power. */
    uint32_t max_cells;
} CpSheetProblem;

typedef enum {
    CP_SHEET_SOLVED = 0,
    CP_SHEET_INVALID = 1,       /* A number or a size is not usable. */
    CP_SHEET_OPEN = 2,          /* A terminal has no path to the ground. */
    CP_SHEET_UNBOUNDED = 3,     /* There is a path, but no upper limit. */
    CP_SHEET_TOO_LARGE = 4,
    CP_SHEET_NOT_CONVERGED = 5,
    CP_SHEET_BESIDE = 6         /* A hole touches no copper, or copper is beside the
                                   board. It would be ignored. */
} CpSheetStatus;

typedef struct {
    double low;
    double high;
    CpBoardPoint at;
    uint32_t layer;
    bool found;
    bool settled; /* Of a density: the squares are small enough at each place that
                     can have it. */
    double thin;  /* The highest density that narrow copper can have in a place where the
                     squares are too large to show it. 0 if it is not above high. */
} CpSheetPeak;

typedef struct {
    CpSheetStatus status;
    uint32_t terminal; /* The one without a path, or CP_SHEET_NO_TERMINAL. */
    double power[CP_SHEET_KINDS]; /* The lower and the upper limit. */
    double low[CP_SHEET_MAX_TERMINALS]; /* Potential of each terminal. */
    double high[CP_SHEET_MAX_TERMINALS];
    /* The highest flow for each metre of width in a layer. An estimate. */
    CpSheetPeak density[CP_COPPER_MAX_LAYERS];
    CpSheetPeak potential; /* The highest one. An estimate. */
    CpSheetPeak barrel;    /* The flow in the hole that has the most for each
                              part of its plating. An estimate. */
    uint32_t barrel_contact;
    int32_t window_nm; /* The side of the squares that was used. */
    uint32_t loss_count;
    uint32_t cells;
    uint32_t rounds;
} CpSheetResult;

/* The flow density in a square, and its square, both times the area. */
typedef struct {
    double flow[CP_SHEET_KINDS];
    double square[CP_SHEET_KINDS];
} CpSheetTile;

/* A range of potentials. It is empty if low is higher than high. */
typedef struct {
    float low;
    float high;
} CpSheetSpan;

/* The places of a layer where the squares must be smaller to know the highest
 * density. */
typedef struct {
    CpBoardPoint at[CP_SHEET_SPOTS];
    uint32_t count;
    double most;       /* The highest sum of both networks in a window. */
    double upper;      /* The highest upper limit in a window, within a margin. */
    CpBoardPoint top;  /* The place of that window. */
    bool moved;        /* The first of them is the highest place. */
    CpBoardPoint last; /* The last highest place that got small squares. */
    bool settled;      /* There is such a place. */
} CpSheetSpots;

/* A side of a polygon, a track or a disc. The numbers of the contacts follow those of the
 * shapes. */
typedef struct {
    uint32_t shape;
    uint32_t edge;
    uint32_t band; /* The first band of the line. */
} CpLocalEntry;

/* The entries of all layers in bands of the same height. */
typedef struct {
    CpLocalEntry entries[CP_LOCAL_ENTRIES];
    uint32_t band_end[CP_LOCAL_BANDS]; /* A band starts at the end of the one before it. */
    uint32_t band_count;
    double low;
    double height;
} CpLocalIndex;

typedef struct {
    CpTree tree;
    CpShapeWork shapes;
    CpLocalIndex local;
    CpNet net;
    CpSheetContact contacts[CP_SHEET_MAX_CONTACTS]; /* For the caller. */
    /* The node of each slot, for this layer, the next and the one before. */
    uint32_t worst[3][CP_TREE_MAX_CELLS * CP_SHEET_WORST_SLOTS];
    uint32_t best[2][CP_TREE_MAX_CELLS * CP_SHEET_BEST_SLOTS];
    float share[CP_TREE_MAX_CELLS * CP_SHEET_WORST_SLOTS]; /* Area in m2. */
    double heat[CP_TREE_MAX_CELLS];
    double error[CP_TREE_MAX_CELLS]; /* Range of the power from each cell. */
    CpSheetTile tiles[CP_TREE_MAX_CELLS];
    float thin[CP_TREE_MAX_CELLS]; /* The field that narrow copper in a square can have,
                                      or 0. */
    uint64_t examined[CP_TREE_MAX_CELLS]; /* One bit for each layer: narrow has an answer. */
    uint64_t narrow[CP_TREE_MAX_CELLS];   /* Narrow copper can go through the square. */
    uint32_t group[CP_TREE_MAX_CELLS];    /* Squares that narrow copper can connect. */
    CpSheetSpan group_span[CP_SHEET_KINDS][CP_TREE_MAX_CELLS]; /* The potentials around them. */
    bool group_known[CP_TREE_MAX_CELLS]; /* A square without a group has its range. */
    double strongest;              /* The highest field in all layers. */
    CpSheetSpots spots[CP_COPPER_MAX_LAYERS];
    int32_t window_nm;
    double current[CP_NET_MAX_NODES];
    double solution[CP_SHEET_KINDS][CP_NET_MAX_NODES];
    double unit[CP_NET_MAX_NODES];
    uint32_t joint[CP_SHEET_MAX_CONTACTS]; /* First joint of each contact. */
    uint32_t parent[CP_SHEET_MAX_JOINTS];
    uint32_t owner[CP_SHEET_MAX_JOINTS]; /* The contact of each joint. */
    /* Two different joints that meet in a square of CP_SHEET_BEST, or twice the
     * same number. */
    uint32_t meeting[CP_TREE_MAX_CELLS][2];
    /* Potentials of CP_SHEET_WORST near a point and near a square in this layer. */
    CpSheetSpan point_span[CP_TREE_MAX_CELLS * CP_SHEET_BEST_SLOTS];
    CpSheetSpan cell_span[CP_TREE_MAX_CELLS];
    /* The largest difference of these potentials near a square that is copper only in
     * CP_SHEET_BEST. */
    float apart[CP_TREE_MAX_CELLS];
    uint32_t joint_node[CP_SHEET_KINDS][CP_SHEET_MAX_JOINTS];
    bool joint_used[CP_SHEET_KINDS][CP_SHEET_MAX_JOINTS]; /* It has a cell. */
    uint32_t joint_count;
    uint32_t first_node[CP_SHEET_KINDS]; /* After the nodes of the joints. */
    uint32_t node_count;
    bool lost; /* A patch is outside the sheets. */
    bool hopeful; /* CP_SHEET_WORST has each square that smaller squares can fill, */
    bool smallest; /* and also the ones that cannot be smaller. */
} CpSheetWork;

/* False if the lower limit of a power is above the upper limit by more than the
 * rounding. Then the solution is not usable. */
bool cp_sheet_in_order(double best, double worst);
void cp_sheet_solve(CpSheetWork *work, const CpSheetProblem *problem,
                    CpSheetResult *result);

#endif
