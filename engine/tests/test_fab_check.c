/* Tests of the complete fabrication check that need its work data: the origin of
 * the netlist, and results after the last step of the searches.
 * Usage: copperline-fab-check-tests <fixtures/fab directory> <profiles directory> */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/fab.h"

enum { PATH = 1024, PITCH = 2540000, LIMITS = 16, POSITION = 2600 };

static int failures = 0;
static CpFabWork work;
static CpFabResults full;
static uint32_t random_state = 71U;
/* The pads of the next copper are round: one point with a radius. */
static bool round_pads = false;
/* The angle of the other pads in degrees. */
static int pad_turn = 0;

static void check(bool ok, const char *label, const char *detail)
{
    if (!ok) {
        failures++;
        printf("FAIL %s: %s\n", label, detail);
    }
}

static size_t random_to(size_t limit)
{
    random_state = (random_state * 1664525U) + 1013904223U;
    return (size_t)(random_state >> 8U) % limit;
}

/* A regular grid of holes. The netlist is relative to the drill origin. */
typedef struct {
    size_t columns;
    size_t rows;
    CpGerberPoint origin;
    /* Each hole with this number modulo skip is not in the drill files, or 0. */
    size_t skip;
    size_t phase;
    bool mixed;
    /* The grid has pads without a hole, on this copper layer, or 0. */
    size_t surface;
} Grid;

static int by_x(const void *left, const void *right)
{
    int32_t a = work.drills.holes[*(const uint32_t *)left].a.x;
    int32_t b = work.drills.holes[*(const uint32_t *)right].a.x;
    return a < b ? -1 : (int)(a > b);
}

/* Add the flash of a pad to the copper layer 1 or 2. */
static void add_flash(size_t layer, CpGerberPoint at)
{
    static const int32_t corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    CpGerberObject object = {0};
    object.kind = CP_GERBER_FLASH;
    object.function = CP_GERBER_FUNCTION_SMD_PAD;
    object.a = at;
    object.b = at;
    bool added = (bool)(cp_gerber_add_object(&work.store, &object)
                        && cp_gerber_add_shape(&work.store, !round_pads, round_pads ? 500000 : 0));
    double cosine = cos((double)pad_turn * 3.14159265358979323846 / 180.0);
    double sine = sin((double)pad_turn * 3.14159265358979323846 / 180.0);
    for (size_t i = 0U; i < (round_pads ? 1U : 4U); ++i) {
        double x = round_pads ? 0.0 : 500000.0 * (double)corners[i][0];
        double y = round_pads ? 0.0 : 400000.0 * (double)corners[i][1];
        CpGerberPoint corner = {at.x + (int32_t)lround(x * cosine - y * sine),
                                at.y + (int32_t)lround(x * sine + y * cosine)};
        added = (bool)(added && cp_gerber_add_point(&work.store, corner));
    }
    cp_gerber_end_object(&work.store);
    check(added, "copper of the test", "too many pads");
    work.layers[0].end = layer == 1U ? work.store.object_count : work.layers[0].end;
    work.layers[1].first = work.layers[0].end;
    work.layers[1].end = work.store.object_count;
}

static void clear_copper(void)
{
    cp_gerber_store_init(&work.store);
    work.layer_count = 2U;
    for (size_t i = 0U; i < 2U; ++i) {
        work.layers[i].first = 0U;
        work.layers[i].end = 0U;
    }
}

static void make_grid(const Grid *grid)
{
    clear_copper();
    size_t total = grid->columns * grid->rows;
    work.netlist.count = total;
    work.netlist_ready = true;
    work.drills.count = 0U;
    for (size_t i = 0U; i < total; ++i) {
        CpFabPoint point = {{0, 0}, 0U, 0U, 0U, 0U, 1000000, 0U, 0U, 0U, true, false};
        CpDrillHole hole = {{0, 0}, {0, 0}, 1000000, 0U, 1U, 2U, true, false};
        point.at.x = (int32_t)(i % grid->columns) * (int32_t)PITCH;
        point.at.y = (int32_t)(i / grid->columns) * (int32_t)PITCH;
        hole.a.x = point.at.x + grid->origin.x;
        hole.a.y = point.at.y + grid->origin.y;
        hole.b = hole.a;
        /* The netlist has rounded positions. */
        point.at.x += (int32_t)random_to(2000U) - 1000;
        point.at.y += (int32_t)random_to(2000U) - 1000;
        bool kept = (bool)(grid->skip == 0U || i % grid->skip != grid->phase);
        point.drill = grid->surface > 0U ? 0 : point.drill;
        point.side = (uint16_t)grid->surface;
        work.netlist.points[i] = point;
        if (kept && grid->surface > 0U) {
            add_flash(grid->surface, hole.a);
        } else if (kept) {
            work.drills.holes[work.drills.count] = hole;
            work.drills.count++;
        }
    }
    for (size_t i = total; i > 1U && grid->mixed; --i) {
        size_t other = random_to(i);
        CpFabPoint point = work.netlist.points[i - 1U];
        work.netlist.points[i - 1U] = work.netlist.points[other];
        work.netlist.points[other] = point;
    }
}

static void order_holes(void)
{
    for (size_t i = 0U; i < work.drills.count; ++i) {
        work.hole_order[i] = (uint32_t)i;
    }
    qsort(work.hole_order, work.drills.count, sizeof work.hole_order[0], by_x);
}

static bool finds_origin(CpGerberPoint origin)
{
    order_holes();
    cp_gerber_grid_init(&work.grid, &work.store);
    cp_fab_align_netlist(&work);
    return (bool)(labs((long)work.netlist_origin.x - origin.x) <= (long)POSITION
                  && labs((long)work.netlist_origin.y - origin.y) <= (long)POSITION);
}

/* A board that has only this setup. */
static void give_board(CpBoardOther *other, const char *text)
{
    size_t len = strlen(text);
    other->source.start = 0U;
    other->source.end = (uint32_t)len;
    other->type.start = 1U;
    other->type.len = 5U;
    other->footprint = CP_BOARD_NONE;
    work.board.text = text;
    work.board.len = len;
    work.board.others = other;
    work.board.counts.others = 1U;
    work.has_board = true;
}

static void check_grid(const Grid *grid, const char *label)
{
    char detail[160];
    make_grid(grid);
    cp_fab_results_init(&work.results);
    /* Pads without a hole and without a name show the origin only if none is missing. */
    bool unknown = (bool)(grid->surface > 0U && grid->skip > 0U);
    bool right = (bool)(finds_origin(grid->origin) || (unknown && !work.netlist_ready));
    (void)snprintf(detail, sizeof detail, "%zu x %zu skip %zu phase %zu: %ld %ld, %llu steps",
        grid->columns, grid->rows, grid->skip, grid->phase, (long)work.netlist_origin.x,
        (long)work.netlist_origin.y, (unsigned long long)work.grid.steps);
    check(right, label, detail);
    /* The alignment must leave most steps to the other searches. */
    check(work.grid.steps < CP_GERBER_MAX_STEPS / 4U && !work.grid.incomplete, "steps of the origin",
          detail);
}

