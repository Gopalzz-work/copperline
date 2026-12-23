#include "test_measure_current.h"

/* More layouts for the number of vias at a layer change: CP_OBL_CURRENT_VIA_COUNT. */

static void start(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
}

static uint32_t count_item(const char *objects)
{
    ct_write();
    CHECK(mt_open(), "open the board");
    return mt_obligation(CP_OBL_CURRENT_VIA_COUNT, objects, 3 * MM, -1);
}

/* The current goes down through two vias, up through three and down through three. A narrow
 * track connects the first and the third part. It is no way for this current, so the first
 * change still has two vias. */
static void test_three_changes(void)
{
    start();
    ct_plated("U1", ct_at(50.0, 10.0), 2.0, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(19.0, 10.0), 2.0);
    ct_track("T2", "B.Cu", ct_at(18.0, 10.0), ct_at(30.0, 10.0), 2.0);
    ct_track("T3", "F.Cu", ct_at(28.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_track("T4", "B.Cu", ct_at(38.0, 10.0), ct_at(50.0, 10.0), 2.0);
    ct_via("V1", ct_at(18.0, 10.0));
    ct_via("V2", ct_at(19.0, 10.0));
    for (int i = 0; i < 3; ++i) {
        static const char *const up[3] = {"V3", "V4", "V5"};
        static const char *const down[3] = {"V6", "V7", "V8"};
        ct_via(up[i], ct_at(28.0 + i, 10.0));
        ct_via(down[i], ct_at(38.0 + i, 10.0));
    }
    ct_track("N1", "F.Cu", ct_at(14.0, 10.0), ct_at(14.0, 20.0), 0.2);
    ct_track("N2", "F.Cu", ct_at(14.0, 20.0), ct_at(34.0, 20.0), 0.2);
    ct_track("N3", "F.Cu", ct_at(34.0, 20.0), ct_at(34.0, 10.0), 0.2);
    const uint32_t item = count_item("S:=VIN");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_place_near(item, ct_at(18.0, 10.0), 0), "the place is the first change");
}

static void short_via(const char *name, CpBoardPoint at, const char *layers)
{
    mt_add("(via blind (at %.6f %.6f) (size 0.6) (drill 0.3) (layers %s) (net \"VIN\")"
           " (uuid %s))\n", (double)at.x / 1e6, (double)at.y / 1e6, layers, name);
}

/* The current goes from the top to In1.Cu through V1 and to In2.Cu through V2. V3 connects both
 * to the bottom, and V4 connects only In1.Cu to it. So two ways without a common via are V1 to
 * V4 and V2 to V3. A search that takes V1 to V3 first must take it back. */
static void test_other_order(void)
{
    start();
    ct_plated("U1", ct_at(45.0, 30.0), 2.0, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(30.0, 10.0), 2.0);
    ct_track("T2", "In1.Cu", ct_at(20.0, 10.0), ct_at(20.0, 30.0), 2.0);
    ct_track("T3", "In1.Cu", ct_at(20.0, 30.0), ct_at(30.0, 30.0), 2.0);
    ct_track("T4", "In2.Cu", ct_at(30.0, 10.0), ct_at(30.0, 30.0), 2.0);
    ct_track("T5", "B.Cu", ct_at(20.0, 30.0), ct_at(45.0, 30.0), 2.0);
    for (int i = 0; i < 2; ++i) {
        const CpBoardPoint both = ct_at(30.0, 30.0);
        const CpBoardPoint one = ct_at(22.0, 30.0);
        if (i == 1) {
            mt_again();
            ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
            ct_plated("U1", ct_at(45.0, 30.0), 2.0, "VIN");
        }
        short_via("V1", ct_at(20.0, 10.0), "\"F.Cu\" \"In1.Cu\"");
        short_via("V2", ct_at(30.0, 10.0), "\"F.Cu\" \"In2.Cu\"");
        short_via(i == 0 ? "V3" : "V4", i == 0 ? both : one, "\"In1.Cu\" \"B.Cu\"");
        short_via(i == 0 ? "V4" : "V3", i == 0 ? one : both, "\"In1.Cu\" \"B.Cu\"");
        mt_expect(count_item("S:=VIN"), CP_OBL_FAIL, 2 * MM, 0);
    }
}

/* The shortest way is V1, V2, V3. Then there is no second way without a common via. But V1, V4, V5
 * and V6 to V9, V3 are two ways, without V2. The second search goes back through V2. */
static void test_long_way(void)
{
    static const char *const names[9] = {"V1", "V2", "V3", "V4", "V5", "V6", "V7", "V8", "V9"};
    const CpBoardPoint places[9] = {ct_at(60.0, 10.0), ct_at(60.0, 30.0), ct_at(60.0, 50.0),
                                    ct_at(75.0, 20.0), ct_at(75.0, 50.0), ct_at(15.0, 10.0),
                                    ct_at(15.0, 20.0), ct_at(15.0, 30.0), ct_at(45.0, 30.0)};
    for (int i = 0; i < 2; ++i) {
        start();
        ct_plated("U1", ct_at(90.0, 50.0), 2.0, "VIN");
        ct_track("S", "F.Cu", ct_at(10.0, 10.0), ct_at(60.0, 10.0), 2.0);
        ct_track("A1", "B.Cu", ct_at(60.0, 10.0), ct_at(60.0, 30.0), 2.0);
        ct_track("A2", "B.Cu", ct_at(60.0, 20.0), ct_at(75.0, 20.0), 2.0);
        ct_track("X1", "F.Cu", ct_at(60.0, 30.0), ct_at(60.0, 50.0), 2.0);
        ct_track("X2", "F.Cu", ct_at(45.0, 30.0), ct_at(60.0, 30.0), 2.0);
        ct_track("Y", "F.Cu", ct_at(75.0, 20.0), ct_at(75.0, 50.0), 2.0);
        ct_track("G", "B.Cu", ct_at(60.0, 50.0), ct_at(90.0, 50.0), 2.0);
        ct_track("P", "B.Cu", ct_at(15.0, 10.0), ct_at(15.0, 20.0), 2.0);
        ct_track("Q", "F.Cu", ct_at(15.0, 20.0), ct_at(15.0, 30.0), 2.0);
        ct_track("R", "B.Cu", ct_at(15.0, 30.0), ct_at(45.0, 30.0), 2.0);
        for (int k = 0; k < 9; ++k) {
            const int next = i == 0 ? k : 8 - k;
            ct_via(names[next], places[next]);
        }
        mt_expect(count_item("S:=VIN"), CP_OBL_FAIL, 2 * MM, 0);
    }
}

/* The vias are wider than the tracks. They also have copper on In1.Cu and In2.Cu: their own pads,
 * and in the second case a pour that leads nowhere. The note must name the bottom. */
static void test_dead_layers(void)
{
    for (int i = 0; i < 4; ++i) {
        const bool pour = (bool)(i >= 2);
        const double end = (i & 1) == 0 ? 20.0 : 40.0;
        start();
        ct_plated("U1", ct_at(50.0, 10.0), 2.0, "VIN");
        ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(end, 10.0), 0.4);
        ct_track("T2", "B.Cu", ct_at(end - 2.0, 10.0), ct_at(50.0, 10.0), 0.4);
        ct_via("V1", ct_at(end - 1.5, 10.0));
        ct_via("V2", ct_at(end - 0.5, 10.0));
        if (pour) {
            mt_plane("VIN", "In1.Cu", ct_box(end - 6.0, 5.0, end + 4.0, 15.0), NULL, 0U);
        }
        const uint32_t item = count_item("S:J1.1 V:U1.1");
        mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
        CHECK(mt_note_has(item, " goes from F.Cu to B.Cu through 2 vias."), "the two layers");
    }
}

