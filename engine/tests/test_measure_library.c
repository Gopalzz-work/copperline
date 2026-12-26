#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_changes.h"
#include "measure_truth.h"

/* Footprints of the KiCad library, and parts in series.
 *
 * "Net ties": each net tie of NetTie.pretty in KiCad 10 connects two pieces of copper between the sides of an
 * isolation, at a random distance from it. The pieces are then one piece. Without the net tie they are two
 * pieces, and none of them goes from one side to the other.
 *
 * "Routes": a line goes from a connector through 0 to 3 parts in series to a chip. The protection part and
 * other chips are at random places of random nets of this line. Some of the parts are not fitted. This file
 * calculates each length from the places. It uses no function of the engine for them. */

enum {
#if defined(MT_SANITIZER)
    TIES = 24,
    ROUTES = 40,
#elif !defined(NDEBUG)
    TIES = 48,
    ROUTES = 120,
#else
    TIES = 120,
    ROUTES = 400,
#endif
    NETS_MAX = 4,
    CHIPS_MAX = 3
};

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static double random_mm(uint32_t *seed, double low, double high)
{
    return (double)tr_from(seed, (int32_t)(low * 1000.0), (int32_t)(high * 1000.0)) / 1000.0;
}

/* ---- The net ties of the library --------------------------------------------------------------------- */

/* A footprint with round pads and a polygon without a net on each layer of its pads. The first pad is at 0, 0 in
 * THT and beside it in SMD. The numbers are those of the file, in millimetres. */
typedef struct {
    const char *name;
    int pads;
    double size;
    double drill; /* 0 for a pad without a hole. */
    double places[4][2];
    double area[4]; /* The smallest x and y, and the largest ones. */
} Tie;

static const Tie ties[] = {
    {"NetTie-2_SMD_Pad0.5mm", 2, 0.5, 0.0, {{-0.5, 0.0}, {0.5, 0.0}}, {-0.5, -0.25, 0.5, 0.25}},
    {"NetTie-2_SMD_Pad2.0mm", 2, 2.0, 0.0, {{-2.0, 0.0}, {2.0, 0.0}}, {-2.0, -1.0, 2.0, 1.0}},
    {"NetTie-2_THT_Pad0.3mm", 2, 0.6, 0.3, {{0.0, 0.0}, {1.2, 0.0}}, {0.0, -0.3, 1.2, 0.3}},
    {"NetTie-2_THT_Pad1.0mm", 2, 1.3, 1.0, {{0.0, 0.0}, {2.6, 0.0}}, {0.0, -0.65, 2.6, 0.65}},
    {"NetTie-3_SMD_Pad0.5mm", 3, 0.5, 0.0, {{-1.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}}, {-1.0, -0.25, 1.0, 0.25}},
    {"NetTie-3_SMD_Pad2.0mm", 3, 2.0, 0.0, {{-4.0, 0.0}, {0.0, 0.0}, {4.0, 0.0}}, {-4.0, -1.0, 4.0, 1.0}},
    {"NetTie-3_THT_Pad0.3mm", 3, 0.6, 0.3, {{0.0, 0.0}, {1.2, 0.0}, {2.4, 0.0}}, {0.0, -0.3, 2.4, 0.3}},
    {"NetTie-3_THT_Pad1.0mm", 3, 1.3, 1.0, {{0.0, 0.0}, {2.6, 0.0}, {5.2, 0.0}}, {0.0, -0.65, 5.2, 0.65}},
    {"NetTie-4_SMD_Pad0.5mm", 4, 0.5, 0.0, {{-0.5, -0.5}, {0.5, -0.5}, {-0.5, 0.5}, {0.5, 0.5}},
     {-0.75, -0.75, 0.75, 0.75}},
    {"NetTie-4_SMD_Pad2.0mm", 4, 2.0, 0.0, {{-2.0, -2.0}, {2.0, -2.0}, {-2.0, 2.0}, {2.0, 2.0}},
     {-3.0, -3.0, 3.0, 3.0}},
    {"NetTie-4_THT_Pad0.3mm", 4, 0.6, 0.3, {{0.0, 0.0}, {1.2, 0.0}, {0.0, 1.2}, {1.2, 1.2}},
     {-0.3, -0.3, 1.5, 1.5}},
    {"NetTie-4_THT_Pad1.0mm", 4, 1.3, 1.0, {{0.0, 0.0}, {2.6, 0.0}, {0.0, 2.6}, {2.6, 2.6}},
     {-0.65, -0.65, 3.25, 3.25}}};

