#include "test_measure_protection.h"
#include <math.h>
#include <stdio.h>

/* The start of a side branch on a line of many tracks. An editor makes one straight trace of
 * several tracks, for example with a new track at each branch. */

/* ---- A line that is divided ----------------------------------------------------------- */

/* The line goes from J1 (10, 10) to the corner (30, 10) and down to U1 (30, 40). The branch
 * goes from (30, 25) to D1 at the left. */
typedef struct {
    double splits[3]; /* On the first part of the line, or 0. */
    double down;      /* On the second part. */
    double width;
    const char *label;
} Divided;

static void line_part(double from, double to, bool down, double width)
{
    const int64_t one = llround(from * 1e6);
    const int64_t two = llround(to * 1e6);
    mt_track("F.Cu", down ? tp_at(30 * MM, one) : tp_at(one, 10 * MM),
             down ? tp_at(30 * MM, two) : tp_at(two, 10 * MM), (int32_t)lround(width * 1e6),
             "LINE");
}

static void divided_board(const Divided *line, CpBoardPoint place)
{
    double from = 10.0;
    tp_two_pins("J1", tp_at(10 * MM, 10 * MM), "LINE");
    tp_two_pins("U1", tp_at(30 * MM, 40 * MM), "LINE");
    tp_two_pins("D1", place, "LINE");
    for (size_t i = 0U; i < 3U && line->splits[i] > 0.0; ++i) {
        line_part(from, line->splits[i], false, line->width);
        from = line->splits[i];
    }
    line_part(from, 30.0, false, line->width);
    /* The tracks have different directions. */
    line_part(line->down, 10.0, true, line->width);
    line_part(line->down, 40.0, true, line->width);
}

static const Divided divided[] = {
    {{0.0, 0.0, 0.0}, 25.0, 0.3, "one track for each part"},
    {{22.0, 0.0, 0.0}, 25.0, 0.3, "the first part in two"},
    {{12.0, 14.0, 22.0}, 13.0, 0.3, "many short tracks"},
    {{29.95, 0.0, 0.0}, 10.05, 0.3, "directly before and after the corner"},
    {{10.55, 28.0, 29.5}, 10.4, 2.0, "wide tracks that are shorter than their width"},
};

static void test_divided_line(void)
{
    static const CpBoardPoint corner = {30 * MM, 10 * MM};
    mt_board();
    uint32_t item = 0U;
    for (size_t i = 0U; i < sizeof divided / sizeof divided[0]; ++i) {
        const Divided *line = &divided[i];
        /* The branch goes to the left, up to the pad at x = 21.5. */
        mt_again();
        divided_board(line, tp_at(21 * MM, 25 * MM));
        mt_track("F.Cu", tp_at(30 * MM, 25 * MM), tp_at(21 * MM, 25 * MM), 300 * UM, "LINE");
        CHECK(mt_open(), line->label);
        if (i == 0U) {
            item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1, 1 * MM);
        }
        mt_expect(item, CP_OBL_FAIL, 8500 * UM, 5 * UM);
        CHECK(mt_place_near(item, tp_at(30 * MM, 25 * MM), 160 * UM), line->label);
        /* The branch goes on straight from the corner to the pad at x = 34.5. */
        mt_again();
        divided_board(line, tp_at(35 * MM, 10 * MM));
        mt_track("F.Cu", corner, tp_at(35 * MM, 10 * MM), 300 * UM, "LINE");
        CHECK(mt_open(), line->label);
        mt_expect(item, CP_OBL_FAIL, 4500 * UM, 5 * UM);
        CHECK(mt_place_near(item, corner, 160 * UM), line->label);
        /* The part is on the line. */
        mt_again();
        divided_board(line, tp_at(30 * MM, 18 * MM));
        CHECK(mt_open(), line->label);
        mt_expect(item, CP_OBL_PASS, 0, 0);
    }
}

