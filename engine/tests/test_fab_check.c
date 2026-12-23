/* Tests of the complete fabrication check that need its work data: the origin of
 * the netlist, and results after the last step of the searches.
 * Usage: copperline-fab-check-tests <fixtures/fab directory> <profiles directory> */
#include <stdio.h>
#include <stdlib.h>
#include "../src/fab.h"

enum { PATH = 1024, PITCH = 2540000, LIMITS = 24, POSITION = 2600 };

static int failures = 0;
static CpFabWork work;
static CpFabResults full;
static uint32_t random_state = 71U;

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
} Grid;

static int by_x(const void *left, const void *right)
{
    int32_t a = work.drills.holes[*(const uint32_t *)left].a.x;
    int32_t b = work.drills.holes[*(const uint32_t *)right].a.x;
    return a < b ? -1 : (int)(a > b);
}

static void make_grid(const Grid *grid)
{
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
        work.netlist.points[i] = point;
        if (grid->skip == 0U || i % grid->skip != grid->phase) {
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

static void check_grid(const Grid *grid, const char *label)
{
    char detail[160];
    make_grid(grid);
    bool right = finds_origin(grid->origin);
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
        for (size_t round = 0U; round < 4U; ++round) {
            Grid grid = {sizes[i][0], sizes[i][1], {100000000, -172040000}, 0U, 0U,
                         (bool)(round % 2U == 1U)};
            grid.origin.x += (int32_t)random_to(40000000U);
            grid.origin.y = round < 2U ? grid.origin.y : 0;
            check_grid(&grid, "origin of a grid");
        }
    }
    /* Holes are missing. In the last rounds, one of them is at each corner. */
    for (size_t round = 0U; round < 12U; ++round) {
        Grid grid = {37U, 26U, {PITCH, 3 * (int32_t)PITCH}, 37U + round, random_to(37U),
                     (bool)(round % 2U == 1U)};
        grid.phase = round < 9U ? grid.phase : 0U;
        grid.skip = round < 9U ? grid.skip : 961U / (round - 8U);
        check_grid(&grid, "origin of a grid without some holes");
    }
}

/* All outer holes and the first holes of the list are missing, so no corner and
 * not each hole gives the origin. */
static void test_other_holes(void)
{
    const Grid grid = {15U, 15U, {90000000, -70000000}, 0U, 0U, false};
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

/* Each side of a large grid is missing. More than one origin agrees with all
 * other holes, and the check must not use all steps to compare them. */
static void test_grid_without_sides(void)
{
    const Grid grid = {120U, 120U, {90000000, -70000000}, 0U, 0U, false};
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
    static const char text[] = "(setup (aux_axis_origin 101.6\n\t200.5) (grid_origin 7 7))";
    static CpBoardOther other;
    Grid grid = {2U, 12U, {101600000, -200500000}, 0U, 0U, false};
    other.source.start = 0U;
    other.source.end = (uint32_t)(sizeof text - 1U);
    other.type.start = 1U;
    other.type.len = 5U;
    other.footprint = CP_BOARD_NONE;
    work.board.text = text;
    work.board.len = sizeof text - 1U;
    work.board.others = &other;
    work.board.counts.others = 1U;
    make_grid(&grid);
    /* The first row is missing. */
    for (size_t i = 2U; i < work.drills.count; ++i) {
        work.drills.holes[i - 2U] = work.drills.holes[i];
    }
    work.drills.count -= 2U;
    work.has_board = true;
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

int main(int argc, char **argv)
{
    if (argc != 3) {
        printf("Usage: copperline-fab-check-tests <fixtures/fab directory> <profiles directory>\n");
        return 2;
    }
    test_grid_origin();
    test_other_holes();
    test_grid_without_sides();
    test_board_origin();
    test_step_limit(argv[1], argv[2]);
    test_tie_limit(argv[1], argv[2]);
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("PASS fabrication check with its work data\n");
    return 0;
}
