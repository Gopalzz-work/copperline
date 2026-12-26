#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"

/* Less copper or a larger opening never makes a result better.
 *
 * The first test makes an opening of the planes larger in steps, and the second one removes each track
 * and each via of the nets of an obligation. Both compare all rules. The next tests are boards with a
 * known answer. */

enum {
    TEXT = 32
};

/* ---- All rules -------------------------------------------------------------------------- */

/* The definition of these rules counts copper as bad, also that of the ground net. */
static bool can_improve(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_ISOLATION_CLEARANCE || rule == CP_OBL_ISOLATION_CREEPAGE
                  || rule == CP_OBL_ISOLATION_BRIDGES || rule == CP_OBL_STACKUP_ASYMMETRY);
}

/* The limit is a little better than the value of the first board, so this fails there for certain. */
static uint32_t add_strict(CpOblRuleId rule, const CpOblResult *before)
{
    const MaExample *example = ma_example(rule);
    const CpOblMeasurement *value = &before->measured;
    const bool max = (bool)(cp_obl_rule(rule)->bound != CP_OBL_BOUND_MIN);
    /* The limit of a count is a whole number. */
    const int64_t step = cp_obl_rule(rule)->quantity == CP_OBL_COUNT ? CP_OBL_SCALE : 1;
    const int64_t limit = max ? (value->high - value->error - 1) / step * step
                              : (value->low + value->error + step) / step * step;
    const CpOblLimit wanted = ma_limit_at(example, limit > 0 ? limit : 0);
    return ma_add_limit(example, example->objects, &wanted);
}

/* The result of the board with less copper, if it is better than that of the board before. */
static bool is_better(CpOblRuleId rule, const CpOblResult *before)
{
    const MaExample *example = ma_example(rule);
    const CpOblMeasurement *value = &before->measured;
    const CpOblResult *wide = mt_judge_only(ma_add(example, example->objects, MA_LIMIT_WIDE));
    /* Also a failure without a value, such as a missing via, does not become a pass. */
    if (before->state != CP_OBL_PASS && wide->state == CP_OBL_PASS) {
        return true;
    }
    if (!value->has_value
        || (cp_obl_rule(rule)->bound != CP_OBL_BOUND_MIN && value->high - value->error <= 0)) {
        return false;
    }
    return (bool)(mt_judge_only(add_strict(rule, before))->state == CP_OBL_PASS);
}

static void read_all(CpOblResult *results)
{
    for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
        const MaExample *example = ma_example((CpOblRuleId)rule);
        results[rule] = *mt_judge_only(ma_add(example, example->objects, MA_LIMIT_WIDE));
    }
}

static void report(CpOblRuleId rule, const CpOblResult *before, const char *what)
{
    CHECK(false, cp_obl_rule(rule)->name);
    printf("     %s\n     before: %s, %.6f to %.6f, error %.6f\n", what,
           cp_obl_state_name(before->state), (double)before->measured.low / 1e6,
           (double)before->measured.high / 1e6, (double)before->measured.error / 1e6);
    ma_print(ma_add(ma_example(rule), ma_example(rule)->objects, MA_LIMIT_WIDE), "now");
}