/* An origin that is wrong by one row agrees with most holes of a grid. */
static void test_grid_origin(void)
{
    static const size_t sizes[][2] = {{37U, 26U}, {26U, 37U}, {64U, 65U}, {2U, 20U}, {1U, 3U},
                                      {120U, 120U}};
    work.has_board = false;
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        /* The largest grid takes the most time. */
        for (size_t round = 0U; round < 8U; round += sizes[i][0] > 100U ? 4U : 1U) {
            Grid grid = {sizes[i][0], sizes[i][1], {100000000, -172040000}, 0U, 0U,
                         (bool)(round % 2U == 1U), round < 4U ? 0U : 1U + (round % 2U)};
            grid.origin.x += (int32_t)random_to(40000000U);
            grid.origin.y = round % 4U < 2U ? grid.origin.y : 0;
            check_grid(&grid, "origin of a grid");
        }
    }
    /* Holes are missing. In the last rounds, one of them is at each corner. */
    for (size_t round = 0U; round < 24U; round += round < 12U ? 1U : 3U) {
        size_t kind = round % 12U;
        Grid grid = {37U, 26U, {PITCH, 3 * (int32_t)PITCH}, 37U + kind, random_to(37U),
                     (bool)(round % 2U == 1U), round < 12U ? 0U : 1U + (round % 2U)};
        grid.phase = kind < 9U ? grid.phase : 0U;
        grid.skip = kind < 9U ? grid.skip : 961U / (kind - 8U);
        check_grid(&grid, "origin of a grid without some holes");
    }
}

/* All outer holes and the first holes of the list are missing, so no corner and
 * not each hole gives the origin. */
static void test_other_holes(void)
{
    const Grid grid = {15U, 15U, {90000000, -70000000}, 0U, 0U, false, 0U};
    make_grid(&grid);
    size_t kept = 0U;
    for (size_t i = 0U; i < work.netlist.count; ++i) {
        CpGerberPoint at = {(int32_t)random_to(10000U) * 10000, (int32_t)random_to(10000U) * 10000};
        bool outer = (bool)(at.x < 5000000 || at.x > 95000000 || at.y < 5000000 || at.y > 95000000);
        work.netlist.points[i].at = at;
        if (!outer && i > 8U) {
            CpDrillHole *hole = &work.drills.holes[kept];
            hole->a.x = at.x + grid.origin.x;
            hole->a.y = at.y + grid.origin.y;
            hole->b = hole->a;
            kept++;
        }
    }
    work.drills.count = kept;
    check(finds_origin(grid.origin), "origin", "a board without its outer holes");
}

/* The netlist has one hole without plating, and the drill files have two equal
 * ones. Only the pads say which of them it is. */
static void test_one_hole(void)
{
    Grid grid = {9U, 5U, {90000000, -70000000}, 0U, 0U, false, 1U};
    make_grid(&grid);
    CpFabPoint point = {{-9000000, 3000000}, 0U, 0U, 0U, 0U, 3200000, 0U, 0U, 0U, false, false};
    CpDrillHole hole = {{0, 0}, {0, 0}, 3200000, 0U, 1U, 2U, false, false};
    work.netlist.points[work.netlist.count] = point;
    work.netlist.count++;
    for (size_t i = 0U; i < 2U; ++i) {
        hole.a.x = point.at.x + grid.origin.x - (i == 0U ? 5000000 : 0);
        hole.a.y = point.at.y + grid.origin.y;
        hole.b = hole.a;
        work.drills.holes[i] = hole;
    }
    work.drills.count = 2U;
    check(finds_origin(grid.origin), "origin", "a board with one hole in the netlist");
    /* Without the copper files, the holes give the origin. */
    make_grid(&grid);
    for (size_t i = 0U; i < 5U; ++i) {
        point.at.x = (int32_t)(i * i) * 1500000;
        hole.a.x = point.at.x + grid.origin.x;
        hole.b = hole.a;
        work.netlist.points[work.netlist.count] = point;
        work.netlist.count++;
        work.drills.holes[i] = hole;
    }
    work.drills.count = 5U;
    work.layers[0].end = 0U;
    check(finds_origin(grid.origin), "origin", "a package without its copper files");
}

/* 40 points, the first ones with a hole. The copper of the other pads has an offset,
 * for all in one direction or for each second one. */
static void make_offset_pads(CpGerberPoint origin, size_t holes, bool all)
{
    clear_copper();
    work.drills.count = 0U;
    work.netlist.count = 40U;
    for (size_t i = 0U; i < 40U; ++i) {
        CpFabPoint point = {{0, 0}, 0U, 0U, 0U, 0U, 0, 0U, 0U, 1U, true, false};
        point.at.x = (int32_t)random_to(5000U) * 20000;
        point.at.y = (int32_t)random_to(5000U) * 20000;
        point.drill = i < holes ? 400000 : 0;
        CpGerberPoint at = {point.at.x + origin.x, point.at.y + origin.y};
        CpDrillHole hole = {at, at, 400000, 0U, 1U, 2U, true, false};
        at.x += all || i % 2U == 0U ? 300000 : 0;
        work.netlist.points[i] = point;
        if (i < holes) {
            work.drills.holes[work.drills.count] = hole;
            work.drills.count++;
        } else {
            add_flash(1U, at);
        }
    }
}

/* The copper of a pad can have an offset from its position. Then the holes give
 * the origin, or the drill origin of the board does. */
static void test_offset(void)
{
    static CpBoardOther other;
    char detail[80];
    for (size_t round = 0U; round < 24U; ++round) {
        size_t holes = round % 4U == 0U ? 0U : round % 4U + 1U;
        CpGerberPoint origin = {round % 2U == 0U ? 0 : 90000000, round % 2U == 0U ? 0 : -120000000};
        make_offset_pads(origin, holes, (bool)(round < 12U));
        if (holes == 0U) {
            give_board(&other, "(setup (aux_axis_origin 90 120))");
        }
        (void)snprintf(detail, sizeof detail, "pads with an offset, round %zu", round);
        check(finds_origin(origin), "origin", detail);
        check(work.grid.steps < CP_GERBER_MAX_STEPS / 100U, "steps of the origin", detail);
        work.has_board = false;
    }
}

/* Parts with two pads. The netlist and the copper have their names, and KiCad
 * rounds the positions of the netlist. */
typedef struct {
    size_t pads;
    CpGerberPoint origin;
    /* The offset of the copper, in one direction or in four. */
    int32_t offset;
    size_t direction;
    bool turned;
    /* Each pad has a hole, and the drill files have it. */
    bool drilled;
    bool kept;
    /* The pads are a regular grid with ten rows. */
    bool grid;
    /* The Gerber files have no names, and the outer pads are missing. */
    bool nameless;
    /* The first characters of all parts are equal, and the parts are mixed. */
    bool equal;
} Parts;

static const CpGerberPoint far_origin = {100000000, -140000000};

static int32_t rounded(int32_t nm)
{
    int32_t half = nm < 0 ? -(int32_t)CP_FAB_NETLIST_STEP_NM / 2 : (int32_t)CP_FAB_NETLIST_STEP_NM / 2;
    return (nm + half) / (int32_t)CP_FAB_NETLIST_STEP_NM * (int32_t)CP_FAB_NETLIST_STEP_NM;
}

/* The complete name of a part, or its first characters. */
static uint32_t part_name(const Parts *parts, size_t number, bool complete)
{
    char name[32];
    int len = snprintf(name, sizeof name, parts->equal ? "SWITCH%zu" : "U%zu-LONG", 100U + number);
    return cp_gerber_name(&work.store, name, complete ? (size_t)len : 6U);
}

static uint32_t pin_name(size_t number, bool complete)
{
    return cp_gerber_name(&work.store, number == 0U ? "100ABC" : "101ABC", complete ? 6U : 4U);
}

static void add_drilled(CpGerberPoint at)
{
    CpDrillHole hole = {at, at, 1000000, 0U, 1U, 2U, true, false};
    work.drills.holes[work.drills.count] = hole;
    work.drills.count++;
}

