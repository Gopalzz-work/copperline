#include "test_measure_protection.h"

/* Copper in the area of a common-mode choke. L1 is at (40, 40) and its courtyard is 10 mm x
 * 8 mm. Pins 1 and 3 are on the left side and pins 2 and 4 are on the right side. */

static const char *const choke_objects = "S:L1.1 V:L1.2 S:L1.3 V:L1.4";

typedef struct {
    int angle;
    bool bottom;
    bool holes;  /* The pins go through the board. */
    bool ground; /* A pin 5 on GND in the middle. */
    bool yard;
} Choke;

static const Choke plain = {0, false, false, false, true};

static void add_pin(int number, double x, double y, const char *net, const Choke *choke)
{
    const char *side = choke->bottom ? "B" : "F";
    mt_add("(pad \"%d\" %s rect (at %.3f %.3f %d) (size 1.5 1.5) ", number,
           choke->holes ? "thru_hole" : "smd", x, y, choke->angle);
    if (choke->holes) {
        mt_add("(drill 0.8) (layers \"*.Cu\" \"*.Mask\")");
    } else {
        mt_add("(layers \"%s.Cu\" \"%s.Mask\")", side, side);
    }
    mt_add(" (net \"%s\") (uuid L1_%d))\n", net, number);
}

static void add_choke(const Choke *choke)
{
    const char *side = choke->bottom ? "B" : "F";
    mt_add("(footprint \"T:Choke\" (layer \"%s.Cu\") (uuid L1) (at 40 40 %d)\n"
           "(property \"Reference\" \"L1\" (at 0 0) (layer \"%s.SilkS\"))\n", side,
           choke->angle, side);
    if (choke->yard) {
        mt_add("(fp_rect (start -5 -4) (end 5 4) (stroke (width 0.05) (type solid)) (fill no)"
               " (layer \"%s.CrtYd\") (uuid L1_yard))\n", side);
    }
    add_pin(1, -3.5, -2.5, "A_IN", choke);
    add_pin(2, 3.5, -2.5, "A_OUT", choke);
    add_pin(3, -3.5, 2.5, "B_IN", choke);
    add_pin(4, 3.5, 2.5, "B_OUT", choke);
    if (choke->ground) {
        add_pin(5, 0.0, 0.0, "GND", choke);
    }
    mt_add(")\n");
}

static void plane(const char *layer, bool open)
{
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    const CpBoardBox hole = {{34 * MM, 34 * MM}, {46 * MM, 46 * MM}};
    mt_plane("GND", layer, box, &hole, open ? 1U : 0U);
}

/* A track with a width of 0.3 mm. */
static void track(const char *net, const char *layer, CpBoardPoint from, CpBoardPoint to)
{
    mt_track(layer, from, to, 300 * UM, net);
}

static uint32_t choke_rule(void)
{
    return mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, choke_objects, -1, 0);
}

/* Start the next board with the choke. */
static void again(const Choke *choke)
{
    mt_again();
    add_choke(choke);
}

static void expect(uint32_t item, int64_t count, const char *label)
{
    CHECK(mt_open(), label);
    mt_expect(item, count > 0 ? CP_OBL_FAIL : CP_OBL_PASS, count * MM, 0);
}

/* A ground plane beneath the choke (acceptance O6). */
static void test_plane_beneath(void)
{
    mt_board();
    add_choke(&plain);
    plane("In1.Cu", false);
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 4U, "each layer");
    CHECK(mt_place_near(item, tp_at(40 * MM, 40 * MM), 0), "beneath the middle");
    CHECK(mt_note_has(item, "a zone of GND on In1.Cu is in the area of L1."), "the plane");
    again(&plain);
    plane("In1.Cu", true);
    expect(item, 0, "the plane has an opening");
    CHECK(mt_note_has(item, "No copper couples the two sides"), "the note");
}

/* A via without a ring on each layer where nothing connects to it. Its hole of 0.6 mm has copper
 * at the wall. */
static void via_without_ring(CpBoardPoint at, const char *net)
{
    mt_add("(via (at %.3f %.3f) (size 1.2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\")"
           " (remove_unused_layers yes) (keep_end_layers no) (net \"%s\") (uuid V1))\n",
           (double)at.x / 1e6, (double)at.y / 1e6, net);
}

/* Copper that is connected is one piece, also through a via or a plated hole. The wall of a hole
 * is copper on each layer, also without a ring. */
