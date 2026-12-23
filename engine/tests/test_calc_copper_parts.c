/* Tests for the parts of the sheet solver: the resistor network, the squares,
 * the drawing, and the drawings that the solver must refuse. */
#include <math.h>
#include <stdio.h>
#include "../src/calc_copper_sheet.h"

enum {
    TEETH = 600,
    COMB_POINTS = 4 * TEETH + 2,
    PITCH = 1 << 18, /* nm. A tooth has half of it, so has the gap. */
    BASE = 1000000,
    TALL = 11000000,
    STAR = 300,
    CHAIN = 5000
};

static CpSheetWork work;
static double current[CP_NET_MAX_NODES];
static double potential[CP_NET_MAX_NODES];
static CpBoardPoint comb[COMB_POINTS];
static CpTree tree;
static int failures = 0;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static bool close_to(double a, double b)
{
    return (bool)(fabs(a - b) <= 1e-6 * fabs(b));
}

static void clear_current(void)
{
    for (size_t i = 0U; i < (size_t)CP_NET_MAX_NODES; ++i) {
        current[i] = 0.0;
    }
}

/* Node 0 has two ways to the ground: 1 S and 2 S, and 1 S and 1 S. */
static void test_small_network(void)
{
    CpNet *net = &work.net;
    clear_current();
    cp_net_clear(net);
    check(!cp_net_solve(net, current, potential), "network: not prepared");
    cp_net_link(net, 0U, 1U, 0.5);
    cp_net_link(net, 1U, 0U, 0.5);
    cp_net_link(net, 1U, CP_NET_GROUND, 2.0);
    cp_net_link(net, 0U, 2U, 1.0);
    cp_net_link(net, CP_NET_GROUND, 2U, 1.0);
    cp_net_link(net, 3U, 4U, 1.0);
    /* These have no effect. */
    cp_net_link(net, 2U, 2U, 5.0);
    cp_net_link(net, 0U, CP_NET_GROUND, 0.0);
    cp_net_link(net, 0U, CP_NET_GROUND, NAN);
    cp_net_link(NULL, 0U, 1U, 1.0);
    check(cp_net_prepare(net, 5U), "network: prepared");
    current[0] = 1.0;
    current[3] = 1.0;
    check(cp_net_solve(net, current, potential), "network: solved");
    check((bool)(close_to(potential[0], 6.0 / 7.0) && close_to(potential[1], 2.0 / 7.0)
                 && close_to(potential[2], 3.0 / 7.0)), "network: potentials");
    check((bool)(cp_net_connected(net, 2U) && !cp_net_connected(net, 3U)
                 && !cp_net_connected(net, 5U) && !cp_net_connected(NULL, 0U)
                 && potential[3] == 0.0), "network: nodes without a path");
    current[0] = NAN;
    check(!cp_net_solve(net, current, potential), "network: not a number");
    check((bool)(!cp_net_solve(NULL, current, potential) && !cp_net_solve(net, NULL, potential)
                 && !cp_net_solve(net, current, NULL)), "network: nothing to solve");
}

/* Parallel links that are much stronger than the way to the ground. The rounding
 * of their sum must not be a current to the ground. */
static void test_strong_links(void)
{
    static const double sizes[] = {1000.0, 1999.9317, 2030.0447, 580011.6};
    CpNet *net = &work.net;
    clear_current();
    current[0] = 1.0;
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        const double s = sizes[i];
        cp_net_clear(net);
        for (int k = 0; k < 6; ++k) {
            cp_net_link(net, 0U, 1U, 0.5 * s);
        }
        cp_net_link(net, 1U, CP_NET_GROUND, s / 1500.0);
        check((bool)(cp_net_prepare(net, 2U) && cp_net_solve(net, current, potential)
                     && close_to(potential[0], (1500.0 + 1.0 / 3.0) / s)),
              "network: strong links");
    }
}

/* Two pads on both sides of a board have thousands of equal links between them.
 * The rounding of their sum is not larger than that of one link. */
static void test_many_links(void)
{
    static const double sizes[] = {0.1, 0.013, 0.7};
    CpNet *net = &work.net;
    clear_current();
    current[0] = 1.0;
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        cp_net_clear(net);
        for (int k = 0; k < 16384; ++k) {
            cp_net_link(net, 0U, 1U, sizes[i]);
        }
        cp_net_link(net, 1U, CP_NET_GROUND, 1e6);
        check((bool)(cp_net_prepare(net, 2U) && cp_net_solve(net, current, potential)
                     && fabs(potential[0] * 16384.0 * sizes[i] / (1.0 + 16384.0 * sizes[i] / 1e6)
                             - 1.0) < 1e-7), "network: many links");
    }
}

