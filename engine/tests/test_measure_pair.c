#include "measure_testing.h"
#include <math.h>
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
    /* The straight parts start at pads, so they do not count. The arcs are 7.853982 mm and
     * 7.304203 mm long. The part that is the same, 7.304203 mm, is not open. */
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 40 * MM);
    mt_expect(open, CP_OBL_PASS, 30 * MM + 549779, 2);
}

/* A pair with a quarter circle and four pads. */
typedef struct {
    const char *nets[2]; /* The outer trace with 3.4 mm and the inner one with 3 mm. */
    int32_t apart;       /* The middle of the inner circle is this far to the right. */
    int32_t late;        /* The inner arc starts this far to the right of its middle. */
    bool back;           /* The inner arc has its end first. */
    int32_t gap[2];
    int32_t open;        /* As kicad-cli 10.0.9 with the rule diff_pair_uncoupled. */
} ArcPair;

static void arc_pad(const char *name, CpBoardPoint at, const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size 0.4 0.4) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"%s\") (uuid %s_1)))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, net, name);
}

static void arc_line(const ArcPair *pair, uint32_t line)
{
    const char *net = pair->nets[line];
    const double radius = line == 0U ? 3.4e6 : 3e6;
    const int32_t side = line == 0U ? 1 : -1;
    const int32_t middle = 20 * MM + (line == 0U ? 0 : pair->apart);
    const int32_t top = 20 * MM - (int32_t)radius;
    const int32_t right = middle + (int32_t)radius;
    const CpBoardPoint in[] = {{13 * MM, top - side * 800 * UM}, {16 * MM, top},
                               {middle + (line == 0U ? 0 : pair->late), top}};
    const CpBoardPoint out[] = {{right, 20 * MM}, {right, 24 * MM},
                                {right + side * 800 * UM, 27 * MM}};
    const bool back = (bool)(line == 1U && pair->back);
    path(net, "F.Cu", 200 * UM, in, 3U);
    path(net, "F.Cu", 200 * UM, out, 3U);
    mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width 0.2) (layer \"F.Cu\")"
           " (net \"%s\") (uuid bend%u))\n",
           (double)(back ? out[0].x : in[2].x) / 1e6, (double)(back ? out[0].y : in[2].y) / 1e6,
           ((double)middle + radius * sqrt(0.5)) / 1e6, (2e7 - radius * sqrt(0.5)) / 1e6,
           (double)(back ? in[2].x : out[0].x) / 1e6, (double)(back ? in[2].y : out[0].y) / 1e6,
           net, (unsigned)line);
    arc_pad(line == 0U ? "J1" : "J2", in[0], net);
    arc_pad(line == 0U ? "U1" : "U2", out[2], net);
}

/* The length without the other line is that of KiCad, also where one arc starts some nanometres
 * before the other one: KiCad then does not count the two arcs. */
