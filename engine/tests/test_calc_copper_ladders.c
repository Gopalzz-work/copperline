/* Tests for the highest current density in islands with several narrow tracks between them, in
 * series and in parallel. The reference is a network of resistors that does not use the solver. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

static void solve(uint32_t max_cells, double target, double window)
{
    CpCopperNet net = make_net(1U, target);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = (int32_t)lround(1e6 * window);
    net.max_cells = max_cells;
    cp_copper_solve(&work, &net, &answer);
}

/* Square islands with straight tracks between them: rows of a ladder. */
enum { ROWS = 2, COLUMNS = 4, NODES = ROWS * COLUMNS, LINKS = 2 * NODES };

typedef struct {
    int from;
    int to;
    double width;
} Link;

typedef struct {
    Link links[LINKS];
    int count;
    int last; /* The current leaves at this island. */
} Ladder;

static const double island = 1.0;
static const double gap = 2.0;

/* The resistance of a track in squares: its length, and at each end the known value for a step
 * from its width to the width of an island. This formula does not use the solver. */
static double count_squares(double width)
{
    const double part = width / island;
    const double step = ((part * part + 1.0) / part * log((1.0 + part) / (1.0 - part))
                         - 2.0 * log(4.0 * part / (1.0 - part * part))) / test_pi;
    return gap / width + 2.0 * step;
}

/* Solve the resistors between the islands with 1 A from the first island to another one. Give
 * the highest current per mm of width. */
static double solve_ladder(const Ladder *ladder)
{
    double rows[NODES][NODES + 1] = {{0.0}};
    double highest = 0.0;
    for (int i = 0; i < ladder->count; ++i) {
        const Link *link = &ladder->links[i];
        const double value = 1.0 / count_squares(link->width);
        rows[link->from][link->from] += value;
        rows[link->to][link->to] += value;
        rows[link->from][link->to] -= value;
        rows[link->to][link->from] -= value;
    }
    rows[0][0] += 1.0; /* This resistor to 0 V carries the full current. */
    rows[ladder->last][NODES] = 1.0;
    for (int pivot = 0; pivot < NODES; ++pivot) {
        for (int i = 0; i < NODES; ++i) {
            const double part = i == pivot ? 0.0 : rows[i][pivot] / rows[pivot][pivot];
            for (int k = pivot; k <= NODES; ++k) {
                rows[i][k] -= part * rows[pivot][k];
            }
        }
    }
    for (int i = 0; i < ladder->count; ++i) {
        const Link *link = &ladder->links[i];
        const double voltage = rows[link->from][NODES] / rows[link->from][link->from]
                               - rows[link->to][NODES] / rows[link->to][link->to];
        highest = fmax(highest, fabs(voltage) / count_squares(link->width) / link->width);
    }
    return highest;
}

static void add_link(Ladder *ladder, int from, int to, double width) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double pitch = island + gap;
    const double x = pitch * (double)(from % COLUMNS) + 0.5 * island;
    const double y = pitch * (double)(from / COLUMNS) + 0.5 * island;
    const double half = 0.5 * width;
    const Link link = {from, to, width};
    add_shape(to - from == 1 ? box(0U, x, y - half, x + pitch, y + half)
                             : box(0U, x - half, y, x + half, y + pitch));
    ladder->links[ladder->count] = link;
    ladder->count++;
}

static uint64_t state;

static double pick_ratio(double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return low * exp(log(high / low) * (double)(state % 1000003U) / 1000003.0);
}

/* Each seed gives other widths. The narrow tracks are in series and in parallel. The current
 * goes from the first island to one of the last four. */
static Ladder draw_ladder(uint32_t seed)
{
    const int last = NODES - 1 - (int)(seed % (uint32_t)COLUMNS);
    const double pitch = island + gap;
    const double x = pitch * (double)(last % COLUMNS) + 0.5 * island;
    const double y = pitch * (double)(last / COLUMNS) + 0.5 * island;
    Ladder ladder = {{{0, 0, 0.0}}, 0, last};
    state = (uint64_t)seed * UINT64_C(2654435761) + UINT64_C(88172645463325252);
    for (int i = 0; i < 9; ++i) {
        (void)pick_ratio(1.0, 2.0);
    }
    clear_drawing(seed % 3U == 0U ? 0.0 : pick_ratio(0.01, 1.5));
    for (int i = 0; i < NODES; ++i) {
        const double left = pitch * (double)(i % COLUMNS);
        const double low = pitch * (double)(i / COLUMNS);
        add_shape(box(0U, left, low, left + island, low + island));
        if (i % COLUMNS < COLUMNS - 1) {
            add_link(&ladder, i, i + 1, pick_ratio(0.01, 0.35));
        }
        if (i + COLUMNS < NODES) {
            add_link(&ladder, i, i + COLUMNS, pick_ratio(0.01, 0.35));
        }
    }
    add_pad(box(0U, 0.2, 0.2, island - 0.2, island - 0.2), 0U, 0U);
    add_pad(box(0U, x - 0.3, y - 0.3, x + 0.3, y + 0.3), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    return ladder;
}

/* Compare a solution with the resistors. They have an error of some percent, because the current
 * turns in the islands. True if the density is known. */
static bool check_ladder(uint32_t seed, uint32_t max_cells, double target) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Ladder ladder = draw_ladder(seed);
    const double density = solve_ladder(&ladder) / 35e-9;
    solve(max_cells, target, 0.5);
    const bool known = (bool)(answer.density.state == CP_CALC_CALCULATED);
    const bool right = known ? (bool)(answer.density.high >= 0.95 * density
                                      && answer.density.low <= 1.1 * density)
                             : refused(&answer.density, CP_CALC_REASON_NOT_CONVERGED);
    printf("%s ladder %u, %u squares: resistors %.1f A/mm2, calculated %.1f to %.1f, guide %.1f "
           "to %.1f\n", right ? "right" : "WRONG", (unsigned)seed, (unsigned)max_cells,
           1e-6 * density, 1e-6 * answer.density.low, 1e-6 * answer.density.high,
           1e-6 * answer.density_guide.low, 1e-6 * answer.density_guide.high);
    check(right, "ladder: density");
    return known;
}

static void test_ladders(void)
{
    static const uint32_t known[] = {161U, 1067U};
    for (size_t i = 0U; i < sizeof known / sizeof known[0]; ++i) {
        check(check_ladder(known[i], 20000U, 0.3), "ladder: enough squares");
    }
    check(!check_ladder(1U, 5000U, 0.3), "ladder: not enough squares");
}

/* The arguments "first count" compare these ladders. It needs some seconds for each one. */
static void search(uint32_t first, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const uint32_t cells[] = {20000U, 35000U, 60000U, 0U};
    for (uint32_t seed = first; seed - first < count; ++seed) {
        for (size_t i = 0U; i < sizeof cells / sizeof cells[0]; ++i) {
            (void)check_ladder(seed, cells[i], 0.3);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc == 3) {
        search(read_number(argv[1]), read_number(argv[2]));
    } else {
        test_ladders();
    }
    if (failures > 0) {
        printf("%d calc_copper_ladders checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_ladders tests passed\n");
    return 0;
}