/* A chain with a path to the ground, and three times as many nodes without one. */
static void test_floating_nodes(void)
{
    enum { ROW = 4096, PIECES = 6144 };
    CpNet *net = &work.net;
    clear_current();
    cp_net_clear(net);
    cp_net_link(net, 0U, CP_NET_GROUND, 1.0);
    for (uint32_t i = 1U; i < (uint32_t)ROW; ++i) {
        cp_net_link(net, i, i - 1U, 1.0);
    }
    for (uint32_t i = 0U; i < (uint32_t)PIECES; ++i) {
        cp_net_link(net, (uint32_t)ROW + 2U * i, (uint32_t)ROW + 2U * i + 1U, 1.0);
    }
    current[ROW - 1] = 1.0;
    current[ROW] = 1.0;
    check((bool)(cp_net_prepare(net, (uint32_t)ROW + 2U * (uint32_t)PIECES)
                 && cp_net_solve(net, current, potential) && net->steps < 60U
                 && close_to(potential[ROW - 1], (double)ROW) && potential[ROW] == 0.0),
          "network: many nodes without a path");
}

/* The rounding can change a limit a little. More than that is an error. */
static void test_order(void)
{
    check((bool)(cp_sheet_in_order(1.0, 1.0) && cp_sheet_in_order(1.0, 2.0)
                 && cp_sheet_in_order(1.0, 1.0 - 1e-7) && cp_sheet_in_order(0.0, 0.0)),
          "limits in the right order");
    check((bool)(!cp_sheet_in_order(1.0, 1.0 - 1e-5) && !cp_sheet_in_order((double)NAN, 1.0)
                 && !cp_sheet_in_order(1.0, (double)NAN) && !cp_sheet_in_order(-1.0, 1.0)),
          "limits in the wrong order");
}

static void test_network_limits(void)
{
    CpNet *net = &work.net;
    cp_net_clear(NULL);
    check(!cp_net_prepare(NULL, 1U), "network: none");
    cp_net_clear(net);
    cp_net_link(net, 0U, CP_NET_GROUND, 1.0);
    check((bool)(!cp_net_prepare(net, 0U)
                 && !cp_net_prepare(net, (uint32_t)CP_NET_MAX_NODES + 1U)), "network: size");
    cp_net_link(net, 0U, (uint32_t)CP_NET_MAX_NODES, 1.0);
    check(!cp_net_prepare(net, 1U), "network: node out of range");
    cp_net_clear(net);
    cp_net_link(net, (uint32_t)CP_NET_MAX_NODES, CP_NET_GROUND, 1.0);
    check(!cp_net_prepare(net, 1U), "network: grounded node out of range");
}

/* A long chain needs all levels. A star cannot be made smaller by pairs. */
static void test_large_networks(void)
{
    CpNet *net = &work.net;
    clear_current();
    cp_net_clear(net);
    for (uint32_t i = 0U; i + 1U < (uint32_t)CHAIN; ++i) {
        cp_net_link(net, i, i + 1U, 1.0);
    }
    cp_net_link(net, (uint32_t)CHAIN - 1U, CP_NET_GROUND, 1.0);
    current[0] = 1.0;
    check((bool)(cp_net_prepare(net, (uint32_t)CHAIN) && cp_net_solve(net, current, potential)
                 && close_to(potential[0], (double)CHAIN)
                 && close_to(potential[CHAIN / 2], (double)CHAIN / 2.0)), "network: chain");
    cp_net_clear(net);
    for (uint32_t i = 1U; i <= (uint32_t)STAR; ++i) {
        cp_net_link(net, 0U, i, 1.0);
        cp_net_link(net, i, CP_NET_GROUND, 1e-3);
    }
    check((bool)(cp_net_prepare(net, (uint32_t)STAR + 1U)
                 && cp_net_solve(net, current, potential)
                 && close_to(potential[0], 1.001 / (1e-3 * (double)STAR))), "network: star");
}