static void test_open_arcs(void)
{
    static const ArcPair pairs[] = {
        {{"D_P", "D_N"}, 0, 0, false, {200 * UM, 200 * UM}, 6837987},
        {{"D_N", "D_P"}, 0, 0, false, {200 * UM, 200 * UM}, 6209668},
        {{"D_P", "D_N"}, 0, 0, true, {200 * UM, 200 * UM}, 6837987},
        {{"D_P", "D_N"}, 0, 50, false, {200 * UM, 200 * UM}, 6838037},
        {{"D_P", "D_N"}, 0, -50, false, {200 * UM, 200 * UM}, 11550425},
        {{"D_N", "D_P"}, 0, 50, false, {200 * UM, 200 * UM}, 11550375},
        {{"D_N", "D_P"}, 0, -50, false, {200 * UM, 200 * UM}, 6209718},
        {{"D_P", "D_N"}, 100 * UM, 0, false, {100 * UM, 200 * UM}, 6837987},
        {{"D_P", "D_N"}, -100 * UM, 0, false, {200 * UM, 300 * UM}, 6937987},
        {{"D_P", "D_N"}, -199 * UM, 0, false, {200 * UM, 399 * UM}, 7036987},
        {{"D_P", "D_N"}, -201 * UM, 0, false, {200 * UM, 401 * UM}, 11751375}};
    mt_board();
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=D_P S:=D_N", -1, 0);
    for (uint32_t i = 0U; i < (uint32_t)(sizeof pairs / sizeof pairs[0]); ++i) {
        mt_again();
        arc_line(&pairs[i], 0U);
        arc_line(&pairs[i], 1U);
        CHECK(mt_open(), "open a pair with a quarter circle");
        const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=D_P S:=D_N", 1 * UM, 150 * UM);
        const CpOblMeasurement found = mt_judge(gap)->measured;
        CHECK(llabs(found.low - pairs[i].gap[0]) <= found.error
              && llabs(found.high - pairs[i].gap[1]) <= found.error, "the gap at the arcs");
        CHECK(abs(pairs[i].apart) != 100 * UM || llabs(found.error - 33 * UM) < 1 * UM,
              "the error has the gap between the ends of the arcs");
        mt_expect(open, CP_OBL_FAIL, pairs[i].open, 4);
        CHECK(mt_judge(open)->measured.error <= 12, "the error of the length");
    }
}

/* The copper of the two traces is in the same place: the gap is not less than nothing. */
static void test_gap_of_overlap(void)
{
    const CpBoardPoint one[] = {{10 * MM, 9 * MM}, {12 * MM, 10 * MM}, {30 * MM, 10 * MM}};
    const CpBoardPoint two[] = {{10 * MM, 11 * MM}, {12 * MM, 10150 * UM}, {30 * MM, 10150 * UM}};
    mt_board();
    arc_pad("J1", one[0], "P");
    arc_pad("J2", two[0], "N");
    path("P", "F.Cu", 200 * UM, one, 3U);
    path("N", "F.Cu", 200 * UM, two, 3U);
    CHECK(mt_open(), "open a pair with a short circuit");
    mt_expect(mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 100 * UM, 200 * UM), CP_OBL_FAIL, 0, 0);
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

/* Two traces from pad to pad with a middle distance of 0.5 mm at the left end, and this much more
 * at the right end. */
static int64_t open_length(int32_t more)
{
    const CpBoardPoint one[2] = {{10 * MM, 10 * MM}, {30 * MM, 10 * MM}};
    const CpBoardPoint two[2] = {{10 * MM, 10500 * UM}, {30 * MM, 10500 * UM + more}};
    mt_board();
    port("J1", one[0], two[0]);
    port("U1", one[1], two[1]);
    path("P", "F.Cu", 200 * UM, one, 2U);
    path("N", "F.Cu", 200 * UM, two, 2U);
    CHECK(mt_open(), "open two traces that are almost parallel");
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 250 * UM, 400 * UM);
    mt_expect(gap, CP_OBL_PASS, more < 0 ? 300 * UM + more : 300 * UM, 1);
    return mt_judge(mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 1 * MM))
        ->measured.high;
}

/* KiCad 10.0.9 takes two tracks as coupled only if their middle lines do not meet within 2.147 m
 * of the origin of the board. These lines meet at x = 10 mm - 0.5 mm x 20 mm / more. */
static void test_lines_that_meet(void)
{
    CHECK(open_length(0) == 0, "parallel lines");
    CHECK(open_length(4600) == 0, "the lines meet at -2.164 m");
    CHECK(open_length(4700) == 20 * MM + 1, "the lines meet at -2.118 m");
    CHECK(open_length(-4700) == 20 * MM + 1, "the lines meet at 2.138 m");
    CHECK(open_length(-4650) == 0, "the lines meet at 2.161 m");
}

/* KiCad 10.0.9 rounds the middle of an arc, here to 100 nm. It gives 4472215 nm for this pair, and
 * the two slopes have only 4472136 nm. */