/* One straight trace with a narrow and a wide track. The pad touches only the wide one. */
static void test_two_widths(void)
{
    mt_board();
    uint32_t item = 0U;
    for (int i = 0; i < 2; ++i) {
        mt_again();
        tp_two_pins("J1", tp_at(10 * MM, 10 * MM), "LINE");
        tp_two_pins("U1", tp_at(50 * MM, 10 * MM), "LINE");
        /* The upper side of the pad is 0.9 mm from the middle of the line. */
        tp_two_pins("D1", tp_at(i == 0 ? 40 * MM : 20 * MM, 11400 * UM), "LINE");
        mt_track("F.Cu", tp_at(10 * MM, 10 * MM), tp_at(32 * MM, 10 * MM), 200 * UM, "LINE");
        mt_track("F.Cu", tp_at(50 * MM, 10 * MM), tp_at(32 * MM, 10 * MM), 2 * MM, "LINE");
        mt_track("F.Cu", tp_at(20 * MM, 10 * MM), tp_at(20 * MM, 11 * MM), 200 * UM, "LINE");
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1, 2 * MM);
        }
        mt_expect(item, CP_OBL_PASS, i == 0 ? 0 : 900 * UM, 5 * UM);
    }
}

/* ---- Random trees ---------------------------------------------------------------------- */

/* A line with 16 places in 4 rows and 4 columns, and exactly one way between two places. J1, D1
 * and three circuits are at places, each with a round pad and a plated hole. Each connection has
 * one to three tracks on one of the outer layers. */
enum {
    SIZE = 4,
    NODES = SIZE * SIZE,
    LINES = 2 * SIZE * (SIZE - 1),
    CIRCUITS = 3,
    ROOT = 0,     /* The connector in the list of places. */
    PART = 1,     /* The protection part. */
    BOARDS = 15
};

static const double pad_radius = 0.25;
static const double via_radius = 0.2;
/* From the middle of F.Cu to the middle of B.Cu. */
static const double depth = 1.535;

typedef struct {
    int one;
    int two;
    bool below;
    bool used;
} Line;

typedef struct {
    double x[SIZE];
    double y[SIZE];
    double width;
    Line lines[LINES];
    int up[NODES]; /* The line to the connector. */
    int above[NODES]; /* The place at its other end. */
    int level[NODES];
    int places[CIRCUITS + 2];
} Tree;

static uint32_t random_state = 11U;

static uint32_t random_below(uint32_t count)
{
    random_state = random_state * 1664525U + 1013904223U;
    return (random_state >> 8U) % count;
}

static double node_x(const Tree *tree, int node)
{
    return tree->x[node % SIZE];
}

static double node_y(const Tree *tree, int node)
{
    return tree->y[node / SIZE];
}

static int top_of(const int groups[NODES], int node)
{
    while (groups[node] != node) {
        node = groups[node];
    }
    return node;
}

/* Use each line that does not close a circle, in a random order. */
static void choose_lines(Tree *tree)
{
    int groups[NODES];
    int count = 0;
    for (int i = 0; i < NODES; ++i) {
        const Line right = {i, i + 1, random_below(3U) == 0U, false};
        const Line down = {i, i + SIZE, random_below(3U) == 0U, false};
        groups[i] = i;
        if (i % SIZE + 1 < SIZE) {
            tree->lines[count] = right;
            count++;
        }
        if (i / SIZE + 1 < SIZE) {
            tree->lines[count] = down;
            count++;
        }
    }
    for (int i = count - 1; i >= 0; --i) {
        const uint32_t other = random_below((uint32_t)i + 1U);
        const Line line = tree->lines[other];
        tree->lines[other] = tree->lines[i];
        tree->lines[i] = line;
        const int one = top_of(groups, line.one);
        const int two = top_of(groups, line.two);
        tree->lines[i].used = (bool)(one != two);
        groups[one] = two;
    }
}

/* Find the way of each place to the connector. */
static void find_ways(Tree *tree)
{
    for (int i = 0; i < NODES; ++i) {
        tree->up[i] = -1;
        tree->level[i] = -1;
    }
    tree->level[tree->places[ROOT]] = 0;
    for (int round = 0; round < NODES * LINES; ++round) {
        const Line *line = &tree->lines[round % LINES];
        const bool first = (bool)(tree->level[line->one] >= 0);
        const int from = first ? line->one : line->two;
        const int to = first ? line->two : line->one;
        if (line->used && tree->level[from] >= 0 && tree->level[to] < 0) {
            tree->level[to] = tree->level[from] + 1;
            tree->up[to] = round % LINES;
            tree->above[to] = from;
        }
    }
}

