#include "measure_testing.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The traces of a pair with the nets P and N. */

/* A part with two round pads of 0.5 mm: pad 1 has P and pad 2 has N. */
static void port(const char *name, CpBoardPoint one, CpBoardPoint two)
{
    mt_add("(footprint \"T:P2\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size 0.5 0.5) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"P\") (uuid %s_1))\n"
           "(pad \"2\" smd circle (at %.6f %.6f) (size 0.5 0.5) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"N\") (uuid %s_2)))\n",
           name, (double)one.x / 1e6, (double)one.y / 1e6, name, name,
           (double)(two.x - one.x) / 1e6, (double)(two.y - one.y) / 1e6, name);
}

/* A line of tracks through all points. */
static void path(const char *net, const char *layer, int32_t width, const CpBoardPoint *points,
                 size_t count)
{
    for (size_t i = 0U; i + 1U < count; ++i) {
        mt_track(layer, points[i], points[i + 1U], width, net);
    }
}

/* The pair starts at pads with a pitch of 1.35 mm. After 2 mm the traces come together, and run
 * with this gap and a width of 0.2 mm from x = 13 to 30 mm. */
static void straight_pair(int32_t gap)
{
    const int32_t p = 10 * MM;
    const int32_t n = p + gap + 200 * UM;
    const int32_t top = 9500 * UM;
    const int32_t low = 10850 * UM;
    const CpBoardPoint one[] = {{10 * MM, top}, {12 * MM, top}, {13 * MM, p}, {30 * MM, p},
                                {31 * MM, top}, {33 * MM, top}};
    const CpBoardPoint two[] = {{10 * MM, low}, {12 * MM, low}, {13 * MM, n}, {30 * MM, n},
                                {31 * MM, low}, {33 * MM, low}};
    port("J1", one[0], two[0]);
    port("U1", one[5], two[5]);
    path("P", "F.Cu", 200 * UM, one, 6U);
    path("N", "F.Cu", 200 * UM, two, 6U);
}

/* ---- The gap ------------------------------------------------------------------------- */

static void test_gap(void)
{
    mt_board();
    straight_pair(250 * UM);
    CHECK(mt_open(), "open the pair");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 140 * UM, 160 * UM);
    mt_expect(item, CP_OBL_FAIL, 250 * UM, 0);
    CHECK(mt_judge(item)->measured.low == 250 * UM, "the parts at the pads do not count");
    CHECK(mt_note_has(item, "The gap of the pair is 0.25 mm."), "the note");
    CHECK(mt_place_near(item, (CpBoardPoint){13 * MM, 10225 * UM}, 0), "between the two traces");
    CHECK(mt_judge(item)->measured.examined == 2U, "two nets");
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 7 * MM);
    /* The parts at the pads and the slopes: P has a slope of 1 mm x 0.5 mm at each end, and N
     * one of 1 mm x 0.4 mm. */
    mt_expect(open, CP_OBL_PASS, 4 * MM + 2 * 1118034, 1);
    CHECK(mt_note_has(open, "P is 23.236068 mm long. The other line is not parallel beside it for "
                            "6.236068 mm."), "the note of the length");
    mt_again();
    straight_pair(150 * UM);
    CHECK(mt_open(), "open the corrected pair");
    mt_expect(item, CP_OBL_PASS, 150 * UM, 0);
}

/* The tracks of a line can have any direction in the file, and a track can be there two times. */
static void test_gap_of_directions(void)
{
    const CpBoardPoint one[] = {{10 * MM, 9500 * UM}, {12 * MM, 9500 * UM}, {13 * MM, 10 * MM},
                                {30 * MM, 10 * MM}, {31 * MM, 9500 * UM}, {33 * MM, 9500 * UM}};
    const CpBoardPoint two[] = {{33 * MM, 10850 * UM}, {31 * MM, 10850 * UM},
                                {30 * MM, 10350 * UM}, {13 * MM, 10350 * UM},
                                {12 * MM, 10850 * UM}, {10 * MM, 10850 * UM}};
    mt_board();
    port("J1", one[0], two[5]);
    port("U1", one[5], two[0]);
    path("P", "F.Cu", 200 * UM, one, 6U);
    path("N", "F.Cu", 200 * UM, two, 6U);
    CHECK(mt_open(), "open a pair with two directions");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 100 * UM, 200 * UM);
    mt_expect(gap, CP_OBL_PASS, 150 * UM, 0);
    /* P starts at its pad on the left and N at its pad on the right. So the first parallel part is
     * not one from two pads, and both parts count. */
    const CpBoardPoint left[] = {{10 * MM, 10 * MM}, {30 * MM, 10 * MM}, {31 * MM, 9 * MM},
                                 {50 * MM, 9 * MM}, {51 * MM, 8 * MM}};
    const CpBoardPoint right[] = {{30 * MM, 10500 * UM}, {10 * MM, 10500 * UM}, {9 * MM, 11 * MM},
                                  {9 * MM, 13 * MM}, {31 * MM, 13 * MM}, {32 * MM, 9700 * UM},
                                  {50 * MM, 9700 * UM}, {51 * MM, 11 * MM}};
    for (int side = 0; side < 2; ++side) {
        mt_again();
        port("J1", left[0], right[0]);
        port("U1", left[4], right[7]);
        path("P", "F.Cu", 200 * UM, left, 5U);
        path("P", "F.Cu", 200 * UM, left, 2U);
        path("N", "F.Cu", 200 * UM, right, 8U);
        if (side == 1) {
            mt_track("F.Cu", left[1], left[0], 200 * UM, "P");
        }
        CHECK(mt_open(), "open a pair with a track that is there two times");
        CHECK(mt_judge(gap)->measured.low == 300 * UM && mt_judge(gap)->measured.high == 500 * UM,
              "both gaps");
    }
}

