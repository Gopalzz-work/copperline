#include <math.h>
#include <stdio.h>
#include "../src/measure_work.h"
#include "measure_all.h"

/* Boards with a zone without a fill, each with an answer that a person calculated from the definition.
 *
 * Each board is a small form of one that gave a wrong answer in a review. First, all zones have their fill. Then one zone
 * after the other has none, and then all of them. Without a fill, a rule has the result of the filled board or no result.
 * For the zones that a rule must find, the list has the number of the zone, so there it must have no result.
 *
 * A zone can also be new: the plane below it still has its fill from before, without an opening for the new zone. */

enum {
    FILLED = -1, /* All zones have their fill. */
    ALL = -2,    /* No zone has it. */
    CHECKS = 4,
    LINE = 200 * UM
};

typedef struct {
    int hidden; /* The number of the zone without a fill, or FILLED or ALL. */
    bool drawn; /* The zone with this number is new. */
    int count;  /* The zones up to here. */
} Form;

static Form form;

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static CpBoardBox box(double left, double top, double right, double bottom)
{
    const CpBoardBox result = {at(left, top), at(right, bottom)};
    return result;
}

static void zone_with(const char *net, const char *layer, CpBoardBox area, const CpBoardBox *holes, size_t count)
{
    const bool open = (bool)(form.hidden == (int)ALL || form.hidden == form.count);
    mt_priority(form.drawn && open ? 1U : 0U);
    mt_zone(net, layer, area, open ? NULL : &area, holes, count);
    form.count++;
}

static void zone(const char *net, const char *layer, CpBoardBox area)
{
    zone_with(net, layer, area, NULL, 0U);
}

/* A plane with an opening for the zone that comes next. The opening for a new zone is not there yet. */
static void plane_around(const char *net, const char *layer, CpBoardBox island)
{
    const CpBoardBox opening = {{island.min.x - 300 * UM, island.min.y - 300 * UM}, {island.max.x + 300 * UM, island.max.y + 300 * UM}};
    const bool closed = (bool)(form.drawn && form.hidden == form.count + 1);
    zone_with(net, layer, box(1, 1, 99, 79), &opening, closed ? 0U : 1U);
}

/* A pad on one side of the board. */
static void pin(const char *name, CpBoardPoint place, const char *net, bool bottom)
{
    const char *side = bottom ? "B" : "F";
    mt_add("(footprint \"T:P\" (layer \"%s.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.8 0.8) (layers \"%s.Cu\" \"%s.Mask\") (net \"%s\") (uuid %s_1)))\n",
           side, name, place.x / 1e6, place.y / 1e6, name, side, side, net, name);
}

/* What a rule must say on the filled board. */
typedef struct {
    CpOblRuleId rule;
    const char *objects;
    int64_t min;
    int64_t max;
    CpOblState filled;
    unsigned zones; /* One bit for each zone that the rule must miss. Bit 31 is all zones. */
} Check;

typedef struct {
    const char *name;
    void (*write)(void);
    int drawn; /* The number of a zone that can be new, or 0. */
    Check checks[CHECKS];
} Board;

static void judge(const Board *board, const uint32_t *items)
{
    const unsigned bit = form.hidden == (int)ALL ? 1U << 31U : 1U << (unsigned)(form.hidden < 0 ? 0 : form.hidden);
    for (size_t i = 0U; i < (size_t)CHECKS && board->checks[i].objects != NULL; ++i) {
        const Check *check = &board->checks[i];
        const CpOblState state = mt_judge(items[i])->state;
        const bool open = (bool)(form.hidden != (int)FILLED && (form.drawn || (check->zones & bit) != 0U));
        const bool good = open ? (bool)(state == CP_OBL_NOT_CHECKED)
                               : (bool)(state == check->filled || (form.hidden != (int)FILLED && state == CP_OBL_NOT_CHECKED));
        CHECK(good, board->name);
        if (!good) {
            printf("     the zone without a fill is %d of %d%s\n", form.hidden, form.count, form.drawn ? ", and it is new" : "");
            ma_print(items[i], cp_obl_rule(check->rule)->name);
        }
    }
}