static void test_arcs_with_other_middles(void)
{
    static const CpBoardPoint one[2][3] = {
        {{23493770, 18848435}, {25493770, 17848435}, {27493770, 17848435}},
        {{29937581, 20292246}, {29937581, 22292246}, {28937581, 24292246}}};
    static const CpBoardPoint two[2][3] = {
        {{23493770, 16348435}, {25493770, 17348435}, {27493770, 17348435}},
        {{30437581, 20292246}, {30437581, 22292246}, {31437581, 24292246}}};
    mt_board();
    port("J1", one[0][0], two[0][0]);
    port("U1", one[1][2], two[1][2]);
    for (int i = 0; i < 2; ++i) {
        path("P", "F.Cu", 200 * UM, one[i], 3U);
        path("N", "F.Cu", 200 * UM, two[i], 3U);
    }
    mt_add("(arc (start 27.493770 17.848435) (mid 29.221805 18.564211) (end 29.937581 20.292246)"
           " (width 0.2) (layer \"F.Cu\") (net \"P\") (uuid arc1))\n");
    mt_add("(arc (start 27.493770 17.348435) (mid 29.575359 18.210657) (end 30.437581 20.292246)"
           " (width 0.2) (layer \"F.Cu\") (net \"N\") (uuid arc2))\n");
    CHECK(mt_open(), "open a pair with arcs that are not on round coordinates");
    const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N", -1, 4472200);
    mt_expect(open, CP_OBL_FAIL, 4472215, 4);
    CHECK(mt_judge(open)->measured.error <= 12, "the error of the length");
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

/* A bend of 90 degrees with 0.2 mm between the traces before and behind it. Each trace has an arc, or
 * this number of tracks. */
typedef struct {
    double radius[2]; /* Of the outer trace P and of the inner trace N. */
    uint32_t tracks[2];
    double gap;       /* In the middle of the bend. */
    bool same;        /* The gap is the same everywhere. */
} Bend;

static void bend_line(const Bend *bend, uint32_t line)
{
    const char *net = line == 0U ? "P" : "N";
    const double radius = bend->radius[line];
    const double side = line == 0U ? 0.4 : 0.0;
    const double x = 30.0 + side - radius;
    const double y = 20.0 - side + radius;
    const uint32_t count = bend->tracks[line];
    CpBoardPoint last = {10 * MM, (int32_t)lround((20.0 - side) * 1e6)};
    for (uint32_t i = 0U; i <= count; ++i) {
        const double angle = 1.5707963267948966 * (double)i / (double)(count > 0U ? count : 1U);
        const CpBoardPoint next = {(int32_t)lround((x + radius * sin(angle)) * 1e6),
                                   (int32_t)lround((y - radius * cos(angle)) * 1e6)};
        mt_track("F.Cu", last, next, 200 * UM, net);
        last = next;
    }
    if (count == 0U) {
        mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width 0.2)"
               " (layer \"F.Cu\") (net \"%s\") (uuid bend%u))\n",
               x, y - radius, x + radius * sqrt(0.5), y - radius * sqrt(0.5), x + radius, y, net,
               (unsigned)line);
        last = (CpBoardPoint){(int32_t)lround((x + radius) * 1e6), (int32_t)lround(y * 1e6)};
    }
    mt_track("F.Cu", last, (CpBoardPoint){last.x, 40 * MM}, 200 * UM, net);
}

/* In a bend, each trace can have its own radius and its own number of tracks. The gap is then not that
 * of the straight parts, and a result must not say so. */
