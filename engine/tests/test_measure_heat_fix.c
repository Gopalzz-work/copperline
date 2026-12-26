#include "test_measure_current.h"
#include <math.h>
#include <string.h>

/* The fixes for a thermal pad with too few vias, and the shapes that a pad can have. Areas are
 * in square millimetres. */

static const CpBoardPoint middle = {30 * MM, 30 * MM};
static const CpBoardBox full = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
static const int64_t full_area = (int64_t)7644 * MM;

/* U1 has one pad with this shape on the top side. */
static void one_pad(const char *shape)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 30 30)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"9\" smd %s (layers \"F.Cu\" \"F.Mask\") (net \"GND\") (uuid U1_9)))\n", shape);
}

/* ---- Fixes --------------------------------------------------------------------------------- */

static const char *const square = "rect (at 0 0) (size 4 4)";

/* The tracks and vias of the test, with a plane and U1. The foreign track is on the bottom. */
static bool open_board(const char *shape, bool foreign)
{
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    one_pad(shape);
    ct_write();
    if (foreign) {
        mt_track("B.Cu", ct_at(10.0, 30.0), ct_at(50.0, 30.0), 3 * MM, "SIG");
    }
    return mt_open();
}

static void start(void)
{
    mt_board();
    ct_clear();
    ct_net("GND");
}

/* V1 is far away and gives only the size. V2 has a track, and V3 is in the pad already. */
static void test_new_vias(void)
{
    start();
    ct_via("V1", ct_at(60.0, 60.0));
    ct_via("V2", ct_at(32.5, 30.0));
    ct_via("V3", middle);
    ct_track("T1", "F.Cu", ct_at(32.5, 30.0), ct_at(40.0, 30.0), 0.3);
    CHECK(open_board(square, false), "open the board");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 5 * MM, -1);
    mt_expect(vias, CP_OBL_FAIL, 1 * MM, 0);
    CpBoardPoint to = {0, 0};
    CHECK(!mt_fix_move(vias, "V2", &to), "a via with a track does not move");
    CHECK(mt_predicted(vias) == 5 * MM && ct_fix(vias) == 4U, "four new vias");
    mt_again();
    CHECK(open_board(square, false), "open the board with the edits");
    mt_expect(vias, CP_OBL_PASS, 5 * MM, 0);
}

/* A track of another net crosses below the pad. The vias stay beside it. */
static void test_foreign_track(void)
{
    start();
    ct_via("V1", ct_at(60.0, 60.0));
    CHECK(open_board(square, true), "open the board");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1);
    /* The edge of the track is 1.5 mm from the center. The pad ends at 2 mm, so there is no
     * space for a via of 0.6 mm. */
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    CHECK(mt_fix(vias)[0] == '\0', "no fix without space");
    mt_again();
    CHECK(open_board("rect (at 0 0 90) (size 8 4)", true), "open the board with a larger pad");
    CHECK(ct_fix(vias) == 4U, "four vias beside the track");
    mt_again();
    CHECK(open_board("rect (at 0 0 90) (size 8 4)", true), "open the board with the edits");
    mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
}

/* The pad has place for four vias of 0.6 mm. */
static void test_small_pad(void)
{
    static const char *const small = "rect (at 0 0) (size 1.5 1.5)";
    start();
    ct_via("V1", ct_at(60.0, 60.0));
    CHECK(open_board(small, false), "open the board");
    const uint32_t many = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 5 * MM, -1);
    const uint32_t four = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.9", 4 * MM, -1);
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1",
                                           (int64_t)7000 * MM, -1);
    const uint32_t large = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9",
                                         (int64_t)8000 * MM, -1);
    CHECK(mt_fix(many)[0] == '\0', "no fix for five vias");
    CHECK(mt_fix(large)[0] == '\0', "no fix for a plane that is too small");
    CHECK(mt_predicted(contact) == full_area, "one via reaches the plane");
    CHECK(ct_fix(four) == 4U, "four vias");
    mt_again();
    CHECK(open_board(small, false), "open the board with the edits");
    mt_expect(four, CP_OBL_PASS, 4 * MM, 0);
    mt_expect(contact, CP_OBL_PASS, full_area, 0);
}

/* The plane ends below the pad. The new vias must be completely in it: a via at its edge makes
 * the area larger, and one beside it does not count. */
static void test_edge_of_plane(void)
{
    static const double edges[2] = {30.25, 30.8};
    for (int i = 0; i < 2; ++i) {
        const CpBoardBox half = ct_box(1.0, 1.0, edges[i], 79.0);
        const int64_t area = (int64_t)llround((edges[i] - 1.0) * 78.0 * 1e6);
        start();
        ct_via("V1", ct_at(20.0, 60.0));
        uint32_t vias = 0U;
        uint32_t contact = 0U;
        for (int k = 0; k < 2; ++k) {
            if (k == 1) {
                CHECK(ct_fix(vias) == 4U, "four new vias");
                mt_again();
            }
            mt_plane("GND", "In1.Cu", half, NULL, 0U);
            one_pad(square);
            ct_write();
            CHECK(mt_open(), "open the board");
            if (k == 0) {
                vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1);
                contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", 100 * MM, -1);
                CHECK(mt_predicted(contact) == area, "the predicted area");
            }
        }
        mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
        mt_expect(contact, CP_OBL_PASS, area, 0);
    }
}

