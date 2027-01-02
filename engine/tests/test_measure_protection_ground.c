#include "test_measure_protection.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The width of the way of a surge, and the ground via of the protection part. D1 is at
 * (15, 40.8) in most cases, so pad 2 is a rectangle from (14.55, 41.2) to (15.45, 42). */

static const char *const ground_objects = "S:D1.2 R:=GND";

/* The number behind a name in the part of the fix that starts with this text. */
static int32_t fix_number(uint32_t item, const char *start, const char *name)
{
    const char *edit = strstr(mt_fix(item), start);
    const char *found = edit != NULL ? strstr(edit, name) : NULL;
    CHECK(found != NULL, "the fix has this number");
    return found != NULL ? (int32_t)strtol(found + strlen(name), NULL, 10) : 0;
}

/* D1 on the line, with nothing at its ground pad. */
static void d1_board(void)
{
    tp_ends();
    mt_two_pads("D1", "TVS", tp_at(15 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 300 * UM, "LINE");
}

static void ground_track(CpBoardPoint from, CpBoardPoint to)
{
    mt_track("F.Cu", from, to, 500 * UM, "GND");
}

/* Put the via and the track of the fix on the board, and measure again. */
static void apply_fix(uint32_t item, void (*rest)(void))
{
    static const char via[] = "\"type\":\"via\"";
    static const char track[] = "\"type\":\"track\"";
    const CpBoardPoint place = {fix_number(item, via, "\"x_nm\":"),
                                fix_number(item, via, "\"y_nm\":")};
    const CpBoardPoint start = {fix_number(item, track, "\"x_nm\":"),
                                fix_number(item, track, "\"y_nm\":")};
    const CpBoardPoint end = {fix_number(item, track, "\"end_x_nm\":"),
                              fix_number(item, track, "\"end_y_nm\":")};
    const int32_t width = fix_number(item, track, "\"width_nm\":");
    const int64_t predicted = mt_predicted(item);
    CHECK(strstr(mt_fix(item), "\"net\":\"GND\",\"layer\":\"F.Cu\"") != NULL, "net and layer");
    CHECK(end.x == place.x && end.y == place.y, "the track ends at the via");
    mt_again();
    rest();
    mt_via("NEW", place, "GND");
    mt_track("F.Cu", start, end, width, "GND");
    CHECK(mt_open(), "open the board with the fix");
    mt_expect(item, CP_OBL_PASS, predicted, 5 * UM);
}

static void far_via(void)
{
    d1_board();
    tp_ground_plane();
    ground_track(tp_at(15 * MM, 41600 * UM), tp_at(15 * MM, 51600 * UM));
    mt_via("G1", tp_at(15 * MM, 51600 * UM), "GND");
}

static void test_far_ground_via(void)
{
    mt_board();
    far_via();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 2 * MM);
    /* 10 mm without 0.4 mm of the pad and 0.3 mm of the via. */
    mt_expect(item, CP_OBL_FAIL, 9300 * UM, 5 * UM);
    CHECK(mt_place_near(item, tp_at(15 * MM, 41600 * UM), 0), "the ground pad");
    CHECK(mt_note_has(item, "along the copper from a via of GND, the nearest ground via."),
          "the via in the note");
    CHECK(mt_predicted(item) == 250 * UM, "a via directly beside the pad");
    apply_fix(item, far_via);
}

/* A trace of another net is directly below the pad, so the new via goes to a side. */
static void blocked_board(void)
{
    d1_board();
    tp_ground_plane();
    mt_track("F.Cu", tp_at(10 * MM, 42500 * UM), tp_at(20 * MM, 42500 * UM), 200 * UM, "OTHER");
}

static void test_no_ground_via(void)
{
    mt_board();
    blocked_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 2 * MM);
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_note_has(item, "D1.2 has no way on its layer to a via"), "the reason");
    CHECK(fix_number(item, "\"type\":\"via\"", "\"y_nm\":") < 42 * MM, "above the other trace");
    apply_fix(item, blocked_board);
    /* A via that only touches the plane, or has its trace on another layer, is no way. */
    mt_again();
    d1_board();
    tp_ground_plane();
    mt_via("G1", tp_at(17 * MM, 41600 * UM), "GND");
    mt_track("B.Cu", tp_at(17 * MM, 41600 * UM), tp_at(15 * MM, 41600 * UM), 500 * UM, "GND");
    CHECK(mt_open(), "open the board with a via beside");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    /* Without a plane there is no ground via, and no place for a new one. The ring of a via in a
     * plane of another net is no plane. */
    for (int i = 0; i < 2; ++i) {
        const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
        const CpBoardBox hole = {{14 * MM, 43 * MM}, {16 * MM, 45 * MM}};
        mt_again();
        d1_board();
        ground_track(tp_at(15 * MM, 41600 * UM), tp_at(15 * MM, 44 * MM));
        mt_via("G1", tp_at(15 * MM, 44 * MM), "GND");
        if (i == 1) {
            mt_plane("VDD", "In1.Cu", box, &hole, 1U);
        }
        CHECK(mt_open(), "open the board without a plane");
        mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
        CHECK(mt_fix(item)[0] == '\0', "no fix");
    }
}