static void add_part_pad(const Parts *parts, size_t index)
{
    static const int32_t turns[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
    const int32_t *turn = turns[parts->turned ? index % 4U : parts->direction];
    CpGerberPoint at = {(int32_t)random_to(90000U) * 1000, (int32_t)random_to(90000U) * 1000};
    if (parts->grid) {
        size_t place = parts->equal ? index * 37U % parts->pads : index;
        at.x = (int32_t)(place / 10U) * (int32_t)PITCH;
        at.y = (int32_t)(place % 10U) * (int32_t)PITCH;
    }
    bool outer = (bool)(at.x < 9000000 || at.x > 81000000 || at.y < 9000000 || at.y > 81000000);
    CpFabPoint point = {{rounded(at.x), rounded(at.y)}, 0U, 0U, 0U, 0U, 0, 0U, 0U, 1U, true, false};
    point.part = part_name(parts, index / 2U, false);
    point.pin = pin_name(index % 2U, false);
    point.drill = parts->drilled ? 1000000 : 0;
    work.netlist.points[index] = point;
    at.x += parts->origin.x;
    at.y += parts->origin.y;
    if (parts->drilled && parts->kept) {
        add_drilled(at);
    }
    at.x += turn[0] * parts->offset;
    at.y += turn[1] * (parts->offset * 4 / 5);
    if (!parts->nameless || !outer) {
        add_flash(1U, at);
        CpGerberObject *pad = &work.store.objects[work.store.object_count - 1U];
        pad->part = parts->nameless ? 0U : part_name(parts, index / 2U, true);
        pad->pin = parts->nameless ? 0U : pin_name(index % 2U, true);
    }
}

static void make_parts(const Parts *parts)
{
    clear_copper();
    cp_fab_results_init(&work.results);
    work.drills.count = 0U;
    work.drills_ready = true;
    work.netlist.count = parts->pads;
    work.netlist_ready = true;
    /* The names do not have the order of the pads. */
    for (size_t i = parts->pads; i > 0U; --i) {
        (void)part_name(parts, i * 7U % parts->pads, false);
    }
    for (size_t i = 0U; i < parts->pads; ++i) {
        add_part_pad(parts, i);
    }
}

/* Add holes that have no name. The drill files have them at other places when moved
 * is not 0. */
static void add_vias(size_t count, int32_t moved)
{
    for (size_t i = 0U; i < count; ++i) {
        CpGerberPoint at = {(int32_t)random_to(90000U) * 1000, (int32_t)random_to(90000U) * 1000};
        CpFabPoint point = {{rounded(at.x), rounded(at.y)}, 0U, 0U, 0U, 0U, 1000000, 0U, 0U, 0U, true,
                            true};
        work.netlist.points[work.netlist.count] = point;
        work.netlist.count++;
        at.x += far_origin.x + moved * (int32_t)(i * i);
        at.y += far_origin.y;
        add_drilled(at);
    }
}

/* An offset of half of the pad puts its position on the edge of the copper. */
static void test_edge_offset(void)
{
    static CpBoardOther other;
    for (size_t round = 0U; round < 24U; ++round) {
        Parts parts = {.pads = 4U + 4U * (round / 2U), .origin = far_origin, .offset = 500000,
                       .direction = round / 2U % 4U, .turned = (bool)(round >= 12U)};
        make_parts(&parts);
        give_board(&other, "(setup (aux_axis_origin 100 140))");
        /* Without the board, nothing shows the origin of these pads exactly. */
        work.has_board = (bool)(round % 2U == 0U || !parts.turned);
        bool found = finds_origin(parts.origin);
        check(found == work.has_board, "origin", "position on the edge of the pad");
        check(work.netlist_ready == work.has_board, "netlist", "position on the edge of the pad");
        const CpFabCheckResult *result = &work.results.checks[CP_FAB_CONNECTIONS];
        check(result->reason == (work.has_board ? CP_FAB_CODE_NONE : CP_FAB_MISSING_INPUT),
              "reason", "position on the edge of the pad");
        work.has_board = false;
    }
}

/* Most pads have an offset, and the board has another drill origin now. Holes or
 * most pads without an offset show the origin, and else it is not known. */
static void test_unknown_origin(void)
{
    static CpBoardOther other;
    for (size_t round = 0U; round < 24U; ++round) {
        size_t kind = round % 4U;
        Parts parts = {.pads = 8U + 2U * round, .origin = far_origin, .offset = kind == 1U ? 0 : 450000,
                       .turned = (bool)(kind != 3U), .drilled = (bool)(kind == 2U), .kept = true};
        make_parts(&parts);
        /* The pads with one offset agree with a wrong origin, but the vias do not. */
        add_vias(kind == 3U ? 4U : 0U, 0);
        give_board(&other, "(setup (aux_axis_origin 70 90))");
        work.has_board = (bool)(round % 8U < 4U);
        bool known = (bool)(kind != 0U);
        check(finds_origin(parts.origin) == known, "origin", "another drill origin");
        check(work.netlist_ready == known, "netlist", "another drill origin");
        /* The mean of many points is better than one rounded position. */
        check((bool)(kind == 0U || kind == 3U || round < 8U
                     || (labs((long)work.netlist_origin.x - parts.origin.x) < 700L
                         && labs((long)work.netlist_origin.y - parts.origin.y) < 700L)),
              "mean", "another drill origin");
        check((bool)(known || work.results.checks[CP_FAB_DRILL].reason == CP_FAB_MISSING_INPUT),
              "reason", "another drill origin");
        work.has_board = false;
    }
}

/* The drill files do not have the plated holes. The pads show the origin, with
 * the board and without it. */
static void test_removed_holes(void)
{
    static CpBoardOther other;
    for (size_t round = 0U; round < 8U; ++round) {
        Parts parts = {.pads = 20U, .origin = far_origin, .drilled = true,
                       .grid = (bool)(round % 4U < 2U)};
        make_parts(&parts);
        /* Two holes without plating are still there. */
        add_vias(round < 4U ? 0U : 2U, 0);
        for (size_t i = 0U; i < work.drills.count; ++i) {
            work.drills.holes[i].plated = false;
            work.netlist.points[parts.pads + i].plated = false;
        }
        give_board(&other, "(setup (aux_axis_origin 100 140))");
        work.has_board = (bool)(round % 2U == 0U);
        check((bool)(finds_origin(parts.origin) && work.netlist_ready), "origin",
              "no drill file with the plated holes");
        work.has_board = false;
    }
}

/* Move the copper of a pad. */
static void move_pad(size_t index, CpGerberPoint by)
{
    CpGerberObject *object = &work.store.objects[index];
    CpGerberShape *shape = &work.store.shapes[object->shape];
    object->a.x += by.x;
    object->a.y += by.y;
    shape->box.left += by.x;
    shape->box.right += by.x;
    shape->box.bottom += by.y;
    shape->box.top += by.y;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        work.store.points[shape->first + i].x += by.x;
        work.store.points[shape->first + i].y += by.y;
    }
}

/* The plated holes are missing, and the pads have an offset. A hole without plating
 * shows the origin. The drill origin of the board does it only when each point is in
 * its pad. Without an origin, the number of the holes is wrong. */
static void test_removed_holes_offset(void)
{
    static CpBoardOther other;
    for (size_t round = 0U; round < 24U; ++round) {
        size_t kind = round % 3U;
        Parts parts = {.pads = 20U, .origin = far_origin, .offset = 350000, .drilled = true,
                       .direction = round % 4U, .turned = (bool)(kind == 2U)};
        round_pads = (bool)(round / 3U % 2U == 1U);
        make_parts(&parts);
        add_vias(kind == 0U ? 1U : 0U, 0);
        for (size_t i = 0U; i < work.drills.count; ++i) {
            work.drills.holes[i].plated = false;
            work.netlist.points[parts.pads + i].plated = false;
        }
        give_board(&other, "(setup (aux_axis_origin 100 140))");
        work.has_board = (bool)(kind == 1U);
        /* When one pad is at another place, no origin agrees with all points. */
        const CpGerberPoint by = {kind == 1U && round >= 12U ? 20000000 : 0, 0};
        move_pad(0U, by);
        bool known = (bool)(kind != 2U && by.x == 0);
        check(finds_origin(parts.origin) == known, "origin", "pads with an offset, no holes");
        check(work.netlist_ready == known, "netlist", "pads with an offset, no holes");
        check((bool)(work.results.checks[CP_FAB_DRILL].failed == (known ? 0U : 1U)),
              "number of the holes", "pads with an offset, no holes");
        work.has_board = false;
        round_pads = false;
    }
}