static void test_gap_in_bend(void)
{
    static const Bend bends[] = {
        {{3.4, 3.0}, {0U, 0U}, 0.2, true},     {{3.0, 3.0}, {0U, 0U}, 0.366, false},
        {{3.6, 3.0}, {0U, 0U}, 0.117, false},  {{3.0, 3.0}, {18U, 18U}, 0.366, false},
        {{3.0, 3.0}, {17U, 18U}, 0.366, false}, {{3.4, 3.0}, {17U, 18U}, 0.2, true},
        {{3.4, 3.0}, {0U, 18U}, 0.2, true},    {{3.0, 3.0}, {0U, 18U}, 0.366, false},
        {{3.0, 3.4}, {31U, 3U}, 0.53, false},  {{1.0, 0.7}, {0U, 0U}, 0.241, false}};
    const CpBoardBox full = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 180 * UM, 220 * UM);
    uint32_t ohm = 0U;
    for (size_t i = 0U; i < sizeof bends / sizeof bends[0]; ++i) {
        mt_again();
        port("J1", (CpBoardPoint){10 * MM, 19600 * UM}, (CpBoardPoint){10 * MM, 20 * MM});
        port("U1", (CpBoardPoint){30400 * UM, 40 * MM}, (CpBoardPoint){30 * MM, 40 * MM});
        bend_line(&bends[i], 0U);
        bend_line(&bends[i], 1U);
        mt_plane("GND", "In1.Cu", full, NULL, 0U);
        CHECK(mt_open(), "open a pair with a bend");
        const CpOblState state = mt_judge(gap)->state;
        const bool good = bends[i].same ? state == CP_OBL_PASS : state != CP_OBL_PASS;
        if (!good) {
            CHECK(false, "the gap in the bend");
            printf("     bend %u: state %d, %s\n", (unsigned)i, (int)state,
                   mt_answer(gap)->note);
        }
        if (i == 0U) {
            const uint32_t first = mt_obligation(CP_OBL_IMPEDANCE_DIFFERENTIAL, "S:=P S:=N R:=GND",
                                                 1 * (int64_t)CP_OBL_SCALE,
                                                 1000 * (int64_t)CP_OBL_SCALE);
            const int64_t value = mt_judge(first)->measured.low;
            CHECK(mt_judge(first)->state == CP_OBL_PASS && value > 0, "the impedance of the pair");
            ohm = mt_obligation(CP_OBL_IMPEDANCE_DIFFERENTIAL, "S:=P S:=N R:=GND",
                                value / 100 * 90, value / 100 * 110);
        }
        /* The last bend has a known gap everywhere, and its effect on the impedance is small. */
        if ((mt_judge(ohm)->state == CP_OBL_PASS) != (bends[i].same || i == 9U)) {
            CHECK(false, "the impedance in the bend");
            printf("     bend %u: %s\n", (unsigned)i, mt_answer(ohm)->note);
        }
    }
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

/* A track of P is 1 mm wide, and N has the correct width. The next track of P starts at this
 * distance from the middle line of the wide one. With a bridge, a short track is between them. */
static void wide_pair(int32_t offset, bool bridge)
{
    const int32_t y = 10 * MM + offset;
    port("J1", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM, 14 * MM});
    port("U1", (CpBoardPoint){40 * MM, y}, (CpBoardPoint){40 * MM, 14 * MM});
    mt_add("(segment (start 10 10) (end 20 10) (width 1) (layer \"F.Cu\") (net \"P\")"
           " (uuid neck1))\n");
    mt_track("F.Cu", (CpBoardPoint){20 * MM, y}, (CpBoardPoint){40 * MM, y}, 200 * UM, "P");
    if (bridge) {
        mt_track("F.Cu", (CpBoardPoint){20 * MM, 10 * MM}, (CpBoardPoint){20 * MM, y}, 200 * UM,
                 "P");
    }
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 14 * MM}, (CpBoardPoint){40 * MM, 14 * MM}, 200 * UM,
             "N");
}

