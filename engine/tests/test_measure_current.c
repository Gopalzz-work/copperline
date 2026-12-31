#include "test_measure_current.h"
#include <math.h>
#include <stdio.h>
#include "../src/measure_work.h"

/* Traces and vias with a large current. The rules for the width and for the vias. */

/* ---- The narrowest copper ---------------------------------------------------------------- */

/* O4: a pour of 20 mm x 40 mm with a neck at x = 30 to 32 mm. The slits come from the top and
 * the bottom, so the neck is in the middle at y = 20 mm. */
static void pour(double neck)
{
    const CpBoardBox slits[2] = {ct_box(30.0, 10.0, 32.0, 20.0 - 0.5 * neck),
                                 ct_box(30.0, 20.0 + 0.5 * neck, 32.0, 30.0)};
    mt_plane("VIN", "F.Cu", ct_box(10.0, 10.0, 50.0, 30.0), slits, 2U);
    ct_part("J1", ct_at(14.0, 20.0), ct_at(3.0, 12.0), "VIN");
    ct_part("U1", ct_at(46.0, 20.0), ct_at(3.0, 12.0), "VIN");
}

static void test_narrow_pour(void)
{
    mt_board();
    pour(1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN V:J1.1 V:U1.1",
                                        5 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(item)->measured.error == 100, "the error of two corners");
    CHECK(mt_judge(item)->measured.examined == 1U, "one path");
    CHECK(mt_place_near(item, ct_at(31.0, 20.0), 1 * MM + 1), "the place is the neck");
    mt_again();
    pour(6.0);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 6 * MM, 0);
}

/* Three tracks in a row. The width of a track has no error, also at 45 degrees. */
static void row(double middle, double slope)
{
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
    ct_part("U1", ct_at(40.0, 10.0 + 30.0 * slope), ct_at(2.0, 2.0), "VIN");
    const double widths[3] = {1.0, middle, 1.0};
    for (int i = 0; i < 3; ++i) {
        const double x = 10.0 + 10.0 * (double)i;
        mt_track("F.Cu", ct_at(x, 10.0 + 10.0 * slope * (double)i),
                 ct_at(x + 10.0, 10.0 + 10.0 * slope * (double)(i + 1)),
                 (int32_t)lround(widths[i] * 1e6), "VIN");
    }
}

static void test_tracks(void)
{
    static const double slopes[3] = {0.0, 1.0, 0.37};
    for (int i = 0; i < 3; ++i) {
        mt_board();
        row(0.5, slopes[i]);
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 500 * UM, -1);
        mt_expect(item, CP_OBL_PASS, 500 * UM, 0);
        mt_again();
        row(0.49, slopes[i]);
        CHECK(mt_open(), "open the board");
        mt_expect(item, CP_OBL_FAIL, 490 * UM, 0);
        CHECK(mt_judge(item)->measured.error == 0, "a track has no error");
        mt_again();
        row(2.0, slopes[i]);
        CHECK(mt_open(), "open the board");
        mt_expect(item, CP_OBL_PASS, 1000 * UM, 0);
        CHECK(mt_judge(item)->measured.error == 0, "a track has no error");
    }
}

/* ---- L4: the remaining copper ------------------------------------------------------------- */

/* A ground pour from (10, 10) to (50, 40) with a pad of 3 mm x 3 mm in two corners. The first
 * slit comes from the top and leaves the last 6 mm. The second one comes from the bottom and
 * leaves only gap at the top. So the way goes down and up again. */
static void cut_pour(double gap)
{
    const CpBoardBox slits[2] = {ct_box(29.0, 10.0, 31.0, 34.0),
                                 ct_box(38.0, 10.0 + gap, 40.0, 40.0)};
    mt_plane("GND", "F.Cu", ct_box(10.0, 10.0, 50.0, 40.0), slits, 2U);
    ct_part("J1", ct_at(14.0, 14.0), (CpBoardPoint){3 * MM, 3 * MM}, "GND");
    ct_part("U1", ct_at(46.0, 14.0), (CpBoardPoint){3 * MM, 3 * MM}, "GND");
}

/* The shortest way in the copper, between the edges of the two pads. */
static CpMeasureWay way_of(uint32_t item)
{
    CpMeasure *m = mt_work(item);
    CpMeasureWay way = {.found = false};
    const CpBoardNet *net = &m->index->nets[mt_net("GND")];
    const CpBoardRef *pads = &m->index->net_items[net->first_item];
    CHECK(net->pad_count == 2U && cp_measure_way(m, pads[0], pads[1], &way) && way.found,
          "there is a way");
    return way;
}

