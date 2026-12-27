#include "test_measure_protection.h"

/* Copper that the index cannot measure, near a way and far from it. Only copper that is not
 * farther from the start of a way than its length can make it shorter. */

typedef enum {
    ZONE_WITHOUT_FILL,
    HATCHED_SHAPE,
    ZONE_WITH_OLD_FILL,
    COUNTERBORE
} Kind;

/* An object of this net on F.Cu, with a side of 1 mm. */
static void unknown_copper(Kind kind, const char *net, CpBoardPoint at)
{
    const double x = (double)at.x / 1e6;
    const double y = (double)at.y / 1e6;
    if (kind == ZONE_WITHOUT_FILL) {
        mt_add("(zone (net \"%s\") (layer \"F.Cu\") (uuid empty) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
               " (thermal_bridge_width 0.3))\n(polygon (pts (xy %.3f %.3f) (xy %.3f %.3f)"
               " (xy %.3f %.3f))))\n", net, x - 0.5, y - 0.5, x + 0.5, y - 0.5, x, y + 0.5);
    } else if (kind == ZONE_WITH_OLD_FILL) {
        const CpBoardBox box = {{at.x - 500 * UM, at.y - 500 * UM},
                                {at.x + 500 * UM, at.y + 500 * UM}};
        mt_plane(net, "F.Cu", box, NULL, 0U);
    } else if (kind == HATCHED_SHAPE) {
        mt_add("(gr_rect (start %.3f %.3f) (end %.3f %.3f) (stroke (width 0.1) (type solid))"
               " (fill hatch) (layer \"F.Cu\") (net \"%s\") (uuid hatched))\n",
               x - 0.5, y - 0.5, x + 0.5, y + 0.5, net);
    } else {
        mt_add("(via (at %.3f %.3f) (size 1) (drill 0.5) (layers \"F.Cu\" \"B.Cu\")"
               " (front_post_machining counterbore (size 0.8) (depth 0.1)) (net \"%s\")"
               " (uuid machined))\n", x, y, net);
    }
}

/* D1 at x = 15 on the line, with its via in a small filled zone. */
static void line_board(void)
{
    const CpBoardBox box = {{14 * MM, 42500 * UM}, {16 * MM, 44 * MM}};
    mt_again();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 40800 * UM));
    mt_plane("GND", "F.Cu", box, NULL, 0U);
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 300 * UM, "LINE");
}

/* The kinds up to last are possible: the ground planes of the net are always read completely. */
typedef struct {
    CpOblRuleId rule;
    const char *objects;
    const char *net;
    int64_t value;
    CpBoardPoint near;
    int last;
} Case;

/* The object comes and goes, first far from the way and then near it. mt_expect compares each
 * answer with that of a new measurement. */
static void look_at(const Case *want, Kind kind)
{
    const CpBoardPoint places[] = {{70 * MM, 20 * MM}, want->near};
    mt_board();
    line_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(want->rule, want->objects, -1, 5 * MM);
    mt_expect(item, CP_OBL_PASS, want->value, 5 * UM);
    for (int i = 0; i < 2; ++i) {
        line_board();
        unknown_copper(kind, want->net, places[i]);
        mt_fills_old((bool)(kind == ZONE_WITH_OLD_FILL));
        CHECK(mt_open(), "open the board with one more object");
        if (i == 1 && (want->rule == CP_OBL_PROTECTION_GROUND_VIA_DISTANCE || kind == ZONE_WITH_OLD_FILL)) {
            /* A nearer via is possibly there, or a new fill makes the way shorter, so the distance is not known. */
            mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
        } else {
            mt_expect(item, i == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, want->value, 5 * UM);
        }
        CHECK(mt_judge(item)->measured.incomplete == (i == 1), "only the near object counts");
        line_board();
        mt_fills_old(false);
        CHECK(mt_open(), "open the first board again");
        mt_expect(item, CP_OBL_PASS, want->value, 5 * UM);
    }
}

static void test_unknown_copper(void)
{
    static const Case cases[] = {
        {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", "LINE", 4050 * UM,
         {12 * MM, 42 * MM}, COUNTERBORE},
        {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", "GND", 800 * UM,
         {16500 * UM, 41600 * UM}, HATCHED_SHAPE}};
    for (size_t i = 0U; i < 2U; ++i) {
        for (int kind = 0; kind <= cases[i].last; ++kind) {
            look_at(&cases[i], (Kind)kind);
        }
    }
}