/* U1.1 has two pads. The first one has a way on the top that is only 1.5 um narrower than the
 * way on the bottom. So the current needs no via. The track to the second pad is thin. */
static void test_equal_ways(void)
{
    start();
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 40 10)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 2 2) (layers \"F.Cu\") (net \"VIN\") (uuid U1a))\n"
           "(pad \"1\" smd rect (at 0 20) (size 2 2) (layers \"F.Cu\") (net \"VIN\") (uuid U1b)))"
           "\n");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(15.0, 10.0), 2.0);
    ct_track("T2", "F.Cu", ct_at(15.0, 10.0), ct_at(35.0, 10.0), 1.9985);
    ct_track("T3", "F.Cu", ct_at(35.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_track("T4", "B.Cu", ct_at(14.0, 10.0), ct_at(36.0, 10.0), 2.0);
    ct_track("T5", "F.Cu", ct_at(40.0, 10.0), ct_at(40.0, 30.0), 0.2);
    ct_via("V1", ct_at(14.0, 10.0));
    ct_via("V2", ct_at(36.0, 10.0));
    const CpOblResult *result = mt_judge(count_item("S:J1.1 V:U1.1"));
    CHECK(result->state == CP_OBL_PASS && result->measured.none_found, "no layer change");
}

/* The way goes from the pad J1 through one via to In1.Cu and to the pad J2. A thin track on another
 * layer connects the two pads too. Both pads are plated, so the check looks for this way last.
 * The thin track is no way without a layer change for this current. */
static void test_thin_bypass(void)
{
    static const char *const layers[3] = {NULL, "In2.Cu", "B.Cu"};
    static const char *const objects[2] = {"S:=VIN", "S:J1.1 V:J2.1"};
    for (int i = 0; i < 6; ++i) {
        const char *layer = layers[i / 2];
        mt_board();
        ct_clear();
        ct_plated("J1", ct_at(10.0, 10.0), 2.4, "VIN");
        ct_plated("J2", ct_at(40.0, 10.0), 2.4, "VIN");
        ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), 2.0);
        ct_track("T2", "In1.Cu", ct_at(20.0, 10.0), ct_at(40.0, 10.0), 2.0);
        ct_via("V1", ct_at(20.0, 10.0));
        if (layer != NULL) {
            ct_track("N1", layer, ct_at(10.0, 10.0), ct_at(10.0, 20.0), 0.2);
            ct_track("N2", layer, ct_at(10.0, 20.0), ct_at(40.0, 20.0), 0.2);
            ct_track("N3", layer, ct_at(40.0, 20.0), ct_at(40.0, 10.0), 0.2);
        }
        mt_expect(count_item(objects[i % 2]), CP_OBL_FAIL, 1 * MM, 0);
    }
}