typedef struct {
    const Tie *tie;
    CpBoardPoint place;
    int ends[2]; /* The pads of the two pieces: one on the left and one on the right. */
    const char *layer;
    bool fitted;
} Placed;

static void write_tie(const Placed *placed)
{
    static const char *const others[] = {"TIE_C", "TIE_D", "TIE_E", "TIE_F"};
    const Tie *tie = placed->tie;
    const bool holes = (bool)(tie->drill > 0.0);
    const double *area = tie->area;
    mt_add("(footprint \"NetTie:%s\" (layer \"F.Cu\") (uuid NT1) (at %.6f %.6f)%s\n"
           "(property \"Reference\" \"NT1\" (at 0 0) (layer \"F.SilkS\") (uuid NT1_r))\n"
           "(net_tie_pad_groups \"1, 2%s%s\")\n", tie->name, placed->place.x / 1e6, placed->place.y / 1e6,
           placed->fitted ? "" : " (attr exclude_from_bom dnp)", tie->pads > 2 ? ", 3" : "",
           tie->pads > 3 ? ", 4" : "");
    for (int i = 0; i < (holes ? 2 : 1); ++i) {
        mt_add("(fp_poly (pts (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f))"
               " (stroke (width 0) (type solid)) (fill yes) (layer \"%s\") (uuid NT1_p%d))\n", area[0], area[1],
               area[2], area[1], area[2], area[3], area[0], area[3], i == 0 ? "F.Cu" : "B.Cu", i);
    }
    for (int i = 0; i < tie->pads; ++i) {
        const char *net = i == placed->ends[0] ? "SH_A" : others[i];
        mt_add("(pad \"%d\" %s circle (at %.3f %.3f) (size %.3f %.3f)", i + 1, holes ? "thru_hole" : "smd",
               tie->places[i][0], tie->places[i][1], tie->size, tie->size);
        if (holes) {
            mt_add(" (drill %.3f)", tie->drill);
        }
        mt_add(" (layers \"%s\") (net \"%s\") (uuid NT1_%d))\n", holes ? "*.Cu" : "F.Cu",
               i == placed->ends[1] ? "SH_B" : net, i + 1);
    }
    mt_add(")\n");
}

/* Each piece is 0.2 mm from the pad of one side, goes down, and then to its pad of the net tie. */
static void write_pieces(const Placed *placed)
{
    static const char *const nets[2] = {"SH_A", "SH_B"};
    static const double starts[2] = {44.0, 56.0};
    mt_add("(footprint \"T:O\" (layer \"F.Cu\") (uuid U1) (at 50 10)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\") (uuid U1_r))\n"
           "(pad \"1\" smd rect (at -5 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at 5 0) (size 3 3) (layers \"F.Cu\") (net \"GND_ISO\") (uuid U1_2)))\n");
    for (int i = 0; i < 2; ++i) {
        const double *pad = placed->tie->places[placed->ends[i]];
        const CpBoardPoint end = {placed->place.x + (int32_t)lround(pad[0] * MM),
                                  placed->place.y + (int32_t)lround(pad[1] * MM)};
        const CpBoardPoint corner = {(int32_t)lround(starts[i] * MM), end.y};
        mt_track(placed->layer, at(starts[i], 11.8), corner, 200 * UM, nets[i]);
        mt_track(placed->layer, corner, end, 200 * UM, nets[i]);
    }
}