static double line(double x, double y)
{
    return sqrt(x * x + y * y);
}

static void test_cut_pour(void)
{
    mt_board();
    cut_pour(2.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=GND", 5 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_place_near(item, ct_at(39.0, 11.0), 1 * MM + 1), "the place is the second slit");
    /* From the pad corner (15.5, 15.5) to the slit corners (29, 34), (31, 34), (38, 12) and
     * (40, 12), and to the pad corner (44.5, 12.5). */
    const double length = line(13.5, 18.5) + 2.0 + line(7.0, 22.0) + 2.0 + line(4.5, 0.5);
    const CpMeasureWay way = way_of(item);
    const double more = (double)way.length - length * 1e6;
    CHECK(more > -1000.0 && more < (double)way.error && way.error < 100 * UM,
          "the length goes around both slits");
    mt_again();
    cut_pour(8.0);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 6 * MM, 0);
    CHECK(mt_place_near(item, ct_at(30.0, 37.0), 3 * MM + 1), "now the first slit is narrower");
}

/* ---- Where a pad meets the copper ---------------------------------------------------------- */

/* The track is 1 mm wide, but it touches only the corner of the pad. The pad ends at x = 11
 * and y = 11. The end of the track is a half circle around (10.9, 10.9). It goes into the pad
 * at (11, 10.4) and at (10.9 - sqrt(0.5^2 - 0.1^2), 11). */
static void test_small_contact(void)
{
    const double wide = line(0.6, 0.1 + sqrt(0.25 - 0.01));
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 10.9), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.9, 10.9), ct_at(40.0, 10.9), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 950 * UM, -1);
    const int64_t error = mt_judge(item)->measured.error;
    mt_expect(item, CP_OBL_FAIL, (int64_t)llround(wide * 1e6), error);
    CHECK(error > 0 && error < 40 * UM, "a small contact has an error");
    CHECK(mt_place_near(item, ct_at(10.8, 10.8), 300 * UM), "the place is the corner");
    CHECK(mt_note_has(item, "at the edge of a pad"), "the note says where");
}

/* An arc of a quarter circle is the narrowest track. */
static void test_arc(void)
{
    const double middle = 10.0 * sqrt(0.5);
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 40.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(30.0, 10.0), 1.0);
    ct_track("T2", "F.Cu", ct_at(40.0, 20.0), ct_at(40.0, 40.0), 1.0);
    ct_write();
    mt_add("(arc (start 30 10) (mid %.6f %.6f) (end 40 20) (width 0.7) (layer \"F.Cu\")"
           " (net \"VIN\") (uuid ARC))\n", 30.0 + middle, 20.0 - middle);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 700 * UM, -1);
    mt_expect(item, CP_OBL_PASS, 700 * UM, 0);
    CHECK(mt_judge(item)->measured.error == 0, "the width of an arc has no error");
}

/* A pour touches the top of a small arc. The two lines cross at a small angle, so a small error
 * of the drawn arc moves the ends of the neck far. The outer edge of the arc has the radius
 * r = 6.5 mm, and the pour goes h = 0.05 mm into it. So the exact contact is a chord of
 * 2 x sqrt(2 x r x h - h x h). */