/* An opening around one place grows. Its sizes in micrometres are half of its sides. */
static void test_growing(void)
{
    static const int32_t places[][2] = {{3600, 10400}, {21000, 9300}, {45500, 17000},
                                        {60500, 27100}, {10000, 9000}, {40600, 23000}};
    static const int32_t sizes[] = {250, 600, 1200, 2500, 4500, 7000};
    static const char *const layers[] = {"In1.Cu", NULL};
    static CpOblResult before[CP_OBL_RULE_COUNT];
    size_t compared = 0U;
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof places / sizeof places[0]; i += (size_t)MT_EACH) {
        MaBoard board = {.layers = 4U, .slot_layer = layers[i % 2U]};
        const int32_t *place = places[i / 2U];
        ma_board(&board);
        CHECK(mt_open(), "the board without an opening");
        mt_measure_once();
        read_all(before);
        for (size_t k = 0U; k < sizeof sizes / sizeof sizes[0]; ++k) {
            const int32_t slot[4] = {place[0] - sizes[k], place[1] - sizes[k],
                                     place[0] + sizes[k], place[1] + sizes[k]};
            memcpy(board.slot, slot, sizeof slot);
            if (slot[0] < 800 || slot[1] < 800 || !ma_slot_is_free(&board)) {
                continue;
            }
            ma_board(&board);
            CHECK(mt_open(), "the board with an opening");
            for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
                char text[TEXT];
                (void)snprintf(text, sizeof text, "place %zu, size %zu", i, k);
                if (!can_improve((CpOblRuleId)rule)
                    && is_better((CpOblRuleId)rule, &before[rule])) {
                    report((CpOblRuleId)rule, &before[rule], text);
                }
                compared++;
            }
            read_all(before);
        }
    }
    printf("     compared %zu results with a larger opening\n", compared);
    CHECK(compared > 800U / (size_t)(MT_EACH * MT_EACH), "the number of openings");
}

/* The obligation names the net. */
static bool names(const MaExample *example, const char *net)
{
    const size_t len = strlen(net);
    for (const char *at = strstr(example->objects, net); at != NULL; at = strstr(at + 1, net)) {
        if (at > example->objects && at[-1] == '=' && (at[len] == ' ' || at[len] == '\0')) {
            return true;
        }
    }
    return false;
}

/* The net of a track or via of the text of the board, or an empty text without this object. */
static void net_of(const char *name, char net[TEXT])
{
    char mark[2 * TEXT];
    (void)snprintf(mark, sizeof mark, "(uuid %s)", name);
    const char *at = strstr(mt_text(), mark);
    net[0] = '\0';
    while (at != NULL && at > mt_text() && at[-1] != '\n') {
        at--;
    }
    const char *start = at != NULL ? strstr(at, "(net \"") : NULL;
    if (start != NULL) {
        (void)snprintf(net, (size_t)TEXT, "%.*s", (int)strcspn(start + 6, "\""), start + 6);
    }
}

/* Without a track or via of a net that the obligation names. Copper of these rules is bad, or the copper
 * that stays is a different trace with its own value. */
static bool is_free(CpOblRuleId rule)
{
    return (bool)(can_improve(rule) || rule == CP_OBL_RETURN_UNCONNECTED_COPPER);
}

static void test_without(void)
{
    static CpOblResult before[CP_OBL_RULE_COUNT];
    size_t compared = 0U;
    MaBoard board = {.layers = 4U};
    ma_board(&board);
    CHECK(mt_open(), "the board with all copper");
    mt_measure_once();
    read_all(before);
    for (unsigned i = 1U; i <= (unsigned)MA_TRACKS + (unsigned)MA_VIAS;
         i += (unsigned)MT_EACH) {
        const bool via = (bool)(i > (unsigned)MA_TRACKS);
        const unsigned number = via ? i - (unsigned)MA_TRACKS : i;
        char name[TEXT];
        char net[TEXT];
        board.gone_track = 0U;
        board.gone_via = 0U;
        ma_board(&board);
        (void)snprintf(name, sizeof name, "%c%u", via ? 'v' : 't', number);
        net_of(name, net);
        if (net[0] == '\0') {
            continue;
        }
        board.gone_track = via ? 0U : number;
        board.gone_via = via ? number : 0U;
        ma_board(&board);
        CHECK(mt_open(), "the board without a track or via");
        for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
            const MaExample *example = ma_example((CpOblRuleId)rule);
            if (names(example, net) && !is_free((CpOblRuleId)rule)) {
                if (is_better((CpOblRuleId)rule, &before[rule])) {
                    report((CpOblRuleId)rule, &before[rule], name);
                }
                compared++;
            }
        }
    }
    printf("     compared %zu results without a track or via\n", compared);
    CHECK(compared > 300U / (size_t)(MT_EACH * MT_EACH), "the number of tracks and vias");
}

/* ---- Slots in two planes ---------------------------------------------------------------- */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