static void make_tree(Tree *tree)
{
    bool taken[NODES] = {false};
    double x = 10.0;
    double y = 10.0;
    for (int i = 0; i < SIZE; ++i) {
        tree->x[i] = x;
        tree->y[i] = y;
        x += 3.0 + 0.01 * random_below(400U);
        y += 3.0 + 0.01 * random_below(400U);
    }
    tree->width = 0.1 + 0.05 * random_below(3U);
    choose_lines(tree);
    for (int i = 0; i < CIRCUITS + 2; ++i) {
        do {
            tree->places[i] = (int)random_below(NODES);
        } while (taken[tree->places[i]]);
        taken[tree->places[i]] = true;
    }
    find_ways(tree);
}

/* ---- The expected values ---------------------------------------------------------------- */

static bool is_place(const Tree *tree, int node)
{
    bool found = false;
    for (int i = 0; i < CIRCUITS + 2; ++i) {
        found = (bool)(found || tree->places[i] == node);
    }
    return found;
}

/* The lines of the place are on both sides of the board. */
static bool has_change(const Tree *tree, int node)
{
    bool sides[2] = {false, false};
    for (int i = 0; i < LINES; ++i) {
        const Line *line = &tree->lines[i];
        if (line->used && (line->one == node || line->two == node)) {
            sides[line->below ? 1 : 0] = true;
        }
    }
    return (bool)(sides[0] && sides[1]);
}

/* How much shorter the way is at a corner, because it goes along the inner edge. */
static double corner_saves(const Tree *tree, int node)
{
    const double radius = is_place(tree, node) ? pad_radius
                                               : (has_change(tree, node) ? via_radius : 0.0);
    const double half = 0.5 * tree->width;
    if (radius <= half) {
        return tree->width;
    }
    const double reach = sqrt(radius * radius - half * half);
    return 2.0 * reach - sqrt(2.0) * (reach - half);
}

static bool is_corner(const Tree *tree, int one, int two)
{
    const Line *first = &tree->lines[one];
    const Line *second = &tree->lines[two];
    return (bool)((first->two == first->one + 1) != (second->two == second->one + 1));
}

static double line_length(const Tree *tree, int line)
{
    const Line *of = &tree->lines[line];
    return node_x(tree, of->two) - node_x(tree, of->one) + node_y(tree, of->two)
        - node_y(tree, of->one);
}

/* The way from the middle of the protection part to a place nearer to the connector. last is the
 * last line of the way. */
static double way_to(const Tree *tree, int node, int *last)
{
    int at = tree->places[PART];
    double length = 0.0;
    *last = -1;
    while (at != node) {
        const int line = tree->up[at];
        length += line_length(tree, line);
        if (*last >= 0 && tree->lines[*last].below != tree->lines[line].below) {
            length += depth;
        } else if (*last >= 0 && is_corner(tree, *last, line)) {
            length -= corner_saves(tree, at);
        }
        *last = line;
        at = tree->above[at];
    }
    return length;
}

/* The branch of the path to a circuit. It starts where the ways to the circuit and to the
 * protection part go away from each other. */
static double branch_of(const Tree *tree, int circuit)
{
    int part = tree->places[PART];
    int at = circuit;
    int ahead = -1; /* The line of the path behind the start of the branch. */
    int first = -1;
    while (at != part) {
        const bool lower = (bool)(tree->level[at] > tree->level[part]);
        ahead = lower ? tree->up[at] : (tree->level[at] == tree->level[part] ? tree->up[at]
                                                                             : ahead);
        if (tree->level[at] >= tree->level[part]) {
            const bool same = (bool)(tree->level[at] == tree->level[part]);
            at = tree->above[at];
            part = same ? tree->above[part] : part;
        } else {
            part = tree->above[part];
        }
    }
    if (at == tree->places[PART]) {
        return 0.0;
    }
    double length = way_to(tree, at, &first) - pad_radius;
    if (at == tree->places[ROOT]) {
        return length - pad_radius;
    }
    const bool below = tree->lines[first].below;
    const bool other = (bool)(tree->lines[tree->up[at]].below != below
                              && (ahead < 0 || tree->lines[ahead].below != below));
    return length + (other ? depth : 0.0);
}

/* The circuits between the connector and the protection part. */
static int count_before(const Tree *tree)
{
    int count = 0;
    for (int at = tree->places[PART]; at != tree->places[ROOT]; at = tree->above[at]) {
        count += at != tree->places[PART] && is_place(tree, at) ? 1 : 0;
    }
    return count;
}