static void test_pieces_through_holes(void)
{
    /* The courtyard ends at x = 45. The ring at x = 45.5 is in it, and the wall is not. */
    static const int64_t places[] = {40 * MM, 45200 * UM, 45500 * UM};
    mt_board();
    add_choke(&plain);
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    for (size_t i = 0U; i < 3U; ++i) {
        again(&plain);
        via_without_ring(tp_at(places[i], 40 * MM), "X");
        expect(item, i < 2U ? 1 : 0, "a via without a ring");
    }
    CHECK(mt_note_has(item, "No copper couples the two sides"), "the ring is not there");
    /* Two planes with and without a via between them in the area. */
    for (int via = 0; via < 4; ++via) {
        again(&plain);
        plane("In1.Cu", false);
        plane("B.Cu", false);
        if (via == 1) {
            mt_via("V1", tp_at(40 * MM, 41 * MM), "GND");
        } else if (via > 1) {
            via_without_ring(tp_at(via == 2 ? 40 * MM : 60 * MM, 41 * MM), "GND");
        }
        expect(item, via == 1 || via == 2 ? 1 : 2, "two planes");
    }
    /* A via of another net in the clearance holes of the planes is one more piece, and a blind via
     * comes only to its last layer. */
    again(&plain);
    plane("In1.Cu", false);
    plane("B.Cu", true);
    via_without_ring(tp_at(40 * MM, 41 * MM), "X");
    expect(item, 2, "a via of another net");
    again(&plain);
    plane("In1.Cu", false);
    plane("In2.Cu", false);
    mt_add("(via blind (at 40 41) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
           " (net \"GND\") (uuid V1))\n");
    expect(item, 2, "a blind via");
    /* The plated hole of another part, without a ring on the layer of the choke. */
    again(&plain);
    mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 40 40)\n"
           "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole oval (at 0 0) (size 2 3) (drill oval 1 2) (layers \"*.Cu\")"
           " (remove_unused_layers yes) (keep_end_layers no) (net \"X\") (uuid H1_1)))\n");
    expect(item, 1, "a plated hole");
}

static void test_other_layers(void)
{
    mt_board();
    add_choke(&plain);
    /* One trace with two tracks and a via at its end, and one single via. */
    track("X", "In2.Cu", tp_at(30 * MM, 40 * MM), tp_at(38 * MM, 40 * MM));
    track("X", "In2.Cu", tp_at(38 * MM, 40 * MM), tp_at(38 * MM, 30 * MM));
    mt_via("V1", tp_at(38 * MM, 40 * MM), "X");
    mt_via("V2", tp_at(42 * MM, 40 * MM), "Y");
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_note_has(item, "a track of X on In2.Cu"), "the trace");
    /* Pads of other parts do not count on the other side of the board. */
    again(&plain);
    mt_add("(footprint \"T:R\" (layer \"B.Cu\") (uuid R1) (at 40 40)\n"
           "(property \"Reference\" \"R1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"X\") (uuid p)))\n");
    expect(item, 0, "a pad on the bottom");
    /* A trace of an input is beneath the pins of the input. It counts, because a pin without
     * a hole does not need it there. */
    again(&plain);
    track("A_IN", "B.Cu", tp_at(30 * MM, 40 * MM), tp_at(38 * MM, 40 * MM));
    expect(item, 1, "a trace of the input");
    /* The traces come to the holes of the pins. Only that in the other half counts. */
    const Choke holes = {0, false, true, false, true};
    again(&holes);
    track("A_IN", "B.Cu", tp_at(30 * MM, 37500 * UM), tp_at(36500 * UM, 37500 * UM));
    track("A_OUT", "In1.Cu", tp_at(50 * MM, 37500 * UM), tp_at(43500 * UM, 37500 * UM));
    expect(item, 0, "traces to the holes");
    again(&holes);
    track("A_IN", "B.Cu", tp_at(43 * MM, 30 * MM), tp_at(43 * MM, 50 * MM));
    expect(item, 1, "a trace of the input below the output");
    /* A via counts in each half, also that of the pin itself. */
    again(&holes);
    mt_via("V1", tp_at(38 * MM, 40 * MM), "A_IN");
    expect(item, 1, "a via of the input");
}