/* A pad on the top is no start for traces on the bottom. */
static void test_gap_of_layers(void)
{
    mt_board();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 11 * MM});
    mt_track("B.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("B.Cu", (CpBoardPoint){10 * MM, 11 * MM}, (CpBoardPoint){30 * MM, 11 * MM}, 200 * UM,
             "N");
    mt_track("F.Cu", (CpBoardPoint){50 * MM, 10 * MM}, (CpBoardPoint){70 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){50 * MM, 10600 * UM}, (CpBoardPoint){70 * MM, 10600 * UM},
             200 * UM, "N");
    CHECK(mt_open(), "open traces that are not connected");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 100 * UM, 200 * UM);
    CHECK(mt_judge(gap)->measured.low == 400 * UM && mt_judge(gap)->measured.high == 800 * UM,
          "both gaps");
}

/* The gap grows along two traces that are almost parallel. Another trace of P behind the first one
 * does not change this. */
static void test_gap_that_grows(void)
{
    mt_board();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 10500 * UM});
    port("U1", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10700 * UM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){15 * MM, 8 * MM}, (CpBoardPoint){20 * MM, 8 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){15 * MM, 8 * MM}, (CpBoardPoint){15 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10500 * UM}, (CpBoardPoint){30 * MM, 10700 * UM},
             200 * UM, "N");
    CHECK(mt_open(), "open two traces with a small angle");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 250 * UM, 400 * UM);
    const CpOblMeasurement *measured = &mt_judge(gap)->measured;
    /* The distance at a right angle to N is shorter by its cosine: 25 nm of 0.5 mm. */
    CHECK(llabs(measured->low - 300 * UM) <= 100 && llabs(measured->high - 500 * UM) <= 100,
          "the gap at both ends");
    CHECK(mt_place_near(gap, (CpBoardPoint){10 * MM, 10250 * UM}, 10 * UM), "the narrow end");
}

/* N comes near P two times for 0.6 mm. Each part is shorter than its distance of 1 mm, and the two
 * parts are too far from each other to be one. */
static void test_short_parts(void)
{
    const CpBoardPoint one[] = {{10 * MM, 10 * MM}, {40 * MM, 10 * MM}};
    const CpBoardPoint two[] = {
        {10 * MM, 14 * MM}, {15 * MM, 14 * MM}, {15 * MM, 11 * MM}, {15600 * UM, 11 * MM},
        {15600 * UM, 14 * MM}, {17 * MM, 14 * MM}, {17 * MM, 11 * MM}, {17600 * UM, 11 * MM},
        {17600 * UM, 14 * MM}, {40 * MM, 14 * MM}};
    mt_board();
    port("J1", one[0], two[0]);
    port("U1", one[1], two[9]);
    path("P", "F.Cu", 200 * UM, one, 2U);
    path("N", "F.Cu", 200 * UM, two, 10U);
    CHECK(mt_open(), "open a pair with two short parts");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", -1, 5 * MM);
    CHECK(mt_judge(gap)->measured.low == 3800 * UM && mt_judge(gap)->measured.high == 3800 * UM,
          "only the long parts count");
}

/* Without a bend, the parts from the pads are the only ones, so they count. */
static void test_gap_of_pads(void)
{
    mt_board();
    const CpBoardPoint one[] = {{10 * MM, 10 * MM}, {20 * MM, 10 * MM}, {30 * MM, 10 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 10800 * UM}, {30 * MM, 10800 * UM}};
    port("J1", one[0], two[0]);
    port("U1", one[2], two[1]);
    path("P", "F.Cu", 200 * UM, one, 3U);
    path("N", "F.Cu", 200 * UM, two, 2U);
    CHECK(mt_open(), "open a pair without a bend");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", -1, 600 * UM);
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 1 * MM);
    CHECK(mt_judge(gap)->measured.has_value && mt_judge(gap)->measured.low == 600 * UM,
          "the only part counts");
    mt_expect(open, CP_OBL_PASS, 0, 0);
}