/* The drill origin of the board changed by less than the size of a pad. When the
 * pads have offsets, another origin agrees with more of them. When most pads have
 * none, a pad that moved in the files does not make their origin uncertain. */
static void test_near_origin(void)
{
    static CpBoardOther other;
    for (size_t round = 0U; round < 8U; ++round) {
        bool moved = (bool)(round % 2U == 1U);
        const Parts parts = {.pads = 40U, .origin = far_origin, .offset = moved ? 0 : 450000,
                             .turned = true};
        make_parts(&parts);
        for (size_t i = 0U; i < 1U + round / 2U && moved; ++i) {
            const CpGerberPoint by = {600000, 0};
            move_pad(i, by);
        }
        give_board(&other, moved ? "(setup (aux_axis_origin 100 140))"
                                 : "(setup (aux_axis_origin 100.2 140.1))");
        work.has_board = true;
        bool found = finds_origin(parts.origin);
        check(found == moved, "origin", "near the drill origin of the board");
        check(work.netlist_ready == moved, "netlist", "near the drill origin of the board");
        work.has_board = false;
    }
}

/* The number of points that the moved netlist has outside of their pads. The pad of
 * each point is the object with the same number. */
static size_t points_outside(const Parts *parts)
{
    size_t count = 0U;
    for (size_t i = 0U; i < parts->pads; ++i) {
        CpGerberPoint at = work.netlist.points[i].at;
        const CpGerberProbe probe = {at, at, (int32_t)CP_FAB_POSITION_NM};
        count += cp_gerber_probe_gap(&work.grid, &probe, (uint32_t)i) > 0.0 ? 1U : 0U;
    }
    return count;
}

/* Give most pads one common offset, and the others none or another one. */
static void move_most(size_t pads, size_t round)
{
    CpGerberPoint common = {(int32_t)random_to(900U) * 1000 - 450000,
                            (int32_t)random_to(700U) * 1000 - 350000};
    /* The other pads can be on the edge of their copper for a wrong origin. */
    common.x = round % 7U == 0U ? 250000 + (int32_t)random_to(30U) * 100 : common.x;
    size_t part = 1U + random_to(10U);
    for (size_t i = 0U; i < pads; ++i) {
        CpGerberPoint by = {common.x, common.y};
        if (random_to(10U) >= part) {
            by.x = random_to(2U) == 0U ? 0 : -common.x;
            by.y = 0;
        }
        move_pad(i, by);
    }
}

/* All files are correct, but most pads have one common offset, and the others have
 * none or another one. The pads can be round or turned. The netlist gets its origin or
 * is not used. Without a hole, it never has a point outside of the true shape of its
 * pad, and with a hole it always has the correct origin. */
static void test_common_offset(void)
{
    static CpBoardOther other;
    size_t known = 0U;
    for (size_t round = 0U; round < 600U; ++round) {
        const Parts parts = {.pads = 3U + random_to(30U), .origin = far_origin,
                             .equal = (bool)(round % 5U == 0U)};
        round_pads = (bool)(round % 2U == 1U);
        pad_turn = round % 4U == 2U ? (int)random_to(180U) : 0;
        make_parts(&parts);
        move_most(parts.pads, round);
        size_t vias = round % 6U == 0U ? 1U + random_to(5U) : 0U;
        add_vias(vias, 0);
        bool saved = (bool)(round % 3U == 0U);
        give_board(&other, saved ? "(setup (aux_axis_origin 100 140))"
                                 : "(setup (aux_axis_origin 97 141))");
        work.has_board = (bool)(round % 3U < 2U);
        bool found = finds_origin(parts.origin);
        /* Only a hole can show that a point is outside of its pad. */
        check((bool)(!work.netlist_ready || vias > 0U || points_outside(&parts) == 0U),
              "point outside of its pad", "pads with a common offset");
        check((bool)(found || vias == 0U), "origin", "pads with a common offset");
        known += work.netlist_ready ? 1U : 0U;
        work.has_board = false;
    }
    check((bool)(known > 250U && known < 590U), "number of known origins", "pads with a common offset");
    round_pads = false;
    pad_turn = 0;
}

/* The number of the holes needs no origin. The netlist does not have each hole
 * without plating. */
static void test_number_of_holes(void)
{
    static const size_t counts[][3] = {{4U, 4U, 0U}, {4U, 3U, 1U}, {3U, 4U, 1U}, {0U, 0U, 0U}};
    for (size_t i = 0U; i < 2U * sizeof counts / sizeof counts[0]; ++i) {
        const size_t *count = counts[i / 2U];
        bool plated = (bool)(i % 2U == 0U);
        const Parts none = {.origin = far_origin};
        make_parts(&none);
        add_vias(4U, 0);
        for (size_t j = 0U; j < 4U; ++j) {
            work.netlist.points[j].plated = plated;
            work.drills.holes[j].plated = plated;
        }
        work.netlist.count = count[0];
        work.drills.count = count[1];
        cp_fab_count_holes(&work);
        size_t failed = !plated && count[1] > count[0] ? 0U : count[2];
        check(work.results.checks[CP_FAB_DRILL].failed == failed, "number of the holes", "");
    }
}

/* The drill origin of the board changed by one pitch of a regular grid, or there is
 * no board. The names in the netlist can be equal. */
static void test_changed_origin(void)
{
    static CpBoardOther other;
    for (size_t round = 0U; round < 16U; ++round) {
        Parts parts = {.pads = 100U, .origin = far_origin, .drilled = (bool)(round % 2U == 0U),
                       .kept = (bool)(round % 4U < 2U), .grid = true, .equal = (bool)(round >= 4U)};
        make_parts(&parts);
        give_board(&other, "(setup (aux_axis_origin 102.54 140))");
        work.has_board = (bool)(round < 8U);
        /* Only holes say which of the pads with an equal name is the correct one. */
        bool known = (bool)(!parts.equal || (parts.drilled && parts.kept));
        bool found = finds_origin(parts.origin);
        check((bool)(work.netlist_ready == known && found == known), "origin",
              "drill origin that changed by one pitch");
        work.has_board = false;
    }
}

/* Gerber files without names, and the outer pads are missing. The other pads can have a
 * common offset, so they do not show the origin. */
static void test_nameless(void)
{
    for (size_t round = 0U; round < 6U; ++round) {
        const Parts parts = {.pads = 60U + round, .origin = far_origin, .nameless = true};
        make_parts(&parts);
        check((bool)(!finds_origin(parts.origin) && !work.netlist_ready), "origin", "pads without names");
    }
}

/* The netlist of another board gives failures, also when all pads of the board
 * have an offset. */
static void test_foreign_netlist(void)
{
    for (size_t round = 0U; round < 6U; ++round) {
        bool holes = (bool)(round % 3U == 2U);
        const Parts parts = {.pads = 40U, .origin = far_origin, .offset = holes ? 450000 : 0,
                             .turned = true, .drilled = (bool)(round % 3U == 1U), .kept = true};
        make_parts(&parts);
        for (size_t i = 0U; i < work.netlist.count && !holes; ++i) {
            work.netlist.points[i].at.x = (int32_t)random_to(90000U) * 1000;
        }
        add_vias(holes ? 8U : 0U, 1000000);
        (void)finds_origin(parts.origin);
        check(work.netlist_ready, "netlist", "netlist of another board");
    }
}