/* One via goes to the center of the pad. A locked via beside the pad does not move. */
static void test_locked_via(void)
{
    start();
    mt_add("(via (at 33 30) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (locked yes)"
           " (net \"GND\") (uuid V1))\n");
    CHECK(open_board(square, false), "open the board with a locked via");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 1 * MM, -1);
    CHECK(strstr(mt_fix(vias), "\"edit\":\"create\"") != NULL
          && strstr(mt_fix(vias), "\"x_nm\":30000000,\"y_nm\":30000000") != NULL,
          "a new via in the center");
}

static uint32_t count_of(const char *text, const char *word)
{
    uint32_t count = 0U;
    for (const char *at = strstr(text, word); at != NULL; at = strstr(at + 1, word)) {
        count++;
    }
    return count;
}

/* Vias beside the pad. V1 is at x = 33 mm. The pour on the top has the pad C1.1 in it. */
typedef struct {
    const char *what;
    double pad;       /* The position of C1. Its first pad is 0.8 mm to the left. */
    double pour;      /* The left edge of the pour, or 0 without one. */
    double second;    /* The position of V2, or 0. */
    int wanted;
    uint32_t moves;   /* The other vias of the fix are new. */
    bool blind;       /* V1 goes only to In1.Cu. */
} BesideCase;

/* A via that connects a pad or a pour with the plane stays, and the fix has a new via. */
static void test_via_that_connects(void)
{
    static const BesideCase cases[8] = {
        {"only a plane", 60.0, 0.0, 0.0, 1, 1U, false},
        {"the only via of a pour", 36.0, 32.4, 0.0, 1, 0U, false},
        {"a pour with another via", 36.0, 32.4, 34.6, 1, 1U, false},
        {"one of two vias can move", 36.0, 32.4, 33.8, 2, 1U, false},
        {"the edge of the pour is in the via", 36.0, 32.9, 34.6, 1, 0U, false},
        {"a pad touches the via", 34.4, 0.0, 0.0, 1, 0U, false},
        {"no copper touches the via", 34.55, 0.0, 0.0, 1, 1U, false},
        {"a blind via", 60.0, 0.0, 0.0, 1, 0U, true}};
    for (int i = 0; i < 8; ++i) {
        const BesideCase *now = &cases[i];
        start();
        ct_via("V9", ct_at(70.0, 60.0));
        mt_two_pads("C1", "100n", ct_at(now->pad, 30.0), 0, "GND", "VDD");
        if (now->blind) {
            mt_add("(via blind (at 33 30) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
                   " (net \"GND\") (uuid V1))\n");
        } else {
            ct_via("V1", ct_at(33.0, 30.0));
        }
        if (now->second > 0.0) {
            ct_via("V2", ct_at(now->second, 30.0));
        }
        if (now->pour > 0.0) {
            mt_plane("GND", "F.Cu", ct_box(now->pour, 29.0, 35.5, 31.0), NULL, 0U);
        }
        CHECK(open_board(square, false), "open the board");
        const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", now->wanted * MM, -1);
        const char *fix = mt_fix(vias);
        CHECK(count_of(fix, "\"edit\":\"move\"") == now->moves
              && count_of(fix, "\"edit\":") == (uint32_t)now->wanted, now->what);
    }
}

/* Without a plane or a via that gives a size, there is no fix. */
static void test_no_fix(void)
{
    start();
    ct_via("V1", ct_at(60.0, 60.0));
    one_pad(square);
    ct_write();
    CHECK(mt_open(), "open the board without a plane");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1);
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    CHECK(mt_fix(vias)[0] == '\0', "no fix without a plane");
    mt_again();
    ct_clear();
    CHECK(open_board(square, false), "open the board without a via");
    CHECK(mt_fix(vias)[0] == '\0', "no fix without a size");
}

void test_heat_fix(void)
{
    test_new_vias();
    test_foreign_track();
    test_small_pad();
    test_edge_of_plane();
    test_locked_via();
    test_via_that_connects();
    test_no_fix();
}

/* ---- Shapes of pads ------------------------------------------------------------------------- */

/* A gap of 2 mm in a wall. The width of the pad decides whether the copper behind counts. */
typedef struct {
    const char *shape;
    int64_t area;
    bool wide; /* The pad is wider than the gap. */
} PadCase;

