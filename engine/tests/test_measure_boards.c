#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"
#include "measure_changes.h"

/* Boards with an answer that a person calculated from the definition. Each board comes from a review: the first
 * program gave another answer. A part is there, or it is not fitted, or it is gone and its traces are still
 * there. */

enum { THERE = 0, UNFITTED = 1, GONE = 2, KINDS = 3 };

static const char *const kinds[KINDS] = {"fitted", "not fitted", "gone"};

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static const CpBoardBox FULL = {{MM, MM}, {99 * MM, 79 * MM}};

static void expect(uint32_t item, CpOblState state, const char *label, int kind)
{
    char text[96];
    (void)snprintf(text, sizeof text, "%s, %s", label, kinds[kind]);
    if (mt_judge(item)->state != state) {
        CHECK(false, text);
        ma_print(item, text);
    }
}

/* Open the board with the part "NAME" as it is, not fitted, or after somebody left it out. */
static void open_with(const char *name, int kind)
{
    CHECK((kind != (int)UNFITTED || mc_not_fitted(name)) && mt_open(), name);
}

/* ---- Parts that are not fitted ----------------------------------------------------------------------- */

/* R2 is in series on a sense line, and R3 is a second place for it. C9 is between the two lines. */
static void test_sense_places(void)
{
    static const char *const names[] = {"R3", "C9"};
    mt_board();
    for (int i = 0; i < 2 * (int)KINDS; ++i) {
        const int kind = i % (int)KINDS;
        const char *name = names[i / (int)KINDS];
        mt_again();
        mt_two_pads("R1", "10m", at(10, 20), 90, "IN", "OUT"); /* Pads at (10, 20.8) and (10, 19.2). */
        mt_track("F.Cu", at(10, 20.8), at(20, 20.8), 200 * UM, "IN");
        mt_two_pads("R2", "10", at(20.8, 20.8), 0, "IN", "FILT");
        mt_track("F.Cu", at(21.6, 20.8), at(30, 20.8), 200 * UM, "FILT");
        mt_track("F.Cu", at(10, 19.2), at(30, 19.2), 200 * UM, "OUT");
        mt_two_pads("U1", "Amp", at(30, 20), 90, "FILT", "OUT");
        if (i < (int)KINDS) {
            mt_track("F.Cu", at(20, 20.8), at(20, 24), 200 * UM, "IN");
            mt_track("F.Cu", at(21.6, 20.8), at(21.6, 24), 200 * UM, "FILT");
        }
        if (kind != (int)GONE) {
            mt_two_pads(name, "10", i < (int)KINDS ? at(20.8, 24) : at(15, 20), i < (int)KINDS ? 0 : 90,
                        "IN", i < (int)KINDS ? "FILT" : "OUT");
        }
        open_with(name, kind);
        const bool load = (bool)(i >= (int)KINDS && kind == (int)THERE);
        expect(mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.1 V:U1.2", -1, 0),
               load ? CP_OBL_FAIL : CP_OBL_PASS, name, kind);
    }
}

/* C2 is nearer to the only via than C1. */
static void test_own_via_places(void)
{
    mt_board();
    for (int kind = 0; kind < (int)KINDS; ++kind) {
        mt_again();
        mt_two_pads("C1", "100n", at(20, 20), 0, "VDD", "GND");
        mt_track("F.Cu", at(20.8, 20), at(24, 20), 200 * UM, "GND");
        mt_via("V1", at(24, 20), "GND");
        if (kind != (int)GONE) {
            mt_two_pads("C2", "100n", at(25.4, 20), 180, "VDD", "GND");
        }
        mt_track("F.Cu", at(24, 20), at(24.6, 20), 200 * UM, "GND");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        open_with("C2", kind);
        expect(mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1, 4 * MM),
               kind == (int)THERE ? CP_OBL_FAIL : CP_OBL_PASS, "a via beside two capacitors", kind);
    }
}