/* V1 and V2 go from the track to the pour at the bottom. An island beside them has one or two
 * more vias, and a narrow track to the track of the pad. So all of them are in parallel. This is
 * the same if the vias also meet a pour on In1.Cu. */
static void test_island(void)
{
    for (int i = 0; i < 4; ++i) {
        const int count = 3 + (i & 1);
        start();
        ct_plated("U1", ct_at(40.0, 10.0), 2.0, "VIN");
        ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), 2.0);
        ct_track("I1", "F.Cu", ct_at(16.0, 15.0), ct_at(19.0, 15.0), 2.0);
        ct_track("N1", "F.Cu", ct_at(14.0, 10.0), ct_at(14.0, 15.0), 0.4);
        ct_track("N2", "F.Cu", ct_at(14.0, 15.0), ct_at(16.0, 15.0), 0.4);
        ct_via("V1", ct_at(18.0, 10.0));
        ct_via("V2", ct_at(19.0, 10.0));
        ct_via("V3", ct_at(18.0, 15.0));
        if (count == 4) {
            ct_via("V4", ct_at(19.0, 15.0));
        }
        mt_plane("VIN", "B.Cu", ct_box(16.0, 5.0, 42.0, 18.0), NULL, 0U);
        if (i >= 2) {
            mt_plane("VIN", "In1.Cu", ct_box(16.0, 5.0, 42.0, 18.0), NULL, 0U);
        }
        mt_expect(count_item("S:=VIN"), CP_OBL_PASS, count * MM, 0);
    }
}