/* A section with another gap in the middle: the range has both ends. */
static void test_gap_range(void)
{
    mt_board();
    const CpBoardPoint one[] = {{10 * MM, 10 * MM}, {11 * MM, 9 * MM}, {20 * MM, 9 * MM},
                                {21 * MM, 9 * MM}, {40 * MM, 9 * MM}, {41 * MM, 10 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 12 * MM}, {11 * MM, 9400 * UM}, {20 * MM, 9400 * UM},
                                {21 * MM, 9900 * UM}, {40 * MM, 9900 * UM}, {41 * MM, 12 * MM}};
    port("J1", one[0], two[0]);
    port("U1", one[5], two[5]);
    path("P", "F.Cu", 200 * UM, one, 6U);
    path("N", "F.Cu", 200 * UM, two, 6U);
    CHECK(mt_open(), "open a pair with two gaps");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 100 * UM, 300 * UM);
    CHECK(mt_judge(gap)->state == CP_OBL_FAIL, "the gap is too wide");
    CHECK(mt_judge(gap)->measured.low == 200 * UM && mt_judge(gap)->measured.high == 700 * UM,
          "the two gaps");
    CHECK(mt_note_has(gap, "The gap of the pair is 0.2 mm to 0.7 mm."), "the note of a range");
    CHECK(mt_judge(gap)->measured.place_count == 2U, "both places");
    /* Uncoupled: the slopes at the ends and in the middle. N: 2.785678, 1.118034, 2.325941. */
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=N S:=P", -1, 2 * MM);
    mt_expect(open, CP_OBL_FAIL, 6229653, 2);
    CHECK(mt_place_near(open, (CpBoardPoint){10500 * UM, 10700 * UM}, 1), "the longest part");
}

/* Two arcs around one middle are parallel. The start of the arcs is a bend. */
static void test_gap_of_arcs(void)
{
    mt_board();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 10350 * UM});
    port("U1", (CpBoardPoint){35 * MM, 25 * MM}, (CpBoardPoint){34650 * UM, 25 * MM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10350 * UM}, (CpBoardPoint){30 * MM, 10350 * UM},
             200 * UM, "N");
    /* The middle is at 30, 15. The radius is 5 mm and 4.65 mm. */
    mt_add("(arc (start 30 10) (mid 33.535534 11.464466) (end 35 15) (width 0.2) (layer \"F.Cu\")"
           " (net \"P\") (uuid arc1))\n");
    mt_add("(arc (start 34.65 15) (mid 33.288046 11.711954) (end 30 10.35) (width 0.2)"
           " (layer \"F.Cu\") (net \"N\") (uuid arc2))\n");
    mt_track("F.Cu", (CpBoardPoint){35 * MM, 15 * MM}, (CpBoardPoint){35 * MM, 25 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){34650 * UM, 15 * MM}, (CpBoardPoint){34650 * UM, 25 * MM},
             200 * UM, "N");
    CHECK(mt_open(), "open a pair with arcs");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 145 * UM, 155 * UM);
    mt_expect(gap, CP_OBL_PASS, 150 * UM, 2);
    CHECK(mt_judge(gap)->measured.error < 10, "the error of an arc");
    /* The straight parts start at pads. Only the arcs count: the larger one has 7.853982 mm. */
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 40 * MM);
    mt_expect(open, CP_OBL_PASS, 30 * MM, 2);
}

/* An arc from a pad is a bend, so the pads are not the start of the parallel part. The straight
 * parts come from the pads at the other end. */
static void test_gap_of_arcs_at_pads(void)
{
    const CpBoardPoint two[] = {{34650 * UM, 15 * MM}, {34400 * UM, 16 * MM},
                                {34400 * UM, 25 * MM}};
    mt_board();
    port("J1", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10350 * UM});
    port("U1", (CpBoardPoint){35 * MM, 25 * MM}, two[2]);
    mt_add("(arc (start 30 10) (mid 33.535534 11.464466) (end 35 15) (width 0.2) (layer \"F.Cu\")"
           " (net \"P\") (uuid arc1))\n");
    mt_add("(arc (start 34.65 15) (mid 33.288046 11.711954) (end 30 10.35) (width 0.2)"
           " (layer \"F.Cu\") (net \"N\") (uuid arc2))\n");
    mt_track("F.Cu", (CpBoardPoint){35 * MM, 15 * MM}, (CpBoardPoint){35 * MM, 25 * MM}, 200 * UM,
             "P");
    path("N", "F.Cu", 200 * UM, two, 3U);
    CHECK(mt_open(), "open a pair with arcs from the pads");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 145 * UM, 155 * UM);
    mt_expect(gap, CP_OBL_PASS, 150 * UM, 2);
    CHECK(mt_judge(gap)->measured.high <= 150 * UM + 2, "the parts at the pads do not count");
}

/* Traces on two layers, or that only cross, are not beside each other. */
static void test_no_parallel_part(void)
{
    mt_board();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 20 * MM});
    port("U1", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){20 * MM, 15 * MM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 20 * MM}, (CpBoardPoint){20 * MM, 15 * MM}, 200 * UM,
             "N");
    CHECK(mt_open(), "open two traces with a slope");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", -1, 20 * MM);
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 5 * MM);
    CHECK(mt_judge(gap)->state == CP_OBL_NOT_CHECKED, "no gap");
    CHECK(!mt_judge(gap)->measured.has_value, "no value");
    CHECK(mt_note_has(gap, "do not run parallel beside each other."), "the reason");
    mt_expect(open, CP_OBL_FAIL, 20 * MM, 0);
    mt_again();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 10500 * UM});
    port("U1", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10500 * UM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("B.Cu", (CpBoardPoint){10 * MM, 10500 * UM}, (CpBoardPoint){30 * MM, 10500 * UM},
             200 * UM, "N");
    mt_via("v1", (CpBoardPoint){10 * MM, 10500 * UM}, "N");
    mt_via("v2", (CpBoardPoint){30 * MM, 10500 * UM}, "N");
    CHECK(mt_open(), "open traces on two layers");
    CHECK(!mt_judge(gap)->measured.has_value, "two layers have no gap");
    mt_expect(open, CP_OBL_FAIL, 20 * MM, 0);
}