/* A narrow trace goes to the load R9. F1 is between the nets RAW and VB. */
static void test_loads(void)
{
    mt_board();
    for (int i = 0; i < 2 * (int)KINDS; ++i) {
        const int kind = i % (int)KINDS;
        const char *name = i < (int)KINDS ? "R9" : "F1";
        mt_again();
        mt_two_pads("J1", "In", at(9.2, 20), 0, "GND", "RAW");
        mt_track("F.Cu", at(10, 20), at(29.2, 20), 700 * UM, "RAW");
        if (kind != (int)GONE || i < (int)KINDS) {
            mt_two_pads("F1", "1A", at(30, 20), 0, "RAW", "VB");
        }
        mt_track("F.Cu", at(30.8, 20), at(59.2, 20), 700 * UM, "VB");
        mt_two_pads("U1", "Load", at(60, 20), 0, "VB", "GND");
        if (i < (int)KINDS) {
            mt_track("F.Cu", at(40, 20), at(40, 30), 100 * UM, "VB");
        }
        if (i < (int)KINDS && kind != (int)GONE) {
            mt_two_pads("R9", "1k", at(40.8, 30), 0, "VB", "GND");
        }
        open_with(name, kind);
        if (i < (int)KINDS) {
            expect(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB", 500 * UM, -1),
                   kind == (int)THERE ? CP_OBL_FAIL : CP_OBL_PASS, "the width of a supply net", kind);
        } else {
            expect(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=RAW S:=VB V:J1.2 V:U1.1", 500 * UM, -1),
                   kind == (int)THERE ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "a fuse between two nets", kind);
        }
    }
}

/* The reference of the protection part has no effect: many arrays of diodes are named U5. */
static void test_subject_places(void)
{
    static const struct {
        CpOblRuleId rule;
        int64_t min;
        int64_t max;
    } rules[] = {{CP_OBL_PROTECTION_CONNECTOR_DISTANCE, -1, 40 * MM}, {CP_OBL_PROTECTION_PATH_ORDER, -1, 0},
                 {CP_OBL_PROTECTION_SIDE_BRANCH, -1, MM}, {CP_OBL_PROTECTION_TRACE_WIDTH, 100 * UM, -1},
                 {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, -1, 3 * MM}};
    static const char *const names[] = {"D1", "U5", "J9", "IC2"};
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof names / sizeof names[0]; ++i) {
        const char *name = names[i / 2U];
        char objects[2][64];
        (void)snprintf(objects[0], sizeof objects[0], "S:%s.1 V:J1.2 R:=GND", name);
        (void)snprintf(objects[1], sizeof objects[1], "S:%s.2 R:=GND", name);
        mt_again();
        mt_two_pads("J1", "In", at(10, 20), 0, "GND", "LINE");
        mt_track("F.Cu", at(10.8, 20), at(39.2, 20), 200 * UM, "LINE");
        mt_two_pads(name, "TVS", at(40, 20), 0, "LINE", "GND");
        mt_track("F.Cu", at(40.8, 20), at(42, 20), 800 * UM, "GND");
        mt_via("V2", at(42, 20), "GND");
        mt_track("F.Cu", at(39.2, 20), at(39.2, 30), 200 * UM, "LINE");
        mt_track("F.Cu", at(39.2, 30), at(59.2, 30), 200 * UM, "LINE");
        mt_two_pads("U1", "MCU", at(60, 30), 0, "LINE", "GND");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        open_with(name, (int)(i % 2U));
        for (size_t k = 0U; k < sizeof rules / sizeof rules[0]; ++k) {
            const bool ground = (bool)(rules[k].rule == CP_OBL_PROTECTION_GROUND_VIA_DISTANCE);
            expect(mt_obligation(rules[k].rule, objects[ground ? 1 : 0], rules[k].min, rules[k].max),
                   i % 2U == 0U ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, name, (int)(i % 2U));
        }
    }
}

/* A capacitor goes across the barrier, and the obligation does not name it. */
static void test_barrier_places(void)
{
    mt_board();
    for (int kind = 0; kind < (int)KINDS; ++kind) {
        mt_again();
        mt_two_pads("U1", "Opto", at(50, 20), 0, "GND", "GND_ISO");
        if (kind != (int)GONE) {
            mt_two_pads("C9", "1n", at(50, 60), 0, "GND", "GND_ISO");
        }
        open_with("C9", kind);
        expect(mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO", 700 * UM, -1),
               kind == (int)THERE ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, "a capacitor across the barrier", kind);
    }
}

/* ---- What a plane is ---------------------------------------------------------------------------------- */

/* A square on B.Cu with this half side, in micrometres. */
static CpBoardBox around(CpBoardPoint place, int32_t half)
{
    const CpBoardBox box = {{place.x - half * UM, place.y - half * UM}, {place.x + half * UM, place.y + half * UM}};
    return box;
}