static void test_ties(void)
{
    unsigned joined = 0U;
    mt_board();
    mt_measure_once();
    for (uint32_t i = 0U; i < (uint32_t)TIES; ++i) {
        uint32_t seed = i * 7919U + 5U;
        const Tie *tie = &ties[i % (uint32_t)(sizeof ties / sizeof ties[0])];
        Placed placed = {.tie = tie, .layer = "F.Cu", .fitted = (bool)(tr_below(&seed, 4U) != 0U)};
        placed.ends[0] = tie->pads == 4 ? 2 * (int)tr_below(&seed, 2U) : 0;
        placed.ends[1] = tie->pads == 4 ? 1 + 2 * (int)tr_below(&seed, 2U) : tie->pads - 1;
        placed.place = at(random_mm(&seed, 49.0, 50.0), random_mm(&seed, 22.0, 74.0));
        if (tie->drill > 0.0 && tr_below(&seed, 2U) == 0U) {
            placed.layer = "B.Cu";
        }
        for (int with = 0; with < 2; ++with) {
            mt_again();
            write_pieces(&placed);
            if (with == 1) {
                write_tie(&placed);
            }
            mt_shuffle(i);
            CHECK(mt_open(), "open a board with a net tie");
            const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO", -1, 0);
            const CpOblResult *result = mt_judge_only(item);
            const bool good = (bool)(result->state == (with == 1 ? CP_OBL_FAIL : CP_OBL_PASS));
            joined += good && with == 1 ? 1U : 0U;
            if (!good) {
                CHECK(false, tie->name);
                printf("     %s at %.3f %.3f on %s\n", with == 1 ? "with the net tie" : "without it",
                       placed.place.x / 1e6, placed.place.y / 1e6, placed.layer);
                ma_print(item, tie->name);
            }
        }
    }
    printf("     %u net ties make one piece\n", joined);
}

/* ---- A route with parts in series ------------------------------------------------------------------- */

/* A chip with a trace of its own from the line. */
typedef struct {
    int net;
    double tap;  /* The place on the line. */
    double stub; /* The length of the trace. */
} Chip;

typedef struct {
    int nets;
    double start[NETS_MAX]; /* The middle of the pad at the start of each net, and the one at its end. */
    double end[NETS_MAX];
    bool fitted[NETS_MAX]; /* The part after this net. */
    Chip chips[CHIPS_MAX];
    int chip_count;
    Chip protection;
} Route;

static const double LINE = 40.0;  /* The y of the line. */
static const double PITCH = 1.6; /* Of the two pads of a part. */
static const double PAD = 0.4;   /* From the middle of a pad to its side. */

static const char *net_name(int net)
{
    static const char *const names[NETS_MAX] = {"LINE_A", "LINE_B", "LINE_C", "LINE_D"};
    return names[net];
}

static Chip random_chip(uint32_t *seed, const Route *route, double least)
{
    Chip chip = {.net = (int)tr_below(seed, (uint32_t)route->nets)};
    chip.tap = random_mm(seed, route->start[chip.net] + 1.5, route->end[chip.net] - 1.5);
    chip.stub = random_mm(seed, least, 14.0);
    return chip;
}

static void draw_route(uint32_t *seed, Route *route)
{
    const Route none = {.nets = 1 + (int)tr_below(seed, (uint32_t)NETS_MAX)};
    double x = 6.0;
    *route = none;
    for (int i = 0; i < route->nets; ++i) {
        route->start[i] = x;
        route->end[i] = x + random_mm(seed, 5.0, 18.0);
        route->fitted[i] = (bool)(tr_below(seed, 8U) != 0U);
        x = route->end[i] + PITCH;
    }
    /* The last chip is at the end of the line. */
    route->protection = random_chip(seed, route, 0.0);
    route->chip_count = (int)tr_below(seed, (uint32_t)CHIPS_MAX + 1U);
    for (int i = 0; i < route->chip_count; ++i) {
        route->chips[i] = random_chip(seed, route, 2.0);
        for (int k = 0; k < i; ++k) {
            /* The parts have space beside each other. */
            if (fabs(route->chips[i].tap - route->chips[k].tap) < 3.0) {
                route->chip_count = i;
                break;
            }
        }
    }
}

static void write_line(const Route *route)
{
    mt_two_pads("J1", "In", at(route->start[0] - PITCH / 2.0, LINE), 0, "GND", net_name(0));
    for (int i = 0; i < route->nets; ++i) {
        char name[24];
        const double middle = route->end[i] + PITCH / 2.0;
        mt_track("F.Cu", at(route->start[i], LINE), at(route->end[i], LINE), 300 * UM, net_name(i));
        if (i + 1 == route->nets) {
            mt_two_pads("U1", "Chip", at(middle, LINE), 0, net_name(i), "GND");
            break;
        }
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        mt_two_pads(name, "22", at(middle, LINE), 0, net_name(i), net_name(i + 1));
    }
}