/* At a bend, the end of the outer trace is opposite to the other trace behind the bend. This short
 * part is no gap of 4.65 mm. */
static void test_corner(void)
{
    mt_board();
    const CpBoardPoint one[] = {{10 * MM, 9 * MM}, {11 * MM, 10 * MM}, {20 * MM, 10 * MM},
                                {20 * MM, 15 * MM}, {40 * MM, 15 * MM}, {41 * MM, 16 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 8 * MM}, {11 * MM, 9650 * UM}, {20350 * UM, 9650 * UM},
                                {20350 * UM, 14650 * UM}, {40 * MM, 14650 * UM},
                                {41 * MM, 13 * MM}};
    port("J1", one[0], two[0]);
    port("U1", one[5], two[5]);
    path("P", "F.Cu", 200 * UM, one, 6U);
    path("N", "F.Cu", 200 * UM, two, 6U);
    CHECK(mt_open(), "open a pair with two bends");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 100 * UM, 200 * UM);
    mt_expect(gap, CP_OBL_PASS, 150 * UM, 0);
    CHECK(mt_judge(gap)->measured.low == 150 * UM, "one gap");
    /* Without a trace beside it: the slopes of N, and 0.35 mm of its two tracks at the bend where
     * it is outside. */
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 5 * MM);
    mt_expect(open, CP_OBL_PASS, 2 * 1929378 + 700 * UM, 2);
}

/* A curve of many short tracks. Each track is shorter than the pitch, but all together are one
 * parallel part. */
static void test_curve_of_tracks(void)
{
    static const double cosines[] = {1.0, 0.99619469809, 0.98480775301, 0.96592582629,
                                     0.93969262079, 0.90630778704, 0.86602540378, 0.81915204429,
                                     0.76604444312};
    static const double sines[] = {0.0, 0.08715574275, 0.17364817767, 0.25881904510,
                                   0.34202014333, 0.42261826174, 0.5, 0.57357643635,
                                   0.64278760969};
    CpBoardPoint one[9];
    CpBoardPoint two[9];
    mt_board();
    for (size_t i = 0U; i < 9U; ++i) {
        const CpBoardPoint outer = {(int32_t)(20e6 + 2.4e6 * cosines[i] + 0.5),
                                    (int32_t)(20e6 + 2.4e6 * sines[i] + 0.5)};
        const CpBoardPoint inner = {(int32_t)(20e6 + 2e6 * cosines[i] + 0.5),
                                    (int32_t)(20e6 + 2e6 * sines[i] + 0.5)};
        one[i] = outer;
        two[i] = inner;
    }
    port("J1", (CpBoardPoint){25 * MM, 15 * MM}, (CpBoardPoint){18 * MM, 15 * MM});
    port("U1", (CpBoardPoint){25 * MM, 25 * MM}, (CpBoardPoint){15 * MM, 22 * MM});
    path("P", "F.Cu", 200 * UM, one, 9U);
    path("N", "F.Cu", 200 * UM, two, 9U);
    mt_track("F.Cu", (CpBoardPoint){25 * MM, 15 * MM}, one[0], 200 * UM, "P");
    mt_track("F.Cu", (CpBoardPoint){18 * MM, 15 * MM}, two[0], 200 * UM, "N");
    mt_track("F.Cu", one[8], (CpBoardPoint){25 * MM, 25 * MM}, 200 * UM, "P");
    mt_track("F.Cu", two[8], (CpBoardPoint){15 * MM, 22 * MM}, 200 * UM, "N");
    CHECK(mt_open(), "open a curve of tracks");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 150 * UM, 250 * UM);
    /* Between two chords of 5 degrees the distance is 0.4 mm x cos 2.5 = 0.399619 mm. */
    mt_expect(gap, CP_OBL_PASS, 199619, 2);
}

/* A detour in P for its length: only the trace that is next to N is beside it. */
static void test_meander(void)
{
    mt_board();
    const CpBoardPoint one[] = {
        {10 * MM, 10 * MM}, {15 * MM, 10 * MM}, {15 * MM, 8 * MM}, {24 * MM, 8 * MM},
        {24 * MM, 9 * MM}, {16 * MM, 9 * MM}, {16 * MM, 10 * MM}, {40 * MM, 10 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 10500 * UM}, {40 * MM, 10500 * UM}};
    port("J1", one[0], two[0]);
    port("U1", one[7], two[1]);
    path("P", "F.Cu", 200 * UM, one, 8U);
    path("N", "F.Cu", 200 * UM, two, 2U);
    CHECK(mt_open(), "open a pair with a detour");
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 5 * MM);
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", -1, 400 * UM);
    /* The detour has 2 + 9 + 1 + 8 + 1 mm. From 15 to 16 mm, N is opposite to a part of it at
     * 2.5 mm. This part is shorter than its distance, so it does not count. */
    mt_expect(open, CP_OBL_FAIL, 21 * MM, 0);
    CHECK(mt_judge(gap)->measured.low == 300 * UM && mt_judge(gap)->measured.high == 300 * UM,
          "one gap");
    CHECK(mt_place_near(open, (CpBoardPoint){19500 * UM, 8 * MM}, 0), "the longest part is first");
}