/* The own object of the plane in its clearance hole, or nothing. */
typedef struct {
    const char *text; /* After the place, or NULL. */
    int32_t half;     /* Of the hole. */
    const char *net;
} Island;

static const Island islands[] = {
    {"smd rect (at 0 0) (size 1 1) (layers \"B.Cu\" \"B.Mask\")", 1000, "GND"},
    {"smd rect (at 0 0) (size 6 6) (layers \"B.Cu\" \"B.Mask\")", 3500, "GND"},
    {"thru_hole rect (at 0 0) (size 1.5 1.5) (drill 0.8) (layers \"*.Cu\" \"*.Mask\")", 1250, "GND"},
    {"via", 600, "GND"},
    {"smd rect (at 0 0) (size 1 1) (layers \"B.Cu\" \"B.Mask\")", 800, "VCC"},
    {"drawing", 1000, "GND"}, /* A shape without a pad: this opening is no clearance hole. */
    {NULL, 1000, "GND"}};

static void add_island(const Island *island, CpBoardPoint place)
{
    const double x = place.x / 1e6;
    const double y = place.y / 1e6;
    if (island->text == NULL) {
        return;
    }
    if (strcmp(island->text, "via") == 0) {
        mt_via("V9", place, island->net);
    } else if (strcmp(island->text, "drawing") == 0) {
        mt_add("(gr_rect (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0) (type solid)) (fill yes)"
               " (layer \"B.Cu\") (net \"%s\") (uuid X9))\n", x - 0.5, y - 0.5, x + 0.5, y + 0.5, island->net);
    } else {
        mt_add("(footprint \"T:I\" (layer \"B.Cu\") (uuid H9) (at %.6f %.6f)\n"
               "(property \"Reference\" \"H9\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" %s (net \"%s\") (uuid H9_1)))\n", x, y, island->text, island->net);
    }
}

/* A trace goes over the middle of an object in its hole. The object and its hole are no gap in the plane. */
static void test_island_crossing(void)
{
    mt_board();
    for (size_t i = 0U; i < sizeof islands / sizeof islands[0]; ++i) {
        const CpBoardPoint place = at(50, 40);
        const CpBoardBox hole = around(place, islands[i].half);
        mt_again();
        mt_two_pads("R1", "1k", at(19.2, 40), 0, "A", "SIG");
        mt_two_pads("R2", "1k", at(80.8, 40), 0, "SIG", "B");
        mt_track("F.Cu", at(20, 40), at(80, 40), 200 * UM, "SIG");
        add_island(&islands[i], place);
        mt_plane("GND", "B.Cu", FULL, &hole, 1U);
        CHECK(mt_open(), "an object of the plane in its hole");
        expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0),
               i < 5U ? CP_OBL_PASS : CP_OBL_FAIL, islands[i].text == NULL ? "an empty hole" : islands[i].text, 0);
    }
}

/* The two rules about the plane beneath a crystal have the same definition of a gap. */
static void test_island_crystal(void)
{
    mt_board();
    for (size_t i = 0U; i < sizeof islands / sizeof islands[0]; ++i) {
        const CpBoardPoint place = at(50, 40);
        const CpBoardBox hole = around(place, islands[i].half);
        mt_again();
        mt_two_pads("Y1", "16MHz", place, 0, "XI", "XO");
        mt_track("F.Cu", at(50.8, 40), at(49.6, 40), 200 * UM, "XO"); /* The copper is above the hole. */
        add_island(&islands[i], place);
        mt_plane("GND", "B.Cu", FULL, &hole, 1U);
        CHECK(mt_open(), "a crystal above an object of the plane");
        const char *label = islands[i].text == NULL ? "an empty hole beneath a crystal" : islands[i].text;
        const CpOblState state = i < 5U ? CP_OBL_PASS : CP_OBL_FAIL;
        expect(mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 S:=XO R:=GND", -1, 0), state, label, 0);
        expect(mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 S:=XO R:=GND", MM, -1), state, label, 0);
    }
}

/* The ground has only a track in a slot of another plane. It hides the switch net at no place. */
static void test_track_in_slot(void)
{
    const CpBoardBox slot = {at(20, 39.5), at(80, 40.5)};
    mt_board();
    mt_again();
    mt_two_pads("R1", "1k", at(29.2, 40), 0, "A", "FB");
    mt_track("F.Cu", at(30, 40), at(60, 40), 200 * UM, "FB");
    mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid L1) (at 60 40)\n"
           "(property \"Reference\" \"L1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.2 0.2) (layers \"B.Cu\") (net \"SW\") (uuid L1_1)))\n");
    mt_track("B.Cu", at(40, 40), at(60, 40), 200 * UM, "SW");
    mt_track("In1.Cu", at(21, 40), at(79, 40), 600 * UM, "GND");
    mt_plane("VIN", "In1.Cu", FULL, &slot, 1U);
    CHECK(mt_open(), "a ground track in a slot");
    expect(mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", MM, -1), CP_OBL_FAIL,
           "a ground track in a slot", 0);
}