/* A new via has a distance of a whole number of 0.25 mm. The way to it has an error, so a limit
 * directly at such a distance needs a nearer via, or there is no fix. */
static void test_ground_via_at_limit(void)
{
    static const int64_t limits[] = {250 * UM, 270 * UM, 300 * UM, 500 * UM};
    mt_board();
    far_via();
    CHECK(mt_open(), "open the board");
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                            -1, limits[i]);
        mt_expect(item, CP_OBL_FAIL, 9300 * UM, 5 * UM);
        CHECK((mt_fix(item)[0] != '\0') == (limits[i] >= 300 * UM), "a fix that meets the limit");
        if (mt_fix(item)[0] != '\0') {
            apply_fix(item, far_via);
            mt_again();
            far_via();
            CHECK(mt_open(), "open the first board again");
        }
    }
}

/* The via that is nearest in a straight line has a longer way. */
static void test_way_and_not_line(void)
{
    mt_board();
    d1_board();
    tp_ground_plane();
    const CpBoardPoint pad = tp_at(15 * MM, 41600 * UM);
    const CpBoardPoint turns[] = {{15 * MM, 48 * MM}, {17500 * UM, 48 * MM},
                                  {17500 * UM, 41600 * UM}};
    ground_track(pad, turns[0]);
    ground_track(turns[0], turns[1]);
    ground_track(turns[1], turns[2]);
    mt_via("A", turns[2], "GND");
    ground_track(pad, tp_at(9 * MM, 41600 * UM));
    mt_via("B", tp_at(9 * MM, 41600 * UM), "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 6 * MM);
    /* 6 mm to the left, without 0.45 mm of the pad and 0.3 mm of the via. */
    mt_expect(item, CP_OBL_PASS, 5250 * UM, 5 * UM);
}

/* The via is on a small island of the plane. The hole of the part J1 is on the main area. */
static void test_island(void)
{
    const CpBoardBox plane = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    const CpBoardBox holes[] = {{{13 * MM, 42 * MM}, {17 * MM, 42200 * UM}},
                                {{13 * MM, 45800 * UM}, {17 * MM, 46 * MM}},
                                {{13 * MM, 42200 * UM}, {13200 * UM, 45800 * UM}},
                                {{16800 * UM, 42200 * UM}, {17 * MM, 45800 * UM}}};
    mt_board();
    d1_board();
    mt_plane("GND", "In1.Cu", plane, holes, 4U);
    ground_track(tp_at(15 * MM, 41600 * UM), tp_at(15 * MM, 44 * MM));
    mt_via("G1", tp_at(15 * MM, 44 * MM), "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 2 * MM);
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    mt_again();
    d1_board();
    mt_plane("GND", "In1.Cu", plane, holes, 4U);
    ground_track(tp_at(15 * MM, 41600 * UM), tp_at(15 * MM, 44 * MM));
    mt_via("G1", tp_at(15 * MM, 44 * MM), "GND");
    ground_track(tp_at(15 * MM, 41600 * UM), tp_at(25 * MM, 41600 * UM));
    tp_part("H1", tp_at(25 * MM, 41600 * UM));
    mt_add("(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
           " (net \"GND\") (uuid H1_1)))\n");
    CHECK(mt_open(), "open the board with a plated hole");
    /* 10 mm without 0.45 mm of the pad and 1 mm of the hole's pad. */
    mt_expect(item, CP_OBL_FAIL, 8550 * UM, 5 * UM);
    CHECK(mt_note_has(item, "from H1.1, the nearest ground via."), "the hole in the note");
}

/* A pad that is on the plane itself. */
static void test_pad_on_plane(void)
{
    const CpBoardBox plane = {{1 * MM, 41 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    d1_board();
    mt_plane("GND", "F.Cu", plane, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 0);
    const uint32_t width = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1",
                                         300 * UM, -1);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, "D1.2 is on the ground plane itself."), "the reason");
    mt_expect(width, CP_OBL_PASS, 300 * UM, 0);
    /* With a second plane, the pad needs a way to a via: 5 mm to the right in the filled
     * copper, without 0.45 mm of the pad and 0.3 mm of the via. */
    mt_again();
    d1_board();
    mt_plane("GND", "F.Cu", plane, NULL, 0U);
    tp_ground_plane();
    mt_via("G1", tp_at(20 * MM, 41600 * UM), "GND");
    CHECK(mt_open(), "open the board with two planes");
    mt_expect(item, CP_OBL_FAIL, 4250 * UM, 5 * UM);
    /* A plated hole in the pad goes to the plane. */
    mt_again();
    tp_ends();
    tp_part("D1", tp_at(15 * MM, 40 * MM));
    mt_add("(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 0.8) (layers \"*.Cu\")"
           " (net \"LINE\") (uuid D1_1))\n(pad \"2\" thru_hole circle (at 0 5) (size 1.6 1.6)"
           " (drill 0.8) (layers \"*.Cu\") (net \"GND\") (uuid D1_2)))\n");
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 300 * UM, "LINE");
    tp_ground_plane();
    CHECK(mt_open(), "open the board with a part with holes");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_expect(width, CP_OBL_PASS, 300 * UM, 0);
}