static void test_arc_contact(void)
{
    const double chord = 2.0 * sqrt(2.0 * 6.5 * 0.05 - 0.05 * 0.05);
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(15.0, 27.0), (CpBoardPoint){4 * MM, 4 * MM}, "VIN");
    ct_part("U1", ct_at(20.0, 15.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    mt_add("(arc (start 15 25) (mid 20 20) (end 25 25) (width 3) (layer \"F.Cu\")"
           " (net \"VIN\") (uuid ARC))\n");
    mt_plane("VIN", "F.Cu", ct_box(10.0, 10.0, 30.0, 18.55), NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 100 * UM, -1);
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    mt_expect(item, CP_OBL_PASS, (int64_t)(chord * 1e6), found->error);
    /* Each crossing can move by 50 nm + 2 x sqrt(1000 nm x r): see geom.h. */
    CHECK(fabs((double)found->error - 100.0 - 4.0 * sqrt(1000.0 * 6.5e6)) < 100.0,
          "the error of the two crossings");
    CHECK(mt_place_near(item, ct_at(20.0, 18.55), 100 * UM), "the place is the contact");
}

/* ---- The ends of the path ------------------------------------------------------------------ */

/* J1 and U1 have a track of 2 mm. R1 uses little current through 0.2 mm. */
static void small_load(void)
{
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){3 * MM, 3 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 10.0), (CpBoardPoint){3 * MM, 3 * MM}, "VIN");
    ct_part("R1", ct_at(25.0, 20.0), (CpBoardPoint){1 * MM, 1 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_track("T2", "F.Cu", ct_at(25.0, 10.0), ct_at(25.0, 20.0), 0.2);
    ct_write();
}

static void test_named_pins(void)
{
    mt_board();
    small_load();
    CHECK(mt_open(), "open the board");
    const uint32_t net = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    const uint32_t pins = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN V:J1.1 V:U1.1",
                                        1 * MM, -1);
    const uint32_t parts = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:J1 V:U1", 1 * MM, -1);
    const uint32_t one = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN V:U1.1", 1 * MM, -1);
    const uint32_t alone = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:U1.1", 1 * MM, -1);
    mt_expect(net, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(mt_note_has(net, "R1.1"), "the note names the small load");
    CHECK(mt_judge(net)->measured.examined == 2U, "three pads need two ways");
    mt_expect(pins, CP_OBL_PASS, 2 * MM, 0);
    mt_expect(parts, CP_OBL_PASS, 2 * MM, 0);
    mt_expect(one, CP_OBL_FAIL, 200 * UM, 0);
    mt_expect_reason(alone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(alone, "U1.1 is the only pin on VIN"), "one pin gives no path");
}

/* A net that is not completely routed. The wide part cannot pass, and a narrow part fails. */
static void open_net(double width)
{
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){3 * MM, 3 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 10.0), (CpBoardPoint){3 * MM, 3 * MM}, "VIN");
    ct_part("U2", ct_at(40.0, 30.0), (CpBoardPoint){3 * MM, 3 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), width);
    ct_write();
}

static void test_open_net(void)
{
    mt_board();
    open_net(2.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_judge(item)->measured.skipped == 1U, "one pad has no way");
    CHECK(mt_note_has(item, "VIN is not completely routed: U2.1 has no copper to the other"
                            " pads."), "the note names the pad");
    mt_again();
    open_net(0.5);
    CHECK(mt_open(), "open the board");
    mt_expect(item, CP_OBL_FAIL, 500 * UM, 0);
}

/* Nobody filled the zone, or KiCad found no space for its copper. */
static void test_no_fill(bool empty)
{
    mt_board();
    mt_filled(empty ? MT_FILLED_EMPTY : MT_FILLED_ALL);
    open_net(2.0);
    mt_add("(zone (net \"VIN\") (layer \"F.Cu\") (uuid Z1) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 5 5) (xy 50 5) (xy 50 40) (xy 5 40))))\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 3 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN", 1 * MM, -1);
    CHECK(mt_judge(item)->measured.has_value == empty && (empty || mt_judge(item)->state == CP_OBL_NOT_CHECKED), "the width");
    mt_expect_reason(vias, CP_OBL_NOT_CHECKED, empty ? CP_OBL_REASON_NO_VALUE : CP_OBL_REASON_OLD_FILLS);
    CHECK(mt_note_has(item, "Fill all zones in KiCad") == !empty, "the note says why");
}

/* Nets without a path, and an object that is not there. */
static void test_no_path(void)
{
    mt_board();
    small_load();
    ct_part("TP1", ct_at(60.0, 10.0), (CpBoardPoint){1 * MM, 1 * MM}, "ONE");
    ct_part("H1", ct_at(70.0, 10.0), (CpBoardPoint){1 * MM, 1 * MM}, "");
    CHECK(mt_open(), "open the board");
    const uint32_t one = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=ONE", 1 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=ONE", 1 * MM, -1);
    const uint32_t gone = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=NO V:U1.1", 1 * MM, -1);
    const uint32_t both = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN S:=ONE", 1 * MM, -1);
    const uint32_t track = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:-T1", 1 * MM, -1);
    mt_expect_reason(one, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_expect_reason(vias, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(one, "ONE has fewer than two pads"), "the note says why");
    mt_expect_reason(gone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    mt_expect(both, CP_OBL_FAIL, 200 * UM, 0);
    mt_expect_reason(track, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

/* A new object that the obligation does not name changes the result. */
static void test_other_edit(void)
{
    mt_board();
    small_load();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN V:J1.1 V:U1.1",
                                        1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 2 * MM, 0);
    mt_again();
    small_load();
    mt_plane("VIN", "F.Cu", ct_box(5.0, 5.0, 45.0, 30.0), NULL, 0U);
    CHECK(mt_open(), "add a pour");
    CHECK(mt_judge(item)->measured.low > 3 * MM, "the pour is wider");
    mt_filled(MT_FILLED_NOT);
    mt_again();
    small_load();
    mt_plane("VIN", "F.Cu", ct_box(5.0, 5.0, 45.0, 30.0), NULL, 0U);
    CHECK(mt_open(), "an edit after the fill");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    mt_filled(MT_FILLED_ALL);
}

/* ---- Branches ------------------------------------------------------------------------------ */

static void test_branches(void)
{
    mt_board();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 6.0), "VIN");
    ct_part("U1", ct_at(40.0, 10.0), ct_at(2.0, 6.0), "VIN");
    mt_track("F.Cu", ct_at(10.0, 8.0), ct_at(40.0, 8.0), 1 * MM, "VIN");
    mt_track("F.Cu", ct_at(10.0, 12.0), ct_at(40.0, 12.0), 300 * UM, "VIN");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 1 * MM, 0);
    CHECK(mt_note_has(item, "A branch beside this path has only 0.3 mm of copper on F.Cu."),
          "branch");
}