/* ---- The board --------------------------------------------------------------------------- */

/* A part with its pin 1 at the place, and a small pin 2 beside it. */
static void draw_part(const Tree *tree, const char *name, int node, const char *other)
{
    mt_add("(footprint \"T:Part\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size %.3f %.3f) (drill 0.3) (layers \"*.Cu\")"
           " (net \"LINE\") (uuid %s_1))\n"
           "(pad \"2\" smd rect (at 1.1 1.2) (size 0.4 0.4) (layers \"F.Cu\") (net \"%s\")"
           " (uuid %s_2)))\n",
           name, node_x(tree, node), node_y(tree, node), name, 2.0 * pad_radius,
           2.0 * pad_radius, name, other, name);
}

/* The tracks of one line. The places between them are anywhere, also directly at an end. */
static void draw_line(const Tree *tree, const Line *line)
{
    const uint32_t count = 1U + random_below(3U);
    const double x = node_x(tree, line->two) - node_x(tree, line->one);
    const double y = node_y(tree, line->two) - node_y(tree, line->one);
    double from = 0.0;
    for (uint32_t i = 0U; i < count; ++i) {
        const double rest = 1.0 - from;
        const double part = random_below(3U) == 0U ? 0.01 : 0.01 * (5.0 + random_below(90U));
        const double to = i + 1U == count ? 1.0 : from + rest * part;
        const CpBoardPoint ends[2] = {
            tp_at(llround((node_x(tree, line->one) + from * x) * 1e6),
                  llround((node_y(tree, line->one) + from * y) * 1e6)),
            tp_at(llround((node_x(tree, line->one) + to * x) * 1e6),
                  llround((node_y(tree, line->one) + to * y) * 1e6))};
        const uint32_t turned = random_below(2U);
        mt_track(line->below ? "B.Cu" : "F.Cu", ends[turned], ends[1U - turned],
                 (int32_t)lround(tree->width * 1e6), "LINE");
        from = to;
    }
}

static void draw_tree(const Tree *tree)
{
    static const char *const circuits[CIRCUITS] = {"U1", "U2", "U3"};
    draw_part(tree, "J1", tree->places[ROOT], "GND");
    draw_part(tree, "D1", tree->places[PART], "GND");
    for (int i = 0; i < CIRCUITS; ++i) {
        draw_part(tree, circuits[i], tree->places[i + 2], "OUT");
    }
    for (int i = 0; i < LINES; ++i) {
        if (tree->lines[i].used) {
            draw_line(tree, &tree->lines[i]);
        }
    }
    for (int i = 0; i < NODES; ++i) {
        if (has_change(tree, i) && !is_place(tree, i)) {
            mt_add("(via (at %.6f %.6f) (size %.3f) (drill 0.2) (layers \"F.Cu\" \"B.Cu\")"
                   " (net \"LINE\") (uuid V%d))\n", node_x(tree, i), node_y(tree, i),
                   2.0 * via_radius, i);
        }
    }
}

/* Compare the three rules of the path with the calculation on the tree. */
static void test_random_trees(void)
{
    static Tree tree;
    uint32_t items[3] = {0U, 0U, 0U};
    mt_board();
    for (int i = 0; i < BOARDS; ++i) {
        int last = -1;
        double worst = 0.0;
        make_tree(&tree);
        mt_again();
        draw_tree(&tree);
        CHECK(mt_open(), "open the board with a random line");
        if (i == 0) {
            items[0] = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1,
                                     200 * MM);
            items[1] = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1,
                                     200 * MM);
            items[2] = mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1,
                                     9 * MM);
        }
        for (int k = 0; k < CIRCUITS; ++k) {
            worst = fmax(worst, branch_of(&tree, tree.places[k + 2]));
        }
        const double way = way_to(&tree, tree.places[ROOT], &last) - 2.0 * pad_radius;
        mt_expect(items[0], CP_OBL_PASS, llround(worst * 1e6), 30 * UM);
        mt_expect(items[1], CP_OBL_PASS, llround(way * 1e6), 30 * UM);
        mt_expect(items[2], CP_OBL_PASS, count_before(&tree) * (int64_t)MM, 0);
    }
}

/* ---- Two branches with almost the same length ----------------------------------------- */

enum {
    LINE_Y = 5,
    PAD_X = 50,
    PAD_Y = 75,
    NARROW = 50 /* Half of the width of each track, in micrometres. */
};