static void test_own_layer(void)
{
    mt_board();
    add_choke(&plain);
    /* The traces of the pins, and a trace that only touches the courtyard at x = 35. */
    track("A_IN", "F.Cu", tp_at(30 * MM, 37500 * UM), tp_at(36500 * UM, 37500 * UM));
    track("A_OUT", "F.Cu", tp_at(50 * MM, 37500 * UM), tp_at(43500 * UM, 37500 * UM));
    track("X", "F.Cu", tp_at(34850 * UM, 30 * MM), tp_at(34850 * UM, 36 * MM));
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    again(&plain);
    track("A_IN", "F.Cu", tp_at(36500 * UM, 37500 * UM), tp_at(39800 * UM, 40 * MM));
    expect(item, 0, "the input goes to x = 39.95");
    again(&plain);
    track("A_IN", "F.Cu", tp_at(36500 * UM, 37500 * UM), tp_at(39900 * UM, 40 * MM));
    expect(item, 1, "the input goes to x = 40.05");
    again(&plain);
    track("B_OUT", "F.Cu", tp_at(43500 * UM, 42500 * UM), tp_at(37 * MM, 40 * MM));
    track("X", "F.Cu", tp_at(40 * MM, 30 * MM), tp_at(40 * MM, 50 * MM));
    mt_two_pads("R2", "1k", tp_at(44 * MM, 40 * MM), 0, "Z1", "A_OUT");
    /* The output on the input side, a foreign trace, and one pad of R2. The other pad is on the
     * net of the output, on its side. */
    expect(item, 3, "copper of each kind");
}

/* A filter with a ground pin in the middle. Its nearest edges are at y = 36 and y = 44. */
static void test_ground_pin(void)
{
    const Choke filter = {0, false, false, true, true};
    mt_board();
    add_choke(&filter);
    /* One straight trace of two tracks. */
    track("GND", "F.Cu", tp_at(40 * MM, 40 * MM), tp_at(40 * MM, 42 * MM));
    track("GND", "F.Cu", tp_at(40 * MM, 46 * MM), tp_at(40 * MM, 42 * MM));
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* The second trace does not touch the first one: the pad between them does not count. */
    again(&filter);
    track("GND", "F.Cu", tp_at(40 * MM, 40 * MM), tp_at(40 * MM, 46 * MM));
    track("GND", "F.Cu", tp_at(40 * MM, 39500 * UM), tp_at(40 * MM, 30 * MM));
    expect(item, 1, "two traces");
    /* A trace to the edge at x = 45, which is not the nearest one. */
    again(&filter);
    track("GND", "F.Cu", tp_at(40 * MM, 40 * MM), tp_at(48 * MM, 40 * MM));
    expect(item, 1, "a trace to a far edge");
    again(&filter);
    track("GND", "F.Cu", tp_at(40 * MM, 40 * MM), tp_at(40 * MM, 42 * MM));
    track("GND", "F.Cu", tp_at(40 * MM, 42 * MM), tp_at(45500 * UM, 42 * MM));
    expect(item, 1, "a trace with a corner to a far edge");
    /* A corner of 45 degrees on the way to the nearest edge, then a trace that ends before it. */
    again(&filter);
    track("GND", "F.Cu", tp_at(40 * MM, 40 * MM), tp_at(40 * MM, 41 * MM));
    track("GND", "F.Cu", tp_at(40 * MM, 41 * MM), tp_at(42 * MM, 43 * MM));
    track("GND", "F.Cu", tp_at(42 * MM, 43 * MM), tp_at(42 * MM, 50 * MM));
    expect(item, 0, "a trace with corners to the nearest edge");
    again(&filter);
    track("GND", "F.Cu", tp_at(40 * MM, 40 * MM), tp_at(40 * MM, 43 * MM));
    expect(item, 1, "a trace that ends in the area");
    /* The same trace on another layer always counts, and also an arc that turns away. */
    again(&filter);
    track("GND", "B.Cu", tp_at(40 * MM, 40 * MM), tp_at(40 * MM, 46 * MM));
    expect(item, 1, "a trace on another layer");
    again(&filter);
    mt_add("(arc (start 40 40) (mid 40.2 42.5) (end 41 45) (width 0.3) (layer \"F.Cu\")"
           " (net \"GND\") (uuid a1))\n");
    expect(item, 0, "an arc to the nearest edge");
    again(&filter);
    mt_add("(arc (start 40 40) (mid 42.5 40.2) (end 44.5 44.5) (width 0.3) (layer \"F.Cu\")"
           " (net \"GND\") (uuid a1))\n");
    expect(item, 1, "an arc that starts to the side");
    again(&filter);
    plane("F.Cu", false);
    expect(item, 1, "filled copper around the ground pin");
}

