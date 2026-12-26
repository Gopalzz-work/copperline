#include "measure_all.h"
#include <stdio.h>
#include <string.h>

/* The order of the objects in the board file, and the order of the objects with the same role in an
 * obligation, are no facts of the design. So each order must give the same state, value, error and
 * counts. If two places are equally bad, the result can name the one or the other.
 *
 * The first test does this for each rule on the board of measure_all_board.c, the second one for
 * random boards with a clock, a pair, slots in the planes and vias on a grid, so many distances are
 * equal. */

enum {
    /* The number of random boards, and the orders of the file for each of them. */
#if defined(MT_SANITIZER)
    BOARDS = 6,
    ORDERS = 1,
    RULE_BOARDS_STEP = 2, /* Not the board with two layers. */
#else
    BOARDS = 60,
    ORDERS = 3,
    RULE_BOARDS_STEP = 1,
#endif
    ITEMS_MAX = 80,
    HOLES_MAX = 24,
    STEP = 500000 /* The grid of the random boards. */
};

/* What each order must give. */
typedef struct {
    CpOblRuleId rule;
    CpOblState state;
    CpOblReason reason;
    CpOblMeasurement value;
    char note[CP_MEASURE_NOTE_CAP];
} Answer;

static Answer first[ITEMS_MAX];
static uint32_t numbers[ITEMS_MAX];
static size_t item_count = 0U;

/* The triangles of a plane follow the order of the file. Their sums differ by a rounding error,
 * which is much smaller than the error of an impedance. The smallest and the largest impedance can
 * also be at one place or at two. */
static bool near(int64_t one, int64_t two, int64_t most)
{
    return (bool)(one - two <= most && two - one <= most);
}

static bool same(const Answer *one, const Answer *two)
{
    const bool ohm = (bool)(one->rule == CP_OBL_IMPEDANCE_SINGLE
                            || one->rule == CP_OBL_IMPEDANCE_DIFFERENTIAL);
    const int64_t most = ohm ? (int64_t)CP_OBL_SCALE / 10000 : 0;
    const CpOblMeasurement *a = &one->value;
    const CpOblMeasurement *b = &two->value;
    return (bool)(one->state == two->state && one->reason == two->reason
                  && a->examined == b->examined && a->skipped == b->skipped
                  && a->absent == b->absent && a->incomplete == b->incomplete
                  && a->none_found == b->none_found && a->has_value == b->has_value
                  && near(a->low, b->low, most) && near(a->high, b->high, most)
                  && near(a->error, b->error, most)
                  && (ohm || a->place_count == b->place_count));
}

static void print_answer(const char *order, const Answer *answer)
{
    printf("     %s: state %s, examined %u, skipped %u, places %u, incomplete %d, value %lld to "
           "%lld, error %lld\n     %s\n", order, cp_obl_state_name(answer->state),
           (unsigned)answer->value.examined, (unsigned)answer->value.skipped,
           (unsigned)answer->value.place_count, (int)answer->value.incomplete,
           (long long)answer->value.low, (long long)answer->value.high,
           (long long)answer->value.error, answer->note);
}

static void read_answer(uint32_t number, Answer *answer)
{
    const CpOblResult *result = mt_judge(number);
    answer->rule = mt_rule(number);
    answer->state = result->state;
    answer->reason = result->reason;
    answer->value = result->measured;
    (void)snprintf(answer->note, sizeof answer->note, "%s", mt_answer(number)->note);
}

static void keep_answers(void)
{
    for (size_t i = 0U; i < item_count; ++i) {
        read_answer(numbers[i], &first[i]);
    }
}

static void compare_answers(const char *where, unsigned board, unsigned order)
{
    static Answer now;
    for (size_t i = 0U; i < item_count; ++i) {
        read_answer(numbers[i], &now);
        if (!same(&first[i], &now)) {
            CHECK(false, "each order of the file gives the same result");
            printf("     %s %u, order %u, %s\n", where, board, order,
                   cp_obl_rule(mt_rule(numbers[i]))->name);
            print_answer("the first order", &first[i]);
            print_answer("this order", &now);
        }
    }
}

static void add_item(uint32_t number)
{
    if (number != 0U && item_count < (size_t)ITEMS_MAX) {
        numbers[item_count] = number;
        item_count++;
    }
}

/* ---- Each rule ------------------------------------------------------------------------------ */

