#include "test_measure_current.h"

/* The fixes for the rules of the current. Each test makes the edits of a fix and compares the
 * new value with the predicted one. */

static const CpBoardPoint pad_size = {4 * MM, 4 * MM};

/* The parts of a test, and then the tracks and vias. */
static bool open_board(bool blocked)
{
    ct_part("J1", ct_at(10.0, 20.0), pad_size, "VIN");
    ct_part("U1", ct_at(50.0, 20.0), pad_size, "VIN");
    if (blocked) {
        ct_part("R1", ct_at(30.0, 21.5), (CpBoardPoint){1 * MM, 1 * MM}, "OUT");
    }
    ct_write();
    return mt_open();
}

/* Two of four tracks are too narrow. One of them is at 45 degrees. */
static void three_tracks(void)
{
    ct_clear();
    ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(20.0, 20.0), 3.0);
    ct_track("T2", "F.Cu", ct_at(20.0, 20.0), ct_at(35.0, 20.0), 0.8);
    ct_track("T3", "F.Cu", ct_at(35.0, 20.0), ct_at(40.0, 25.0), 0.5);
    ct_track("T4", "F.Cu", ct_at(40.0, 25.0), ct_at(50.0, 20.0), 2.5);
}

static void test_wider_tracks(void)
{
    mt_board();
    three_tracks();
    CHECK(open_board(false), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 2 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 500 * UM, 0);
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted == 2 * MM, "the fix gives the limit");
    CHECK(ct_fix(item) == 2U, "the fix changes two tracks");
    mt_again();
    CHECK(open_board(false), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
}

/* R1 is 1 mm below the track: its edge is at y = 21 mm. A width of 2 mm would leave 0 mm. */
static void test_no_space(void)
{
    mt_board();
    three_tracks();
    CHECK(open_board(true), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 2 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 500 * UM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix without space");
    /* With 1.6 mm, the space to R1 is exactly 0.2 mm. */
    const uint32_t other = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1600 * UM, -1);
    CHECK(ct_fix(other) == 2U, "there is space for 1.6 mm");
}

/* The pad is narrower than the limit, so no width of the track helps. */
static void test_no_help(void)
{
    mt_board();
    ct_clear();
    ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(50.0, 20.0), 0.5);
    ct_part("J1", ct_at(10.0, 20.0), pad_size, "VIN");
    ct_part("U1", ct_at(50.0, 20.0), (CpBoardPoint){1 * MM, 1 * MM}, "VIN");
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 500 * UM, 0);
    CHECK(mt_predicted(item) == 1 * MM, "a track as wide as the pad");
}

/* A person locked the track, so a fix does not change it. */
static void test_locked_track(void)
{
    mt_board();
    ct_clear();
    CHECK(open_board(false), "open the board without a track");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    for (int i = 0; i < 2; ++i) {
        mt_again();
        mt_add("(segment (start 10 20) (end 50 20) (width 0.5) (layer \"F.Cu\") (locked %s)"
               " (net \"VIN\") (uuid T1))\n", i == 0 ? "yes" : "no");
        CHECK(open_board(false), "open the board");
        mt_expect(item, CP_OBL_FAIL, 500 * UM, 0);
        CHECK((mt_fix(item)[0] == '\0') == (i == 0), "only the other track has a fix");
    }
}

/* 10 A with a limit of 100 A/mm2 need 10 / (100 x 0.035) = 2.857 mm. With the error of the
 * width, the next two decimals are 2.86 mm. */
static void test_density(void)
{
    mt_board();
    three_tracks();
    CHECK(open_board(false), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_DENSITY, "S:=VIN", -1, 100 * MM);
    mt_input(item, CP_OBL_INPUT_CURRENT, 10 * MM);
    mt_expect(item, CP_OBL_FAIL, 571428571, 1);
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted == 99900100, "the density in 2.86 mm x 0.035 mm");
    CHECK(ct_fix(item) == 3U, "the fix changes three tracks");
    mt_again();
    CHECK(open_board(false), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
    /* R1 is too near for this width. */
    mt_again();
    three_tracks();
    CHECK(open_board(true), "open the board with R1");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_fix(item)[0] == '\0', "no space, no fix");
    /* A second way takes a part of the current. */
    mt_again();
    three_tracks();
    ct_track("T5", "F.Cu", ct_at(10.0, 18.5), ct_at(50.0, 18.5), 0.4);
    CHECK(open_board(false), "open the board with a second way");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_fix(item)[0] == '\0', "no fix for two ways");
}