/* Pins of one net on both sides have no role: each has its own trace to its edge. */
static void test_net_without_side(void)
{
    static const char *const nets[4] = {"A_IN", "A_OUT", "GND", "GND"};
    mt_board();
    for (size_t i = 0U; i < 4U; ++i) {
        mt_again();
        mt_add("(footprint \"T:Choke\" (layer \"F.Cu\") (uuid L1) (at 40 40)\n"
               "(property \"Reference\" \"L1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_rect (start -5 -4) (end 5 4) (stroke (width 0.05) (type solid)) (fill no)"
               " (layer \"F.CrtYd\") (uuid L1_yard))\n");
        add_pin(1, -3.5, -2.5, nets[0], &plain);
        add_pin(2, 3.5, -2.5, nets[1], &plain);
        add_pin(3, -3.5, 2.5, nets[2], &plain);
        add_pin(4, 3.5, 2.5, nets[3], &plain);
        mt_add(")\n");
        /* The pins are 1.5 mm from the edge in x and in y, so both edges are the nearest one. */
        track("GND", "F.Cu", tp_at(36500 * UM, 42500 * UM), tp_at(30 * MM, 42500 * UM));
        track("GND", "F.Cu", tp_at(43500 * UM, 42500 * UM), i == 2U ? tp_at(37 * MM, 42500 * UM)
                                                                 : tp_at(43500 * UM, 50 * MM));
        if (i == 1U) {
            track("A_IN", "F.Cu", tp_at(36500 * UM, 37500 * UM), tp_at(41 * MM, 37500 * UM));
        }
        if (i == 3U) {
            mt_via("V1", tp_at(36500 * UM, 42500 * UM), "GND");
        }
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1.1 V:L1.2",
                                            -1, 0);
        mt_expect(item, i == 0U ? CP_OBL_PASS : CP_OBL_FAIL, i == 0U ? 0 : 1 * MM, 0);
    }
}

/* The trace of a pin without a side goes to the nearest edge if it is less than 45 degrees away
 * from the shortest way. Here the nearest edge is only the left one, 0.75 mm from pad 3. */
static void test_slanted_trace(void)
{
    static const int64_t ends[2] = {42700 * UM, 43300 * UM};
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        mt_add("(footprint \"T:Choke\" (layer \"F.Cu\") (uuid L1) (at 40 40)\n"
               "(property \"Reference\" \"L1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_rect (start -5 -4) (end 5 4) (stroke (width 0.05) (type solid)) (fill no)"
               " (layer \"F.CrtYd\") (uuid L1_yard))\n");
        add_pin(1, -3.5, -2.5, "A_IN", &plain);
        add_pin(2, 3.5, -2.5, "A_OUT", &plain);
        add_pin(3, -3.5, 1.5, "GND", &plain);
        add_pin(4, 3.5, 1.5, "GND", &plain);
        mt_add(")\n");
        /* 1.5 mm to the left, and 1.2 mm (39 degrees) or 1.8 mm (50 degrees) down. */
        track("GND", "F.Cu", tp_at(36500 * UM, 41500 * UM), tp_at(35 * MM, ends[i]));
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1.1 V:L1.2",
                                            -1, 0);
        mt_expect(item, i == 0U ? CP_OBL_PASS : CP_OBL_FAIL, i == 0U ? 0 : 1 * MM, 0);
    }
}

/* Copper of each side goes to the middle line of the part, but not over it. */
static void test_middle_line(void)
{
    mt_board();
    add_choke(&plain);
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    for (int side = 0; side < 4; ++side) {
        const bool right = (bool)(side % 2 == 1);
        const int64_t over = side < 2 ? 0 : 20 * UM;
        const int64_t end = right ? 40150 * UM - over : 39850 * UM + over;
        again(&plain);
        track(right ? "A_OUT" : "A_IN", "F.Cu", tp_at(right ? 43500 * UM : 36500 * UM, 37500 * UM),
              tp_at(end, 37500 * UM));
        expect(item, side < 2 ? 0 : 1, "a trace to the middle line");
    }
}