/* The leaves fill the square, and neighbours differ by a factor of 2 or less. */
static bool tree_is_balanced(void)
{
    double area = 0.0;
    bool ok = true;
    cp_tree_connect(&tree);
    for (uint32_t i = 0U; i < tree.count; ++i) {
        const double size = (double)cp_tree_size(&tree, i);
        if (!cp_tree_leaf(&tree, i)) {
            continue;
        }
        area += size * size;
        for (uint32_t side = 0U; side < (uint32_t)CP_TREE_SIDES; ++side) {
            const uint32_t across = tree.cells[i].beside[side];
            ok = (bool)(ok && (across == CP_TREE_NONE
                               || tree.cells[across].level == tree.cells[i].level
                               || tree.cells[across].level + 1U == tree.cells[i].level));
        }
    }
    return (bool)(ok && area == (double)tree.size * (double)tree.size);
}

static void test_tree(void)
{
    cp_tree_start(NULL, 0, 0, 64);
    cp_tree_connect(NULL);
    cp_tree_start(&tree, -5, 7, 64);
    int32_t smallest = 64;
    for (int i = 0; i < 20; ++i) {
        const uint32_t leaf = cp_tree_find(&tree, 26, 38);
        smallest = cp_tree_size(&tree, leaf);
        if (!cp_tree_split(&tree, leaf)) {
            break;
        }
    }
    check((bool)(smallest == 2 && tree.count > 40U), "squares: the smallest has a middle");
    check(tree_is_balanced(), "squares: neighbours");
    check((bool)(cp_tree_find(&tree, -6, 7) == CP_TREE_NONE
                 && cp_tree_find(&tree, 59, 7) == CP_TREE_NONE
                 && cp_tree_find(&tree, 58, 70) != CP_TREE_NONE), "squares: outside");
    cp_tree_start(&tree, 0, 0, 1 << 20);
    uint32_t next = 0U;
    while (next < tree.count && cp_tree_split(&tree, next)) {
        next++;
    }
    check((bool)(tree.count <= (uint32_t)CP_TREE_MAX_CELLS
                 && tree.count + 4U > (uint32_t)CP_TREE_MAX_CELLS && tree_is_balanced()),
          "squares: no more room");
}

/* The comb starts at 7, 7, so that no edge is on the side of a square. */
static CpCopperDrawing draw_comb(CpCopperShape *shape)
{
    const CpCopperShape polygon = {CP_COPPER_POLYGON, 0U, {0, 0}, {0, 0}, 0, 0U,
                                   (uint32_t)COMB_POINTS};
    const CpCopperDrawing drawing = {shape, 1U, comb, (uint32_t)COMB_POINTS};
    for (int i = 0; i < TEETH; ++i) {
        const int32_t x = 7 + i * PITCH;
        const CpBoardPoint points[4] = {{x, BASE + 7}, {x, TALL + 7}, {x + PITCH / 2, TALL + 7},
                                        {x + PITCH / 2, BASE + 7}};
        for (int k = 0; k < 4; ++k) {
            comb[4 * i + k] = points[k];
        }
    }
    comb[4 * TEETH].x = 7 + TEETH * PITCH;
    comb[4 * TEETH].y = 7;
    comb[4 * TEETH + 1].x = 7;
    comb[4 * TEETH + 1].y = 7;
    *shape = polygon;
    return drawing;
}

/* The gap after the last tooth is a triangle: that part is not compared. */
static bool leaf_agrees(uint32_t leaf)
{
    const int64_t size = cp_tree_size(&tree, leaf);
    const int64_t left = (int64_t)tree.cells[leaf].x - 7;
    const int64_t low = (int64_t)tree.cells[leaf].y - 7;
    const bool inside = (bool)((tree.cells[leaf].inside & 1U) != 0U);
    const bool touch = (bool)((tree.cells[leaf].touch & 1U) != 0U);
    if (left < 0 || low < 0 || left + size > (int64_t)(TEETH - 1) * PITCH || low >= TALL) {
        return true;
    }
    const int64_t at = left % PITCH;
    const bool tooth = (bool)(at + size < PITCH / 2 && low + size < TALL);
    const bool gap = (bool)(at > PITCH / 2 && at + size < PITCH && low > BASE);
    const bool base = (bool)(low + size < BASE);
    if (tooth || base) {
        return (bool)(inside && touch);
    }
    return (bool)(!inside && touch != gap);
}