/* The capacitor and the chip have 20 mm between them, and the planes of the ground and of the supply
 * can have a slot across it. slots has a bit for each plane. */
static void two_planes(unsigned slots, double end)
{
    const CpBoardBox full = {at(10, 20), at(50, 60)};
    const CpBoardBox slot = {at(29.5, 20.0), at(30.5, end)};
    mt_again();
    mt_two_pads("C1", "100n", at(20, 40), 0, "VDD", "GND");
    mt_two_pads("U1", "Chip", at(40, 40), 0, "VDD", "GND");
    mt_plane("GND", "In1.Cu", full, &slot, slots & 1U);
    mt_plane("VDD", "In2.Cu", full, &slot, (slots >> 1U) & 1U);
    mt_via("V1", at(19.2, 41), "VDD");
    mt_via("V2", at(20.8, 41), "GND");
    mt_via("V3", at(39.2, 41), "VDD");
    mt_via("V4", at(40.8, 41), "GND");
    for (int i = 0; i < 4; ++i) {
        static const double x[4] = {19.2, 20.8, 39.2, 40.8};
        mt_track("F.Cu", at(x[i], 40), at(x[i], 41), 300 * UM, i % 2 == 0 ? "VDD" : "GND");
    }
    CHECK(mt_open(), "two planes with slots");
}

/* A separate calculation of the two planes alone, with a sheet of elements of 1 mm, gives 4.92 nH for a
 * slot up to y = 57 in both planes. The vias, traces and parts add to this. */
static void test_slots(void)
{
    static const double ends[] = {41.0, 45.0, 50.0, 57.0};
    mt_board();
    for (size_t i = 0U; i < sizeof ends / sizeof ends[0]; ++i) {
        double most[4];
        for (unsigned slots = 0U; slots < 4U; ++slots) {
            two_planes(slots, ends[i]);
            const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                                "S:C1 V:U1.1 R:=GND", -1, 100 * MM);
            const CpOblMeasurement *value = &mt_judge_only(item)->measured;
            most[slots] = (double)(value->high + value->error) / 1e6;
        }
        printf("     slot to %.0f: %.2f, %.2f, %.2f, %.2f nH\n", ends[i], most[0], most[1],
               most[2], most[3]);
        CHECK(most[1] >= most[0] && most[2] >= most[0], "a slot does not make the loop better");
        /* An edge of these planes is nearer than the distance of the vias. So the bound never is that of
         * two large planes, also without a slot. */
        CHECK(most[3] >= most[0], "slots in both planes do not make it better");
        CHECK(ends[i] < 57.0 || most[3] > 4.92, "the separate calculation");
    }
}

/* Two planes that are much larger than the loop, with openings of other vias in both of them. The formula
 * for large planes is valid without openings, and with small ones that are not near each other. An opening
 * never makes the bound smaller, and without the formula it is much higher. */
static void test_holes_in_planes(void)
{
    static const struct {
        CpBoardBox holes[2];
        size_t count;
        bool formula;
    } rows[] = {{{{{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}}, 0U, true},
                {{{{47650 * UM, 44650 * UM}, {48350 * UM, 45350 * UM}}, {{0, 0}, {0, 0}}}, 1U, true},
                {{{{47650 * UM, 69 * MM}, {52 * MM, 74 * MM}}, {{0, 0}, {0, 0}}}, 1U, true},
                {{{{47650 * UM, 44650 * UM}, {48350 * UM, 45350 * UM}},
                  {{48660 * UM, 44650 * UM}, {49360 * UM, 45350 * UM}}}, 2U, false},
                {{{{45 * MM, 44 * MM}, {50 * MM, 49 * MM}}, {{0, 0}, {0, 0}}}, 1U, false}};
    static const double x[4] = {44.2, 45.8, 50.2, 51.8};
    const CpBoardBox full = {at(1, 1), at(99, 79)};
    double first = 0.0;
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        mt_again();
        mt_two_pads("C1", "100n", at(45, 40), 0, "VDD", "GND");
        mt_two_pads("U1", "Chip", at(51, 40), 0, "VDD", "GND");
        mt_plane("GND", "In1.Cu", full, rows[i].holes, rows[i].count);
        mt_plane("VDD", "In2.Cu", full, rows[i].holes, rows[i].count);
        for (int k = 0; k < 4; ++k) {
            char name[TEXT];
            (void)snprintf(name, sizeof name, "V%d", k);
            mt_via(name, at(x[k], 41), k % 2 == 0 ? "VDD" : "GND");
            mt_track("F.Cu", at(x[k], 40), at(x[k], 41), 300 * UM, k % 2 == 0 ? "VDD" : "GND");
        }
        CHECK(mt_open(), "two large planes");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                            "S:C1 V:U1.1 R:=GND", -1, 100 * MM);
        const CpOblMeasurement *value = &mt_judge_only(item)->measured;
        const double most = (double)(value->high + value->error) / 1e6;
        printf("     openings %zu: up to %.3f nH\n", i, most);
        first = i == 0U ? most : first;
        CHECK(value->has_value && most >= first, "an opening does not make the loop better");
        CHECK((most < 1.1 * first) == rows[i].formula, "the formula for large planes");
    }
}

