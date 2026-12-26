#include "test_measure_protection.h"

/* The fix that puts D1 on its line. J1 is at (10, 40) and U1 at (50, 40). D1 is first at the end
 * of a trace from the line. */

static void line_track(CpBoardPoint from, CpBoardPoint to, int32_t width)
{
    mt_track("F.Cu", from, to, width, "LINE");
}

/* ---- The value after the fix --------------------------------------------------------- */

/* The line turns at x = 13. Pad 1 of D1 is at (30, 60), and the part has any angle. */
static void turned_board(int angle, int32_t width)
{
    const CpBoardPoint from_pad = cp_board_rotate(tp_at(800 * UM, 0), (double)angle);
    tp_ends();
    tp_ground_plane();
    mt_two_pads("D1", "TVS", tp_at(30 * MM + from_pad.x, 60 * MM + from_pad.y), angle,
                "LINE", "GND");
    line_track(tp_at(10 * MM, 40 * MM), tp_at(13 * MM, 40 * MM), width);
    line_track(tp_at(13 * MM, 40 * MM), tp_at(17 * MM, 44 * MM), width);
    line_track(tp_at(17 * MM, 44 * MM), tp_at(46 * MM, 44 * MM), width);
    line_track(tp_at(46 * MM, 44 * MM), tp_at(50 * MM, 40 * MM), width);
    line_track(tp_at(30 * MM, 44 * MM), tp_at(30 * MM, 60 * MM), width);
}

/* The rule has the value of the fix after its edits, for each angle of the part and each width of
 * the line. */
static void test_turned_part(void)
{
    static const int angles[] = {0, 17, 45, 90, 135, 200, 270, 315};
    static const int32_t widths[] = {200 * UM, 600 * UM, 1200 * UM};
    mt_board();
    uint32_t item = 0U;
    for (size_t i = 0U; i < sizeof angles / sizeof angles[0]; ++i) {
        mt_again();
        turned_board(angles[i], widths[i % 3U]);
        CHECK(mt_open(), "open the board with a turned part");
        if (i == 0U) {
            item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 R:=GND V:J1.1",
                                 -1, 10 * MM);
        }
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "D1 is far from J1");
        CpBoardPoint to = {0, 0};
        CHECK(mt_fix_move(item, "D1", &to), "a new place");
        const int64_t predicted = mt_predicted(item);
        CHECK(mt_open_fixed(item), "open the board with the fix");
        mt_expect(item, CP_OBL_PASS, predicted, 2 * UM);
    }
}

/* J1 is on the bottom, so the new pad of D1 can touch the ring of its pin. */
static void test_pad_on_pin(void)
{
    mt_board();
    mt_add("(footprint \"T:Part\" (layer \"B.Cu\") (uuid J1) (at 10 40)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" thru_hole rect (at 0 0) (size 2 1) (drill 0.5) (layers \"*.Cu\")"
           " (net \"LINE\") (uuid J1_1))\n"
           "(pad \"2\" smd rect (at 0 10) (size 1 1) (layers \"B.Cu\") (net \"GND\")"
           " (uuid J1_2)))\n");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_ground_plane();
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 50800 * UM), 270, "LINE", "GND");
    line_track(tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 200 * UM);
    line_track(tp_at(30 * MM, 40 * MM), tp_at(30 * MM, 50 * MM), 200 * UM);
    CHECK(mt_open(), "open the board with a pin from the bottom");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                                        "S:D1.1 R:=GND V:J1.1", -1, 1 * MM);
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "D1", &to) && to.x < 11450 * UM && to.y == 40800 * UM,
          "D1 goes to the pin");
    CHECK(mt_predicted(item) == 0, "the pads touch");
    CHECK(mt_open_fixed(item), "open the board with the fix");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* ---- The line stays complete --------------------------------------------------------- */

/* Two tracks end at the sides of the pad of D1 at (30, 40). A trace to U2 leaves the line before
 * it. If complete is true, one track goes across the pad. */