/* A track to a third pad is no way between the other two. */
static void test_third_pad(void)
{
    mt_board();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("U1", ct_at(40.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("R1", ct_at(40.0, 30.0), ct_at(1.0, 1.0), "VIN");
    mt_track("F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 1 * MM, "VIN");
    mt_track("F.Cu", ct_at(40.0, 10.0), ct_at(40.0, 30.0), 200 * UM, "VIN");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:J1.1 V:U1.1", 1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 1 * MM, 0);
    CHECK(!mt_note_has(item, "branch") && mt_judge(item)->measured.place_count == 1U,
          "the track to R1 is not beside the path");
    mt_expect(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1), CP_OBL_FAIL,
              200 * UM, 0);
}

/* ---- The number of vias ------------------------------------------------------------------ */

/* The tracks are 2 mm wide. The current goes down through three vias and up through two. */
static void two_changes(void)
{
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), 2.0);
    ct_track("T2", "B.Cu", ct_at(18.0, 10.0), ct_at(32.0, 10.0), 2.0);
    ct_track("T3", "F.Cu", ct_at(30.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_via("V1", ct_at(18.0, 10.0));
    ct_via("V2", ct_at(19.0, 10.0));
    ct_via("V3", ct_at(20.0, 10.0));
    ct_via("V4", ct_at(30.0, 10.0));
    ct_via("V5", ct_at(31.0, 10.0));
}

static uint32_t count_vias(int64_t least)
{
    ct_write();
    CHECK(mt_open(), "open the board");
    return mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN", least * MM, -1);
}

static void test_changes(void)
{
    mt_board();
    two_changes();
    const uint32_t item = count_vias(3);
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_place_near(item, ct_at(30.0, 10.0), 0), "the place is the first of the two vias");
    CHECK(mt_judge(item)->measured.place_count == 2U, "both vias are places");
    CHECK(mt_note_has(item, "The current of VIN between J1.1 and U1.1 goes from B.Cu to F.Cu"
                            " through 2 vias."), "the note names the layers");
    const uint32_t width = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    mt_expect(width, CP_OBL_PASS, 2 * MM, 0);
    CHECK(mt_note_has(width, "This width does not include their plating."), "the note says so");
    /* A third via makes it correct. */
    mt_again();
    two_changes();
    ct_via("V6", ct_at(32.0, 10.0));
    ct_write();
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 3 * MM, 0);
}