static void test_comb(void)
{
    CpCopperShape shape;
    const CpCopperDrawing drawing = draw_comb(&shape);
    uint32_t wrong = 0U;
    uint32_t place = 1U;
    cp_tree_start(&tree, -(1 << 26), -(1 << 27), 1 << 28);
    for (int i = 0; i < 400; ++i) {
        place = place * 1103515245U + 12345U;
        const int64_t x = (int64_t)(place >> 4U) % ((int64_t)TEETH * PITCH);
        const int64_t y = (int64_t)i * TALL / 400;
        for (int k = 0; k < 13; ++k) {
            (void)cp_tree_split(&tree, cp_tree_find(&tree, x, y));
        }
    }
    check(cp_shape_prepare(&work.shapes, &drawing), "comb: drawing");
    cp_shape_classify(&work.shapes, &drawing, &tree, 0U, 0);
    for (uint32_t i = 0U; i < tree.count; ++i) {
        wrong += cp_tree_leaf(&tree, i) && !leaf_agrees(i) ? 1U : 0U;
    }
    check((bool)(tree.count > 10000U && wrong == 0U), "comb: each square");
}

/* A strip of 6 mm x 1 mm with a pad at each end. */
typedef struct {
    CpBoardPoint points[8]; /* The last 4 are a very large square. */
    CpCopperShape shape;
    CpSheetLayer layer;
    CpSheetContact contacts[2];
    CpSheetTerminal terminals[2];
    CpSheetPatch patch;
    CpSheetProblem problem;
} Strip;

static void make_strip(Strip *strip)
{
    static const Strip empty = {0};
    static const CpBoardPoint corners[4] = {{0, 0}, {6000000, 0}, {6000000, 1000000},
                                            {0, 1000000}};
    static const CpCopperShape polygon = {CP_COPPER_POLYGON, 0U, {0, 0}, {0, 0}, 0, 0U, 4U};
    *strip = empty;
    for (size_t i = 0U; i < 4U; ++i) {
        strip->points[i] = corners[i];
        strip->points[i + 4U].x = i == 0U || i == 3U ? INT32_MIN : INT32_MAX;
        strip->points[i + 4U].y = i < 2U ? INT32_MIN : INT32_MAX;
    }
    strip->shape = polygon;
    strip->layer.copper[CP_SHEET_BEST] = 1000.0;
    strip->layer.copper[CP_SHEET_WORST] = 1000.0;
    for (size_t i = 0U; i < 2U; ++i) {
        const int32_t x = i == 0U ? 500000 : 5500000;
        const CpCopperShape disc = {CP_COPPER_DISC, 0U, {x, 500000}, {x, 500000}, 800000, 0U, 0U};
        strip->contacts[i].area = disc;
        strip->contacts[i].terminal = (uint32_t)i;
    }
    strip->terminals[0].ground = true;
    strip->terminals[1].flow = 1.0;
    strip->patch.size = 1000000;
    strip->problem.drawing.shapes = &strip->shape;
    strip->problem.drawing.shape_count = 1U;
    strip->problem.drawing.points = strip->points;
    strip->problem.drawing.point_count = 4U;
    strip->problem.layers = &strip->layer;
    strip->problem.layer_count = 1U;
    strip->problem.contacts = strip->contacts;
    strip->problem.contact_count = 2U;
    strip->problem.terminals = strip->terminals;
    strip->problem.terminal_count = 2U;
    strip->problem.patches = &strip->patch;
    strip->problem.window_nm = 100000;
    strip->problem.target = 0.2;
    strip->problem.max_cells = (uint32_t)CP_TREE_MAX_CELLS;
}

static CpSheetStatus solve(const Strip *strip)
{
    CpSheetResult result;
    cp_sheet_solve(&work, &strip->problem, &result);
    return result.status;
}

/* Spoil one part of the drawing. False after the last one. */
static bool spoil_drawing(Strip *strip, int which)
{
    CpSheetProblem *problem = &strip->problem;
    switch (which) {
    case 0: problem->drawing.shapes = NULL; break;
    case 1: problem->drawing.points = NULL; break;
    case 2: problem->drawing.shape_count = 0U; break;
    case 3: problem->drawing.shape_count = (uint32_t)CP_COPPER_MAX_SHAPES + 1U; break;
    case 4: problem->drawing.point_count = 3U; break;
    case 5: problem->drawing.point_count = (uint32_t)CP_COPPER_MAX_POINTS + 1U; break;
    case 6: strip->shape.layer = (uint8_t)CP_COPPER_BOARD_LAYER + 1U; break;
    case 7: strip->shape.point_count = 2U; break;
    case 8: strip->shape.first_point = 5U; break;
    case 9: strip->shape.form = CP_COPPER_DISC; break; /* Without a width. */
    case 10: strip->points[1].x = INT32_MAX; break;
    case 11: problem->layers = NULL; break;
    case 12: problem->layer_count = 0U; break;
    case 13: problem->layer_count = (uint32_t)CP_COPPER_MAX_LAYERS + 1U; break;
    case 14: strip->layer.copper[CP_SHEET_BEST] = 999.0; break;
    case 15: strip->layer.copper[CP_SHEET_WORST] = -1.0; break;
    case 16: strip->layer.surface[CP_SHEET_BEST] = NAN; break;
    case 17: strip->layer.gap[CP_SHEET_BEST] = 1.0; break;
    case 18: problem->board = true; break; /* Without a board material. */
    case 19: strip->shape.layer = 1U; break; /* It has no data. */
    default: return false;
    }
    return true;
}