/* A narrower track must not lose the next track. As in KiCad, the copper of the two must touch. */
static void test_width_that_connects(void)
{
    static const int32_t offsets[] = {90, 180, 210, 350, 590};
    for (size_t i = 0U; i < 2U * sizeof offsets / sizeof offsets[0]; ++i) {
        const int32_t offset = offsets[i / 2U] * UM;
        const bool bridge = (bool)(i % 2U == 1U);
        mt_board();
        wide_pair(offset, bridge);
        CHECK(mt_open(), "open a pair with a wide track");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_WIDTH, "S:=P S:=N", 180 * UM, 220 * UM);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "too wide");
        CHECK(fix_has(item, "neck1", 200 * UM) == (bridge || offset < 200 * UM),
              "the fix keeps the next track");
        if (mt_fix(item)[0] != '\0') {
            CHECK(mt_open_fixed(item), "do the fix");
            mt_expect(item, CP_OBL_PASS, 200 * UM, 0);
        }
    }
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

/* The answer after an edit is that of a new measurement, also its counts: another signal that is
 * farther away than the nearest one goes to the layer of the pair and back. */
static void test_spacing_after_edits(void)
{
    static const char *const layers[] = {"In1.Cu", "F.Cu", "In1.Cu"};
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_PAIR_SPACING, "S:=P S:=N", 100 * UM, -1);
    for (uint32_t i = 0U; i < 3U; ++i) {
        mt_again();
        straight_pair(150 * UM);
        /* 0.4 mm and 0.2 mm from the first pad of P. */
        mt_track(layers[i], (CpBoardPoint){9250 * UM, 9200 * UM},
                 (CpBoardPoint){9250 * UM, 9800 * UM}, 200 * UM, "Z");
        mt_track("F.Cu", (CpBoardPoint){10 * MM, 8950 * UM}, (CpBoardPoint){12 * MM, 8950 * UM},
                 200 * UM, "Y");
        CHECK(mt_open(), "open a pair with two signals");
        mt_expect(item, CP_OBL_PASS, 200 * UM, 2);
        CHECK(mt_judge(item)->measured.examined == 16U, "two nets, ten tracks and four pads");
    }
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

/* A pair with capacitors in series: from U1 to the capacitors, the two traces are straight, and
 * from there to J1 they come together. The capacitor of N1 is at another place in x. */
static void series_pair(int32_t apart, int32_t stagger)
{
    const int32_t top = 20 * MM;
    const int32_t low = top + 200 * UM + apart;
    const int32_t near = top + (200 * UM + apart) / 2;
    const CpBoardPoint one[] = {{20800 * UM, top}, {24 * MM, top}, {25 * MM, near - 200 * UM},
                                {47 * MM, near - 200 * UM}, {48 * MM, top}, {50 * MM, top}};
    const CpBoardPoint two[] = {{20800 * UM - stagger, low}, {24 * MM, low},
                                {25 * MM, near + 200 * UM}, {47 * MM, near + 200 * UM},
                                {48 * MM, low}, {50 * MM, low}};
    mt_two_pads("C1", "100n", (CpBoardPoint){20 * MM, top}, 0, "P1", "P2");
    mt_two_pads("C2", "100n", (CpBoardPoint){20 * MM - stagger, low}, 0, "N1", "N2");
    mt_two_pads("R1", "50", (CpBoardPoint){10 * MM, top}, 0, "A", "P1");
    mt_two_pads("R2", "50", (CpBoardPoint){10 * MM, low}, 0, "B", "N1");
    mt_two_pads("R3", "50", (CpBoardPoint){50800 * UM, top}, 0, "P2", "C");
    mt_two_pads("R4", "50", (CpBoardPoint){50800 * UM, low}, 0, "N2", "D");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, top}, (CpBoardPoint){19200 * UM, top}, 200 * UM,
             "P1");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, low}, (CpBoardPoint){19200 * UM - stagger, low},
             200 * UM, "N1");
    path("P2", "F.Cu", 200 * UM, one, 6U);
    path("N2", "F.Cu", 200 * UM, two, 6U);
}

/* The straight part from the pads is the only one between U1 and the capacitors, so it counts. The
 * parts from the capacitors and to J1 do not count, because their nets have another part. With the
 * capacitors at different places, P1 is also beside N2, but these two are no section. */