/* Ten vias at each change are more than a result has places. */
static void test_many_vias(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_part("U1", ct_at(60.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(30.0, 10.0), 2.0);
    ct_track("T2", "B.Cu", ct_at(20.0, 10.0), ct_at(50.0, 10.0), 2.0);
    ct_track("T3", "F.Cu", ct_at(40.0, 10.0), ct_at(60.0, 10.0), 2.0);
    for (int i = 0; i < 20; ++i) {
        char name[8];
        (void)snprintf(name, sizeof name, "V%d", i + 1);
        ct_via(name, ct_at((i < 10 ? 20.5 : 30.5) + (double)i, 10.0));
    }
    const uint32_t item = count_vias(11);
    mt_expect(item, CP_OBL_FAIL, 10 * MM, 0);
    const CpOblMeasurement *value = &mt_judge(item)->measured;
    CHECK(value->place_count == (size_t)CP_MEASURE_PLACES && value->places_cut,
          "the result says that it has not all places");
}

/* A thin track on the top goes past the vias. The widest way still needs them, so the thin
 * track is not a way without a layer change. It also joins no two areas. */
static void test_thin_bypass(void)
{
    mt_board();
    two_changes();
    ct_track("T4", "F.Cu", ct_at(10.0, 10.0), ct_at(10.0, 20.0), 0.2);
    ct_track("T5", "F.Cu", ct_at(10.0, 20.0), ct_at(40.0, 20.0), 0.2);
    ct_track("T6", "F.Cu", ct_at(40.0, 20.0), ct_at(40.0, 10.0), 0.2);
    const uint32_t item = count_vias(3);
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    const uint32_t width = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", 1 * MM, -1);
    mt_expect(width, CP_OBL_PASS, 2 * MM, 0);
    CHECK(mt_note_has(width, "A branch beside this path has only 0.2 mm of copper on F.Cu."),
          "the note has the thin track");
}

/* A third via with a narrow track of 0.4 mm on both layers is still in parallel. */
static void test_narrow_via(void)
{
    mt_board();
    two_changes();
    ct_via("V6", ct_at(31.0, 13.0));
    ct_track("T4", "F.Cu", ct_at(31.0, 13.0), ct_at(31.0, 10.0), 0.4);
    ct_track("T5", "B.Cu", ct_at(31.0, 13.0), ct_at(31.0, 10.0), 0.4);
    const uint32_t item = count_vias(3);
    mt_expect(item, CP_OBL_PASS, 3 * MM, 0);
}

/* The way stays on the top. The vias go to an area on the bottom that has no other end, and
 * to one that is in parallel. */
static void test_no_change(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_track("T2", "B.Cu", ct_at(15.0, 10.0), ct_at(20.0, 10.0), 2.0);
    ct_track("T3", "B.Cu", ct_at(25.0, 10.0), ct_at(25.0, 30.0), 2.0);
    ct_via("V1", ct_at(15.0, 10.0));
    ct_via("V2", ct_at(20.0, 10.0));
    ct_via("V3", ct_at(25.0, 10.0));
    const uint32_t item = count_vias(2);
    const CpOblResult *result = mt_judge(item);
    CHECK(result->state == CP_OBL_PASS && result->measured.none_found
          && !result->measured.has_value, "nothing to count");
    CHECK(mt_note_has(item, "The path of the current has no layer change."), "the note");
}

/* The plated pad of J2 is the only connection of the two tracks, so it counts as a via. With
 * J2 as one end of the path, there is no layer change. */
static void test_plated_pad(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_plated("J2", ct_at(25.0, 10.0), 2.0, "VIN");
    ct_plated("J3", ct_at(40.0, 10.0), 2.0, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(25.0, 10.0), 1.5);
    ct_track("T2", "B.Cu", ct_at(25.0, 10.0), ct_at(40.0, 10.0), 1.5);
    const uint32_t item = count_vias(2);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_place_near(item, ct_at(25.0, 10.0), 0), "the place is the plated pad");
    CHECK(mt_fix(item)[0] == '\0', "no via gives the size of a new one");
    const uint32_t pins = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:=VIN V:J1.1 V:J2.1",
                                        2 * MM, -1);
    CHECK(mt_judge(pins)->state == CP_OBL_PASS && mt_judge(pins)->measured.none_found,
          "no layer change before J2");
}

/* A blind via does not reach the bottom. */
static void test_blind_vias(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_part("U1", ct_at(40.0, 10.0), (CpBoardPoint){2 * MM, 2 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), 2.0);
    ct_track("T2", "In1.Cu", ct_at(18.0, 10.0), ct_at(32.0, 10.0), 2.0);
    ct_track("T3", "F.Cu", ct_at(30.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_track("T4", "B.Cu", ct_at(18.0, 10.0), ct_at(32.0, 10.0), 2.0);
    ct_via("V1", ct_at(18.0, 10.0));
    for (int i = 0; i < 2; ++i) {
        mt_add("(via blind (at %d 10) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
               " (net \"VIN\") (uuid B%d))\n", 30 + i, i);
    }
    const uint32_t item = count_vias(3);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_place_near(item, ct_at(18.0, 10.0), 0), "the place is the through via");
}

void test_measure_current(void)
{
    test_narrow_pour();
    test_tracks();
    test_cut_pour();
    test_small_contact();
    test_arc();
    test_arc_contact();
    test_named_pins();
    test_open_net();
    test_no_fill(false);
    test_no_fill(true);
    test_no_path();
    test_other_edit();
    test_branches();
    test_third_pad();
    test_changes();
    test_many_vias();
    test_thin_bypass();
    test_narrow_via();
    test_no_change();
    test_plated_pad();
    test_blind_vias();
    test_layer_changes();
    test_current_fix();
    test_current_density();
}