/* The plane of the supply, or both planes, get narrower. The numbers are from a separate calculation of
 * the two planes alone, with a sheet of elements of 1 mm. Vias, traces and parts add to this, so a limit
 * at this number can never pass, and a limit that is a little smaller can never pass on a wider plane
 * that is not better. */
static void test_narrow_planes(void)
{
    static const struct {
        double length;
        double width[2]; /* Of the ground and of the supply. */
        double known;    /* In nH, or 0. */
    } rows[] = {{20, {60, 60}, 1.75}, {20, {60, 7}, 3.30}, {20, {7, 7}, 3.71}, {50, {60, 60}, 0},
                {50, {60, 20}, 0},    {50, {60, 7}, 7.48}, {50, {7, 7}, 8.49}, {50, {5, 5}, 8.49}};
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const double end = 20.0 + rows[i].length;
        const double x[4] = {19.2, 20.8, end - 0.8, end + 0.8};
        const double halves[2] = {rows[i].width[0] / 2.0, rows[i].width[1] / 2.0};
        mt_again();
        mt_two_pads("C1", "100n", at(20, 40), 0, "VDD", "GND");
        mt_two_pads("U1", "Chip", at(end, 40), 0, "VDD", "GND");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(5, 41 - halves[0]), at(95, 41 + halves[0])},
                 NULL, 0U);
        mt_plane("VDD", "In2.Cu", (CpBoardBox){at(5, 41 - halves[1]), at(95, 41 + halves[1])},
                 NULL, 0U);
        for (int k = 0; k < 4; ++k) {
            char name[TEXT];
            (void)snprintf(name, sizeof name, "V%d", k);
            mt_via(name, at(x[k], 41), k % 2 == 0 ? "VDD" : "GND");
            mt_track("F.Cu", at(x[k], 40), at(x[k], 41), 300 * UM, k % 2 == 0 ? "VDD" : "GND");
        }
        CHECK(mt_open(), "two planes that are narrow");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                            "S:C1 V:U1.1 R:=GND", -1, 100 * MM);
        const CpOblMeasurement *value = &mt_judge_only(item)->measured;
        const double most = (double)(value->high + value->error) / 1e6;
        printf("     %.0f mm, planes of %.0f and %.0f mm: up to %.2f nH\n", rows[i].length,
               rows[i].width[0], rows[i].width[1], most);
        CHECK(!value->has_value || most > rows[i].known, "the upper bound is not too low");
    }
}

/* ---- Pads in a plane ---------------------------------------------------------------------- */

/* A pad of another net or of the ground in the plane, and its hole. */
typedef struct {
    double wide;
    double high;
    double more; /* The clearance around it. */
    double angle;
    bool drilled;
    bool own; /* A pad of the ground with four spokes. */
} PadHole;

static CpBoardPoint turned(const PadHole *pad, double x, double y)
{
    const double turn = pad->angle * 3.14159265358979 / 180.0;
    return at(30.0 + x * cos(turn) + y * sin(turn), 20.0 - x * sin(turn) + y * cos(turn));
}

