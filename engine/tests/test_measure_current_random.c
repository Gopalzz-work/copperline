#include "test_measure_current.h"
#include <stdio.h>

/* Random nets of tracks, vias and pads on a grid. The tracks are far from each other, so the
 * answer needs only the graph of the grid. A simple search in this graph gives the expected
 * result: it shares nothing with the measurement. */

enum {
    COLUMNS = 5,
    ROWS = 4,
    PLACES = COLUMNS * ROWS,
    NODES = 2 * PLACES, /* The top and the bottom. */
    PITCH = 6,          /* In millimetres. */
    MOST_VIAS = 7
};

typedef struct {
    int32_t track[NODES][NODES]; /* The width in nanometres, or 0. */
    bool via[PLACES];
    bool pad[PLACES];
    bool plated[PLACES];
    uint32_t state;
} Grid;

static uint32_t pick(Grid *grid, uint32_t count)
{
    grid->state ^= grid->state << 13U;
    grid->state ^= grid->state >> 17U;
    grid->state ^= grid->state << 5U;
    return (grid->state >> 8U) % count;
}

static CpBoardPoint place_at(int place)
{
    return ct_at((double)(10 + PITCH * (place % (int)COLUMNS)),
                 (double)(10 + PITCH * (place / (int)COLUMNS)));
}

static void add_track(Grid *grid, int from, int to, int32_t width)
{
    const int place = from % (int)PLACES;
    grid->track[from][to] = width;
    grid->track[to][from] = width;
    mt_track(from < (int)PLACES ? "F.Cu" : "B.Cu", place_at(place), place_at(to % (int)PLACES),
             width, "VIN");
}

/* same gives all tracks the same width. */
static void fill_grid(Grid *grid, uint32_t seed, bool same)
{
    static const int32_t widths[4] = {500 * UM, 800 * UM, 1200 * UM, 2 * MM};
    const Grid empty = {.state = 2463534242U + 7919U * seed};
    int vias = 0;
    *grid = empty;
    for (int i = 0; i < (int)NODES; ++i) {
        const int place = i % (int)PLACES;
        const int next[2] = {i + 1, i + (int)COLUMNS};
        const bool inside[2] = {(bool)(place % (int)COLUMNS != (int)COLUMNS - 1),
                                (bool)(place / (int)COLUMNS != (int)ROWS - 1)};
        for (int k = 0; k < 2; ++k) {
            if (inside[k] && pick(grid, 100U) < 55U) {
                add_track(grid, i, next[k], widths[same ? 1U : pick(grid, 4U)]);
            }
        }
    }
    for (int i = 0; i < (int)PLACES; ++i) {
        char name[16];
        const uint32_t kind = pick(grid, 100U);
        (void)snprintf(name, sizeof name, "%c%d",
                       kind < 40U && vias < (int)MOST_VIAS ? 'V' : 'J', i);
        if (kind < 40U && vias < (int)MOST_VIAS) {
            grid->via[i] = true;
            mt_via(name, place_at(i), "VIN");
            vias++;
        } else if (kind < 60U) {
            grid->pad[i] = true;
            ct_part(name, place_at(i), (CpBoardPoint){2400 * UM, 2400 * UM}, "VIN");
        } else if (kind < 70U && vias < (int)MOST_VIAS) {
            grid->pad[i] = true;
            grid->plated[i] = true;
            ct_plated(name, place_at(i), 2.4, "VIN");
            vias++;
        }
    }
}

/* ---- The search in the graph ------------------------------------------------------------- */

/* The places that a current can reach through tracks that are at least this wide. A hole in
 * gone is not there. A plated pad has copper on both layers, but only its hole connects
 * them. */
static void reach(const Grid *grid, int start, int32_t width, uint32_t gone, bool seen[NODES])
{
    int list[NODES];
    int count = 0;
    for (int i = 0; i < (int)NODES; ++i) {
        seen[i] = (bool)(i == start || (grid->plated[start] && i == start + (int)PLACES));
        if (seen[i]) {
            list[count] = i;
            count++;
        }
    }
    for (int k = 0; k < count; ++k) {
        const int from = list[k];
        const int place = from % (int)PLACES;
        for (int i = 0; i < (int)NODES; ++i) {
            const bool hole = (bool)(i != from && i % (int)PLACES == place
                                     && (grid->via[place] || grid->plated[place])
                                     && (gone & (1U << (unsigned)place)) == 0U);
            if (!seen[i] && (hole || grid->track[from][i] >= width) && (hole
                || grid->track[from][i] > 0)) {
                seen[i] = true;
                list[count] = i;
                count++;
            }
        }
    }
}

static bool connects(const Grid *grid, const int ends[2], int32_t width, uint32_t gone)
{
    bool seen[NODES];
    reach(grid, ends[0], width, gone, seen);
    return (bool)(seen[ends[1]] || (grid->plated[ends[1]] && seen[ends[1] + (int)PLACES]));
}