/* The same for the contacts, the sources and the settings. */
static bool spoil_source(Strip *strip, int which)
{
    CpSheetProblem *problem = &strip->problem;
    switch (which) {
    case 0: problem->contacts = NULL; break;
    case 1: problem->contact_count = (uint32_t)CP_SHEET_MAX_CONTACTS + 1U; break;
    case 2: strip->contacts[1].bottom = 1U; break;
    case 3: strip->contacts[1].terminal = 2U; break;
    case 4: strip->contacts[1].barrel[CP_SHEET_WORST] = 1.0; break;
    case 5: strip->contacts[1].area.width = 0; break;
    case 6: strip->contacts[1].area = strip->shape;
            strip->contacts[1].area.point_count = 5U; break;
    case 7: problem->terminals = NULL; break;
    case 8: problem->terminal_count = (uint32_t)CP_SHEET_MAX_TERMINALS + 1U; break;
    case 9: strip->terminals[1].flow = INFINITY; break;
    case 10: problem->patch_count = 1U; problem->patches = NULL; break;
    case 11: problem->patch_count = 1U; strip->patch.size = 0; break;
    case 12: problem->patch_count = 1U; strip->patch.layer = 1U; break;
    case 13: problem->patch_count = 1U; strip->patch.at.x = INT32_MAX; break;
    case 14: problem->patch_count = 1U; strip->patch.flow = NAN; break;
    case 15: problem->edge_nm = -1; break;
    case 16: problem->window_nm = (int32_t)CP_SHEET_MIN_WINDOW_NM - 1; break;
    case 17: problem->window_nm = (int32_t)CP_COPPER_MAX_EXTENT_NM / 2; break;
    case 18: problem->target = 0.0; break;
    case 19: strip->contacts[1].area.width = INT32_MAX; break;
    case 20: strip->contacts[1].area.form = CP_COPPER_TRACK;
             strip->contacts[1].area.end.y = INT32_MIN; break;
    case 21: strip->contacts[1].area = strip->shape;
             strip->contacts[1].area.first_point = 4U;
             problem->drawing.point_count = 8U; break;
    default: return false;
    }
    return true;
}

static void test_invalid(void)
{
    static Strip strip;
    make_strip(&strip);
    check(solve(&strip) == CP_SHEET_SOLVED, "strip: solved");
    int count = 0;
    for (; spoil_drawing(&strip, count); ++count) {
        if (solve(&strip) != CP_SHEET_INVALID) {
            failures++;
            printf("FAIL drawing %d must be invalid\n", count);
        }
        make_strip(&strip);
    }
    for (int i = 0; spoil_source(&strip, i); ++i) {
        if (solve(&strip) != CP_SHEET_INVALID) {
            failures++;
            printf("FAIL source %d must be invalid\n", i);
        }
        make_strip(&strip);
        count++;
    }
    check(count == 42, "strip: all parts");
    CpSheetResult result;
    cp_sheet_solve(NULL, &strip.problem, &result);
    check(result.status == CP_SHEET_INVALID, "strip: no memory");
    cp_sheet_solve(&work, NULL, &result);
    check(result.status == CP_SHEET_INVALID, "strip: no problem");
    cp_sheet_solve(&work, &strip.problem, NULL);
}

/* Without a current there is no power, and that is a solution. */
static void test_special(void)
{
    static Strip strip;
    CpSheetResult result;
    make_strip(&strip);
    strip.terminals[1].flow = 0.0;
    cp_sheet_solve(&work, &strip.problem, &result);
    check((bool)(result.status == CP_SHEET_SOLVED && result.power[CP_SHEET_WORST] == 0.0
                 && result.high[1] == 0.0), "strip: no current");
    /* All copper can be missing when the edge can move by half of the width. */
    make_strip(&strip);
    strip.problem.edge_nm = 600000;
    check(solve(&strip) == CP_SHEET_UNBOUNDED, "strip: no upper limit");
    make_strip(&strip);
    strip.terminals[0].ground = false;
    cp_sheet_solve(&work, &strip.problem, &result);
    check((bool)(result.status == CP_SHEET_OPEN && result.terminal == 0U), "strip: no ground");
}