/* The ground plane on the bottom has a hole around the pad. The outline of the fill goes to the hole
 * and back on one line. */
static void add_ground(const PadHole *pad)
{
    static const double sides[5][2] = {{-1, -1}, {-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
    mt_add("(zone (net \"GND\") (layer \"B.Cu\") (uuid zg) (hatch edge 0.5) (connect_pads (clearance"
           " 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
           "(filled_polygon (layer \"B.Cu\") (pts (xy 1 1)");
    for (int i = 0; i < 5; ++i) {
        const CpBoardPoint corner = turned(pad, sides[i][0] * (pad->wide / 2.0 + pad->more),
                                           sides[i][1] * (pad->high / 2.0 + pad->more));
        mt_add(" (xy %.6f %.6f)", corner.x / 1e6, corner.y / 1e6);
    }
    mt_add(" (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n");
    /* A cross through the pad connects it. */
    for (int i = 0; pad->own && i < 2; ++i) {
        const double x = i == 0 ? pad->wide / 2.0 + pad->more + 0.1 : 0.25;
        const double y = i == 0 ? 0.25 : pad->high / 2.0 + pad->more + 0.1;
        const CpBoardPoint c[4] = {turned(pad, -x, -y), turned(pad, x, -y), turned(pad, x, y),
                                   turned(pad, -x, y)};
        mt_add("(filled_polygon (layer \"B.Cu\") (pts (xy %.6f %.6f) (xy %.6f %.6f)"
               " (xy %.6f %.6f) (xy %.6f %.6f)))\n", c[0].x / 1e6, c[0].y / 1e6, c[1].x / 1e6,
               c[1].y / 1e6, c[2].x / 1e6, c[2].y / 1e6, c[3].x / 1e6, c[3].y / 1e6);
    }
    mt_add(")\n");
}

/* A trace crosses the plane beside the middle of the pad. */
static void pad_board(const PadHole *pad)
{
    mt_again();
    mt_two_pads("R1", "0", at(9.2, 20.4), 0, "A", "SIG");
    mt_two_pads("R2", "0", at(50.8, 20.4), 0, "SIG", "B");
    mt_track("F.Cu", at(10, 20.4), at(50, 20.4), 350 * UM, "SIG");
    add_ground(pad);
    mt_add("(footprint \"T:Q\" (layer \"B.Cu\") (uuid Q1) (at 30 20)\n"
           "(property \"Reference\" \"Q1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" %s rect (at 0 0 %.0f) (size %.3f %.3f) %s (net \"%s\") (uuid Q1_1)))\n",
           pad->drilled ? "thru_hole" : "smd", pad->angle, pad->wide, pad->high,
           pad->drilled ? "(drill 0.3) (layers \"*.Cu\")" : "(layers \"B.Cu\")",
           pad->own ? "GND" : "VOUT");
    CHECK(mt_open(), "a pad in a plane");
}

/* The limit is 4 mm between two points of the hole, for each kind of pad and each angle. The hole of a
 * ground pad with its spokes is never a gap. The numbers are from the sizes, not from the code. */
static void test_pads(void)
{
    static const double sizes[][3] = {{0.5, 0.5, 0.3}, {1.0, 1.0, 0.5}, {1.5, 1.5, 0.5},
                                      {1.8, 1.8, 0.5}, {1.9, 1.9, 0.5}, {2.9, 2.9, 0.5},
                                      {2.8, 0.5, 0.5}, {3.0, 0.5, 0.5}, {4.0, 0.5, 0.5},
                                      {8.0, 8.0, 0.5}};
    static const double angles[] = {0.0, 30.0, 45.0, 90.0};
    mt_board();
    mt_measure_once();
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0] * 16U; ++i) {
        const double *size = sizes[i / 16U];
        const PadHole pad = {size[0], size[1], size[2], angles[i / 4U % 4U], (i & 1U) != 0U,
                             (i & 2U) != 0U};
        const double most = hypot(pad.wide + 2.0 * pad.more, pad.high + 2.0 * pad.more);
        pad_board(&pad);
        const uint32_t crossings = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
        const uint32_t impedance = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
                                                 20 * (int64_t)CP_OBL_SCALE,
                                                 200 * (int64_t)CP_OBL_SCALE);
        const CpOblState wanted = pad.own || most <= 4.0 ? CP_OBL_PASS : CP_OBL_FAIL;
        const CpOblState state = mt_judge_only(crossings)->state;
        const CpOblState single = mt_judge_only(impedance)->state;
        /* The impedance counts each hole of another net, and 1 mm of them together. */
        const bool strict = (bool)(!pad.own && pad.angle == 0.0 && pad.wide + 2.0 * pad.more > 1.0);
        if (state != wanted || (strict && single != CP_OBL_NOT_CHECKED)) {
            CHECK(false, "the hole of a pad");
            printf("     pad %.1f x %.1f mm at %.0f degrees, drilled %d, own %d, hole %.2f mm\n",
                   pad.wide, pad.high, pad.angle, pad.drilled, pad.own, most);
            ma_print(crossings, "crossings");
            ma_print(impedance, "impedance");
        }
    }
    mt_compare_with_new();
}