/* The width of the widest way, or 0. */
static int32_t widest(const Grid *grid, const int ends[2])
{
    static const int32_t widths[4] = {2 * MM, 1200 * UM, 800 * UM, 500 * UM};
    for (int i = 0; i < 4; ++i) {
        if (connects(grid, ends, widths[i], 0U)) {
            return widths[i];
        }
    }
    return 0;
}

static int bits_of(uint32_t set)
{
    int count = 0;
    for (; set != 0U; set &= set - 1U) {
        count++;
    }
    return count;
}

/* The smallest number of holes that divides the two ends, or 0 for a way on one layer. */
static int fewest(const Grid *grid, const int ends[2])
{
    uint32_t holes = 0U;
    int best = 0;
    for (int i = 0; i < (int)PLACES; ++i) {
        const bool hole = (bool)(grid->via[i] || (grid->plated[i] && i != ends[0]
                                                  && i != ends[1]));
        holes |= hole ? 1U << (unsigned)i : 0U;
    }
    /* All subsets of the holes. */
    for (uint32_t gone = holes; gone != 0U; gone = (gone - 1U) & holes) {
        const int count = bits_of(gone);
        if ((best == 0 || count < best) && !connects(grid, ends, 1, gone)) {
            best = count;
        }
    }
    return best;
}

typedef struct {
    int32_t width;
    int vias; /* 0 without a layer change. */
    int pads;
    bool open;
} Expected;

static Expected search_all(const Grid *grid)
{
    Expected result = {0, 0, 0, false};
    for (int i = 0; i < (int)PLACES; ++i) {
        result.pads += grid->pad[i] ? 1 : 0;
        for (int k = i + 1; grid->pad[i] && k < (int)PLACES; ++k) {
            const int ends[2] = {i, k};
            const int32_t width = grid->pad[k] ? widest(grid, ends) : 0;
            const int vias = width > 0 ? fewest(grid, ends) : 0;
            result.open = (bool)(result.open || (grid->pad[k] && width == 0));
            result.width = width > 0 && (result.width == 0 || width < result.width)
                ? width : result.width;
            result.vias = vias > 0 && (result.vias == 0 || vias < result.vias)
                ? vias : result.vias;
        }
    }
    return result;
}

/* ---- The comparison ---------------------------------------------------------------------- */

static void compare_width(uint32_t item, const Expected *expected)
{
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    CHECK(found->has_value == (expected->width > 0), "the net has a way");
    CHECK(found->incomplete == expected->open || expected->pads < 2, "the net is open");
    if (found->has_value) {
        CHECK(found->low == expected->width && found->error == 0, "the narrowest track");
    }
}

static void compare_vias(uint32_t item, const Expected *expected)
{
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    CHECK(found->has_value == (expected->vias > 0), "the net has a layer change");
    if (found->has_value) {
        CHECK(found->low == (int64_t)expected->vias * CP_OBL_SCALE, "the fewest vias");
    } else {
        CHECK(found->none_found == (expected->pads > 1 && !expected->open), "nothing to find");
    }
}

/* ---- The current in each track ------------------------------------------------------------- */

/* The tracks are resistors with the same length, and a hole has no resistance. One ampere goes
 * from one end to the other. The equations of the currents at each place give the voltages. */
typedef struct {
    double rows[NODES][NODES + 1];
    double volts[NODES];
} Network;

/* A place with a hole is one node on both layers. */
static int node_of(const Grid *grid, int place)
{
    const int top = place % (int)PLACES;
    return grid->via[top] || grid->plated[top] ? top : place;
}

static void add_resistors(const Grid *grid, Network *net)
{
    for (int i = 0; i < (int)NODES; ++i) {
        for (int k = 0; k < (int)NODES; ++k) {
            const double wide = (double)grid->track[i][k] / 1e6;
            net->rows[node_of(grid, i)][node_of(grid, i)] += wide;
            net->rows[node_of(grid, i)][node_of(grid, k)] -= wide;
        }
    }
}

static void solve(Network *net)
{
    for (int i = 0; i < (int)NODES; ++i) {
        for (int row = 0; row < (int)NODES; ++row) {
            const double part = row == i ? 0.0 : net->rows[row][i] / net->rows[i][i];
            for (int k = i; k <= (int)NODES && row != i; ++k) {
                net->rows[row][k] -= part * net->rows[i][k];
            }
        }
    }
    for (int i = 0; i < (int)NODES; ++i) {
        net->volts[i] = net->rows[i][NODES] / net->rows[i][i];
    }
}