static void run(const Board *board)
{
    uint32_t items[CHECKS] = {0U};
    int count = 0;
    mt_board();
    for (size_t i = 0U; i < (size_t)CHECKS && board->checks[i].objects != NULL; ++i) {
        const Check *check = &board->checks[i];
        items[i] = mt_obligation(check->rule, check->objects, check->min, check->max);
    }
    for (int hidden = (int)ALL; hidden < count || hidden <= (int)FILLED; ++hidden) {
        const Form next = {hidden, false, 0};
        form = next;
        mt_again();
        board->write();
        count = form.count;
        CHECK(mt_open(), board->name);
        judge(board, items);
    }
    if (board->drawn > 0) {
        const Form next = {board->drawn, true, 0};
        form = next;
        mt_again();
        board->write();
        CHECK(mt_open(), board->name);
        judge(board, items);
    }
}

/* ---- The boards ------------------------------------------------------------------------------- */

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};

static CpBoardBox hole(double x, double y)
{
    return box(x - 0.5, y - 0.5, x + 0.5, y + 0.5);
}

/* An optocoupler with 9 mm between its pins, and a fiducial between the two sides. */
static void write_barrier(void)
{
    static const char *const layers[2] = {"F.Cu", "B.Cu"};
    mt_add("(footprint \"T:OPTO\" (layer \"F.Cu\") (uuid U3) (at 44 20)\n"
           "(property \"Reference\" \"U3\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at -4.5 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid U3_1))\n"
           "(pad \"2\" smd rect (at 4.5 0) (size 1 1) (layers \"F.Cu\") (net \"GND_ISO\") (uuid U3_2)))\n");
    mt_add("(footprint \"T:FID\" (layer \"F.Cu\") (uuid FID1) (at 44 60)\n"
           "(property \"Reference\" \"FID1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (uuid FID1_1)))\n");
    for (int i = 0; i < 2; ++i) {
        zone("GND", layers[i], box(1, 1, 40, 79));
        zone("GND_ISO", layers[i], box(48, 1, 99, 79));
    }
}

/* A trace that changes from the top to the bottom at x. */
static void change_at(double x)
{
    pin("P1", at(20, 30), "LINE", false);
    mt_track("F.Cu", at(20, 30), at(x, 30), LINE, "LINE");
    mt_via("V1", at(x, 30), "LINE");
    mt_track("B.Cu", at(x, 30), at(80, 30), LINE, "LINE");
    pin("P2", at(80, 30), "LINE", true);
}

/* In1.Cu has a border at x = 50, and the layer change is 2 mm behind it. */
static void write_split(const char *left, const char *right, CpBoardPoint ground)
{
    const CpBoardBox holes[2] = {hole(52, 30), hole(ground.x / 1e6, ground.y / 1e6)};
    change_at(52);
    mt_via("G1", ground, "GND");
    zone(left, "In1.Cu", box(1, 1, 50, 79));
    zone_with(right, "In1.Cu", box(50.4, 1, 99, 79), holes, 1U);
    zone_with("GND", "In2.Cu", most, holes, 1U);
}

static void write_split_supply(void)
{
    write_split("GND", "VDD", at(48.5, 31));
}

static void write_split_ground(void)
{
    write_split("VDD", "GND", at(53, 30.6));
}

/* The trace goes to the bottom 1.2 mm behind its first pad, and back to the top 1.2 mm before its last pad. */
static void write_near_pads(const char *const in1[2], const char *in2)
{
    const CpBoardBox holes[2] = {hole(31.2, 30), hole(68.8, 30)};
    pin("P1", at(30, 30), "LINE", false);
    mt_track("F.Cu", at(30, 30), at(31.2, 30), LINE, "LINE");
    mt_via("V1", at(31.2, 30), "LINE");
    mt_track("B.Cu", at(31.2, 30), at(68.8, 30), LINE, "LINE");
    mt_via("V2", at(68.8, 30), "LINE");
    mt_track("F.Cu", at(68.8, 30), at(70, 30), LINE, "LINE");
    pin("P2", at(70, 30), "LINE", false);
    zone_with(in1[1], "In1.Cu", box(1, 25.4, 99, 79), holes, 2U);
    zone(in1[0], "In1.Cu", box(1, 1, 99, 25));
    zone_with(in2, "In2.Cu", most, holes, 2U);
}