/* Copper of 1600 nm x 1000 nm with 0.8 squares between its pads. The smallest
 * squares are not much smaller. */
static void test_small_drawing(void)
{
    static Strip strip;
    CpSheetResult result;
    make_strip(&strip);
    for (size_t i = 0U; i < 4U; ++i) {
        strip.points[i].x = strip.points[i].x > 0 ? 1600 : 0;
        strip.points[i].y = strip.points[i].y > 0 ? 1000 : 0;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        const int32_t x = i == 0U ? -10000 : 11600;
        const CpBoardPoint middle = {x, 500};
        strip.contacts[i].area.start = middle;
        strip.contacts[i].area.end = middle;
        strip.contacts[i].area.width = 20800;
    }
    strip.problem.window_nm = (int32_t)CP_SHEET_MIN_WINDOW_NM;
    cp_sheet_solve(&work, &strip.problem, &result);
    check((bool)(result.status == CP_SHEET_SOLVED && result.power[CP_SHEET_BEST] < 0.8e-3
                 && result.power[CP_SHEET_WORST] > 0.8e-3), "a drawing of 1600 nm");
}

/* Shapes with 2 um between them. Compare them in both directions. */
static void test_distances(void)
{
    static const CpBoardPoint points[8] = {
        {0, 0}, {10000, 0}, {10000, 10000}, {0, 10000},
        {2000, 2000}, {8000, 2000}, {8000, 8000}, {2000, 8000}
    };
    static const CpCopperShape square = {CP_COPPER_POLYGON, 0U, {0, 0}, {0, 0}, 0, 0U, 4U};
    static const CpCopperShape small = {CP_COPPER_POLYGON, 0U, {0, 0}, {0, 0}, 0, 4U, 4U};
    static const CpCopperShape disc = {CP_COPPER_DISC, 0U, {5000, 13000}, {0, 0}, 2000, 0U, 0U};
    static const CpCopperShape in = {CP_COPPER_DISC, 0U, {1000, 5000}, {0, 0}, 200, 0U, 0U};
    static const CpCopperShape track = {CP_COPPER_TRACK, 0U, {5000, 17000}, {25000, 17000}, 2000,
                                        0U, 0U};
    static const CpCopperShape cross = {CP_COPPER_TRACK, 0U, {24000, 5000}, {15000, 30000}, 0,
                                        0U, 0U};
    static const CpCopperShape apart = {CP_COPPER_TRACK, 0U, {-3000, 0}, {-3000, 9000}, 2000,
                                        0U, 0U};
    const CpCopperDrawing shapes = {NULL, 0U, points, 8U};
    static const struct {
        const CpCopperShape *a;
        const CpCopperShape *b;
        bool touch;
        bool within; /* With a gap of 2000 nm. */
    } rows[8] = {
        {&square, &small, true, true}, {&square, &disc, false, true}, {&square, &in, true, true},
        {&small, &in, false, true}, {&disc, &track, false, true}, {&track, &cross, true, true},
        {&square, &apart, false, true}, {&small, &disc, false, false}
    };
    for (size_t i = 0U; i < 8U; ++i) {
        check((bool)(cp_shape_meets(&shapes, rows[i].a, rows[i].b, 0.0) == rows[i].touch
                     && cp_shape_meets(&shapes, rows[i].b, rows[i].a, 0.0) == rows[i].touch
                     && cp_shape_meets(&shapes, rows[i].a, rows[i].b, 2000.0) == rows[i].within
                     && cp_shape_meets(&shapes, rows[i].b, rows[i].a, 1999.0)
                            == (bool)(rows[i].touch || i == 3U)), "distance of two shapes");
    }
}

int main(void)
{
    test_small_network();
    test_strong_links();
    test_many_links();
    test_floating_nodes();
    test_order();
    test_network_limits();
    test_large_networks();
    test_tree();
    test_comb();
    test_invalid();
    test_special();
    test_small_drawing();
    test_distances();
    if (failures > 0) {
        printf("%d calc_copper_parts checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_parts tests passed\n");
    return 0;
}