/* The current goes down through two vias and up through one. The thin track above it has the
 * same width up to both changes, so the via in it can belong to each of them. The answer is the
 * smaller number, at each place of the via and in each direction of the tracks. */
static void test_between(void)
{
    for (int i = 0; i < 8; ++i) {
        const bool mirror = (bool)((i & 1) != 0);
        const double sign = mirror ? -1.0 : 1.0;
        const double place = 24.0 + 3.7 * (double)(i / 2);
        const CpBoardPoint ends[2] = {ct_at(30.0 - sign * 10.0, 10.0),
                                      ct_at(30.0 + sign * 10.0, 10.0)};
        mt_board();
        ct_clear();
        ct_part("J1", ct_at(30.0 - sign * 20.0, 10.0), ct_at(2.0, 2.0), "VIN");
        ct_part("U1", ct_at(30.0 + sign * 20.0, 10.0), ct_at(2.0, 2.0), "VIN");
        ct_track("T1", "F.Cu", ct_at(30.0 - sign * 20.0, 10.0), ends[0], 2.0);
        ct_track("T2", "In1.Cu", ct_at(30.0 - sign * 11.0, 10.0), ends[1], 2.0);
        ct_track("T3", "F.Cu", ends[1], ct_at(30.0 + sign * 20.0, 10.0), 2.0);
        ct_track("N1", "F.Cu", ends[i / 2 % 2], ends[1 - i / 2 % 2], 0.35);
        ct_via("V1", ct_at(30.0 - sign * 11.0, 10.0));
        ct_via("V2", ends[0]);
        ct_via("V3", ends[1]);
        ct_via("V4", ct_at(place, 10.0));
        mt_expect(count_item("S:J1.1 V:U1.1"), CP_OBL_FAIL, 1 * MM, 0);
    }
}

/* The second layer change needs one more via. The nearest free place is in the thin track, and a
 * via there does not help. The next one is in the copper that is as wide as the way. */
static void test_new_via_place(void)
{
    uint32_t item = 0U;
    for (int i = 0; i < 2; ++i) {
        if (i == 0) {
            mt_board();
            ct_clear();
            ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(21.0, 10.0), 0.6);
            ct_track("T2", "In1.Cu", ct_at(19.0, 10.0), ct_at(43.0, 10.0), 0.6);
            ct_track("T3", "F.Cu", ct_at(40.0, 10.0), ct_at(50.0, 10.0), 0.6);
            ct_track("N1", "F.Cu", ct_at(21.0, 10.0), ct_at(40.0, 10.0), 0.4);
            ct_via("V1", ct_at(20.0, 10.0));
            ct_via("V2", ct_at(21.0, 10.0));
            ct_via("V3", ct_at(40.0, 10.0));
        } else {
            CHECK(ct_fix(item) == 1U, "one new via");
            mt_again();
        }
        ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
        ct_part("U1", ct_at(50.0, 10.0), ct_at(2.0, 2.0), "VIN");
        ct_write();
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            item = mt_obligation(CP_OBL_CURRENT_VIA_COUNT, "S:J1.1 V:U1.1", 2 * MM, -1);
            mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
            CHECK(mt_predicted(item) == 2 * MM, "the fix gives two vias");
        } else {
            mt_expect(item, CP_OBL_PASS, 2 * MM, 0);
        }
    }
}

void test_layer_changes(void)
{
    test_three_changes();
    test_other_order();
    test_long_way();
    test_dead_layers();
    test_equal_ways();
    test_thin_bypass();
    test_island();
    test_between();
    test_new_via_place();
}