static void test_directions(void)
{
    const Choke turned = {90, false, false, false, true};
    const Choke slanted = {30, false, false, false, true};
    const Choke below = {0, true, false, false, true};
    const Choke no_yard = {0, false, false, false, false};
    mt_board();
    /* At 90 degrees, the left side of the part is down. */
    add_choke(&turned);
    track("A_IN", "F.Cu", tp_at(37500 * UM, 43500 * UM), tp_at(42 * MM, 41 * MM));
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    again(&turned);
    track("A_IN", "F.Cu", tp_at(37500 * UM, 43500 * UM), tp_at(42 * MM, 39 * MM));
    expect(item, 1, "over the middle line");
    /* The corner of the courtyard is at (5 cos 30 + 4 sin 30, 5 sin 30 - 4 cos 30), that is
     * (6.330, 0.964) with y up. A trace at x = 46 and one at x = 46.6 beside it. */
    again(&slanted);
    track("X", "F.Cu", tp_at(46600 * UM, 30 * MM), tp_at(46600 * UM, 50 * MM));
    expect(item, 0, "beside the corner");
    again(&slanted);
    track("X", "F.Cu", tp_at(46 * MM, 30 * MM), tp_at(46 * MM, 50 * MM));
    expect(item, 1, "over the corner");
    /* A part on the bottom: its own layer is B.Cu, and the plane is below it on In1.Cu. */
    again(&below);
    track("A_IN", "B.Cu", tp_at(30 * MM, 37500 * UM), tp_at(36500 * UM, 37500 * UM));
    expect(item, 0, "the trace of the input on the bottom");
    again(&below);
    track("A_IN", "F.Cu", tp_at(30 * MM, 37500 * UM), tp_at(36500 * UM, 37500 * UM));
    expect(item, 1, "the same on the top");
    /* Without a courtyard, the area has only the pads: from x = 35.75 and y = 36.75. */
    again(&no_yard);
    track("X", "In1.Cu", tp_at(35500 * UM, 30 * MM), tp_at(35500 * UM, 50 * MM));
    CHECK(mt_open(), "open the board without a courtyard");
    CHECK(mt_judge(item)->state != CP_OBL_FAIL, "outside the pads");
}

static void test_filter_not_checked(void)
{
    mt_board();
    add_choke(&plain);
    CHECK(mt_open(), "open the board");
    const uint32_t item = choke_rule();
    const uint32_t part = mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1 V:L1.2", -1, 0);
    const uint32_t mixed = mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING,
                                         "S:L1.1 V:L1.2 S:L1.4 V:L1.3", -1, 0);
    mt_expect_reason(part, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(part, "needs the pins of both sides of one part"), "the part is named");
    mt_expect_reason(mixed, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(mixed, "not in two halves"), "the sides are mixed");
    /* A zone without a fill in the area, and then one that is far away. */
    static const int places[] = {40, 80};
    for (size_t i = 0U; i < 2U; ++i) {
        again(&plain);
        mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid empty) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
               " (thermal_bridge_width 0.3))\n(polygon (pts (xy %d 41) (xy 90 41) (xy 90 60)"
               " (xy %d 60))))\n", places[i], places[i]);
        CHECK(mt_open(), "open the board with an empty zone");
        CHECK(mt_judge(item)->state == (i == 0U ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "only a zone in the area");
    }
    /* A text on copper has no outline. */
    for (size_t i = 0U; i < 2U; ++i) {
        again(&plain);
        mt_add("(gr_text \"V1\" (at %d 40) (layer \"B.Cu\") (uuid text) (effects (font (size 1 1)"
               " (thickness 0.15))))\n", places[i]);
        CHECK(mt_open(), "open the board with a text");
        CHECK(mt_judge(item)->state == (i == 0U ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "only a text in the area");
    }
}

/* One net on both sides, such as a choke without a separation of the grounds. */
static void test_one_net(void)
{
    mt_board();
    mt_two_pads("L1", "ferrite", tp_at(40 * MM, 40 * MM), 0, "GND", "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1.1 V:L1.2", -1,
                                        0);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "One net is on both sides of the part."), "the reason");
}

void test_measure_protection_filter(void)
{
    test_plane_beneath();
    test_pieces_through_holes();
    test_other_layers();
    test_own_layer();
    test_ground_pin();
    test_net_without_side();
    test_slanted_trace();
    test_middle_line();
    test_directions();
    test_filter_not_checked();
    test_one_net();
}