/* ---- The subject is a pin ------------------------------------------------------------------------------ */

/* A trace on In2.Cu with a ground plane on In1.Cu. A counterbore cuts the plane in the middle of the trace, far
 * from its pins. The answer is the same for the net, a pin and a via. */
static void test_far_counterbore(void)
{
    static const char *const names[] = {"S:=SIG R:=GND", "S:R1.2 R:=GND", "S:@V1 R:=GND"};
    static const struct {
        CpOblRuleId rule;
        int64_t limit;
    } rules[] = {{CP_OBL_RETURN_PLANE_CROSSINGS, 0}, {CP_OBL_IMPEDANCE_SINGLE, 90 * (int64_t)CP_OBL_SCALE},
                 {CP_OBL_IMPEDANCE_TRACE_WIDTH, 250 * UM}};
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        mt_two_pads("R1", "1k", at(9.2, 40), 0, "A", "SIG");
        mt_two_pads("R2", "1k", at(88.8, 40), 0, "SIG", "B");
        mt_via("V1", at(11, 40), "SIG");
        mt_track("F.Cu", at(10, 40), at(11, 40), 200 * UM, "SIG");
        mt_track("In2.Cu", at(11, 40), at(87, 40), 200 * UM, "SIG");
        mt_via("V2", at(87, 40), "SIG");
        mt_track("F.Cu", at(87, 40), at(88, 40), 200 * UM, "SIG");
        mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 50 42.4)\n"
               "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 4 4) (drill 2) (layers \"*.Cu\" \"*.Mask\") %s"
               " (net \"GND\") (uuid H1_1)))\n",
               bored == 1 ? "(front_post_machining counterbore (size 6) (depth 0.6))" : "");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        CHECK(mt_open(), "a counterbore beside a trace");
        for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
            const bool lines = (bool)(rules[i].rule == CP_OBL_IMPEDANCE_SINGLE);
            const uint32_t first = mt_obligation(rules[i].rule, names[0], lines ? 0 : -1, rules[i].limit);
            const CpOblState state = mt_judge(first)->state;
            for (size_t k = 0U; k < sizeof names / sizeof names[0]; ++k) {
                expect(mt_obligation(rules[i].rule, names[k], lines ? 0 : -1, rules[i].limit),
                       bored == 1 ? CP_OBL_NOT_CHECKED : state, names[k], 0);
            }
        }
    }
}

/* ---- Unknown copper without an effect ----------------------------------------------------------------- */

/* A zone without a fill. */
static void open_zone(const char *net, const char *layer, CpBoardBox box)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid open) (hatch edge 0.5) (connect_pads (clearance 0.2))"
           " (min_thickness 0.2) (fill (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts (xy %.6f %.6f)"
           " (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))\n", net, layer, box.min.x / 1e6, box.min.y / 1e6,
           box.max.x / 1e6, box.min.y / 1e6, box.max.x / 1e6, box.max.y / 1e6, box.min.x / 1e6,
           box.max.y / 1e6);
}