/* The shortest way from the middle of the line to the round pad. The track to the pad starts at
 * this distance from the middle of the board. The way goes across the line and around the inner
 * corner between the two tracks. */
static double straight_branch(double away)
{
    const double half = (double)NARROW / 1e3;
    const double down = (double)(PAD_Y - LINE_Y);
    const double length = hypot(away, down);
    const double corner = away - half * (away + length) / down;
    return half + hypot(corner, down - half) - pad_radius;
}

/* The search looks at positions with a distance of about 0.2 mm on the line. The shorter one of the
 * two ways can start between them, so the other one is the result: it is 0.015 mm longer on some of
 * these boards. The error includes the difference. */
static void test_two_branches(void)
{
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 5; ++i) {
        const double left = 39.915 - 0.017 * (double)i;
        const double right = left + 0.03;
        const double ends[] = {(double)PAD_X - left, (double)PAD_X + right};
        mt_again();
        tp_two_pins("J1", tp_at(5 * MM, LINE_Y * MM), "LINE");
        tp_two_pins("U1", tp_at(95 * MM, LINE_Y * MM), "LINE");
        tp_part("D1", tp_at(PAD_X * MM, PAD_Y * MM));
        mt_add("(pad \"1\" smd circle (at 0 0) (size %.3f %.3f) (layers \"F.Cu\") (net \"LINE\")"
               " (uuid D1_1))\n(pad \"2\" smd rect (at 3 0) (size 1 1) (layers \"F.Cu\")"
               " (net \"GND\") (uuid D1_2)))\n", 2.0 * pad_radius, 2.0 * pad_radius);
        mt_track("F.Cu", tp_at(5 * MM, LINE_Y * MM), tp_at(95 * MM, LINE_Y * MM),
                 2 * NARROW * UM, "LINE");
        for (int k = 0; k < 2; ++k) {
            mt_track("F.Cu", tp_at(llround(ends[k] * 1e6), LINE_Y * MM),
                     tp_at(PAD_X * MM, PAD_Y * MM), 2 * NARROW * UM, "LINE");
        }
        CHECK(mt_open(), "open the board with two branches");
        if (i == 0) {
            item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1, 200 * MM);
        }
        const CpOblMeasurement *found = &mt_judge(item)->measured;
        const double want = 1e6 * fmin(straight_branch(left), straight_branch(right));
        CHECK(fabs((double)found->low - want) <= (double)found->error, "the error is large enough");
        CHECK(found->error < 200 * UM, "the error is not more than one step");
    }
}

/* ---- Several routes through parts in series --------------------------------------------------- */

/* A chain of resistors from J1 to D1, on its own line of the board. x is the place of the way down and up. */
typedef struct {
    int parts;
    double y;
} Chain;

/* Bit i of lanes is chain i. The nets between the parts of a chain have its number. */
static void write_chains(const Chain *chains, unsigned lanes)
{
    tp_two_pins("J1", tp_at(5 * MM, 10 * MM), "IN");
    tp_two_pins("D1", tp_at(60 * MM, 10 * MM), "LINE");
    for (int i = 0; i < 3; ++i) {
        const int64_t y = llround(chains[i].y * 1e6);
        char net[16] = "IN";
        int64_t x = 5 * MM;
        if ((lanes & (1U << (unsigned)i)) == 0U) {
            continue;
        }
        mt_track("F.Cu", tp_at(x, 10 * MM), tp_at(x, y), 200 * UM, net);
        for (int k = 0; k < chains[i].parts; ++k) {
            const int64_t at = 5 * MM + 55 * (int64_t)MM * (k + 1) / (chains[i].parts + 1);
            char name[16];
            char next[16];
            (void)snprintf(name, sizeof name, "R%d%d", i + 1, k + 1);
            if (k + 1 < chains[i].parts) {
                (void)snprintf(next, sizeof next, "N%d%d", i, k);
            } else {
                (void)snprintf(next, sizeof next, "LINE");
            }
            mt_track("F.Cu", tp_at(x, y), tp_at(at - 800 * UM, y), 200 * UM, net);
            mt_two_pads(name, "22", tp_at(at, y), 0, net, next);
            (void)snprintf(net, sizeof net, "%s", next);
            x = at + 800 * UM;
        }
        mt_track("F.Cu", tp_at(x, y), tp_at(60 * MM, y), 200 * UM, net);
        mt_track("F.Cu", tp_at(60 * MM, y), tp_at(60 * MM, 10 * MM), 200 * UM, net);
    }
}