/* ---- Vias -------------------------------------------------------------------------------- */

/* The current goes down and up again. The tracks are 3 mm wide. */
static void two_changes(bool narrow)
{
    const double width = narrow ? 0.6 : 3.0;
    ct_clear();
    ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(20.0, 20.0), width);
    ct_track("T2", "B.Cu", ct_at(18.0, 20.0), ct_at(42.0, 20.0), width);
    ct_track("T3", "F.Cu", ct_at(40.0, 20.0), ct_at(50.0, 20.0), width);
    ct_via("V1", ct_at(19.0, 20.0));
    ct_via("V2", ct_at(19.0, 21.0));
    ct_via("V3", ct_at(41.0, 20.0));
}

static void test_more_vias(void)
{
    mt_board();
    two_changes(false);
    CHECK(open_board(false), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN", 4 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_place_near(item, ct_at(41.0, 20.0), 0), "the place is the only via");
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted == 4 * MM, "the fix gives four vias");
    CHECK(ct_fix(item) == 5U, "three vias on one side and two on the other");
    mt_again();
    CHECK(open_board(false), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
}

/* The overlap of the two tracks is 2 mm x 0.6 mm: there is place for only one more via. */
static void test_no_place(void)
{
    mt_board();
    two_changes(true);
    CHECK(open_board(false), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN", 4 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix without a place");
}

/* The new via must be 0.8 mm from V1. In the first case, its hole of 0.3 mm would go over the
 * end of the top track, which is at x = 19.9 mm. In the second case, only the place at the pad
 * J1 is free, and the solder of the pad would flow into the hole. */
static void test_edge_of_track(void)
{
    static const double via[2] = {19.0, 13.0};
    static const double end[2] = {19.65, 13.2};
    for (int i = 0; i < 4; ++i) {
        const int k = i / 2;
        const bool longer = (bool)((i & 1) != 0);
        mt_board();
        ct_clear();
        ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(end[k] + (longer ? 1.0 : 0.0), 20.0), 0.5);
        ct_track("T2", "B.Cu", ct_at(k == 0 ? 18.8 : 11.0, 20.0), ct_at(42.0, 20.0), 0.5);
        ct_track("T3", "F.Cu", ct_at(40.0, 20.0), ct_at(50.0, 20.0), 0.5);
        ct_via("V1", ct_at(via[k], 20.0));
        ct_via("V2", ct_at(41.0, 20.0));
        ct_via("V3", ct_at(42.0, 20.0));
        CHECK(open_board(false), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN", 2 * MM, -1);
        mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
        CHECK((mt_fix(item)[0] != '\0') == longer, "only a longer track has a place");
    }
}

/* The space of 2 mm between two pours becomes the narrowest place after the fix. Its width has
 * an error, so it is not sure that it meets a limit of 2 mm. */
static void test_not_sure(void)
{
    const CpBoardBox slots[2] = {ct_box(29.0, 10.0, 31.0, 19.0), ct_box(29.0, 21.0, 31.0, 30.0)};
    mt_board();
    ct_clear();
    ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(25.0, 20.0), 0.5);
    mt_plane("VIN", "F.Cu", ct_box(20.0, 10.0, 60.0, 30.0), slots, 2U);
    CHECK(open_board(false), "open the board");
    const uint32_t sure = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1990 * UM, -1);
    mt_expect(sure, CP_OBL_FAIL, 500 * UM, 0);
    CHECK(mt_predicted(sure) == 1990 * UM, "a wider track is enough");
    const uint32_t equal = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 2 * MM, -1);
    mt_expect(equal, CP_OBL_FAIL, 500 * UM, 0);
    CHECK(mt_fix(equal)[0] == '\0', "no fix for a result that is not sure");
}

void test_current_fix(void)
{
    test_edge_of_track();
    test_not_sure();
    test_wider_tracks();
    test_no_space();
    test_no_help();
    test_locked_track();
    test_density();
    test_more_vias();
    test_no_place();
}