static void test_gap_of_sections(void)
{
    static const int32_t staggers[] = {0, 3 * MM};
    const char *objects = "S1:=P1 S1:=P2 S2:=N1 S2:=N2";
    for (int32_t apart = 1 * MM; apart <= 2 * MM; apart += 500 * UM) {
        for (size_t i = 0U; i < 2U; ++i) {
            const int64_t slope = llround(hypot(1e6, (double)apart / 2.0 - 1e5));
            mt_board();
            series_pair(apart, staggers[i]);
            CHECK(mt_open(), "open a pair with capacitors");
            const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, objects, 150 * UM, 250 * UM);
            CHECK(mt_judge(gap)->state == CP_OBL_FAIL, "the gap before the capacitors counts");
            CHECK(mt_judge(gap)->measured.low == 200 * UM, "the gap behind the capacitors");
            CHECK(mt_judge(gap)->measured.high == apart, "the gap before the capacitors");
            CHECK(mt_place_near(gap, (CpBoardPoint){25 * MM, 20100 * UM + apart / 2}, 1000),
                  "the first place is the smaller gap");
            const uint32_t open = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, objects, -1,
                                                12 * MM);
            /* P1 is without N1 where its capacitor is nearer. */
            const int64_t pads = 5200 * UM + 2 * slope;
            mt_expect(open, CP_OBL_PASS, pads + staggers[i], 2);
        }
    }
}

/* A part of P is a line of copper shapes, or a zone, that is no track. Its width and its distance
 * to N are not measured. A teardrop is only a part of the end of a track. */