/* The two traces run around the third one, so N is on both sides of P. */
static void test_both_sides(void)
{
    mt_board();
    const CpBoardPoint one[] = {{10 * MM, 10 * MM}, {30 * MM, 10 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 11 * MM}, {12 * MM, 10400 * UM}, {31 * MM, 10400 * UM},
                                {31 * MM, 9500 * UM}, {12 * MM, 9500 * UM}, {11 * MM, 8 * MM}};
    port("J1", one[0], two[0]);
    port("U1", one[1], two[5]);
    path("P", "F.Cu", 200 * UM, one, 2U);
    path("N", "F.Cu", 200 * UM, two, 6U);
    CHECK(mt_open(), "open a trace on both sides");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 200 * UM, 300 * UM);
    CHECK(mt_judge(gap)->measured.low == 200 * UM && mt_judge(gap)->measured.high == 300 * UM,
          "both gaps");
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 10 * MM);
    /* N: two slopes, two ends of 1 mm that go farther than P, and 0.9 mm between them. */
    mt_expect(open, CP_OBL_PASS, 2088061 + 1802776 + 2900 * UM, 2);
}

/* ---- The width ----------------------------------------------------------------------------- */

static void width_pair(int32_t one, int32_t two)
{
    const int32_t n = 11 * MM;
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, n});
    port("U1", (CpBoardPoint){40 * MM, 10 * MM}, (CpBoardPoint){40 * MM, n});
    mt_add("(segment (start 10 10) (end 12 10) (width %.6f) (layer \"F.Cu\") (net \"P\")"
           " (uuid neck1))\n", (double)one / 1e6);
    mt_track("F.Cu", (CpBoardPoint){12 * MM, 10 * MM}, (CpBoardPoint){40 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_add("(segment (start 10 11) (end 12 11) (width %.6f) (layer \"F.Cu\") (net \"N\")"
           " (uuid neck2))\n", (double)two / 1e6);
    mt_track("F.Cu", (CpBoardPoint){12 * MM, n}, (CpBoardPoint){40 * MM, n}, 200 * UM, "N");
}

static bool fix_has(uint32_t item, const char *name, int32_t width)
{
    char uuid[CP_OBL_UUID_CAP];
    char text[128];
    mt_uuid(name, strlen(name), uuid);
    (void)snprintf(text, sizeof text, "{\"edit\":\"set_width\",\"uuid\":\"%s\",\"width_nm\":%ld}",
                   uuid, (long)width);
    return (bool)(strstr(mt_fix(item), text) != NULL);
}

static void test_width(void)
{
    mt_board();
    width_pair(150 * UM, 120 * UM);
    CHECK(mt_open(), "open a pair with two thin parts");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=N", 180 * UM, 220 * UM);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the traces are too thin");
    CHECK(mt_judge(item)->measured.low == 120 * UM && mt_judge(item)->measured.high == 200 * UM
          && mt_judge(item)->measured.error == 0, "the exact widths");
    CHECK(mt_note_has(item, "The traces of the pair are 0.12 mm to 0.2 mm wide."), "the note");
    CHECK(mt_place_near(item, (CpBoardPoint){11 * MM, 11 * MM}, 0), "the thinnest track");
    CHECK(fix_has(item, "neck1", 200 * UM) && fix_has(item, "neck2", 200 * UM),
          "both tracks get the width of the others");
    CHECK(mt_predicted(item) == 200 * UM, "the predicted smallest width");
    mt_again();
    width_pair(200 * UM, 200 * UM);
    CHECK(mt_open(), "open the pair after the fix");
    mt_expect(item, CP_OBL_PASS, 200 * UM, 0);
    /* A track that is too wide does not need more space. */
    mt_again();
    width_pair(200 * UM, 900 * UM);
    CHECK(mt_open(), "open a pair with a wide part");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_judge(item)->measured.high == 900 * UM,
          "a wide track");
    CHECK(fix_has(item, "neck2", 200 * UM), "a smaller width");
    CHECK(mt_predicted(item) == 200 * UM, "the predicted largest width");
    /* All of the pair is outside, so a new width also needs another gap. */
    const uint32_t other = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=N", 240 * UM, 260 * UM);
    CHECK(mt_judge(other)->state == CP_OBL_FAIL && mt_fix(other)[0] == '\0', "no simple edit");
}

/* Two thin tracks beside each other. Behind them, the two lines have 0.18 mm for 1 mm, then 0.2 mm
 * while they go apart, and N has 0.21 mm at its end. The neck of P can be locked. */