static void bridge_board(bool complete)
{
    tp_ends();
    tp_ground_plane();
    tp_two_pins("U2", tp_at(20 * MM, 60 * MM), "LINE");
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 40800 * UM), 270, "LINE", "GND");
    line_track(tp_at(10 * MM, 40 * MM), tp_at(29700 * UM, 40 * MM), 200 * UM);
    line_track(tp_at(complete ? 29700 * UM : 30300 * UM, 40 * MM), tp_at(50 * MM, 40 * MM),
               200 * UM);
    line_track(tp_at(20 * MM, 40 * MM), tp_at(20 * MM, 60 * MM), 200 * UM);
}

/* A move of the part would cut the line to U1. */
static void test_bridge(void)
{
    static const CpOblRuleId rules[] = {CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                                        CP_OBL_PROTECTION_SIDE_BRANCH};
    static const int64_t limits[] = {5 * MM, 1 * MM};
    uint32_t items[2] = {0U, 0U};
    mt_board();
    for (int round = 0; round < 2; ++round) {
        const bool complete = (bool)(round == 1);
        mt_again();
        bridge_board(complete);
        CHECK(mt_open(), "open the board with two tracks at the pad");
        for (size_t i = 0U; i < 2U; ++i) {
            if (round == 0) {
                items[i] = mt_obligation(rules[i], "S:D1.1 R:=GND V:J1.1", -1, limits[i]);
            }
            CpBoardPoint to = {0, 0};
            CHECK(mt_judge(items[i])->state == CP_OBL_FAIL, "D1 is behind the branch");
            CHECK(mt_fix_move(items[i], "D1", &to) == complete, "a fix only for a complete line");
        }
    }
    CHECK(mt_open_fixed(items[1]), "open the board with the fix");
    mt_expect(items[1], CP_OBL_PASS, 0, 0);
}

/* ---- The new ground via -------------------------------------------------------------- */

/* D1 is on a branch of 10 mm, and the ground plane is a part of the board. */
static void via_board(CpBoardBox box, const CpBoardBox *hole)
{
    tp_ends();
    mt_plane("GND", "In1.Cu", box, hole, hole == NULL ? 0U : 1U);
    mt_two_pads("D1", "TVS", tp_at(30 * MM, 50800 * UM), 270, "LINE", "GND");
    line_track(tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 200 * UM);
    line_track(tp_at(30 * MM, 40 * MM), tp_at(30 * MM, 50 * MM), 200 * UM);
}

/* The new via is on the plane, also if the first place beside the pad has an opening there. */
static void test_via_on_plane(void)
{
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    const CpBoardBox hole = {{5 * MM, 42200 * UM}, {28 * MM, 45 * MM}};
    mt_board();
    via_board(box, &hole);
    CHECK(mt_open(), "open the board with an opening in the plane");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1,
                                        1 * MM);
    const uint32_t via = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND",
                                       -1, 2 * MM);
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "D1", &to) && to.x < 28 * MM && to.y == 40800 * UM,
          "D1 goes to the line above the opening");
    CHECK(mt_open_fixed(item), "open the board with the fix");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_expect(via, CP_OBL_PASS, 250 * UM, 5 * UM);
}

/* The plane ends above the ground pad at the new place of D1. The only place on it is between the
 * two pads, and a via there touches the pad of the line. */
static void test_via_beside_own_pad(void)
{
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 41 * MM}};
    mt_board();
    via_board(box, NULL);
    CHECK(mt_open(), "open the board with a small plane");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1,
                                        1 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "D1 is on a long branch");
    CHECK(mt_fix(item)[0] == '\0', "no fix without a place for the via");
}

void test_measure_protection_fix(void)
{
    test_turned_part();
    test_pad_on_pin();
    test_bridge();
    test_via_on_plane();
    test_via_beside_own_pad();
}