/* The route is the shortest one, also if another one has fewer parts. With all chains, the value is the smallest one of
 * the chains alone. */
static void test_shortest_chain(void)
{
    static const int counts[6][3] = {{1, 2, 3}, {1, 3, 2}, {2, 1, 3}, {2, 3, 1}, {3, 1, 2}, {3, 2, 1}};
    static const double lines[3] = {12.0, 20.0, 40.0};
    for (int i = 0; i < 6; ++i) {
        Chain chains[3];
        int64_t least = INT64_MAX;
        for (int k = 0; k < 3; ++k) {
            chains[k] = (Chain){counts[i][k], lines[k]};
        }
        mt_board();
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1, 65 * MM);
        for (unsigned lanes = 1U; lanes < 8U; ++lanes) {
            mt_again();
            write_chains(chains, lanes);
            CHECK(mt_open(), "open the board with chains");
            const CpOblResult *judged = mt_judge(item);
            const int64_t value = judged->measured.low;
            const bool alone = (bool)(lanes == 1U || lanes == 2U || lanes == 4U);
            least = alone && lanes == 1U ? value : least; /* The first chain is always the shortest one. */
            const bool good = (bool)(judged->measured.has_value && (lanes & 1U) != 0U ? value == least : value > least);
            CHECK(good && judged->state == ((lanes & 1U) != 0U ? CP_OBL_PASS : CP_OBL_FAIL), "the shortest chain");
            if (!good) {
                printf("     %d %d %d parts, chains %u: %.3f mm in place of %.3f mm\n", counts[i][0], counts[i][1],
                       counts[i][2], lanes, (double)value / 1e6, (double)least / 1e6);
            }
        }
    }
}

/* Two ways to the net MID, and one part behind it. The way with two parts is the shorter one. */
static void test_shared_part(void)
{
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1, 60 * MM);
    for (int long_way = 0; long_way < 2; ++long_way) {
        mt_again();
        tp_two_pins("J1", tp_at(5 * MM, 10 * MM), "IN");
        tp_two_pins("D1", tp_at(50 * MM, 10 * MM), "LINE");
        mt_two_pads("R2", "22", tp_at(15 * MM, 10 * MM), 0, "IN", "NEXT");
        mt_two_pads("R3", "22", tp_at(25 * MM, 10 * MM), 0, "NEXT", "MID");
        mt_two_pads("R4", "22", tp_at(40 * MM, 10 * MM), 0, "MID", "LINE");
        mt_track("F.Cu", tp_at(5 * MM, 10 * MM), tp_at(14200 * UM, 10 * MM), 200 * UM, "IN");
        mt_track("F.Cu", tp_at(15800 * UM, 10 * MM), tp_at(24200 * UM, 10 * MM), 200 * UM, "NEXT");
        mt_track("F.Cu", tp_at(25800 * UM, 10 * MM), tp_at(39200 * UM, 10 * MM), 200 * UM, "MID");
        mt_track("F.Cu", tp_at(40800 * UM, 10 * MM), tp_at(50 * MM, 10 * MM), 200 * UM, "LINE");
        if (long_way == 1) {
            mt_two_pads("R1", "22", tp_at(20 * MM, 60 * MM), 0, "IN", "MID");
            mt_track("F.Cu", tp_at(5 * MM, 10 * MM), tp_at(5 * MM, 60 * MM), 200 * UM, "IN");
            mt_track("F.Cu", tp_at(5 * MM, 60 * MM), tp_at(19200 * UM, 60 * MM), 200 * UM, "IN");
            mt_track("F.Cu", tp_at(20800 * UM, 60 * MM), tp_at(35 * MM, 60 * MM), 200 * UM, "MID");
            mt_track("F.Cu", tp_at(35 * MM, 60 * MM), tp_at(35 * MM, 10 * MM), 200 * UM, "MID");
        }
        CHECK(mt_open(), "open the board with two ways to a net");
        mt_expect(item, CP_OBL_PASS, 44 * MM, MM);
    }
}

void test_measure_protection_path(void)
{
    test_shortest_chain();
    test_shared_part();
    test_two_branches();
    test_divided_line();
    test_two_widths();
    test_random_trees();
}