/* ---- The plane of an oscillator, and a guard ring ------------------------------------------- */

/* The hole of the nearest plane beneath the crystal grows, and B.Cu has a complete plane. */
static void test_oscillator(void)
{
    mt_board();
    for (int i = 0; i < 12; ++i) {
        const double half = 0.5 + 0.75 * i;
        const CpBoardBox hole = {at(30 - half, 30 - half), at(30 + half, 30 + half)};
        const CpBoardBox full = {at(1, 1), at(99, 79)};
        mt_again();
        mt_two_pads("Y1", "25MHz", at(30, 30), 0, "XI", "XO");
        mt_plane("GND", "In1.Cu", full, &hole, 1U);
        mt_plane("GND", "B.Cu", full, NULL, 0U);
        CHECK(mt_open(), "a hole beneath a crystal");
        const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS,
                                            "S:Y1 S:=XI S:=XO R:=GND", -1, 0);
        const uint32_t edge = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                                            "S:Y1 S:=XI S:=XO R:=GND", MM / 2, -1);
        CHECK(mt_judge_only(gaps)->state == CP_OBL_FAIL, "the hole is a gap");
        CHECK(mt_judge_only(edge)->state != CP_OBL_PASS, "the edge of the hole is near");
    }
}

/* No ring is one gap for the definition, but it is not better than a ring with one gap. */
static void test_ring(void)
{
    static const CpOblState with[3] = {CP_OBL_FAIL, CP_OBL_PASS, CP_OBL_PASS};
    static const CpOblState without[3] = {CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED};
    mt_board();
    for (int i = 0; i < 6; ++i) {
        const CpOblRuleId rule = CP_OBL_CRITICAL_GUARD_RING_GAPS;
        mt_again();
        mt_two_pads("R1", "0", at(20, 20), 0, "SENS", "");
        mt_two_pads("R2", "0", at(70, 60), 0, "GND", "");
        for (int side = 0; side < 4 && i < 3; ++side) {
            static const double x[5] = {15, 25, 25, 15, 15};
            static const double y[5] = {15, 15, 25, 25, 15};
            const double end = side == 3 ? 16.0 : y[side + 1];
            mt_track("F.Cu", at(x[side], y[side]), at(x[side + 1], end), 300 * UM, "GND");
        }
        CHECK(mt_open(), "a guard ring");
        const uint32_t item = mt_obligation(rule, "S:=SENS R:=GND", -1,
                                            i % 3 * (int64_t)CP_OBL_SCALE);
        if (mt_judge_only(item)->state != (i < 3 ? with[i % 3] : without[i % 3])) {
            CHECK(false, i < 3 ? "a ring with one gap" : "no ring");
            ma_print(item, "ring");
        }
    }
}

void test_measure_less(void)
{
    test_growing();
    test_without();
    test_slots();
    test_holes_in_planes();
    test_narrow_planes();
    test_pads();
    test_oscillator();
    test_ring();
}
