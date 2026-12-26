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
    CP_GERBER_MAX_HITS = 65536,
    /* A distance that is not larger is a contact. It is above the error of an
     * arc, and no board has such a gap. */
    CP_GERBER_TOUCH_NM = 500
};

/* The steps of all searches of one check. Many objects at one place need the
 * square of their number, so there must be an end. See docs/fabrication-check.md
 * for the largest number that a real board needed. */
#define CP_GERBER_MAX_STEPS 1000000000ULL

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
    /* The number of the last query that found each object. */
    uint32_t seen[CP_GERBER_MAX_OBJECTS];
    uint32_t query;
    /* The steps since the start of the check. incomplete stays true after a
     * search that did not find everything. */
    uint64_t steps;
    uint64_t step_limit;
    bool incomplete;
} CpGerberGrid;

/* Two edges of different objects in one cell, or done. */
typedef struct {
    size_t cell;
    size_t i;
    size_t j;
    uint32_t a;
    uint32_t b;
} CpGerberPairs;

/* The objects that a query found. */
typedef struct {
    uint32_t objects[CP_GERBER_MAX_HITS];
    size_t count;
} CpGerberHits;

/* A thick line: a hole, a slot or one point. */
typedef struct {
    CpGerberPoint a;
    CpGerberPoint b;
    int32_t radius;
} CpGerberProbe;

/* Start a check of the objects in store. The number of steps continues in each
 * new grid. */
void cp_gerber_grid_init(CpGerberGrid *grid, const CpGerberStore *store);
/* Count steps. Return false when there are too many: then the check must stop
 * and must not report what it did not find. */
bool cp_gerber_step(CpGerberGrid *grid, uint64_t steps);
/* Put the edges of the objects [first, end) in the grid. Two edges that are
 * not farther apart than margin share at least one cell. Return false when the
 * grid has too many entries. */
bool cp_gerber_grid_build(CpGerberGrid *grid, const CpGerberStore *store,
                          size_t first, size_t end, int32_t margin);
void cp_gerber_pairs_start(CpGerberPairs *pairs);
/* The same pair can come more than one time, once for each shared cell. After
 * too many steps there are no more pairs, and the grid is incomplete. */
bool cp_gerber_pairs_next(CpGerberGrid *grid, CpGerberPairs *pairs);
/* The distance between the two thick edges in nanometres. It is negative when they
 * overlap. It does not see that one area is complete inside another. It counts its
 * steps. After too many of them, the gap is very large. */
double cp_gerber_pair_gap(CpGerberGrid *grid, const CpGerberPairs *pairs);
/* Find each object that is not farther than distance from the probe. distance
 * must not be larger than the margin of the grid. The grid is incomplete when
 * an object is missing. */
void cp_gerber_find(CpGerberGrid *grid, const CpGerberProbe *probe,
                    int32_t distance, CpGerberHits *hits);
/* The gap between two probes: negative when they overlap. */
double cp_gerber_probe_distance(const CpGerberProbe *left, const CpGerberProbe *right);
/* The gap between a probe and one object: negative when they overlap. It counts
 * its steps. After too many of them, the grid is incomplete and the gap is very
 * large. */
double cp_gerber_probe_gap(CpGerberGrid *grid, const CpGerberProbe *probe, uint32_t object);
/* The least width of material around a probe that is inside one shape of the
 * object. The result is negative when the probe is not inside. A long probe that
 * crosses a shape with a notch is measured at 65 points. It counts its steps in
 * the same way, and the result is then negative. */
double cp_gerber_probe_ring(CpGerberGrid *grid, const CpGerberProbe *probe, uint32_t object);

#endif