static void test_width_of_pad(void)
{
    static const PadCase cases[5] = {
        {"rect (at 0 0) (size 5 1.9)", 9500000, false},
        {"rect (at 0 0 37) (size 2.1 5)", 10500000, true},
        {"custom (at 0 0) (size 1 1) (options (clearance outline) (anchor rect))"
         " (primitives (gr_poly (pts (xy -2.5 -0.95) (xy 2.5 -0.95) (xy 2.5 0.95)"
         " (xy -2.5 0.95)) (width 0) (fill yes)))", 9500000, false},
        {"custom (at 0 0 37) (size 1 1) (options (clearance outline) (anchor rect))"
         " (primitives (gr_poly (pts (xy -2.5 -1.05) (xy 2.5 -1.05) (xy 2.5 1.05)"
         " (xy -2.5 1.05)) (width 0) (fill yes)))", 10500000, true},
        /* An "L" with sides of 1.6 mm in a box of 5 mm. Its largest circle is 1.87 mm wide. */
        {"custom (at 0 0) (size 1 1) (options (clearance outline) (anchor rect))"
         " (primitives (gr_poly (pts (xy -0.8 -4.2) (xy 0.8 -4.2) (xy 0.8 -0.8)"
         " (xy 4.2 -0.8) (xy 4.2 0.8) (xy -0.8 0.8)) (width 0) (fill yes)))",
         13440000, false}};
    const CpBoardBox walls[2] = {ct_box(40.0, 1.0, 41.0, 29.0), ct_box(40.0, 31.0, 41.0, 79.0)};
    for (int i = 0; i < 5; ++i) {
        mt_board();
        one_pad(cases[i].shape);
        mt_via("V1", middle, "GND");
        mt_plane("GND", "In1.Cu", full, walls, 2U);
        CHECK(mt_open(), "open the board");
        const uint32_t area = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1", 1 * MM, -1);
        const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1",
                                               (int64_t)4000 * MM, -1);
        mt_expect(area, CP_OBL_PASS, cases[i].area, 60);
        if (cases[i].wide) {
            /* 39 x 78 mm2. The neck is a line in the gap of 1 mm x 2 mm. */
            mt_expect(contact, CP_OBL_FAIL, (int64_t)3043 * MM, 1 * MM + 1);
        } else {
            mt_expect(contact, CP_OBL_PASS, full_area - (int64_t)76 * MM, 0);
        }
    }
}

/* The number is inside the stated error of the measurement. */
static bool is_near(uint32_t item, double area)
{
    const CpOblMeasurement *measured = &mt_judge(item)->measured;
    return (bool)(measured->has_value
                  && fabs((double)measured->low - area * 1e6) <= (double)measured->error);
}

/* The mesh of a round pad has straight lines, so it is a little too small. */
static void test_round_pad(void)
{
    static const double pi = 3.141592653589793;
    mt_board();
    ct_plated("J1", middle, 3.0, "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:J1", 7 * MM, -1);
    mt_expect(item, CP_OBL_PASS, (int64_t)llround(2.25 * pi * 1e6), 10000);
    CHECK(is_near(item, 2.25 * pi), "the area of a circle");
    CHECK(mt_judge(item)->measured.error < 11000, "a small error");
}

/* A zone with this outline, which is also its fill. */
static void zone(const char *points)
{
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid zone) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts %s))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts %s)))\n", points, points);
}

/* The corners of an area are narrower than the pad, but they are no necks. */
static void test_sharp_corners(void)
{
    mt_board();
    one_pad(square);
    mt_via("V1", middle, "GND");
    zone("(xy 10 10) (xy 50 10) (xy 30 60)");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", 950 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 1000 * MM, 20);
    CHECK(!mt_note_has(item, "neck"), "a corner is no neck");
    /* A round corner. The square of 1 mm at the corner has 0.22 mm2 without copper. */
    mt_again();
    one_pad(square);
    mt_via("V1", middle, "GND");
    zone("(xy 10 11) (xy 10.1 10.5) (xy 10.5 10.1) (xy 11 10) (xy 50 10) (xy 50 50) (xy 10 50)");
    CHECK(mt_open(), "open the board with a round corner");
    mt_expect(item, CP_OBL_PASS, (int64_t)1600 * MM - 220 * 1000, 0);
    CHECK(!mt_note_has(item, "neck"), "a round corner is no neck");
    /* All corners of this zone are at necks of 2 mm. Behind them are four other areas. */
    mt_again();
    one_pad(square);
    mt_via("V1", middle, "GND");
    zone("(xy 29 20) (xy 20 10) (xy 40 10) (xy 31 20) (xy 40 29) (xy 50 20) (xy 50 40)"
         " (xy 40 31) (xy 31 40) (xy 40 50) (xy 20 50) (xy 29 40) (xy 20 31) (xy 10 40)"
         " (xy 10 20) (xy 20 29)");
    CHECK(mt_open(), "open the board with four necks");
    /* A square of 20 mm without four triangles of 9 mm x 9 mm. */
    mt_expect(item, CP_OBL_FAIL, 238 * MM, 0);
    CHECK(mt_judge(item)->measured.place_count == 2U, "the pad and a neck");
}

void test_heat_pads(void)
{
    test_round_pad();
    test_sharp_corners();
    test_width_of_pad();
}