static void test_each_rule(const MaBoard *board, unsigned number)
{
    mt_board();
    mt_measure_once();
    item_count = 0U;
    ma_board(board);
    CHECK(mt_open(), "open the first order");
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        if (example != NULL) {
            add_item(ma_add(example, example->objects, MA_LIMIT_NORMAL));
        }
    }
    keep_answers();
    for (unsigned order = 1U; order <= (unsigned)ORDERS; ++order) {
        mt_new_memory();
        ma_board(board);
        mt_shuffle(100U * number + order);
        CHECK(mt_open(), "open another order");
        compare_answers("the board of all rules", number, order);
    }
}

/* ---- Random boards --------------------------------------------------------------------------- */

static uint64_t now = 1U;

/* A number from 0 to count - 1. */
static int32_t any(int32_t count)
{
    now = now * 6364136223846793005ULL + 1442695040888963407ULL;
    return (int32_t)((now >> 33U) % (uint64_t)count);
}

static CpBoardPoint on_grid(int32_t x, int32_t y)
{
    return (CpBoardPoint){x * STEP, y * STEP};
}

typedef struct {
    CpBoardBox list[HOLES_MAX];
    size_t count;
} Holes;

static void add_hole(Holes *holes, CpBoardPoint low, CpBoardPoint high)
{
    if (holes->count < (size_t)HOLES_MAX) {
        holes->list[holes->count] = (CpBoardBox){low, high};
        holes->count++;
    }
}

/* A via with a clearance hole in the planes of the other nets. */
static void via(Holes *holes, const char *name, unsigned number, CpBoardPoint at, const char *net)
{
    char full[16];
    const int32_t half = 500 * UM;
    (void)snprintf(full, sizeof full, "%s%u", name, number);
    mt_via(full, at, net);
    add_hole(holes, (CpBoardPoint){at.x - half, at.y - half},
             (CpBoardPoint){at.x + half, at.y + half});
}

/* A clock from one part to the other one, with a layer change at some of its corners. */
static void add_clock(Holes *others)
{
    int32_t x = 24;
    int32_t y = 40;
    bool top = true;
    mt_two_pads("R1", "33R", (CpBoardPoint){12 * MM - 800 * UM, 20 * MM}, 0, "DRV", "CLK");
    for (unsigned i = 0U; i < 7U; ++i) {
        const int32_t next_x = x + 6 + any(6);
        const int32_t next_y = 30 + any(20);
        const bool change = (bool)(i == 6U ? !top : any(2) == 0);
        const int32_t width = any(4) == 0 ? 300 * UM : 200 * UM;
        mt_track(top ? "F.Cu" : "B.Cu", on_grid(x, y), on_grid(next_x, next_y), width, "CLK");
        if (any(5) == 0) {
            mt_track(top ? "F.Cu" : "B.Cu", on_grid(x, y), on_grid(next_x, next_y), 250 * UM, "CLK");
        }
        x = next_x;
        y = next_y;
        if (change) {
            via(others, "K", i, on_grid(x, y), "CLK");
            top = !top;
        }
    }
    mt_two_pads("U1", "U", (CpBoardPoint){x * STEP + 800 * UM, y * STEP}, 0, "CLK", "GND");
}

/* A pair with a jog, and sometimes with a layer change. */
static void add_pair(Holes *others)
{
    static const char *const nets[2] = {"CK_P", "CK_N"};
    const int32_t middle = 50 + any(20);
    const bool change = (bool)(any(2) == 0);
    const bool bend = (bool)(any(2) == 0);
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t side = i == 0 ? -200 * UM : 200 * UM;
        const int32_t out = i == 0 ? -500 * UM : 500 * UM;
        const CpBoardPoint start = {12 * MM, 34 * MM + side};
        const CpBoardPoint turn = {(middle - 4) * STEP, 34 * MM + side};
        const CpBoardPoint far = {middle * STEP, 34 * MM + (change || bend ? out : side)};
        const CpBoardPoint back = {(middle + 4) * STEP, 34 * MM + side};
        const CpBoardPoint end = {48 * MM, 34 * MM + side};
        const char *last = change ? "B.Cu" : "F.Cu";
        mt_track("F.Cu", start, turn, 200 * UM, nets[i]);
        mt_track("F.Cu", turn, far, 200 * UM, nets[i]);
        mt_track(last, far, back, 200 * UM, nets[i]);
        mt_track(last, back, end, 200 * UM, nets[i]);
        if (change) {
            via(others, "D", (unsigned)i, far, nets[i]);
        }
        if (any(4) == 0) {
            mt_track("F.Cu", (CpBoardPoint){16 * MM, start.y}, (CpBoardPoint){18 * MM, start.y},
                     300 * UM, nets[i]);
        }
    }
}