/* No origin agrees with a large netlist. The search must leave steps to the other
 * checks. */
static void test_other_netlist(void)
{
    enum { PADS = 12000 };
    for (size_t round = 0U; round < 2U; ++round) {
        clear_copper();
        work.drills.count = 0U;
        work.netlist.count = (size_t)PADS;
        for (size_t i = 0U; i < (size_t)PADS; ++i) {
            CpFabPoint point = {{0, 0}, 0U, 0U, 0U, 0U, 0, 0U, 0U, 1U, true, false};
            CpGerberPoint at = {(int32_t)random_to(20000U) * 10000, (int32_t)random_to(20000U) * 10000};
            CpDrillHole hole = {at, at, 400000, 0U, 1U, 2U, true, false};
            point.at.x = (int32_t)random_to(20000U) * 10000;
            point.at.y = (int32_t)random_to(20000U) * 10000;
            point.drill = round == 0U ? 0 : 400000;
            work.netlist.points[i] = point;
            add_flash(1U, at);
            work.drills.holes[i] = hole;
        }
        work.drills.count = round == 0U ? 0U : (size_t)PADS;
        const CpGerberPoint zero = {0, 0};
        cp_fab_results_init(&work.results);
        work.netlist_ready = true;
        check(finds_origin(zero), "origin", "a netlist of another board");
        /* The files have no names, so the search can end without a result. */
        bool ended = (bool)(work.grid.steps >= CP_GERBER_MAX_STEPS / 10U);
        check((bool)(ended || round > 0U), "steps of the origin", "too few pads for this test");
        check((bool)(ended != work.netlist_ready
                     && (work.results.checks[CP_FAB_DRILL].reason == CP_FAB_LIMIT_REACHED) == ended),
              "reason", "a netlist of another board");
        check(work.grid.steps < CP_GERBER_MAX_STEPS / 4U && !work.grid.incomplete,
              "steps of the origin", "a netlist of another board");
    }
}

/* The names of the pads show soon that a large netlist is for another board. Then it
 * gives failures, also when the search used its steps for the holes. */
static void test_large_foreign_netlist(void)
{
    const Parts parts = {.pads = 24000U, .origin = far_origin, .drilled = true, .kept = true};
    make_parts(&parts);
    for (size_t i = 0U; i < work.netlist.count; ++i) {
        work.netlist.points[i].at.x = (int32_t)random_to(90000U) * 1000;
    }
    (void)finds_origin(parts.origin);
    check((bool)(work.netlist_ready && work.grid.steps > CP_GERBER_MAX_STEPS / 20U), "netlist",
          "large netlist of another board");
}

/* The netlist has no larger number than 9999 for a hole. */
static void test_large_hole(void)
{
    static const int32_t sizes[][2] = {{25000000, 1}, {25390000, 1}, {25398000, 1}, {30000000, 1},
                                       {80000000, 1}, {25380000, 0}, {20000000, 0}};
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        CpDrillHole hole = {{0, 0}, {0, 0}, sizes[i][0], 0U, 1U, 2U, i % 2U == 0U, false};
        CpFabPoint point = {{0, 0}, 0U, 0U, 0U, 0U, 0, 0U, 0U, 0U, i % 2U == 0U, false};
        point.drill = sizes[i][0] / (int32_t)CP_FAB_NETLIST_STEP_NM * (int32_t)CP_FAB_NETLIST_STEP_NM;
        if (point.drill > (int32_t)CP_FAB_NETLIST_HOLE_NM || sizes[i][1] == 0) {
            point.drill = (int32_t)CP_FAB_NETLIST_HOLE_NM;
        }
        check(cp_fab_same_hole(&point, &hole) == (sizes[i][1] == 1), "size of a large hole", "");
    }
}

/* Many points without something to compare take steps too. */
static void test_many_points(void)
{
    enum { PADS = 130000, POINTS = 130, HOLES = 65000 };
    clear_copper();
    work.netlist.count = 0U;
    work.netlist_ready = true;
    for (size_t i = 0U; i < (size_t)PADS + (size_t)POINTS; ++i) {
        CpFabPoint point = {{0, 0}, 0U, 0U, 0U, 0U, 0, 0U, 0U, 1U, true, false};
        point.at.x = (int32_t)random_to(40000U) * 10000;
        point.at.y = (int32_t)random_to(40000U) * 10000;
        point.drill = i < (size_t)PADS ? 0 : 1000000;
        work.netlist.points[i] = point;
        work.netlist.count++;
    }
    for (size_t i = 0U; i < (size_t)HOLES; ++i) {
        CpDrillHole hole = {{0, 0}, {0, 0}, 1000000, 0U, 1U, 2U, true, false};
        hole.a.x = (int32_t)random_to(40000U) * 10000;
        hole.a.y = (int32_t)random_to(40000U) * 10000;
        hole.b = hole.a;
        work.drills.holes[i] = hole;
    }
    work.drills.count = (size_t)HOLES;
    /* All points with a hole are at one place, so each hole agrees with most of them. */
    for (size_t i = 0U; i < (size_t)POINTS; ++i) {
        work.netlist.points[(size_t)PADS + i].at.x = i % 3U == 2U ? (int32_t)i * 100000 : 0;
        work.netlist.points[(size_t)PADS + i].at.y = 0;
    }
    clock_t start = clock();
    (void)finds_origin(work.netlist.points[0].at);
    check((bool)((clock() - start) / CLOCKS_PER_SEC < 40), "time of the origin", "many points");
    for (size_t i = 0U; i < (size_t)POINTS; ++i) {
        work.drills.holes[i].a = work.netlist.points[(size_t)PADS + i].at;
        work.drills.holes[i].b = work.drills.holes[i].a;
    }
    work.drills.count = (size_t)POINTS;
    const CpGerberPoint zero = {0, 0};
    check((bool)(finds_origin(zero) && work.grid.steps > (uint64_t)PADS), "steps of the origin",
          "many points");
}

/* Each side of a large grid is missing. More than one origin agrees with all
 * other holes, and the check must not use all steps to compare them. */
static void test_grid_without_sides(void)
{
    const Grid grid = {120U, 120U, {90000000, -70000000}, 0U, 0U, false, 0U};
    make_grid(&grid);
    size_t kept = 0U;
    for (size_t i = 0U; i < work.netlist.count; ++i) {
        size_t column = i % grid.columns;
        size_t row = i / grid.columns;
        if (column > 0U && row > 0U && column + 1U < grid.columns && row + 1U < grid.rows) {
            work.drills.holes[kept] = work.drills.holes[i];
            kept++;
        }
    }
    work.drills.count = kept;
    (void)finds_origin(grid.origin);
    check(work.grid.steps < CP_GERBER_MAX_STEPS / 4U && !work.grid.incomplete, "steps of the origin",
          "a large grid without its sides");
}

/* The board gives its drill origin. An origin that is wrong by one row agrees
 * with the same number of holes when the first row is missing, and with more
 * holes when the drill file has the wrong origin. */
static void test_board_origin(void)
{
    static CpBoardOther other;
    Grid grid = {2U, 12U, {101600000, -200500000}, 0U, 0U, false, 0U};
    make_grid(&grid);
    /* The first row is missing. */
    for (size_t i = 2U; i < work.drills.count; ++i) {
        work.drills.holes[i - 2U] = work.drills.holes[i];
    }
    work.drills.count -= 2U;
    give_board(&other, "(setup (aux_axis_origin 101.6\n\t200.5) (grid_origin 7 7))");
    check(finds_origin(grid.origin), "origin of the board", "a grid without its first row");
    /* The drill file is wrong by one row, so another origin agrees with all holes. */
    work.has_board = false;
    make_grid(&grid);
    for (size_t i = 0U; i < work.drills.count; ++i) {
        work.drills.holes[i].a.y += (int32_t)PITCH;
        work.drills.holes[i].b.y += (int32_t)PITCH;
    }
    work.has_board = true;
    check(finds_origin(grid.origin), "origin of the board", "drill file that is wrong by one row");
    work.has_board = false;
}