static void width_beside(int32_t distance, bool locked, const char *layer)
{
    const int32_t y = 10 * MM + distance;
    mt_add("(segment (start 10 10) (end 12 10) (width 0.1)%s (layer \"F.Cu\") (net \"P\")"
           " (uuid neck1))\n", locked ? " (locked yes)" : "");
    mt_track("F.Cu", (CpBoardPoint){12 * MM, 10 * MM}, (CpBoardPoint){13 * MM, 10 * MM}, 180 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){13 * MM, 10 * MM}, (CpBoardPoint){40 * MM, 5 * MM}, 200 * UM,
             "P");
    mt_add("(segment (start 10 %.6f) (end 12 %.6f) (width 0.1) (layer \"%s\") (net \"N\")"
           " (uuid neck2))\n", (double)y / 1e6, (double)y / 1e6, layer);
    mt_track(layer, (CpBoardPoint){12 * MM, y}, (CpBoardPoint){13 * MM, y}, 180 * UM, "N");
    mt_track(layer, (CpBoardPoint){13 * MM, y}, (CpBoardPoint){40 * MM, 15 * MM}, 200 * UM, "N");
    mt_track(layer, (CpBoardPoint){40 * MM, 15 * MM}, (CpBoardPoint){41 * MM, 15 * MM}, 210 * UM,
             "N");
}

static void test_width_of_two(void)
{
    mt_board();
    width_beside(400 * UM, false, "F.Cu");
    CHECK(mt_open(), "open a pair with two thin tracks beside each other");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=N", 180 * UM, 220 * UM);
    CHECK(fix_has(item, "neck1", 200 * UM) && fix_has(item, "neck2", 200 * UM),
          "the width of the longest track");
    CHECK(mt_predicted(item) == 180 * UM, "another track is the smallest one then");
    CHECK(mt_judge(item)->measured.place_count == 2U
              && mt_answer(item)->places[1].x == 40500 * UM, "the widest track is second");
    mt_again();
    width_beside(399 * UM, false, "F.Cu");
    CHECK(mt_open(), "there is space for only one of the two");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_fix(item)[0] == '\0', "no fix");
    mt_again();
    width_beside(400 * UM, true, "F.Cu");
    CHECK(mt_open(), "lock one track");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_fix(item)[0] == '\0', "a person locked it");
    mt_again();
    width_beside(0, false, "B.Cu");
    CHECK(mt_open(), "the tracks are on two layers");
    CHECK(fix_has(item, "neck1", 200 * UM) && fix_has(item, "neck2", 200 * UM),
          "one track can be above the other one");
}

/* The space beside a thin track: 0.2 mm to other copper. */
static void test_width_without_space(void)
{
    mt_board();
    width_pair(100 * UM, 200 * UM);
    /* The edge of this trace is 0.29 mm from the middle of the thin track. */
    mt_add("(segment (start 11 9.61) (end 11 5) (width 0.2) (layer \"F.Cu\") (net \"X\")"
           " (uuid near))\n");
    CHECK(mt_open(), "open a pair with a trace near it");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=N", 180 * UM, 220 * UM);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "a thin track");
    CHECK(mt_fix(item)[0] == '\0', "there is no space for a wider track");
    mt_again();
    width_pair(100 * UM, 200 * UM);
    mt_add("(segment (start 11 9.59) (end 11 5) (width 0.2) (layer \"F.Cu\") (net \"X\")"
           " (uuid near))\n");
    CHECK(mt_open(), "open a pair with a trace that is farther away");
    CHECK(fix_has(item, "neck1", 200 * UM), "now there is space");
    /* One fix can change eight tracks, and here ten are outside the limit. */
    mt_again();
    width_pair(100 * UM, 100 * UM);
    for (int32_t i = 0; i < 8; ++i) {
        mt_track("F.Cu", (CpBoardPoint){(40 + 5 * i) * MM, 10 * MM},
                 (CpBoardPoint){(45 + 5 * i) * MM, 10 * MM}, 100 * UM, "P");
    }
    CHECK(mt_open(), "open a pair with ten thin tracks");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_fix(item)[0] == '\0', "no fix");
    const uint32_t none = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=X", 180 * UM, 220 * UM);
    CHECK(mt_judge(none)->state != CP_OBL_PASS, "a net that is not there");
}

/* ---- Vias ---------------------------------------------------------------------------------- */

static void via_pair(bool corrected)
{
    const CpBoardPoint one[] = {{10 * MM, 10 * MM}, {20 * MM, 10 * MM}, {30 * MM, 10 * MM},
                                {40 * MM, 10 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 11 * MM}, {20 * MM, 11 * MM}, {30 * MM, 11 * MM},
                                {40 * MM, 11 * MM}};
    port("J1", one[0], two[0]);
    port("U1", one[3], two[3]);
    path("P", "F.Cu", 200 * UM, one, 2U);
    mt_via("p1", one[1], "P");
    path("P", "In1.Cu", 200 * UM, &one[1], 2U);
    mt_via("p2", one[2], "P");
    path("P", "F.Cu", 200 * UM, &one[2], 2U);
    path("N", "F.Cu", 200 * UM, two, corrected ? 2U : 4U);
    if (corrected) {
        /* A blind via connects only the first two layers. */
        mt_add("(via blind (at 20 11) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
               " (net \"N\") (uuid n1))\n");
        mt_via("n2", two[2], "N");
        path("N", "In1.Cu", 200 * UM, &two[1], 2U);
        path("N", "F.Cu", 200 * UM, &two[2], 2U);
    }
}