/* The air is already hotter than the limit, so no copper can correct this. */
static void test_hot_air(void)
{
    mt_board();
    mt_again();
    mt_two_pads("J1", "In", at(20, 20), 0, "GND", "VB");
    mt_track("F.Cu", at(20.8, 20), at(59.2, 20), 500 * UM, "VB");
    mt_two_pads("U1", "Load", at(60, 20), 0, "VB", "GND");
    open_zone("VB", "F.Cu", (CpBoardBox){at(30, 19), at(40, 21)});
    CHECK(mt_open(), "a supply net with a zone without a fill");
    for (int hot = 0; hot < 2; ++hot) {
        const uint32_t item = mt_obligation(CP_OBL_CURRENT_TEMPERATURE, "S:=VB V:J1.2 V:U1.1", -1,
                                            90 * (int64_t)CP_OBL_SCALE);
        mt_input(item, CP_OBL_INPUT_CURRENT, CP_OBL_SCALE);
        mt_input(item, CP_OBL_INPUT_AMBIENT, (hot == 1 ? 95 : 40) * (int64_t)CP_OBL_SCALE);
        expect(item, hot == 1 ? CP_OBL_FAIL : CP_OBL_NOT_CHECKED, "the temperature of the air", 0);
    }
}

/* The ground plane is the largest area of the layer. D1 is above the smaller one. The size of a zone without a
 * fill is known, so a small one has no effect. A counterbore has an effect only up to 10 mm from D1. */
static void test_far_ground(void)
{
    static const CpOblState states[] = {CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_PASS, CP_OBL_PASS, CP_OBL_PASS,
                                        CP_OBL_NOT_CHECKED};
    static const CpOblRuleId rules[] = {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, CP_OBL_DECOUPLING_OWN_GROUND_VIA};
    const CpBoardBox left = {at(1, 1), at(50, 79)};
    mt_board();
    for (int kind = 0; kind < 6; ++kind) {
        mt_again();
        mt_two_pads("D1", "TVS", at(90, 20), 0, "LINE", "GND");
        mt_track("F.Cu", at(90.8, 20), at(93, 20), 400 * UM, "GND");
        mt_via("V1", at(93, 20), "GND");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(60, 1), at(99, 79)}, NULL, 0U);
        if (kind == 0) {
            mt_plane("GND", "In1.Cu", left, NULL, 0U);
        } else if (kind < 3) {
            open_zone("GND", "In1.Cu", kind == 1 ? left : (CpBoardBox){at(1, 1), at(9, 9)});
        } else if (kind > 3) {
            mt_add("(via (at %d %d) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                   " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"GND\") (uuid bored))\n",
                   kind == 4 ? 60 : 90, kind == 4 ? 20 : 28);
        }
        CHECK(mt_open(), "two ground areas");
        for (size_t i = 0U; i < 2U; ++i) {
            const CpOblState state = i == 1U && kind == 0 ? CP_OBL_FAIL : states[kind];
            expect(mt_obligation(rules[i], "S:D1.2 R:=GND", -1, 5 * MM), state, "the largest ground area", 0);
        }
    }
}

/* A ground plane hides the switch net from the feedback net. The unknown copper is far from both, or at them. A
 * zone without a fill near the feedback net gives no result, although more ground copper only hides more. */
static void test_far_from_feedback(void)
{
    mt_board();
    for (int kind = 0; kind < 4; ++kind) {
        const double x = kind < 2 ? 80 : 33;
        mt_again();
        mt_two_pads("R1", "1k", at(29.2, 40), 0, "A", "FB");
        mt_track("F.Cu", at(30, 40), at(40, 40), 200 * UM, "FB");
        mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid L1) (at 40 40)\n"
               "(property \"Reference\" \"L1\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"SW\") (uuid L1_1)))\n");
        mt_track("B.Cu", at(30, 41), at(40, 41), 200 * UM, "SW");
        mt_track("B.Cu", at(40, 41), at(40, 40), 200 * UM, "SW");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        if (kind % 2 == 0) {
            open_zone("GND", "In2.Cu", (CpBoardBox){at(x, 39), at(x + 3, 42)});
        } else {
            mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at %.3f 40.5)\n"
                   "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
                   "(pad \"1\" thru_hole circle (at 0 0) (size 0.8 0.8) (drill 0.4) (layers \"*.Cu\" \"*.Mask\")"
                   " (front_post_machining countersink (size 1.5) (angle 90)) (net \"GND\") (uuid H1_1)))\n", x);
        }
        CHECK(mt_open(), "unknown ground copper and a feedback net");
        expect(mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", 2 * MM, -1),
               kind < 2 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, kind < 2 ? "far from the feedback net"
                                                                     : "at the feedback net", 0);
    }
}