/* The protection part is below the line, and the chips are above it. */
static void write_route(const Route *route)
{
    const Chip *own = &route->protection;
    write_line(route);
    mt_two_pads("D1", "TVS", at(own->tap, LINE + own->stub + PITCH / 2.0), 90, "GND", net_name(own->net));
    if (own->stub > 0.0) {
        mt_track("F.Cu", at(own->tap, LINE), at(own->tap, LINE + own->stub), 300 * UM, net_name(own->net));
    }
    for (int i = 0; i < route->chip_count; ++i) {
        const Chip *chip = &route->chips[i];
        char name[24];
        (void)snprintf(name, sizeof name, "U%d", i + 2);
        mt_two_pads(name, "Chip", at(chip->tap, LINE - chip->stub - PITCH / 2.0), 90, net_name(chip->net), "GND");
        mt_track("F.Cu", at(chip->tap, LINE), at(chip->tap, LINE - chip->stub), 300 * UM, net_name(chip->net));
    }
    for (int i = 0; i + 1 < route->nets; ++i) {
        char name[24];
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        if (!route->fitted[i]) {
            CHECK(mc_not_fitted(name), "the board has this part");
        }
    }
}

/* All parts between the connector and this net are fitted. */
static bool is_reached(const Route *route, int net)
{
    bool reached = true;
    for (int i = 0; i < net; ++i) {
        reached = (bool)(reached && route->fitted[i]);
    }
    return reached;
}

/* The branch is the way from the place where the path to a chip goes away from the path to the protection
 * part. Return a number below 0 if no path comes to a chip. */
static double longest_branch(const Route *route)
{
    const Chip *own = &route->protection;
    double longest = is_reached(route, route->nets - 1) ? own->stub : -1.0;
    for (int i = 0; i < route->chip_count; ++i) {
        const Chip *chip = &route->chips[i];
        if (is_reached(route, chip->net)) {
            longest = fmax(longest, own->stub + fmax(0.0, own->tap - chip->tap));
        }
    }
    return longest;
}

static unsigned compared;
static unsigned decided;

/* The value is right within the size of a pad and the width of a trace. */
static void expect_length(CpOblRuleId rule, double truth, const char *where)
{
    const uint32_t item = mt_obligation(rule, "S:D1.2 V:J1.2", -1, 5 * MM);
    const CpOblResult *result = mt_judge_only(item);
    const CpOblMeasurement *value = &result->measured;
    const double tolerance = 0.9;
    const bool known = (bool)(value->has_value && !value->incomplete && value->skipped == 0U);
    const bool near = (bool)((double)value->low / 1e6 > truth - tolerance
                             && (double)value->high / 1e6 < truth + tolerance);
    const bool wrong = (bool)((result->state == CP_OBL_PASS && truth > 5.0 + tolerance)
                              || (result->state == CP_OBL_FAIL && truth < 5.0 - tolerance));
    compared++;
    decided += known ? 1U : 0U;
    if (wrong || (known && !near)) {
        CHECK(false, cp_obl_rule(rule)->name);
        printf("     the length is %.3f mm\n", truth);
        ma_print(item, where);
    }
}

static void test_routes(void)
{
    unsigned open = 0U;
    mt_board();
    mt_measure_once();
    for (uint32_t i = 0U; i < (uint32_t)ROUTES; ++i) {
        uint32_t seed = i * 7919U + 11U;
        Route route;
        char where[64];
        draw_route(&seed, &route);
        mt_again();
        write_route(&route);
        mt_shuffle(i);
        if (!mt_open()) {
            CHECK(false, "open a board with a route");
            continue;
        }
        (void)snprintf(where, sizeof where, "route %u with %d nets, protection on net %d", (unsigned)i,
                       route.nets, route.protection.net);
        const double branch = longest_branch(&route);
        if (is_reached(&route, route.protection.net)) {
            expect_length(CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                          fmax(0.0, route.protection.tap - route.start[0] - PAD) + route.protection.stub - PAD, where);
            if (branch >= 0.0) {
                expect_length(CP_OBL_PROTECTION_SIDE_BRANCH, fmax(0.0, branch - PAD), where);
            }
        } else {
            open++;
            const uint32_t item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.2 V:J1.2", -1, 100 * MM);
            CHECK(mt_judge_only(item)->state != CP_OBL_PASS, "no path goes through a part that is not fitted");
        }
    }
    printf("     %u of %u lengths have a value, and %u routes are open\n", decided, compared, open);
    CHECK(decided * 10U > compared * 9U && open > 0U, "most routes have a value");
}

void test_measure_library(void)
{
    test_ties();
    test_routes();
}