static void write_near_vcc(void)
{
    write_near_pads((const char *const[2]){"VBUS", "GND"}, "VCC");
}

static void write_near_agnd(void)
{
    write_near_pads((const char *const[2]){"VBUS", "GND"}, "AGND");
}

static void write_near_ground(void)
{
    write_near_pads((const char *const[2]){"GND", "VBUS"}, "GND");
}

static void write_near_supply(void)
{
    write_near_pads((const char *const[2]){"GND", "VBUS"}, "VCC");
}

/* A supply area of 2 mm in the ground plane, with its via, beneath a trace. */
static void write_island_trace(void)
{
    const CpBoardBox island = box(49, 29, 51, 31);
    const CpBoardBox via = hole(50.6, 30.6);
    pin("P1", at(20, 30), "LINE", false);
    mt_track("F.Cu", at(20, 30), at(80, 30), LINE, "LINE");
    pin("P2", at(80, 30), "LINE", false);
    mt_via("V1", at(50.6, 30.6), "VDD");
    plane_around("GND", "In1.Cu", island);
    zone("VDD", "In1.Cu", island);
    zone_with("GND", "In2.Cu", most, &via, 1U);
}

/* The same area at a layer change. */
static void write_island_change(void)
{
    const CpBoardBox island = box(48.8, 28.8, 51.8, 31.8);
    const CpBoardBox via = hole(50, 30);
    change_at(50);
    mt_via("V2", at(51.2, 31.2), "VDD");
    mt_via("G1", at(47.5, 30), "GND");
    plane_around("GND", "In1.Cu", island);
    zone_with("VDD", "In1.Cu", island, &via, 1U);
    const CpBoardBox holes[2] = {via, hole(51.2, 31.2)};
    zone_with("GND", "In2.Cu", most, holes, 2U);
}

/* The same area beneath a crystal. */
static void write_island_crystal(void)
{
    const CpBoardBox island = box(49, 29, 51, 31);
    mt_two_pads("Y1", "8M", at(50, 30), 0, "XI", "XO");
    mt_via("V1", at(50, 30), "VDD");
    plane_around("GND", "In1.Cu", island);
    zone("VDD", "In1.Cu", island);
}

/* The same area between the feedback on the top and the switch net on the bottom. */
static void write_island_feedback(void)
{
    const CpBoardBox island = box(49, 28.6, 51.4, 31);
    pin("P1", at(30, 30), "FB", false);
    mt_track("F.Cu", at(30, 30), at(70, 30), LINE, "FB");
    pin("P2", at(70, 30), "FB", false);
    pin("P3", at(30, 30), "SW", true);
    mt_track("B.Cu", at(30, 30), at(70, 30), LINE, "SW");
    pin("P4", at(70, 30), "SW", true);
    mt_via("V1", at(50.4, 29), "VDD");
    plane_around("GND", "In1.Cu", island);
    zone("VDD", "In1.Cu", island);
}

/* C1 and D1 have their nearest ground via in the right area of In1.Cu, and the left area is the largest one. Another via of
 * each one is there. A small zone on In2.Cu connects the two areas far away. */
static void write_joined(void)
{
    mt_two_pads("C1", "100n", at(63, 30), 0, "VDD", "GND");
    mt_track("F.Cu", at(63.8, 30), at(64.6, 30), LINE, "GND");
    mt_via("G1", at(64.6, 30), "GND");
    mt_track("F.Cu", at(63.8, 30), at(58, 28), LINE, "GND");
    mt_via("G5", at(58, 28), "GND");
    mt_two_pads("D1", "TVS", at(65, 40), 0, "GND", "VIN");
    mt_track("F.Cu", at(64.2, 40), at(63.4, 40), LINE, "GND");
    mt_via("G2", at(63.4, 40), "GND");
    mt_track("F.Cu", at(64.2, 40), at(58, 42), LINE, "GND");
    mt_via("G6", at(58, 42), "GND");
    mt_via("G3", at(57, 65), "GND");
    mt_via("G4", at(68, 65), "GND");
    zone("GND", "In1.Cu", box(1, 1, 60, 79));
    zone("GND", "In1.Cu", box(61, 1, 99, 79));
    zone("GND", "In2.Cu", box(55, 60, 70, 70));
    zone("GND", "In2.Cu", box(1, 1, 54, 79)); /* So the small zone is not the largest area of its layer. */
}