/* A pad of rectangles in columns and rows, its opening, and how they are turned. The
 * lengths are along the sides of the pad, from its first corner. */
enum { SEAM_COLUMNS = 3, SEAM_ROWS = 2, SEAM_ROUNDS = 400, MANY_COLUMNS = 9, MANY_ROWS = 4, SEAM_PARTS = 44 };

typedef struct {
    CpBoardPoint points[4 * SEAM_PARTS];
    CpBoardShape shapes[SEAM_PARTS];
    CpBoardCopper copper;
    double angle;
    uint32_t windows[4];
    size_t window_count;
} SeamPad;

typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} Rect;

static CpBoardPoint seam_corner(const SeamPad *pad, const Rect *rect, size_t corner)
{
    double x = (double)(corner == 1U || corner == 2U ? rect->right : rect->left);
    double y = (double)(corner >= 2U ? rect->bottom : rect->top);
    CpBoardPoint point = {50000000 + (int32_t)lround(x * cos(pad->angle) - y * sin(pad->angle)),
                          70000000 + (int32_t)lround(x * sin(pad->angle) + y * cos(pad->angle))};
    return point;
}

static void add_seam_part(SeamPad *pad, const Rect *rect)
{
    uint32_t part = pad->copper.primitive_count;
    CpBoardShape *shape = &pad->shapes[part];
    (void)memset(shape, 0, sizeof *shape);
    shape->kind = CP_BOARD_SHAPE_RECT;
    shape->fill = CP_BOARD_FILL_SOLID;
    shape->first_point = 4U * part;
    shape->point_count = 4U;
    for (size_t i = 0U; i < 4U; ++i) {
        pad->points[shape->first_point + i] = seam_corner(pad, rect, i);
    }
    pad->copper.primitive_count++;
}

static void add_window(SeamPad *pad, const Rect *rect)
{
    CpGerberObject object = {0};
    object.kind = CP_GERBER_FLASH;
    bool added = (bool)(cp_gerber_add_object(&work.store, &object)
                        && cp_gerber_add_shape(&work.store, true, 0));
    for (size_t i = 0U; i < 4U; ++i) {
        CpBoardPoint corner = seam_corner(pad, rect, i);
        CpGerberPoint point = {corner.x, -corner.y};
        added = (bool)(added && cp_gerber_add_point(&work.store, point));
    }
    cp_gerber_end_object(&work.store);
    check(added, "opening of the test", "too many windows");
    pad->windows[pad->window_count] = (uint32_t)(work.store.object_count - 1U);
    pad->window_count++;
}

/* The fit of the opening with these windows. The second one can be empty. */
static CpFabFit seam_fit(SeamPad *pad, int32_t margin, const Rect *first, const Rect *second)
{
    const CpFabMargin same = {margin, margin, true};
    const CpFabExpected expected = {&pad->copper, 0.0, same};
    const CpBoardPoint zero = {0, 0};
    cp_gerber_store_init(&work.store);
    pad->window_count = 0U;
    add_window(pad, first);
    if (second != NULL) {
        add_window(pad, second);
    }
    const CpFabImage image = {pad->windows, pad->window_count};
    work.origin = zero;
    work.board.shapes = pad->shapes;
    work.board.points = pad->points;
    cp_gerber_grid_init(&work.grid, &work.store);
    check(cp_gerber_grid_build(&work.grid, &work.store, 0U, work.store.object_count,
                               (int32_t)CP_GERBER_TOUCH_NM), "opening of the test", "grid");
    return cp_fab_fit(&work, &expected, &image);
}

/* The places of the seams. Each part has 0.4 mm to 0.9 mm. */
static void make_seams(int32_t *places, size_t parts)
{
    places[0] = 0;
    for (size_t i = 0U; i < parts; ++i) {
        places[i + 1U] = places[i] + 400000 + (int32_t)random_to(500000U);
    }
}

/* Two parts touch in one half of the cases. In the others they overlap. */
static int32_t seam_overlap(size_t part)
{
    return part == 0U || random_to(2U) == 0U ? 0 : 1000 + (int32_t)random_to(200000U);
}

/* The parts of a pad join to one rectangle, so its opening is this rectangle without the
 * margin at its sides. The seams change nothing. An opening that lost a strip at a seam
 * is wrong. When the parts are apart, each part has an opening of its own. */
static void test_seams(void)
{
    static SeamPad pad;
    char detail[120];
    size_t sure = 0U;
    for (size_t round = 0U; round < (size_t)SEAM_ROUNDS; ++round) {
        int32_t x[SEAM_COLUMNS + 1];
        int32_t y[SEAM_ROWS + 1];
        size_t columns = 2U + random_to((size_t)SEAM_COLUMNS - 1U);
        size_t rows = 1U + random_to((size_t)SEAM_ROWS);
        int32_t cut = 20000 + (int32_t)random_to(130000U);
        int32_t half = (30000 + (int32_t)random_to(270000U)) / 2;
        (void)memset(&pad, 0, sizeof pad);
        pad.angle = round % 4U == 0U ? 0.0 : (double)random_to(36000U) / 18000.0 * 3.14159265358979323846;
        pad.copper.outline = CP_BOARD_OUTLINE_CUSTOM;
        pad.copper.anchor = CP_BOARD_OUTLINE_CIRCLE;
        pad.copper.size.x = 100000;
        pad.copper.size.y = 100000;
        make_seams(x, columns);
        make_seams(y, rows);
        const Rect anchor = {200000, 200000, 200000, 200000};
        pad.copper.center = seam_corner(&pad, &anchor, 0U);
        for (size_t i = 0U; i < columns * rows; ++i) {
            size_t column = i % columns;
            size_t row = i / columns;
            const Rect part = {x[column] - seam_overlap(column), y[row] - seam_overlap(row),
                               x[column + 1U], y[row + 1U]};
            add_seam_part(&pad, &part);
        }
        const Rect whole = {cut, cut, x[columns] - cut, y[rows] - cut};
        (void)snprintf(detail, sizeof detail, "round %zu, %zu x %zu parts, margin %ld, strip %ld", round,
                       columns, rows, -(long)cut, 2L * half);
        check(seam_fit(&pad, -cut, &whole, NULL) == CP_FAB_FIT_SAME, "opening of a pad with seams", detail);
        /* A strip is missing at a seam of the columns or of the rows. */
        Rect before = whole;
        Rect after = whole;
        if (rows > 1U && round % 2U == 0U) {
            before.bottom = y[1] - half;
            after.top = y[1] + half;
        } else {
            size_t seam = 1U + random_to(columns - 1U);
            before.right = x[seam] - half;
            after.left = x[seam] + half;
        }
        CpFabFit fit = seam_fit(&pad, -cut, &before, &after);
        check(fit != CP_FAB_FIT_SAME, "strip at a seam", detail);
        sure += fit == CP_FAB_FIT_OTHER ? 1U : 0U;
        /* The last column is apart from the others. */
        pad.copper.primitive_count = 0U;
        const Rect left = {0, 0, x[1], y[1]};
        const Rect right = {x[1] + 2 * half, 0, x[2] + 2 * half, y[1]};
        const Rect left_window = {cut, cut, x[1] - cut, y[1] - cut};
        const Rect right_window = {right.left + cut, cut, right.right - cut, y[1] - cut};
        const Rect joined = {cut, cut, right.right - cut, y[1] - cut};
        add_seam_part(&pad, &left);
        add_seam_part(&pad, &right);
        check(seam_fit(&pad, -cut, &left_window, &right_window) == CP_FAB_FIT_SAME,
              "openings of two parts", detail);
        check(seam_fit(&pad, -cut, &joined, NULL) != CP_FAB_FIT_SAME, "one opening for two parts", detail);
    }
    (void)snprintf(detail, sizeof detail, "%zu of %d", sure, (int)SEAM_ROUNDS);
    check(sure * 10U >= (size_t)SEAM_ROUNDS * 9U, "strips with a certain result", detail);
}