static void bad_ground(void)
{
    mt_board();
    d1_board();
    mt_add("(zone (net \"GND\") (layer \"F.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 5 41) (xy 45 41) (xy 45 60)"
           " (xy 5 60))))\n");
    tp_ground_plane();
}

/* Copper that is not known is not a missing via. */
static void test_ground_not_known(void)
{
    bad_ground();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 2 * MM);
    uint32_t line = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
                                  "S:D1.1 R:=GND", -1, 2 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "a zone without a fill");
    CHECK(!mt_judge(item)->measured.absent, "the via is not absent");
    mt_expect_reason(line, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    bad_ground();
    mt_filled(MT_FILLED_EMPTY);
    CHECK(mt_open(), "KiCad filled the zones");
    line = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND", -1, 2 * MM);
    mt_expect_reason(line, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(line, "D1.1 has no pad on the ground net."), "the wrong pin");
    mt_filled(MT_FILLED_ALL);
}

/* The blind via beside the pad comes to a plane without a fill. Another via is farther: it is the
 * nearest known one, if there is a second plane. */
static void test_plane_without_fill(void)
{
    static const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        tp_ends();
        mt_two_pads("D1", "TVS", tp_at(15 * MM, 40800 * UM), 270, "LINE", "GND");
        ground_track(tp_at(15 * MM, 41600 * UM), tp_at(25 * MM, 41600 * UM));
        mt_add("(via blind (at 16.5 41.6) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
               " (net \"GND\") (uuid near))\n");
        mt_via("far", tp_at(25 * MM, 41600 * UM), "GND");
        if (i > 0) {
            mt_plane("GND", "In2.Cu", box, NULL, 0U);
        }
        if (i == 2) {
            tp_ground_plane();
        } else {
            mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid empty) (hatch edge 0.5)\n"
                   "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
                   " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79)"
                   " (xy 1 79))))\n");
        }
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects, -1,
                                 2 * MM);
        }
        if (i < 2) {
            CHECK(mt_judge(item)->measured.incomplete, "the plane is not known");
            CHECK(mt_note_has(item, " fill"), "the reason");
        } else {
            /* 1.5 mm without 0.45 mm and 0.3 mm. */
            mt_expect(item, CP_OBL_PASS, 750 * UM, 5 * UM);
        }
    }
}

/* A blind via reaches the plane on In1.Cu, but not a plane on In2.Cu. The part has two ground
 * pins, and the farther one is the result. */
static void test_blind_via(void)
{
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    static const char *const layers[] = {"In1.Cu", "In2.Cu"};
    uint32_t item = 0U;
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        tp_part("D1", tp_at(15 * MM, 40 * MM));
        tp_pad("D1", 1, 0.0, "LINE");
        tp_pad("D1", 2, 5.0, "GND");
        tp_pad("D1", 3, 10.0, "GND");
        tp_pad("D1", 2, 15.0, "GND");
        mt_add(")\n");
        mt_plane("GND", layers[i], box, NULL, 0U);
        mt_add("(via blind (at 20 45) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
               " (net \"GND\") (uuid blind))\n");
        ground_track(tp_at(15 * MM, 45 * MM), tp_at(20 * MM, 45 * MM));
        ground_track(tp_at(15 * MM, 50 * MM), tp_at(18 * MM, 50 * MM));
        mt_via("G2", tp_at(18 * MM, 50 * MM), "GND");
        CHECK(mt_open(), "open the board");
        if (i == 0U) {
            item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1 R:=GND", -1,
                                 6 * MM);
            /* 5 mm without 0.5 mm and 0.3 mm. The second pad with number 2 has no way, but it
             * is the same pin. */
            mt_expect(item, CP_OBL_PASS, 4200 * UM, 5 * UM);
            CHECK(mt_judge(item)->measured.examined == 2U, "two pins");
        } else {
            mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
        }
    }
}