static void test_vias(void)
{
    mt_board();
    via_pair(false);
    CHECK(mt_open(), "open a pair with vias in one line");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_UNPAIRED_VIAS, "S:=P S:=N", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "P has 2 vias from F.Cu to B.Cu, and the other line has 0 vias."),
          "the note");
    CHECK(mt_place_near(item, (CpBoardPoint){10 * MM, 10 * MM}, 0), "the line with more vias");
    mt_again();
    via_pair(true);
    CHECK(mt_open(), "open a pair with a blind via");
    /* From the first to the second layer both lines have two vias. To the bottom it is one. */
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "P has 2 vias from F.Cu to B.Cu, and the other line has 1 via."),
          "the blind via does not go to the bottom");
}

/* A plated hole of a pad is a via if the net changes its layer there. */
static void test_vias_of_pins(void)
{
    mt_board();
    mt_add("(footprint \"T:H2\" (layer \"F.Cu\") (uuid J1) (at 20 10)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 0.8)\n"
           " (layers \"*.Cu\" \"*.Mask\") (net \"P\") (uuid J1_1))\n"
           "(pad \"2\" thru_hole circle (at 0 2.54) (size 1.6 1.6) (drill 0.8)\n"
           " (layers \"*.Cu\" \"*.Mask\") (net \"N\") (uuid J1_2)))\n");
    port("U1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 12540 * UM});
    port("U2", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 12540 * UM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){20 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 12540 * UM}, (CpBoardPoint){20 * MM, 12540 * UM},
             200 * UM, "N");
    mt_track("B.Cu", (CpBoardPoint){20 * MM, 12540 * UM}, (CpBoardPoint){29 * MM, 12540 * UM},
             200 * UM, "N");
    mt_via("n", (CpBoardPoint){29 * MM, 12540 * UM}, "N");
    mt_track("F.Cu", (CpBoardPoint){29 * MM, 12540 * UM}, (CpBoardPoint){30 * MM, 12540 * UM},
             200 * UM, "N");
    CHECK(mt_open(), "open a pair through a connector");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_UNPAIRED_VIAS, "S:=P S:=N", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "N has 2 vias from F.Cu to B.Cu, and the other line has 0 vias."),
          "the pin of N and the via");
}

/* ---- The distance to other signals ----------------------------------------------------------- */

static void test_spacing(void)
{
    const CpBoardBox plane = {{0, 0}, {100 * MM, 80 * MM}};
    mt_board();
    straight_pair(150 * UM);
    mt_plane("GND", "In1.Cu", plane, NULL, 0U);
    CHECK(mt_open(), "open a pair alone");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND", 500 * UM, -1);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "no other signal is there");
    CHECK(mt_judge(item)->measured.none_found, "nothing was found");
    CHECK(mt_note_has(item, "There is no other signal on the layers of the pair."), "the note");
    CHECK(mt_answer(item)->facts.has_plane_height
          && mt_answer(item)->facts.plane_height == 200 * UM, "the distance to the plane");
    mt_again();
    straight_pair(150 * UM);
    mt_plane("GND", "In1.Cu", plane, NULL, 0U);
    /* A trace on another layer does not count. The one on the top is 0.3 mm from P. */
    mt_track("B.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "X");
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 9500 * UM}, (CpBoardPoint){25 * MM, 9500 * UM},
             200 * UM, "Y");
    CHECK(mt_open(), "open a pair with a signal");
    mt_expect(item, CP_OBL_FAIL, 300 * UM, 2);
    CHECK(mt_note_has(item, "a track of P is 0.3 mm from a track of Y on F.Cu."), "the note");
    mt_again();
    straight_pair(150 * UM);
    mt_plane("GND", "In1.Cu", plane, NULL, 0U);
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 9 * MM}, (CpBoardPoint){25 * MM, 9 * MM},
             200 * UM, "Y");
    CHECK(mt_open(), "open a pair with a signal that is farther away");
    mt_expect(item, CP_OBL_PASS, 800 * UM, 2);
    /* Without a plane layer, a limit that is a number of its distances has no value. */
    mt_again();
    straight_pair(150 * UM);
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 9 * MM}, (CpBoardPoint){25 * MM, 9 * MM},
             200 * UM, "Y");
    CHECK(mt_open(), "open a pair without a plane");
    CHECK(!mt_answer(item)->facts.has_plane_height, "no distance to a plane");
}

/* The largest distance to a plane counts: P is on the top and N on the bottom. Both layers have
 * another distance to the plane on the second inner layer. */
static void test_spacing_of_layers(void)
{
    const CpBoardBox plane = {{0, 0}, {100 * MM, 80 * MM}};
    mt_board();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 20 * MM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("B.Cu", (CpBoardPoint){10 * MM, 20 * MM}, (CpBoardPoint){30 * MM, 20 * MM}, 200 * UM,
             "N");
    mt_plane("GND", "In2.Cu", plane, NULL, 0U);
    CHECK(mt_open(), "open traces on two layers with a plane");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND", 500 * UM, -1);
    /* 0.2 mm, the copper of the first inner layer with 0.0175 mm, and 1.065 mm. */
    CHECK(mt_answer(item)->facts.has_plane_height
          && mt_answer(item)->facts.plane_height == 1282500, "the distance of the top");
}