static void copy_holes(const Holes *from, Holes *to)
{
    for (size_t i = 0U; i < from->count; ++i) {
        add_hole(to, from->list[i].min, from->list[i].max);
    }
}

/* A plane layer: one ground, a ground and a supply, or two areas of the ground, with slots. */
static void add_plane(const char *layer, const Holes *signal, const Holes *ground,
                      const Holes *supply)
{
    const CpBoardBox all = {{5 * MM, 5 * MM}, {70 * MM, 45 * MM}};
    const int32_t kind = any(4);
    const int32_t split = (40 + any(40)) * STEP;
    CpBoardBox left = all;
    CpBoardBox right = all;
    Holes in_ground = {.count = 0U};
    Holes in_supply = {.count = 0U};
    copy_holes(signal, &in_ground);
    copy_holes(signal, &in_supply);
    copy_holes(supply, &in_ground);
    copy_holes(ground, &in_supply);
    for (int32_t i = any(3); i > 0; --i) {
        const CpBoardPoint low = on_grid(24 + any(60), 28 + any(20));
        const CpBoardPoint high = {low.x + (1 + any(3)) * STEP, low.y + (2 + any(20)) * STEP};
        add_hole(&in_ground, low, high);
    }
    left.max.x = split - 200 * UM;
    right.min.x = split + 200 * UM;
    if (kind < 2) {
        mt_plane("GND", layer, all, in_ground.list, in_ground.count);
    } else {
        mt_plane("GND", layer, left, in_ground.list, in_ground.count);
        mt_plane(kind == 2 ? "GND" : "VDD", layer, right,
                 kind == 2 ? in_ground.list : in_supply.list,
                 kind == 2 ? in_ground.count : in_supply.count);
    }
}

static void random_board(unsigned number)
{
    Holes signal = {.count = 0U};
    Holes ground = {.count = 0U};
    Holes supply = {.count = 0U};
    now = number * 7919ULL + 1U;
    mt_again();
    add_clock(&signal);
    add_pair(&signal);
    for (unsigned i = 0U; i < 6U; ++i) {
        via(&ground, "G", i, on_grid(24 + any(60), 26 + any(26)), "GND");
    }
    for (unsigned i = 0U; i < 2U; ++i) {
        via(&supply, "P", i, on_grid(24 + any(60), 26 + any(26)), "VDD");
    }
    mt_track("F.Cu", on_grid(24, 56 + any(4)), on_grid(80, 56 + any(4)), 200 * UM, "SIG");
    mt_track("F.Cu", on_grid(24, 72), on_grid(90, 72), 200 * UM, "GND");
    for (int32_t i = any(3); i > 0; --i) {
        /* Ground or another trace of the pair beside the pair. */
        const CpBoardPoint start = {(26 + any(40)) * STEP, 34 * MM + (any(2) == 0 ? 600 : -600) * UM};
        const CpBoardPoint end = {start.x + (1 + any(12)) * STEP, start.y};
        mt_track("F.Cu", start, end, (100 + 50 * any(3)) * UM, any(3) == 0 ? "CK_N" : "GND");
    }
    if (any(3) == 0) {
        /* A supply zone without a fill, so its copper is not known. */
        const CpBoardPoint low = on_grid(24 + any(60), 28 + any(30));
        mt_add("(zone (net \"%s\") (layer \"F.Cu\") (uuid unfilled) (hatch edge 0.5)\n"
               "(connect_pads yes (clearance 0.2)) (min_thickness 0.2)\n"
               "(polygon (pts (xy %d %d) (xy %d %d) (xy %d %d))))\n",
               any(2) == 0 ? "SIG" : "OTHER", low.x / MM, low.y / MM, low.x / MM + 1 + any(8),
               low.y / MM, low.x / MM + 1, low.y / MM + 1 + any(5));
    }
    add_plane("In1.Cu", &signal, &ground, &supply);
    add_plane("In2.Cu", &signal, &ground, &supply);
}

/* The two texts have the objects of the same role in another order. */
typedef struct {
    CpOblRuleId rule;
    const char *objects;
    const char *turned;
    int64_t limit;
} Rule;