/* A choke with its pins at (30 +- 2, 40 +- 1). */
static void add_choke(void)
{
    static const char *const nets[] = {"N1", "N2", "N3", "N4"};
    mt_add("(footprint \"T:L\" (layer \"F.Cu\") (uuid L2) (at 30 40)\n"
           "(property \"Reference\" \"L2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_rect (start -3.5 -2.5) (end 3.5 2.5) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid L2_y))\n");
    for (int i = 0; i < 4; ++i) {
        mt_add("(pad \"%d\" smd rect (at %d %d) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"%s\")"
               " (uuid L2_%d))\n", i + 1, i < 2 ? -2 : 2, i % 2 == 0 ? -1 : 1, nets[i], i + 1);
    }
    mt_add(")\n");
}

/* A ground zone without a fill at the choke, or 27 mm from it. */
static void test_far_from_filter(void)
{
    mt_board();
    for (int kind = 0; kind < 2; ++kind) {
        const double x = kind == 0 ? 60 : 29.5;
        mt_again();
        add_choke();
        mt_two_pads("R1", "1k", at(80, 60), 0, "GND", "N1");
        open_zone("GND", "F.Cu", (CpBoardBox){at(x, 38), at(x + 1, 42)});
        CHECK(mt_open(), "a choke and a ground zone");
        expect(mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, "S:L2.1 S:L2.2 V:L2.3 V:L2.4 R:=GND", -1, 0),
               kind == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "a ground zone and a choke", 0);
    }
}

/* The ground cannot change the way of the line. */
static void test_ground_and_line(void)
{
    mt_board();
    for (int kind = 0; kind < 2; ++kind) {
        mt_again();
        mt_two_pads("J1", "In", at(10, 20), 0, "GND", "LINE");
        mt_track("F.Cu", at(10.8, 20), at(19.2, 20), 200 * UM, "LINE");
        mt_two_pads("D1", "TVS", at(20, 20), 0, "LINE", "GND");
        open_zone(kind == 0 ? "GND" : "LINE", "In1.Cu", (CpBoardBox){at(5, 15), at(30, 25)});
        CHECK(mt_open(), "a zone without a fill and a line");
        expect(mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.2 R:=GND", -1, 10 * MM),
               kind == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "a zone without a fill and a line", 0);
    }
}

/* A zone is no via, so it does not change the number of the vias. */
static void test_zone_and_vias(void)
{
    static const struct {
        CpOblRuleId rule;
        const char *objects;
    } rules[] = {{CP_OBL_GENERAL_VIA_COUNT, "S:=DP"}, {CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=DP S:=DN"},
                 {CP_OBL_PAIR_UNPAIRED_VIAS, "S:=DP S:=DN"}};
    static const char *const nets[] = {"DP", "DN"};
    mt_board();
    mt_again();
    for (int i = 0; i < 2; ++i) {
        const double y = 20 + 2 * i;
        mt_two_pads(i == 0 ? "R1" : "R3", "22", at(9.2, y), 0, i == 0 ? "A" : "B", nets[i]);
        mt_track("F.Cu", at(10, y), at(30, y), 200 * UM, nets[i]);
        mt_via(i == 0 ? "V1" : "V2", at(30, y), nets[i]);
        mt_track("B.Cu", at(30, y), at(50, y), 200 * UM, nets[i]);
        mt_via(i == 0 ? "V3" : "V4", at(50, y), nets[i]);
        mt_track("F.Cu", at(50, y), at(60, y), 200 * UM, nets[i]);
        mt_two_pads(i == 0 ? "R2" : "R4", "22", at(60.8, y), 0, nets[i], i == 0 ? "C" : "D");
    }
    open_zone("DP", "In2.Cu", (CpBoardBox){at(5, 5), at(70, 30)});
    CHECK(mt_open(), "a zone of a pair");
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const bool range = (bool)(rules[i].rule == CP_OBL_GENERAL_VIA_COUNT);
        expect(mt_obligation(rules[i].rule, rules[i].objects, range ? 0 : -1, 2 * CP_OBL_SCALE), CP_OBL_PASS,
               "a zone and the vias", 0);
        expect(mt_obligation(rules[i].rule, rules[i].objects, range ? 0 : -1, range ? CP_OBL_SCALE : 0),
               range ? CP_OBL_FAIL : CP_OBL_PASS, "a zone and too many vias", 0);
    }
}

/* ---- Unknown copper with an effect --------------------------------------------------------------------- */