/* ---- The lines ------------------------------------------------------------------------------- */

/* A pair with a resistor in series in each line. The names show the lines in no order. */
static void test_ranks(void)
{
    mt_board();
    mt_two_pads("R1", "22", (CpBoardPoint){20800 * UM, 10 * MM}, 0, "P1", "P2");
    mt_two_pads("R2", "22", (CpBoardPoint){20800 * UM, 11 * MM}, 0, "N1", "N2");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){20 * MM, 10 * MM}, 200 * UM,
             "P1");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 11 * MM}, (CpBoardPoint){20 * MM, 11 * MM}, 200 * UM,
             "N1");
    mt_track("F.Cu", (CpBoardPoint){21600 * UM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM},
             200 * UM, "P2");
    mt_track("F.Cu", (CpBoardPoint){21600 * UM, 11 * MM}, (CpBoardPoint){35 * MM, 11 * MM},
             250 * UM, "N2");
    CHECK(mt_open(), "open a pair with four nets");
    const char *objects = "S1:=P1 S2:=N1 S2:=N2 S1:=P2";
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, objects, -1, 900 * UM);
    CHECK(mt_judge(gap)->measured.low == 775 * UM && mt_judge(gap)->measured.high == 800 * UM,
          "the gaps of both sections");
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, objects, -1, 4 * MM);
    mt_expect(open, CP_OBL_FAIL, 5 * MM, 0);
    CHECK(mt_note_has(open, "The line of N1 is 23.4 mm long."), "the length of the line");
    const uint32_t width = mt_obligation(CP_OBL_PAIR_WIDTH, objects, 180 * UM, 260 * UM);
    CHECK(mt_judge(width)->state == CP_OBL_PASS && mt_judge(width)->measured.low == 200 * UM
          && mt_judge(width)->measured.high == 250 * UM, "the widths of both sections");
    static const CpOblRuleId rules[] = {
        CP_OBL_PAIR_WIDTH, CP_OBL_PAIR_GAP, CP_OBL_PAIR_UNCOUPLED_LENGTH,
        CP_OBL_PAIR_UNPAIRED_VIAS};
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const uint32_t one = mt_obligation(rules[i], "S:=P1", -1, 900 * CP_OBL_SCALE);
        CHECK(mt_judge(one)->state == CP_OBL_NOT_CHECKED && !mt_judge(one)->measured.has_value,
              "one line is no pair");
        CHECK(mt_note_has(one, "The check needs the nets of two lines."), "the reason");
    }
    const uint32_t spacing = mt_obligation(CP_OBL_PAIR_SPACING, "S:=P1", 1 * UM, -1);
    CHECK(mt_judge(spacing)->state == CP_OBL_NOT_CHECKED, "one line has no spacing");
}

/* A net that is not completely routed can still get traces beside the other one. */
static void test_not_routed(void)
{
    mt_board();
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 11 * MM});
    port("U1", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 11 * MM});
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){30 * MM, 10 * MM}, 200 * UM,
             "P");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 11 * MM}, (CpBoardPoint){20 * MM, 11 * MM}, 150 * UM,
             "N");
    CHECK(mt_open(), "open a pair with a gap in N");
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 1 * MM);
    CHECK(mt_judge(open)->state == CP_OBL_NOT_CHECKED && !mt_judge(open)->measured.has_value,
          "the length is not final");
    CHECK(mt_note_has(open, "N is not completely routed."), "the reason");
    const uint32_t vias = mt_obligation(CP_OBL_PAIR_UNPAIRED_VIAS, "S:=P S:=N", -1, 0);
    CHECK(mt_judge(vias)->state == CP_OBL_NOT_CHECKED, "the vias are not final");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", -1, 1 * MM);
    CHECK(mt_judge(gap)->state == CP_OBL_NOT_CHECKED && mt_judge(gap)->measured.has_value,
          "the gap of the traces that are there");
    const uint32_t width = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=N", 100 * UM, 300 * UM);
    CHECK(mt_judge(width)->state == CP_OBL_NOT_CHECKED, "the widths are not complete");
    const uint32_t thin = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=N S:=P", 180 * UM, 300 * UM);
    CHECK(mt_judge(thin)->state == CP_OBL_FAIL, "a thin trace stays too thin");
}

void test_measure_pair(void)
{
    test_gap();
    test_gap_of_directions();
    test_gap_of_layers();
    test_gap_that_grows();
    test_short_parts();
    test_gap_of_pads();
    test_gap_range();
    test_gap_of_arcs();
    test_gap_of_arcs_at_pads();
    test_no_parallel_part();
    test_corner();
    test_curve_of_tracks();
    test_meander();
    test_both_sides();
    test_width();
    test_width_of_two();
    test_width_without_space();
    test_vias();
    test_vias_of_pins();
    test_spacing();
    test_spacing_of_layers();
    test_ranks();
    test_not_routed();
}