/* The highest density for one ampere, in A/mm2. */
static double real_density(const Grid *grid, const int ends[2])
{
    static Network net;
    const Network empty = {.volts = {0.0}};
    bool seen[NODES];
    double most = 0.0;
    net = empty;
    reach(grid, ends[0], 1, 0U, seen);
    add_resistors(grid, &net);
    net.rows[node_of(grid, ends[0])][NODES] = 1.0;
    for (int i = 0; i < (int)NODES; ++i) {
        /* The second end has 0 V, and a place without a way has no equation. */
        for (int k = 0; k <= (int)NODES && (i == node_of(grid, ends[1]) || !seen[i]
                                            || i != node_of(grid, i)); ++k) {
            net.rows[i][k] = k == i ? 1.0 : 0.0;
        }
    }
    solve(&net);
    for (int i = 0; i < (int)NODES; ++i) {
        for (int k = 0; k < (int)NODES; ++k) {
            const double volts = net.volts[node_of(grid, i)] - net.volts[node_of(grid, k)];
            most = seen[i] && grid->track[i][k] > 0 && volts > most ? volts : most;
        }
    }
    return most / 0.035;
}

/* The boards by what the check knows: only the upper limit, both limits, and a lower limit that
 * is the real density. */
typedef struct {
    int high;
    int both;
    int equal;
} Known;

/* The first two pads with a way. The function gives false if no two pads have one. */
static bool find_ends(const Grid *grid, int ends[2])
{
    ends[0] = 0;
    ends[1] = 0;
    for (int i = 0; i < (int)PLACES * (int)PLACES && ends[1] == 0; ++i) {
        const int pair[2] = {i / (int)PLACES, i % (int)PLACES};
        if (pair[0] < pair[1] && grid->pad[pair[0]] && grid->pad[pair[1]]
            && connects(grid, pair, 1, 0U)) {
            ends[0] = pair[0];
            ends[1] = pair[1];
        }
    }
    return (bool)(ends[1] != 0);
}

/* The real density is between the two limits. */
static void compare_density(const Grid *grid, uint32_t item, const int ends[2], Known *known)
{
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    const double low = (double)(found->low - found->error) / 1e6;
    const double high = (double)(found->low + found->error) / 1e6;
    const double real = real_density(grid, ends);
    CHECK(found->has_value, "there is a value");
    CHECK(low < real * 1.0001 && real < high * 1.0001, "the density is between the limits");
    CHECK(high < 1.0 / (0.5 * 0.035) * 1.02, "no track is narrower");
    if (low >= real * 1.0001 || real >= high * 1.0001) {
        printf("     J%d to J%d: %.3f to %.3f, and it is %.3f\n", ends[0], ends[1], low, high,
               real);
    }
    known->high += low > 0.0 ? 0 : 1;
    known->both += low > 0.0 ? 1 : 0;
    known->equal += low > real * 0.98 ? 1 : 0;
}

/* All obligations come before the first result: each new one measures all of them again. */
static void compare_board(const Grid *grid, uint32_t seed, const Expected *expected, Known *known)
{
    const bool same = (bool)(seed % 2U == 0U);
    /* No track is narrower than 0.5 mm. The other limit starts the search for a correction, which
     * takes most of the time: one board of five has it. */
    const int64_t least = seed % 5U == 0U ? 1 * MM : 500 * UM;
    int ends[2];
    char objects[32];
    uint32_t density = 0U;
    const uint32_t width = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", least, -1);
    const uint32_t vias = same
        ? mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN", 1 * MM, -1) : 0U;
    if (find_ends(grid, ends)) {
        (void)snprintf(objects, sizeof objects, "S:J%d.1 V:J%d.1", ends[0], ends[1]);
        density = mt_obligation(CP_OBL_CURRENT_DENSITY, objects, -1, 100 * MM);
        mt_input(density, CP_OBL_INPUT_CURRENT, 1 * MM);
    }
    compare_width(width, expected);
    if (density != 0U) {
        compare_density(grid, density, ends, known);
    }
    if (same) {
        compare_vias(vias, expected);
    }
}

void test_measure_current_random(void)
{
    static Grid grid;
    int changes = 0;
    int many = 0;
    int open = 0;
    Known known = {0, 0, 0};
    for (uint32_t seed = 1U; seed <= 48U; ++seed) {
        const int before = mt_failures();
        const bool same = (bool)(seed % 2U == 0U);
        mt_board();
        fill_grid(&grid, seed, same);
        CHECK(mt_open(), "open the board");
        const Expected expected = search_all(&grid);
        compare_board(&grid, seed, &expected, &known);
        changes += expected.vias > 0 ? 1 : 0;
        many += expected.vias > 1 ? 1 : 0;
        open += expected.open ? 1 : 0;
        if (mt_failures() > before) {
            printf("     seed %u\n", (unsigned)seed);
        }
    }
    CHECK(changes > 12 && many > 2 && open > 5 && open < 43, "the boards are different");
    CHECK(known.high < 3 && known.both > 40 && known.equal > 20, "the limits are often known");
}