/* A supply strip divides the ground plane, and C1 is on the right side of it. A new strip is above the complete plane. */
static void write_strip(void)
{
    mt_two_pads("C1", "100n", at(84, 30), 0, "VDD", "GND");
    mt_track("F.Cu", at(84.8, 30), at(85.6, 30), LINE, "GND");
    mt_via("G1", at(85.6, 30), "GND");
    mt_two_pads("R1", "10k", at(20, 30), 0, "GND", "SIG");
    mt_via("G2", at(18.4, 30), "GND");
    mt_track("F.Cu", at(18.4, 30), at(19.2, 30), LINE, "GND");
    zone("GND", "In2.Cu", box(1, 1, 3, 3));
    zone("VDD", "In1.Cu", box(79.8, 1, 80.2, 79));
    if (form.drawn) {
        zone("GND", "In1.Cu", most);
    } else {
        zone("GND", "In1.Cu", box(1, 1, 79.5, 79));
        zone("GND", "In1.Cu", box(80.5, 1, 99, 79));
    }
}

#define BIT_ALL (1U << 31U)
#define RETURNS(state, zones) \
    {{CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=LINE R:=GND", -1, 0, state, zones}, \
     {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=LINE R:=GND", -1, 5 * MM, state, zones}}

static const Board boards[] = {
    {"a fiducial in the barrier", write_barrier, 0,
     {{CP_OBL_ISOLATION_BRIDGES, "S:U3 R:=GND R:=GND_ISO", -1, 0, CP_OBL_FAIL, BIT_ALL | 15U}}},
    {"a layer change above a supply area", write_split_supply, 0, RETURNS(CP_OBL_FAIL, BIT_ALL | 2U)},
    {"a layer change above a ground area", write_split_ground, 0, RETURNS(CP_OBL_PASS, BIT_ALL | 2U)},
    {"vias near the pads, above VCC", write_near_vcc, 0, RETURNS(CP_OBL_FAIL, BIT_ALL | 1U)},
    {"vias near the pads, above AGND", write_near_agnd, 0, RETURNS(CP_OBL_FAIL, BIT_ALL | 1U)},
    {"vias near the pads, VBUS above GND", write_near_ground, 0, RETURNS(CP_OBL_FAIL, BIT_ALL | 1U)},
    {"vias near the pads, VBUS above VCC", write_near_supply, 0, RETURNS(CP_OBL_FAIL, BIT_ALL | 1U)},
    {"a trace above a supply area", write_island_trace, 1,
     {{CP_OBL_RETURN_PLANE_CROSSINGS, "S:=LINE R:=GND", -1, 0, CP_OBL_FAIL, BIT_ALL | 3U}}},
    {"a layer change in a supply area", write_island_change, 1, RETURNS(CP_OBL_FAIL, BIT_ALL | 3U)},
    {"a crystal above a supply area", write_island_crystal, 1,
     {{CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0, CP_OBL_FAIL, BIT_ALL | 3U},
      {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", MM, -1, CP_OBL_FAIL, BIT_ALL | 3U}}},
    {"a supply area between the feedback and the switch net", write_island_feedback, 1,
     {{CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", 2 * MM, -1, CP_OBL_FAIL, BIT_ALL | 2U}}},
    {"a small zone connects two ground areas", write_joined, 0,
     {{CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1.2 R:=GND", -1, MM, CP_OBL_PASS, BIT_ALL | 6U},
      {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND", -1, MM, CP_OBL_PASS, BIT_ALL | 6U}}},
    {"a strip divides the ground plane", write_strip, 1,
     {{CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1.2 R:=GND", -1, MM, CP_OBL_FAIL, BIT_ALL},
      {CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", -1, 0, CP_OBL_FAIL, BIT_ALL}}}};

/* ---- An area with two forms ------------------------------------------------------------------------ */

/* J1.1 and D1.2 are in one area of VIN. With the gap, the way between them goes around it. */
static void write_area(bool gap)
{
    mt_two_pads("J1", "Conn", at(20.8, 30), 0, "VIN", "GND");
    mt_two_pads("D1", "TVS", at(49.2, 30), 0, "GND", "VIN");
    if (gap) {
        zone("VIN", "F.Cu", box(15, 25, 33, 60));
        zone("VIN", "F.Cu", box(34, 25, 55, 60));
        zone("VIN", "F.Cu", box(15, 58, 55, 60));
    } else {
        zone("VIN", "F.Cu", box(15, 25, 55, 60));
    }
}

/* The fill has the form from before an edit. A new fill can make the way shorter or longer. A new zone of another net in the
 * area shows that the fill is old, also if the caller does not know it. */
static void test_way_in_area(void)
{
    static const struct {
        const char *label;
        bool gap;
        bool old;
        int wall; /* A zone of another net in the gap: 1 without a fill, 2 with it. */
        CpOblState far;  /* For a limit of 35 mm. */
        CpOblState near; /* For a limit of 20 mm. */
    } rows[] = {{"the area has no gap", false, false, 0, CP_OBL_PASS, CP_OBL_FAIL},
                {"the area has a gap", true, false, 2, CP_OBL_FAIL, CP_OBL_FAIL},
                {"the track in the gap is gone", true, true, 0, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED},
                {"the area is old", false, true, 0, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED},
                {"a zone in the area is new", false, false, 1, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED}};
    const CpBoardBox wall = box(33.3, 24, 33.7, 57.7);
    mt_board();
    const uint32_t far = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.2 V:J1.1", -1, 35 * MM);
    const uint32_t near = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.2 V:J1.1 R:=GND", -1, 20 * MM);
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const Form next = {(int)FILLED, false, 0};
        form = next;
        mt_again();
        write_area(rows[i].gap);
        if (rows[i].wall > 0) {
            mt_zone("SIG", "F.Cu", wall, rows[i].wall == 2 ? &wall : NULL, NULL, 0U);
        }
        mt_fills_old(rows[i].old);
        CHECK(mt_open(), rows[i].label);
        if (mt_judge(far)->state != rows[i].far || mt_judge(near)->state != rows[i].near) {
            CHECK(false, rows[i].label);
            ma_print(far, "35 mm");
            ma_print(near, "20 mm");
        }
    }
    mt_fills_old(false);
}

/* ---- A counterbore between two areas ------------------------------------------------------------------ */

/* The right part of the ground plane with the via of C1 has only one connection to the left part. A counterbore there can
 * cut it, so C1 can have no via to the largest area. */
static void test_counterbore_on_neck(void)
{
    static const char *const labels[2] = {"a neck", "a counterbore on the neck"};
    for (int bored = 0; bored < 2; ++bored) {
        const Form next = {(int)FILLED, false, 0};
        form = next;
        mt_board();
        mt_two_pads("C1", "100n", at(80, 30), 0, "VDD", "GND");
        mt_track("F.Cu", at(80.8, 30), at(81.6, 30), LINE, "GND");
        mt_via("G1", at(81.6, 30), "GND");
        zone("GND", "In1.Cu", box(1, 1, 60, 79));
        zone("GND", "In1.Cu", box(61, 1, 99, 79));
        zone("GND", "In1.Cu", box(59, 39.6, 62, 40.4));
        if (bored == 1) {
            mt_add("(via (at 60.5 40) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                   " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"GND\") (uuid bored))\n");
        }
        CHECK(mt_open(), labels[bored]);
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1.2 R:=GND", -1, MM);
        if (mt_judge(item)->state != (bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS)) {
            CHECK(false, labels[bored]);
            ma_print(item, labels[bored]);
        }
    }
}

/* ---- The order of the rules ----------------------------------------------------------------------------- */

/* A zone without a fill is the only connection between the pad and the via with its track. A count of vias does not look at
 * the zone. The next rule must find it again. */
static void test_count_first(void)
{
    for (int open = 0; open < 2; ++open) {
        const Form next = {open == 1 ? (int)ALL : (int)FILLED, false, 0};
        form = next;
        mt_board();
        mt_measure_once();
        pin("P1", at(20, 20), "SIG", false);
        mt_via("V1", at(30, 20), "SIG");
        mt_track("B.Cu", at(30, 20), at(35, 20), LINE, "SIG");
        zone("SIG", "F.Cu", box(18, 18, 32, 22));
        CHECK(mt_open(), "open a zone between a pad and a via");
        const uint32_t count = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, "S:=SIG", -1, MM);
        const uint32_t loose = mt_obligation(CP_OBL_RETURN_UNCONNECTED_COPPER, "", -1, 0);
        CHECK(mt_judge(count)->measured.examined > 0U, "the count runs first");
        if (mt_judge(loose)->state != (open == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS)) {
            CHECK(false, "a rule after a count of vias");
            ma_print(loose, open == 1 ? "without the fill" : "with the fill");
        }
    }
}

/* ---- New zones ------------------------------------------------------------------------------------------- */

/* A zone without a fill above the copper of another zone is newer than the fill. Then each answer with a fill is old, also
 * that of a net far away. If the fill goes around the zone, only the fill of this zone is missing. */
static void test_new_zone(void)
{
    typedef struct {
        const char *label;
        const char *net;
        int priority;
        CpBoardBox area;
        bool higher; /* The plane has the priority 2. */
        bool around; /* The plane has an opening with the size of the zone. KiCad rounds, so it is 2 um smaller. */
        bool old;
        const char *name; /* With the same priority, the zone with the last name in the alphabet comes first. */
    } New;
    const CpBoardBox small = box(40, 40, 50, 50);
    const CpBoardBox large = box(35, 0.5, 45, 79.5);
    const New zones[] = {{"a new zone of another net", "OUT", 0, small, false, false, true, "zone"},
                         {"a new zone that comes first", "OUT", 2, small, true, false, true, "zone"},
                         {"a new zone that comes last", "OUT", 2, small, true, false, false, "a"},
                         {"a new zone of the same net", "GND", 1, small, false, false, true, "zone"},
                         {"a new zone of the same net that is higher than the plane", "GND", 1, large, false, false, true, "zone"},
                         {"a zone with a smaller priority", "OUT", 1, small, true, false, false, "zone"},
                         {"a zone of the same net with the same priority", "GND", 0, small, false, false, false, "zone"},
                         {"the plane ends at the zone of the same net", "GND", 1, small, false, true, false, "zone"},
                         {"a new zone beside the plane", "OUT", 1, box(99.1, 40, 99.9, 50), false, false, true, "zone"},
                         {"the plane keeps its clearance", "OUT", 1, box(99.2, 40, 99.9, 50), false, false, false, "zone"},
                         {"no place of the zone has copper", "OUT", 1, box(1, 79.5, 99, 79.9), false, false, false, "zone"}};
    for (size_t i = 0U; i < sizeof zones / sizeof zones[0]; ++i) {
        const New *zone = &zones[i];
        const Form next = {(int)FILLED, false, 0};
        const CpBoardBox opening = cp_measure_larger_box(zone->area, -(int64_t)2 * UM);
        form = next;
        mt_board();
        if (zone->higher) {
            mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid higher) (hatch edge 0.5) (priority 2)\n"
                   "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3))\n"
                   "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
                   "(filled_polygon (layer \"In1.Cu\") (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79))))\n");
        } else {
            zone_with("GND", "In1.Cu", most, &opening, zone->around ? 1U : 0U);
        }
        zone_with("SIG", "F.Cu", box(5, 5, 9, 9), NULL, 0U);
        mt_add("(zone (net \"%s\") (layer \"In1.Cu\") (uuid %s) (hatch edge 0.5) (priority %d)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3) (thermal_bridge_width 0.3))\n"
               "(polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))\n",
               zone->net, zone->name, zone->priority, zone->area.min.x / 1e6, zone->area.min.y / 1e6, zone->area.max.x / 1e6,
               zone->area.min.y / 1e6, zone->area.max.x / 1e6, zone->area.max.y / 1e6, zone->area.min.x / 1e6,
               zone->area.max.y / 1e6);
        mt_track("F.Cu", at(5, 7), at(9, 7), LINE, "SIG");
        CHECK(mt_open(), zone->label);
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=SIG", -1, 2 * MM);
        if (mt_judge(item)->state != (zone->old ? CP_OBL_NOT_CHECKED : CP_OBL_PASS)
            || mt_note_has(item, "Fill the zones in KiCad again first.") != zone->old) {
            CHECK(false, zone->label);
            ma_print(item, zone->label);
        }
    }
}

/* ---- The edge -------------------------------------------------------------------------------------------- */

/* The planes are only known if the edge is closed. */
static void test_open_edge(void)
{
    static const char *const labels[2] = {"the edge is closed", "the edge is open"};
    static const Check checks[] = {{CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=LINE R:=GND", -1, 0, CP_OBL_PASS, 0U},
                                   {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=LINE R:=GND", -1, 5 * MM, CP_OBL_PASS, 0U},
                                   {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=LINE R:=GND", -1, 0, CP_OBL_PASS, 0U},
                                   {CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0, CP_OBL_PASS, 0U},
                                   {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", MM, -1, CP_OBL_PASS, 0U}};
    mt_board();
    for (int open = 0; open < 2; ++open) {
        const CpBoardBox via = hole(50, 30);
        const Form next = {(int)FILLED, false, 0};
        form = next;
        mt_again_without_edge();
        for (int i = 0; i < 4 - open; ++i) {
            static const int corners[5][2] = {{0, 0}, {100, 0}, {100, 80}, {0, 80}, {0, 0}};
            mt_add("(gr_line (start %d %d) (end %d %d) (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\") (uuid edge%d))\n",
                   corners[i][0], corners[i][1], corners[i + 1][0], corners[i + 1][1], i);
        }
        change_at(50);
        mt_via("G1", at(51, 30.6), "GND");
        mt_two_pads("Y1", "8M", at(60, 50), 0, "XI", "XO");
        zone_with("GND", "In1.Cu", most, &via, 1U);
        zone_with("GND", "In2.Cu", most, &via, 1U);
        CHECK(mt_open(), labels[open]);
        for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
            const uint32_t item = mt_obligation(checks[i].rule, checks[i].objects, checks[i].min, checks[i].max);
            if (mt_judge(item)->state != (open == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS)) {
                CHECK(false, labels[open]);
                ma_print(item, labels[open]);
            }
        }
    }
}

/* The question for the plane layers has one answer for each check. Without the answer, no layer is in the list. */
static void test_plane_questions(void)
{
    for (int open = 0; open < 2; ++open) {
        const Form next = {open == 1 ? 0 : (int)FILLED, false, 0};
        form = next;
        mt_board();
        zone("GND", "In1.Cu", most);
        zone("GND", "In2.Cu", most);
        CHECK(mt_open(), "two planes");
        CpMeasure *m = mt_work(mt_obligation(CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", -1, 0));
        const bool known = (bool)(open == 0);
        bool plane = false;
        CHECK(cp_measure_planes_certain(m) == known, "the planes are certain");
        for (int i = 0; i < 2; ++i) {
            uint32_t layers = 99U;
            CHECK(cp_measure_plane_layers(m, &layers) == known && layers == (known ? 6U : 0U), "the plane layers");
            CHECK(cp_measure_planes_known(m) == known, "the planes are known");
        }
        CHECK(m->answer->value.incomplete == !known, "the answer is not complete");
        CHECK(cp_measure_plane_here(m, 1U, &plane) == known && plane == known, "the layer of the zone without a fill");
        CHECK(cp_measure_plane_here(m, 2U, &plane) && plane, "the layer of the other zone");
    }
}

void test_measure_zones(void)
{
    for (size_t i = 0U; i < sizeof boards / sizeof boards[0]; ++i) {
        run(&boards[i]);
    }
    test_way_in_area();
    test_counterbore_on_neck();
    test_count_first();
    test_new_zone();
    test_open_edge();
    test_plane_questions();
}