/* A zone without a fill, a hatched drawing or a counterbore is near the objects of a rule. On another board it is
 * far away or it is not there, and the result is definite. */

/* The ground plane has a large opening beneath a crystal. A hatched ground drawing can close it. A filled drawing in
 * the opening is no plane, also if all of the crystal is above it. */
static void test_drawing_in_opening(void)
{
    static const char *const fills[] = {NULL, "hatch", "yes"};
    const CpBoardBox hole = around(at(50, 40), 8000);
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
        mt_plane("GND", "B.Cu", FULL, &hole, 1U);
        if (fills[i] != NULL) {
            mt_add("(gr_rect (start 45 35) (end 55 45) (stroke (width 0.1) (type solid)) (fill %s)"
                   " (layer \"B.Cu\") (net \"GND\") (uuid drawn))\n", fills[i]);
        }
        CHECK(mt_open(), "a drawing in an opening of the ground");
        const CpOblState state = i == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL;
        expect(mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0), state, "gaps", 0);
        expect(mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", MM, -1), state, "the edge", 0);
    }
}

/* A long crystal with a counterbore of the ground near its second pin. The rule measures the complete part, also if
 * the obligation names only the first pin. */
static void test_pin_of_crystal(void)
{
    static const char *const names[] = {"S:Y1 R:=GND", "S:Y1.1 R:=GND"};
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        mt_add("(footprint \"T:Y\" (layer \"F.Cu\") (uuid Y1) (at 40 40)\n"
               "(property \"Reference\" \"Y1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"XI\") (uuid Y1_1))\n"
               "(pad \"2\" smd rect (at 12 0) (size 1 1) (layers \"F.Cu\") (net \"XO\") (uuid Y1_2)))\n");
        mt_add("(via (at 58 40) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") %s (net \"GND\") (uuid bored))\n",
               bored == 1 ? "(front_post_machining counterbore (size 1) (depth 0.2))" : "");
        mt_plane("GND", "B.Cu", FULL, NULL, 0U);
        CHECK(mt_open(), "a counterbore near a crystal");
        for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
            expect(mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, names[i], -1, 0),
                   bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, names[i], 0);
        }
    }
}

/* The ground fills only a small part of In1.Cu, so this is no plane layer. A large zone of another net can make
 * a plane layer of it, and then the ground hides the switch net. */
static void test_open_layer(void)
{
    mt_board();
    for (int kind = 0; kind < 3; ++kind) {
        mt_again();
        mt_two_pads("R1", "1k", at(29.2, 40), 0, "A", "FB");
        mt_track("F.Cu", at(30, 40), at(40, 40), 200 * UM, "FB");
        mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid L1) (at 35 41)\n"
               "(property \"Reference\" \"L1\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"SW\") (uuid L1_1)))\n");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(20, 30), at(50, 50)}, NULL, 0U);
        if (kind == 1) {
            open_zone("VIN", "In1.Cu", (CpBoardBox){at(55, 1), at(99, 79)});
        } else if (kind == 2) {
            mt_plane("VIN", "In1.Cu", (CpBoardBox){at(55, 1), at(99, 79)}, NULL, 0U);
        }
        CHECK(mt_open(), "a layer that is possibly a plane");
        static const CpOblState states[] = {CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_PASS};
        expect(mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", 2 * MM, -1), states[kind],
               "the feedback net above the switch net", 0);
    }
}

/* The plane layers are not known without an edge of the board. Then the ground possibly hides the switch net on the
 * other side, but not the copper on the same side. */
static void test_feedback_without_edge(void)
{
    mt_board();
    for (int beside = 0; beside < 2; ++beside) {
        mt_again_without_edge();
        mt_two_pads("R1", "1k", at(29.2, 40), 0, "A", "FB");
        mt_track("F.Cu", at(30, 40), at(40, 40), 200 * UM, "FB");
        mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid L1) (at 35 41)\n"
               "(property \"Reference\" \"L1\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" smd rect (at %d 0) (size 1 1) (layers \"%s\") (net \"SW\") (uuid L1_1)))\n",
               beside == 1 ? 6 : 0, beside == 1 ? "F.Cu" : "B.Cu");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        CHECK(mt_open(), "a feedback net on a board without an edge");
        expect(mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", 2 * MM, -1),
               beside == 1 ? CP_OBL_FAIL : CP_OBL_NOT_CHECKED,
               beside == 1 ? "the switch net on the same side" : "the switch net on the other side", 0);
    }
}