static void test_areas_in_pair(void)
{
    static const char *const others[] = {
        "(gr_line (start 25 20) (end 35 20) (stroke (width 0.1) (type solid)) (layer \"F.Cu\")"
        " (net \"P\") (uuid more))\n",
        "(zone (net \"P\") (layer \"F.Cu\") (uuid more) (hatch edge 0.5) (connect_pads"
        " (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
        " (thermal_bridge_width 0.3)) (polygon (pts (xy 24 19.5) (xy 36 19.5) (xy 36 20.5)"
        " (xy 24 20.5))) (filled_polygon (layer \"F.Cu\") (pts (xy 24 19.5) (xy 36 19.5)"
        " (xy 36 20.5) (xy 24 20.5))))\n",
        "(zone (net \"P\") (layer \"F.Cu\") (uuid more) (attr (teardrop (type padvia)))"
        " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.2) (fill yes"
        " (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts (xy 10 19.8) (xy 11 19.9)"
        " (xy 11 20.1) (xy 10 20.2))) (filled_polygon (layer \"F.Cu\") (pts (xy 10 19.8)"
        " (xy 11 19.9) (xy 11 20.1) (xy 10 20.2))))\n"
        "(segment (start 25 20) (end 35 20) (width 0.3) (layer \"F.Cu\") (net \"P\")"
        " (uuid last))\n"};
    static const CpOblRuleId rules[] = {CP_OBL_PAIR_WIDTH, CP_OBL_PAIR_GAP,
                                        CP_OBL_PAIR_UNCOUPLED_LENGTH};
    static const int64_t limits[] = {350 * UM, 1200 * UM, 11 * MM};
    for (size_t i = 0U; i < 9U; ++i) {
        const size_t rule = i % 3U;
        mt_board();
        port("J1", (CpBoardPoint){10 * MM, 20 * MM}, (CpBoardPoint){10 * MM, 21400 * UM});
        port("U1", (CpBoardPoint){50 * MM, 20 * MM}, (CpBoardPoint){50 * MM, 21400 * UM});
        mt_track("F.Cu", (CpBoardPoint){10 * MM, 20 * MM}, (CpBoardPoint){25 * MM, 20 * MM},
                 300 * UM, "P");
        mt_track("F.Cu", (CpBoardPoint){35 * MM, 20 * MM}, (CpBoardPoint){50 * MM, 20 * MM},
                 300 * UM, "P");
        mt_track("F.Cu", (CpBoardPoint){10 * MM, 21400 * UM}, (CpBoardPoint){50 * MM, 21400 * UM},
                 300 * UM, "N");
        mt_add("%s", others[i / 3U]);
        CHECK(mt_open(), "open a pair with other copper");
        const uint32_t item = mt_obligation(rules[rule], "S:=P S:=N", -1, limits[rule]);
        CHECK(mt_judge(item)->state == (i < 6U ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "the other copper is not compared");
        CHECK(i >= 6U || mt_judge(item)->measured.skipped == 1U, "one skipped object");
        CHECK(i >= 6U || mt_note_has(item, "The trace has 1 zone or shape without a middle line"),
              "the reason");
        const uint32_t tight = mt_obligation(rules[rule], "S:=P S:=N", -1, 10);
        CHECK(i == 8U || mt_judge(tight)->state == CP_OBL_FAIL, "a violation is still certain");
    }
}

/* The middle line of a pair that goes to the right, back on a slope, and to the right again. */
typedef struct {
    double x[36];
    double y[36];
    uint32_t count;
} BackWay;

/* A corner from the direction at to the direction at + turn: a point, or a curve of tracks. */
static void way_corner(BackWay *way, double x, double y, const double angles[2], uint32_t steps)
{
    const double radius = 300.0 * UM;
    const double turn = angles[1] - angles[0];
    const double side = turn > 0.0 ? 1.0 : -1.0;
    const double away = steps > 0U ? radius * fabs(tan(turn / 2.0)) : 0.0;
    const double middle[2] = {x - away * cos(angles[0]) - side * radius * sin(angles[0]),
                              y - away * sin(angles[0]) + side * radius * cos(angles[0])};
    for (uint32_t i = 0U; i <= steps; ++i) {
        const double at = angles[0] + (steps > 0U ? turn * (double)i / (double)steps : 0.0);
        way->x[way->count] = steps > 0U ? middle[0] + side * radius * sin(at) : x;
        way->y[way->count] = steps > 0U ? middle[1] - side * radius * cos(at) : y;
        way->count++;
    }
}

/* The point beside the middle line, on both of its neighbour lines. */
static CpBoardPoint beside_way(const BackWay *way, uint32_t at, double side)
{
    const uint32_t before = at == 0U ? 0U : at - 1U;
    const uint32_t after = at + 1U == way->count ? at - 1U : at;
    const double one = atan2(way->y[before + 1U] - way->y[before],
                             way->x[before + 1U] - way->x[before]);
    const double two = atan2(way->y[after + 1U] - way->y[after],
                             way->x[after + 1U] - way->x[after]);
    const double half = remainder(two - one, 2.0 * acos(-1.0)) / 2.0;
    const CpBoardPoint point = {
        (int32_t)lround(way->x[at] + side * sin(one + half) / cos(half)),
        (int32_t)lround(way->y[at] - side * cos(one + half) / cos(half))};
    return point;
}

/* At the turn, a piece of the first part is opposite to a piece of the last part, but the slope is
 * between them. The gap there is up to 9.5 mm and is no gap of the pair. */
static void test_way_back(void)
{
    static const double lows[] = {30e6, 22e6, 25e6};
    static const uint32_t steps[] = {0U, 0U, 14U};
    for (uint32_t i = 0U; i < 3U; ++i) {
        BackWay way = {{12e6}, {20e6}, 1U};
        const double slope = atan2(lows[i] - 20e6, -12e6);
        way_corner(&way, 40e6, 20e6, (const double[2]){0.0, slope}, steps[i]);
        way_corner(&way, 28e6, lows[i], (const double[2]){slope, 0.0}, steps[i]);
        way.x[way.count] = 58e6;
        way.y[way.count] = lows[i];
        way.count++;
        mt_board();
        for (uint32_t line = 0U; line < 2U; ++line) {
            const double side = line == 0U ? 175.0 * UM : -175.0 * UM;
            CpBoardPoint points[38];
            points[0] = beside_way(&way, 0U, side);
            points[0].x = 10 * MM;
            points[0].y += line == 0U ? -400 * UM : 400 * UM;
            for (uint32_t k = 0U; k < way.count; ++k) {
                points[k + 1U] = beside_way(&way, k, side);
            }
            points[way.count + 1U] = points[way.count];
            points[way.count + 1U].x = 60 * MM;
            points[way.count + 1U].y += line == 0U ? -400 * UM : 400 * UM;
            path(line == 0U ? "P" : "N", "F.Cu", 150 * UM, points, way.count + 2U);
            arc_pad(line == 0U ? "J1" : "J2", points[0], line == 0U ? "P" : "N");
            arc_pad(line == 0U ? "U1" : "U2", points[way.count + 1U], line == 0U ? "P" : "N");
        }
        CHECK(mt_open(), "open a pair that goes back on a slope");
        const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, "S:=P S:=N", 195 * UM, 205 * UM);
        /* At such a sharp turn, the outer trace is alone for more than 5 times the distance. So the gap
         * is not known everywhere, but it is no violation. */
        CHECK(mt_judge(gap)->state != CP_OBL_FAIL && mt_judge(gap)->measured.high <= 201 * UM,
              "only the gap beside each other");
    }
}