/* The trace goes around, and a zone without a fill can make the way shorter. So a long way is no
 * failure, but a long straight distance is one. */
static void test_shorter_way_possible(void)
{
    uint32_t item = 0U;
    uint32_t near = 0U;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        tp_ends();
        tp_ground_plane();
        tp_protection(tp_at(15 * MM, 40800 * UM));
        mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(10 * MM, 34 * MM), 300 * UM, "LINE");
        mt_track("F.Cu", tp_at(10 * MM, 34 * MM), tp_at(15 * MM, 34 * MM), 300 * UM, "LINE");
        mt_track("F.Cu", tp_at(15 * MM, 34 * MM), tp_at(15 * MM, 40 * MM), 300 * UM, "LINE");
        if (i == 1) {
            unknown_copper(ZONE_WITHOUT_FILL, "LINE", tp_at(12 * MM, 38 * MM));
        }
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1,
                                 5 * MM);
            near = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1", -1,
                                 4 * MM);
            CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_judge(near)->state == CP_OBL_FAIL,
                  "the way is 16 mm long");
        } else {
            mt_expect(item, CP_OBL_NOT_CHECKED, 4050 * UM, 5 * UM);
            mt_expect(near, CP_OBL_FAIL, 4050 * UM, 5 * UM);
        }
    }
}

/* The size of a counterbore is not known, so one that is a little farther counts too. */
static void test_counterbore_beside(void)
{
    static const int64_t places[] = {16, 25};
    mt_board();
    line_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1",
                                        -1, 5 * MM);
    mt_expect(item, CP_OBL_PASS, 4050 * UM, 5 * UM);
    for (size_t i = 0U; i < 2U; ++i) {
        line_board();
        unknown_copper(COUNTERBORE, "LINE", tp_at(places[i] * MM, 43 * MM));
        CHECK(mt_open(), "open the board with a counterbore");
        mt_expect(item, i == 0U ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, 4050 * UM, 5 * UM);
    }
}

/* Without a way, each zone of the net can be the missing one. */
static void test_no_way(void)
{
    mt_board();
    mt_again();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 40800 * UM));
    CHECK(mt_open(), "open the board without a trace");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1",
                                        -1, 5 * MM);
    CHECK(!mt_judge(item)->measured.absent && mt_judge(item)->measured.incomplete, "no trace");
    for (int i = 0; i < 2; ++i) {
        mt_again();
        tp_ends();
        tp_ground_plane();
        tp_protection(tp_at(15 * MM, 40800 * UM));
        if (i == 0) {
            unknown_copper(ZONE_WITHOUT_FILL, "LINE", tp_at(70 * MM, 20 * MM));
        }
        CHECK(mt_open(), "open the board with a zone");
        mt_expect(item, CP_OBL_NOT_CHECKED, 4050 * UM, 5 * UM);
        CHECK(mt_note_has(item, "a zone without a fill") == (i == 0), "the zone in the note");
    }
}

/* Each of the two ways has a gap that is far from its start. */
static void gap_board(bool complete)
{
    mt_again();
    tp_ends();
    tp_ground_plane();
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(20 * MM, 40 * MM), 300 * UM, "LINE");
    mt_track("F.Cu", tp_at(complete ? 20 * MM : 21 * MM, 40 * MM), tp_at(50 * MM, 40 * MM),
             300 * UM, "LINE");
    mt_track("F.Cu", tp_at(30 * MM, 41600 * UM), tp_at(30 * MM, complete ? 52 * MM : 51 * MM),
             300 * UM, "GND");
    mt_via("G1", tp_at(30 * MM, 52 * MM), "GND");
}

static void test_far_gap(void)
{
    uint32_t line = 0U;
    uint32_t ground = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        gap_board((bool)(i == 1));
        CHECK(mt_open(), "open the board with or without the gaps");
        if (i == 0) {
            line = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1,
                                 30 * MM);
            ground = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1,
                                   30 * MM);
        }
        CHECK(mt_judge(line)->measured.incomplete == (i != 1), "the line has a gap");
        CHECK(mt_judge(ground)->measured.absent == (i != 1), "the way to the via has a gap");
        if (i == 1) {
            mt_expect(line, CP_OBL_PASS, 19050 * UM, 5 * UM);
            mt_expect(ground, CP_OBL_PASS, 9700 * UM, 5 * UM);
        }
    }
}

void test_measure_protection_area(void)
{
    test_far_gap();
    test_unknown_copper();
    test_shorter_way_possible();
    test_counterbore_beside();
    test_no_way();
}