/* The way from the line to the protection part is long. A zone of the line can make a shorter one. */
static void test_zone_at_branch(void)
{
    mt_board();
    for (int kind = 0; kind < 3; ++kind) {
        const CpBoardBox zone = {at(18, 19.9), at(20.2, 26)};
        mt_again();
        mt_two_pads("J1", "In", at(9.2, 20), 0, "GND", "LINE");
        mt_track("F.Cu", at(10, 20), at(40, 20), 200 * UM, "LINE");
        mt_two_pads("U1", "MCU", at(40.8, 20), 0, "LINE", "GND");
        mt_track("F.Cu", at(30, 20), at(30, 26), 200 * UM, "LINE");
        mt_track("F.Cu", at(30, 26), at(20, 26), 200 * UM, "LINE");
        mt_two_pads("D1", "TVS", at(19.2, 26), 180, "LINE", "GND");
        if (kind == 1) {
            open_zone("LINE", "F.Cu", zone);
        } else if (kind == 2) {
            mt_plane("LINE", "F.Cu", zone, NULL, 0U);
        }
        CHECK(mt_open(), "a zone at a branch");
        static const CpOblState states[] = {CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_PASS};
        expect(mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.2", -1, 8 * MM), states[kind],
               "a long branch", 0);
    }
}

/* A counterbore beside a trace. It can cut copper up to 3 mm from its pad, and this is less than the field of the
 * trace. The board has a thickness of about 1.6 mm, so the field ends at 16 mm. */
static void test_field_of_trace(void)
{
    mt_board();
    for (int kind = 0; kind < 2; ++kind) {
        mt_again();
        mt_two_pads("R1", "1k", at(9.2, 40), 0, "A", "SIG");
        mt_two_pads("R2", "1k", at(88.8, 40), 0, "SIG", "B");
        mt_track("F.Cu", at(10, 40), at(88, 40), 200 * UM, "SIG");
        mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 50 %d)\n"
               "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 4 4) (drill 2) (layers \"*.Cu\" \"*.Mask\")"
               " (front_post_machining counterbore (size 5) (depth 0.6)) (net \"GND\") (uuid H1_1)))\n",
               kind == 0 ? 47 : 65);
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        CHECK(mt_open(), "a counterbore near a trace");
        const CpOblState state = kind == 0 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS;
        expect(mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 0, 200 * (int64_t)CP_OBL_SCALE), state,
               kind == 0 ? "2 mm from the trace" : "20 mm from the trace", 0);
        expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), state,
               kind == 0 ? "2 mm beside the crossings" : "20 mm beside the crossings", 0);
    }
}

/* Most of the parts are not placed yet, and they are outside of the board. */
static void test_parked_parts(void)
{
    mt_board();
    mt_again();
    mt_two_pads("R1", "1k", at(9.2, 40), 0, "A", "SIG");
    mt_two_pads("R2", "1k", at(88.8, 40), 0, "SIG", "B");
    mt_track("F.Cu", at(10, 40), at(88, 40), 200 * UM, "SIG");
    for (int i = 0; i < 9; ++i) {
        char name[8];
        (void)snprintf(name, sizeof name, "C%d", i);
        mt_two_pads(name, "1u", at(120 + 5 * i, 40), 0, "VDD", "GND");
    }
    mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
    CHECK(mt_open(), "parts outside of the board");
    const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
    expect(item, CP_OBL_NOT_CHECKED, "parts outside of the board", 0);
    CHECK(mt_note_has(item, "Most of the pads are outside of the lines on Edge.Cuts"), "the note has the reason");
}

/* ---- The tests ----------------------------------------------------------------------------------------- */

void test_measure_boards(void)
{
    test_sense_places();
    test_own_via_places();
    test_loads();
    test_subject_places();
    test_barrier_places();
    test_island_crossing();
    test_island_crystal();
    test_track_in_slot();
    test_far_counterbore();
    test_hot_air();
    test_far_ground();
    test_far_from_feedback();
    test_far_from_filter();
    test_ground_and_line();
    test_zone_and_vias();
    test_drawing_in_opening();
    test_pin_of_crystal();
    test_open_layer();
    test_feedback_without_edge();
    test_zone_at_branch();
    test_field_of_trace();
    test_parked_parts();
}