static CpFabFit fit_windows(SeamPad *pad, const Rect *windows, size_t count)
{
    const CpFabMargin same = {0, 0, true};
    const CpFabExpected expected = {&pad->copper, 0.0, same};
    cp_gerber_store_init(&work.store);
    pad->window_count = 0U;
    for (size_t i = 0U; i < count; ++i) {
        add_window(pad, &windows[i]);
    }
    const CpFabImage image = {pad->windows, pad->window_count};
    work.board.shapes = pad->shapes;
    work.board.points = pad->points;
    cp_gerber_grid_init(&work.grid, &work.store);
    check(cp_gerber_grid_build(&work.grid, &work.store, 0U, work.store.object_count,
                               (int32_t)CP_GERBER_TOUCH_NM), "copper of the test", "grid");
    return cp_fab_fit(&work, &expected, &image);
}

/* A pad with more shapes than the check keeps ready: rectangles that cover one rectangle,
 * a filled circle in it, a line without a width, and a shape without points. The copper is
 * four pieces around a window, or a complete rectangle. */
static void test_many_shapes(void)
{
    static SeamPad pad;
    enum { SIDE = 500000, WIDE = MANY_COLUMNS * SIDE, HIGH = MANY_ROWS * SIDE };
    char detail[80];
    size_t sure = 0U;
    for (size_t round = 0U; round < 60U; ++round) {
        const Rect anchor = {SIDE / 2, SIDE / 2, SIDE / 2, SIDE / 2};
        const Rect whole = {0, 0, WIDE, HIGH};
        (void)memset(&pad, 0, sizeof pad);
        pad.angle = (double)random_to(36000U) / 18000.0 * 3.14159265358979323846;
        pad.copper.outline = CP_BOARD_OUTLINE_CUSTOM;
        pad.copper.anchor = CP_BOARD_OUTLINE_CIRCLE;
        pad.copper.size.x = 100000;
        pad.copper.size.y = 100000;
        pad.copper.center = seam_corner(&pad, &anchor, 0U);
        for (int32_t i = 0; i < (int32_t)MANY_COLUMNS * (int32_t)MANY_ROWS; ++i) {
            int32_t x = i % (int32_t)MANY_COLUMNS * SIDE;
            int32_t y = i / (int32_t)MANY_COLUMNS * SIDE;
            const Rect part = {x == 0 ? 0 : x - 20000, y == 0 ? 0 : y - 20000, x + SIDE, y + SIDE};
            add_seam_part(&pad, &part);
        }
        const Rect inside = {SIDE, SIDE, SIDE + 100000, SIDE + 100000};
        for (uint32_t i = 0U; i < 3U; ++i) {
            add_seam_part(&pad, &inside);
        }
        CpBoardShape *shapes = &pad.shapes[pad.copper.primitive_count - 3U];
        shapes[0].kind = CP_BOARD_SHAPE_CIRCLE;
        shapes[1].fill = CP_BOARD_FILL_NONE;
        shapes[2].point_count = 0U;
        (void)snprintf(detail, sizeof detail, "round %zu", round);
        check(fit_windows(&pad, &whole, 1U) == CP_FAB_FIT_SAME, "pad with many shapes", detail);
        int32_t half = 20000 + (int32_t)random_to(300000U);
        int32_t x = 400000 + (int32_t)random_to((size_t)WIDE - 800000U);
        int32_t y = 400000 + (int32_t)random_to((size_t)HIGH - 800000U);
        const Rect pieces[4] = {{0, 0, x - half, HIGH}, {x + half, 0, WIDE, HIGH}, {0, 0, WIDE, y - half},
                                {0, y + half, WIDE, HIGH}};
        CpFabFit fit = fit_windows(&pad, pieces, 4U);
        check(fit != CP_FAB_FIT_SAME, "window in a pad with many shapes", detail);
        const Rect shorter = {0, 0, WIDE - 2 * half, HIGH};
        sure += fit_windows(&pad, &shorter, 1U) == CP_FAB_FIT_OTHER ? 1U : 0U;
    }
    (void)snprintf(detail, sizeof detail, "%zu of 60", sure);
    check(sure == 60U, "shorter copper of a pad with many shapes", detail);
}

/* Add one shape to the last object: a filled contour, or a line with a radius. The points
 * are in nm around the middle of the pad. */
static void add_image_shape(const CpGerberPoint *points, size_t count, int32_t radius)
{
    bool added = cp_gerber_add_shape(&work.store, count > 2U, radius);
    for (size_t i = 0U; i < count; ++i) {
        CpGerberPoint point = {50000000 + points[i].x, -70000000 + points[i].y};
        added = (bool)(added && cp_gerber_add_point(&work.store, point));
    }
    check(added, "image of the test", "too many shapes");
}

/* The fit of a pad without shapes of its own, whose image is one object. A rectangle has two
 * halves, and the second one starts at this place. An oval is a line that is wider by this
 * length. When it is negative, the oval has a second line that goes out of the pad. */
static CpFabFit two_shapes_fit(CpBoardOutline outline, int32_t second)
{
    static const CpGerberPoint left[4] = {{-500000, -250000}, {0, -250000}, {0, 250000}, {-500000, 250000}};
    static const CpGerberPoint line[2] = {{-250000, 0}, {250000, 0}};
    static const CpGerberPoint spur[2] = {{0, 0}, {0, 400000}};
    const CpGerberPoint right[4] = {{second, -250000}, {500000, -250000}, {500000, 250000}, {second, 250000}};
    CpBoardCopper copper = {0};
    copper.outline = outline;
    copper.size.x = 1000000;
    copper.size.y = 500000;
    copper.center.x = 50000000;
    copper.center.y = 70000000;
    const CpFabMargin none = {0, 0, true};
    const CpFabExpected expected = {&copper, 0.0, none};
    CpGerberObject object = {0};
    object.kind = CP_GERBER_FLASH;
    cp_gerber_store_init(&work.store);
    check(cp_gerber_add_object(&work.store, &object), "image of the test", "object");
    if (outline == CP_BOARD_OUTLINE_OVAL) {
        add_image_shape(line, 2U, second > 0 ? 250000 + second : 250000);
    }
    if (outline == CP_BOARD_OUTLINE_OVAL && second < 0) {
        add_image_shape(spur, 2U, -second);
    }
    if (outline == CP_BOARD_OUTLINE_RECT) {
        add_image_shape(left, 4U, 0);
        add_image_shape(right, 4U, 0);
    }
    cp_gerber_end_object(&work.store);
    const uint32_t index = 0U;
    const CpFabImage image = {&index, 1U};
    cp_gerber_grid_init(&work.grid, &work.store);
    check(cp_gerber_grid_build(&work.grid, &work.store, 0U, 1U, (int32_t)CP_GERBER_TOUCH_NM),
          "image of the test", "grid");
    return cp_fab_fit(&work, &expected, &image);
}