/* Pad 2 has a trace to a ground plane on its own layer. The nearest via there does not come to the
 * plane on the bottom. Then 81 vias that are nearer have no copper of the pad. */
static void test_wrong_vias(void)
{
    const CpBoardBox top = {{20 * MM, 41 * MM}, {99 * MM, 79 * MM}};
    const CpBoardBox below = {{30 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    d1_board();
    mt_plane("GND", "F.Cu", top, NULL, 0U);
    mt_plane("GND", "B.Cu", below, NULL, 0U);
    ground_track(tp_at(15 * MM, 41600 * UM), tp_at(21 * MM, 41600 * UM));
    mt_add("(via blind (at 22 41.6) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
           " (net \"GND\") (uuid blind))\n");
    mt_via("G2", tp_at(35 * MM, 41600 * UM), "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, ground_objects,
                                        -1, 2 * MM);
    /* 20 mm without 0.45 mm and 0.3 mm. */
    mt_expect(item, CP_OBL_FAIL, 19250 * UM, 5 * UM);
    mt_again();
    d1_board();
    mt_plane("GND", "In1.Cu", (CpBoardBox){{1 * MM, 1 * MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    ground_track(tp_at(15 * MM, 41600 * UM), tp_at(35 * MM, 41600 * UM));
    for (int i = 0; i < 81; ++i) {
        char name[8];
        (void)snprintf(name, sizeof name, "V%d", i);
        mt_via(name, tp_at(15 * MM + i % 9 * MM, 43 * MM + i / 9 * MM), "GND");
    }
    mt_via("G2", tp_at(35 * MM, 41600 * UM), "GND");
    CHECK(mt_open(), "open the board with many vias");
    mt_expect(item, CP_OBL_FAIL, 19250 * UM, 5 * UM);
}

/* ---- The width ----------------------------------------------------------------------- */

static uint32_t width_rule(int64_t min)
{
    return mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1", min, -1);
}

/* D1 at (30, 40.8) with its via, and a line with the given width in the middle. */
static void wide_board(int32_t line, int32_t middle, int32_t ground)
{
    tp_ends();
    tp_ground_plane();
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(18 * MM, 40 * MM), line, "LINE");
    mt_track("F.Cu", tp_at(18 * MM, 40 * MM), tp_at(22 * MM, 40 * MM), middle, "LINE");
    mt_track("F.Cu", tp_at(22 * MM, 40 * MM), tp_at(30 * MM, 40 * MM), line, "LINE");
    /* The line behind D1 does not count. */
    mt_track("F.Cu", tp_at(30 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 100 * UM, "LINE");
    mt_track("F.Cu", tp_at(30 * MM, 41600 * UM), tp_at(30 * MM, 46 * MM), ground, "GND");
    mt_via("G1", tp_at(30 * MM, 46 * MM), "GND");
}

static void test_width(void)
{
    mt_board();
    wide_board(500 * UM, 150 * UM, 500 * UM);
    CHECK(mt_open(), "open the board");
    const uint32_t item = width_rule(500 * UM);
    mt_expect(item, CP_OBL_FAIL, 150 * UM, 0);
    CHECK(mt_place_near(item, tp_at(20 * MM, 40 * MM), 2100 * UM), "the thin part");
    CHECK(mt_note_has(item, "The copper from J1.1 to D1.1 is 0.15 mm wide at its narrowest"),
          "the width in the note");
    mt_again();
    wide_board(500 * UM, 500 * UM, 200 * UM);
    CHECK(mt_open(), "open the board with a thin ground");
    mt_expect(item, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(mt_note_has(item, "The copper from D1.2 to the ground plane is 0.2 mm wide"),
          "the ground in the note");
    mt_again();
    wide_board(500 * UM, 500 * UM, 500 * UM);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 500 * UM, 0);
    /* The hole of the via has a circumference of 0.3 mm * pi. */
    mt_again();
    wide_board(2 * MM, 2 * MM, 2 * MM);
    CHECK(mt_open(), "open the board with wide traces");
    mt_expect(item, CP_OBL_PASS, 942478, 2);
    CHECK(mt_note_has(item, "in the hole of a via"), "the hole in the note");
    /* Without a via, only the width of the line is known. */
    mt_again();
    tp_ends();
    tp_ground_plane();
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(30 * MM, 40 * MM), 500 * UM, "LINE");
    CHECK(mt_open(), "open the board without a ground via");
    mt_expect(item, CP_OBL_NOT_CHECKED, 500 * UM, 0);
    CHECK(mt_note_has(item, "No complete copper connects D1.2 with a ground plane."),
          "the reason");
}

/* The pad is on a small area of GND on a layer with a large area of GND. It is no part of this plane, so the thin track
 * to the via counts. */
static void test_width_from_island(void)
{
    const CpBoardBox island = {{28 * MM, 41100 * UM}, {32 * MM, 43 * MM}};
    const CpBoardBox plane = {{1 * MM, 48 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    wide_board(500 * UM, 500 * UM, 200 * UM);
    mt_plane("GND", "F.Cu", island, NULL, 0U);
    mt_plane("GND", "F.Cu", plane, NULL, 0U);
    CHECK(mt_open(), "open the board with a small area at the pad");
    mt_expect(width_rule(500 * UM), CP_OBL_FAIL, 200 * UM, 0);
}

/* The only plane is on the top. Four spokes of 0.35 mm go from the pad to it. */
static void test_spokes(void)
{
    const CpBoardBox plane = {{1 * MM, 41 * MM}, {99 * MM, 79 * MM}};
    /* The pad is from (14.55, 47.4) to (15.45, 48.2), and the gap has 0.3 mm. */
    const CpBoardBox holes[] = {{{14250 * UM, 47100 * UM}, {14825 * UM, 47400 * UM}},
                                {{15175 * UM, 47100 * UM}, {15750 * UM, 47400 * UM}},
                                {{14250 * UM, 48200 * UM}, {14825 * UM, 48500 * UM}},
                                {{15175 * UM, 48200 * UM}, {15750 * UM, 48500 * UM}},
                                {{14250 * UM, 47400 * UM}, {14550 * UM, 47625 * UM}},
                                {{14250 * UM, 47975 * UM}, {14550 * UM, 48200 * UM}},
                                {{15450 * UM, 47400 * UM}, {15750 * UM, 47625 * UM}},
                                {{15450 * UM, 47975 * UM}, {15750 * UM, 48200 * UM}},
                                /* The other pad and its trace. */
                                {{14250 * UM, 41 * MM}, {15750 * UM, 47100 * UM}}};
    mt_board();
    tp_ends();
    mt_plane("GND", "F.Cu", plane, holes, 9U);
    mt_two_pads("D1", "TVS", tp_at(15 * MM, 47 * MM), 270, "LINE", "GND");
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 600 * UM, "LINE");
    mt_track("F.Cu", tp_at(15 * MM, 40 * MM), tp_at(15 * MM, 46200 * UM), 600 * UM, "LINE");
    CHECK(mt_open(), "open the board");
    const uint32_t item = width_rule(300 * UM);
    mt_expect(item, CP_OBL_PASS, 350 * UM, 200);
    CHECK(mt_place_near(item, tp_at(15 * MM, 47800 * UM), 1 * MM), "beside the pad");
}

/* A zone in place of the line, with a neck of 0.6 mm at x = 20. */
static void test_zone_neck(void)
{
    const CpBoardBox box = {{9 * MM, 36 * MM}, {32 * MM, 40500 * UM}};
    const CpBoardBox holes[] = {{{19 * MM, 36 * MM}, {21 * MM, 38 * MM}},
                                {{19 * MM, 38600 * UM}, {21 * MM, 40500 * UM}}};
    mt_board();
    tp_ends();
    tp_ground_plane();
    mt_plane("LINE", "F.Cu", box, holes, 2U);
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_track("F.Cu", tp_at(30 * MM, 41600 * UM), tp_at(30 * MM, 46 * MM), 800 * UM, "GND");
    mt_via("G1", tp_at(30 * MM, 46 * MM), "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = width_rule(500 * UM);
    mt_expect(item, CP_OBL_PASS, 600 * UM, 200);
    CHECK(mt_judge(item)->measured.error <= 100, "straight edges");
    CHECK(mt_place_near(item, tp_at(20 * MM, 38300 * UM), 1100 * UM), "the neck");
}

void test_measure_protection_ground(void)
{
    test_far_ground_via();
    test_no_ground_via();
    test_ground_via_at_limit();
    test_way_and_not_line();
    test_island();
    test_pad_on_plane();
    test_ground_not_known();
    test_plane_without_fill();
    test_blind_via();
    test_wrong_vias();
    test_width();
    test_width_from_island();
    test_spokes();
    test_zone_neck();
}