/* The same between two arcs with the radii 5 mm and 3 mm: a track of the outer net goes back from
 * the end of its arc, between the two. */
static void test_slope_between_arcs(void)
{
    static const char *const orders[2] = {"S:=P S:=N", "S:=N S:=P"};
    for (uint32_t i = 0U; i < 4U; ++i) {
        const bool slope = (bool)(i % 2U == 1U);
        mt_board();
        arc_pad("J1", (CpBoardPoint){20 * MM, 15 * MM}, "P");
        arc_pad("U1", slope ? (CpBoardPoint){20 * MM, 16 * MM} : (CpBoardPoint){25 * MM, 20 * MM},
                "P");
        arc_pad("J2", (CpBoardPoint){20 * MM, 17 * MM}, "N");
        arc_pad("U2", (CpBoardPoint){23 * MM, 20 * MM}, "N");
        mt_add("(arc (start 20 15) (mid 23.535534 16.464466) (end 25 20) (width 0.2)"
               " (layer \"F.Cu\") (net \"P\") (uuid arc1))\n"
               "(arc (start 20 17) (mid 22.12132 17.87868) (end 23 20) (width 0.2)"
               " (layer \"F.Cu\") (net \"N\") (uuid arc2))\n");
        if (slope) {
            mt_track("F.Cu", (CpBoardPoint){25 * MM, 20 * MM}, (CpBoardPoint){20 * MM, 16 * MM},
                     200 * UM, "P");
        }
        CHECK(mt_open(), "open a pair of arcs");
        const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, orders[i / 2U], 1 * MM, 2 * MM);
        if (slope) {
            CHECK(!mt_judge(gap)->measured.has_value, "the slope is between the arcs");
        } else {
            mt_expect(gap, CP_OBL_PASS, 1800 * UM, 2);
        }
    }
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
    test_open_arcs();
    test_gap_of_arcs_at_pads();
    test_lines_that_meet();
    test_arcs_with_other_middles();
    test_gap_of_overlap();
    test_no_parallel_part();
    test_corner();
    test_curve_of_tracks();
    test_gap_in_bend();
    test_meander();
    test_both_sides();
    test_width();
    test_width_of_two();
    test_width_without_space();
    test_width_that_connects();
    test_vias();
    test_vias_of_pins();
    test_spacing();
    test_spacing_after_edits();
    test_spacing_of_layers();
    test_ranks();
    test_gap_of_sections();
    test_areas_in_pair();
    test_way_back();
    test_slope_between_arcs();
    test_not_routed();
}
