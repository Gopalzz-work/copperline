#ifndef COPPERLINE_GERBER_GRID_H
#define COPPERLINE_GERBER_GRID_H

#include "gerber_store.h"

/* A search grid over the edges of the shapes, so that a check compares only
 * shapes that are near each other. */
enum {
    CP_GERBER_GRID_SIDE = 512,
    CP_GERBER_GRID_CELLS = CP_GERBER_GRID_SIDE * CP_GERBER_GRID_SIDE,
    CP_GERBER_GRID_ENTRIES = 4194304,
    CP_GERBER_GRID_MIN_CELL_NM = 200000,
    CP_GERBER_MAX_HITS = 512,
    /* A distance that is not larger is a contact. It is above the error of an
     * arc, and no board has such a gap. */
    CP_GERBER_TOUCH_NM = 500
};

typedef struct {
    const CpGerberStore *store;
    size_t first;
    size_t end;
    int32_t margin;
    int64_t left;
    int64_t bottom;
    int64_t cell;
    size_t columns;
    size_t rows;
    /* The entries of cell i start at starts[i] and end at starts[i + 1]. An
     * entry is the first point of an edge. */
    uint32_t starts[CP_GERBER_GRID_CELLS + 1];
    uint32_t entries[CP_GERBER_GRID_ENTRIES];
    /* Work data of one point query. */
    unsigned char inside[CP_GERBER_MAX_SHAPES];
} CpGerberGrid;

/* Two edges of different objects in one cell, or done. */
typedef struct {
    size_t cell;
    size_t i;
    size_t j;
    uint32_t a;
    uint32_t b;
} CpGerberPairs;

/* The objects that a query found. full means that some are missing. */
typedef struct {
    uint32_t objects[CP_GERBER_MAX_HITS];
    size_t count;
    bool full;
} CpGerberHits;

/* A thick line: a hole, a slot or one point. */
typedef struct {
    CpGerberPoint a;
    CpGerberPoint b;
    int32_t radius;
} CpGerberProbe;

/* Put the edges of the objects [first, end) in the grid. Two edges that are
 * not farther apart than margin share at least one cell. Return false when the
 * grid has too many entries. */
bool cp_gerber_grid_build(CpGerberGrid *grid, const CpGerberStore *store,
                          size_t first, size_t end, int32_t margin);
void cp_gerber_pairs_start(CpGerberPairs *pairs);
/* The same pair can come more than one time, once for each shared cell. */
bool cp_gerber_pairs_next(const CpGerberGrid *grid, CpGerberPairs *pairs);
/* The distance between the thick edges in nanometres. It is negative when they
 * overlap. It does not see that one area is complete inside another. */
double cp_gerber_edge_gap(const CpGerberStore *store, uint32_t a, uint32_t b);
/* Find each object that is not farther than distance from the probe. distance
 * must not be larger than the margin of the grid. */
void cp_gerber_find(CpGerberGrid *grid, const CpGerberProbe *probe,
                    int32_t distance, CpGerberHits *hits);
/* The gap between two probes: negative when they overlap. */
double cp_gerber_probe_distance(const CpGerberProbe *left, const CpGerberProbe *right);
/* The gap between a probe and one object: negative when they overlap. */
double cp_gerber_probe_gap(const CpGerberStore *store, const CpGerberProbe *probe,
                           uint32_t object);
/* The least width of material around a probe that is inside one shape of the
 * object. The result is negative when the probe is not inside. */
double cp_gerber_probe_ring(const CpGerberStore *store, const CpGerberProbe *probe,
                            uint32_t object);

#endif