/* Two shapes that join to the pad are the pad, and a gap between them is a difference. */
static void test_images(void)
{
    check(two_shapes_fit(CP_BOARD_OUTLINE_RECT, 0) == CP_FAB_FIT_SAME, "two halves of a pad", "touch");
    check(two_shapes_fit(CP_BOARD_OUTLINE_RECT, -100000) == CP_FAB_FIT_SAME, "two halves of a pad", "overlap");
    check(two_shapes_fit(CP_BOARD_OUTLINE_RECT, 1000) != CP_FAB_FIT_SAME, "two halves of a pad", "gap");
    check(two_shapes_fit(CP_BOARD_OUTLINE_RECT, 100000) == CP_FAB_FIT_OTHER, "two halves of a pad", "wide gap");
    check(two_shapes_fit(CP_BOARD_OUTLINE_OVAL, 0) == CP_FAB_FIT_SAME, "oval pad", "line");
    check(two_shapes_fit(CP_BOARD_OUTLINE_OVAL, 20000) == CP_FAB_FIT_OTHER, "oval pad", "wide line");
    check(two_shapes_fit(CP_BOARD_OUTLINE_OVAL, -10000) == CP_FAB_FIT_OTHER, "oval pad", "second line");
}

/* One package and the inputs of its check. */
typedef struct {
    const char *directory;
    const char *board;
    const char *profile;
    const char *rotations;
    const char *access;
} Package;

static bool state_is_done(const CpFabResults *results, CpFabCheckId id)
{
    CpFabState state = cp_fab_state(results, id);
    return (bool)(state == CP_FAB_PASS || state == CP_FAB_NOT_APPLICABLE);
}

/* A check that ended early has no failure, no advice and no pass that the
 * complete check does not have. */
static void compare_results(const char *name, uint64_t limit)
{
    char detail[256];
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        CpFabCheckId id = (CpFabCheckId)i;
        const CpFabCheckResult *early = &work.results.checks[i];
        const CpFabCheckResult *all = &full.checks[i];
        bool done = state_is_done(&work.results, id);
        (void)snprintf(detail, sizeof detail, "%s, %s, %llu steps: %zu failures, not %zu", name,
                       cp_fab_check_name(id), (unsigned long long)limit, early->failed, all->failed);
        check(early->failed <= all->failed, "failure after the last step", detail);
        check(early->advised <= all->advised, "advice after the last step", detail);
        check((bool)(!done || cp_fab_state(&work.results, id) == cp_fab_state(&full, id)),
              "pass after the last step", detail);
        check((bool)(!done || (early->has_least == all->has_least && early->least == all->least)),
              "lowest value after the last step", detail);
    }
}

static void check_package(const Package *package, const char *root, const char *profiles)
{
    static char paths[5][PATH];
    const char *const names[5] = {package->directory, package->board, package->profile,
                                  package->rotations, package->access};
    for (size_t i = 0U; i < 5U; ++i) {
        const char *from = i == 2U && names[i][0] == 'f' ? profiles : root;
        (void)snprintf(paths[i], sizeof paths[i], "%s/%s", from, names[i] == NULL ? "" : names[i]);
    }
    CpFabInputs inputs = {paths[0], paths[2], names[1] == NULL ? NULL : paths[1],
                          names[3] == NULL ? NULL : paths[3], names[4] == NULL ? NULL : paths[4], 0U};
    CpError problem;
    if (!cp_fab_check(&work, &inputs, &problem)) {
        check(false, "complete check", names[0]);
        return;
    }
    check(!work.grid.incomplete, "complete check", names[0]);
    full = work.results;
    uint64_t steps = work.grid.steps;
    bool known = work.origin_known;
    CpGerberPoint shift = work.netlist_origin;
    size_t ended = 0U;
    for (size_t i = 0U; i < (size_t)LIMITS; ++i) {
        uint64_t part = steps / (uint64_t)LIMITS;
        inputs.step_limit = 1U + (part * i) + random_to((size_t)part + 1U);
        check(cp_fab_check(&work, &inputs, &problem), "check with a limit", names[0]);
        ended += work.grid.incomplete ? 1U : 0U;
        check((bool)(!work.origin_known || known), "origin after the last step", names[0]);
        check((bool)((work.netlist_origin.x == shift.x && work.netlist_origin.y == shift.y)
                     || (work.netlist_origin.x == 0 && work.netlist_origin.y == 0)),
              "origin of the netlist after the last step", names[0]);
        compare_results(names[0], inputs.step_limit);
    }
    check(ended + 2U >= (size_t)LIMITS, "number of checks with a limit", names[0]);
    inputs.step_limit = 0U;
    check(cp_fab_check(&work, &inputs, &problem), "last complete check", names[0]);
}

/* A net tie needs steps for each object that touches it, so try each limit of the
 * connections alone. */
static void test_tie_limit(const char *root, const char *profiles)
{
    const Package round = {"round", "fab-round.kicad_pcb", "fab-jlcpcb.json", NULL, NULL};
    check_package(&round, root, profiles);
    /* The board is closed, and the search for its rows replaced the names of the pads. */
    cp_gerber_grid_init(&work.grid, &work.store);
    cp_fab_align_netlist(&work);
    uint64_t last = 1U;
    for (uint64_t limit = 0U; limit <= last ; ++limit) {
        cp_fab_results_init(&work.results);
        cp_gerber_grid_init(&work.grid, &work.store);
        work.results.search_ended = &work.grid.incomplete;
        work.grid.step_limit = limit == 0U ? CP_GERBER_MAX_STEPS : limit;
        work.copper_ready = true;
        cp_fab_connect(&work);
        last = limit == 0U ? work.grid.steps : last;
        check(work.results.checks[CP_FAB_CONNECTIONS].failed == 0U, "net tie after the last step",
              limit == 0U ? "no limit" : "round");
    }
    check(last > 100U, "net tie after the last step", "number of steps");
}

static void test_step_limit(const char *root, const char *profiles)
{
    static const Package packages[] = {
        {"mini", "fab-mini.kicad_pcb", "fab-jlcpcb.json", "rotations.json", "access.json"},
        {"mini", NULL, "profile-strict.json", NULL, NULL},
        {"arcs", "fab-arcs.kicad_pcb", "profile-strict.json", NULL, NULL},
        {"margins", "fab-margins.kicad_pcb", "fab-jlcpcb.json", NULL, NULL},
        {"pads", "fab-pads.kicad_pcb", "fab-jlcpcb.json", NULL, NULL}};
    for (size_t i = 0U; i < sizeof packages / sizeof packages[0]; ++i) {
        check_package(&packages[i], root, profiles);
    }
}

static int finish(void)
{
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("PASS fabrication check with its work data\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 4 || (strcmp(argv[3], "origins") != 0 && strcmp(argv[3], "limits") != 0
                      && strcmp(argv[3], "seams") != 0 && strcmp(argv[3], "grid") != 0)) {
        printf("Usage: copperline-fab-check-tests <fixtures/fab directory> <profiles directory> "
               "origins|grid|limits|seams\n");
        return 2;
    }
    /* The checks with a limit of the steps need as much time as all other tests. */
    if (strcmp(argv[3], "limits") == 0) {
        test_step_limit(argv[1], argv[2]);
        test_tie_limit(argv[1], argv[2]);
        return finish();
    }
    if (strcmp(argv[3], "seams") == 0) {
        test_seams();
        test_many_shapes();
        test_images();
        return finish();
    }
    /* The grid of holes at each origin needs half of the time. */
    if (strcmp(argv[3], "grid") == 0) {
        test_grid_origin();
        return finish();
    }
    test_other_holes();
    test_one_hole();
    test_offset();
    test_edge_offset();
    test_unknown_origin();
    test_removed_holes();
    test_removed_holes_offset();
    test_near_origin();
    test_common_offset();
    test_number_of_holes();
    test_changed_origin();
    test_nameless();
    test_foreign_netlist();
    test_other_netlist();
    test_large_foreign_netlist();
    test_large_hole();
    test_many_points();
    test_grid_without_sides();
    test_board_origin();
    return finish();
}