static const Rule rules[] = {
    {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=CLK R:=GND", NULL, 0},
    {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=CK_P S:=CK_N R:=GND", "R:=GND S:=CK_N S:=CK_P", 0},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=CLK R:=GND", NULL, 0},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=CK_P S:=CK_N R:=GND", "R:=GND S:=CK_N S:=CK_P", 0},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=CLK R:=GND", NULL, 2 * MM},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=CK_P S:=CK_N R:=GND", "R:=GND S:=CK_N S:=CK_P",
     2 * MM},
    {CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", NULL, 0},
    {CP_OBL_RETURN_UNCONNECTED_COPPER, "", NULL, 0},
    {CP_OBL_PAIR_WIDTH, "S:=CK_P S:=CK_N", "S:=CK_N S:=CK_P", 200 * UM},
    {CP_OBL_PAIR_GAP, "S:=CK_P S:=CK_N", "S:=CK_N S:=CK_P", 200 * UM},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=CK_P S:=CK_N", "S:=CK_N S:=CK_P", MM},
    {CP_OBL_PAIR_UNPAIRED_VIAS, "S:=CK_P S:=CK_N", "S:=CK_N S:=CK_P", 0},
    {CP_OBL_PAIR_SPACING, "S:=CK_P S:=CK_N R:=GND", "R:=GND S:=CK_N S:=CK_P", 500 * UM},
    {CP_OBL_MATCHING_PAIR_SKEW, "S:=CK_P S:=CK_N", "S:=CK_N S:=CK_P", MM},
    {CP_OBL_MATCHING_GROUP_SPREAD, "S:=CK_P S:=CK_N S:=CLK", "S:=CLK S:=CK_N S:=CK_P", MM},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=CK_P S:=CK_N S:=CLK", "S:=CLK S:=CK_N S:=CK_P", 0},
    {CP_OBL_IMPEDANCE_SINGLE, "S:=CLK R:=GND", NULL, 90 * CP_OBL_SCALE},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, "S:=CK_P S:=CK_N R:=GND", "R:=GND S:=CK_N S:=CK_P",
     100 * CP_OBL_SCALE},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=CLK R:=GND", NULL, 200 * UM},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=CLK", NULL, MM},
    {CP_OBL_GENERAL_TRACE_LENGTH, "S:=CLK", NULL, MM},
    {CP_OBL_CRITICAL_SPACING, "S:=CLK R:=GND", NULL, MM},
    {CP_OBL_CRITICAL_SPACING, "S:=CK_P S:=CK_N R:=GND", "R:=GND S:=CK_N S:=CK_P", MM}};

static void add_rules(void)
{
    item_count = 0U;
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const Rule *rule = &rules[i];
        const bool lower = (bool)(cp_obl_rule(rule->rule)->bound == CP_OBL_BOUND_MIN);
        add_item(mt_obligation(rule->rule, rule->objects, lower ? rule->limit : -1,
                               lower ? -1 : rule->limit));
    }
}

/* The set of obligations sorts nothing, so another text is another obligation. */
static void compare_turned(unsigned board)
{
    static Answer turned;
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const Rule *rule = &rules[i];
        const bool lower = (bool)(cp_obl_rule(rule->rule)->bound == CP_OBL_BOUND_MIN);
        if (rule->turned == NULL) {
            continue;
        }
        const uint32_t number = mt_obligation(rule->rule, rule->turned, lower ? rule->limit : -1,
                                              lower ? -1 : rule->limit);
        read_answer(number, &turned);
        if (!same(&first[i], &turned)) {
            CHECK(false, "each order of the obligation gives the same result");
            printf("     random board %u, %s\n", board, cp_obl_rule(rule->rule)->name);
            print_answer(rule->objects, &first[i]);
            print_answer(rule->turned, &turned);
        }
    }
}

static void test_random_board(unsigned number)
{
    mt_board();
    mt_measure_once();
    random_board(number);
    CHECK(mt_open(), "open a random board");
    add_rules();
    keep_answers();
    compare_turned(number);
    for (unsigned order = 1U; order <= (unsigned)ORDERS; ++order) {
        mt_new_memory();
        random_board(number);
        mt_shuffle(1000U * number + order);
        CHECK(mt_open(), "open a random board in another order");
        compare_answers("random board", number, order);
    }
}

void test_measure_order(void)
{
    static const MaBoard boards[] = {
        {.layers = 4U}, {.layers = 2U}, {.layers = 4U, .features = MA_ALL_FEATURES}};
    for (unsigned i = 0U; i < (unsigned)(sizeof boards / sizeof boards[0]);
         i += (unsigned)RULE_BOARDS_STEP) {
        test_each_rule(&boards[i], i);
    }
    for (unsigned i = 0U; i < (unsigned)BOARDS; ++i) {
        test_random_board(i);
    }
}
