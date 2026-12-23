#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_testing.h"

/* The own ground via of a capacitor and the width of its connections. The pads are 0.8 mm x
 * 0.9 mm, and their middle is 0.8 mm beside the middle of the part. */

enum {
    ROW = 24,      /* Capacitors in the random test. */
    WAY = 1200,    /* A way starts a little inside the edge of a pad: see CpGeomRim. */
    VIA_HALF = 300 * UM,
    PAD_HALF = 400 * UM
};

static const char *const ground_objects = "S:C1 R:=GND";

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint result = {x * UM, y * UM};
    return result;
}

static void ground_plane(const char *layer)
{
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    mt_plane("GND", layer, box, NULL, 0U);
}

/* ---- One capacitor -------------------------------------------------------------------- */

/* C1.2 ends at x = 21.2 mm. The way to a via at x is x - 21.2 - 0.3. */
static void one_capacitor(int32_t via_x)
{
    ground_plane("In1.Cu");
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(via_x, 20000), 500 * UM, "GND");
    mt_via("v1", at_um(via_x, 20000), "GND");
}

static void test_one(void)
{
    mt_board();
    one_capacitor(22500);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                        1500 * UM);
    mt_expect(item, CP_OBL_PASS, 1 * MM, WAY);
    CHECK(mt_note_has(item, " mm along the copper from its own ground via."), "the note");
    /* The via goes to a place 2.5 mm away. */
    mt_again();
    one_capacitor(24000);
    CHECK(mt_open(), "open the second board");
    mt_expect(item, CP_OBL_FAIL, 2500 * UM, WAY);
    CHECK(mt_place_near(item, at_um(20800, 20000), 10), "the place is the pad");
}

/* Without a plane, a via is no ground via. The same is true for one that reaches only a small
 * island of the plane. */
static void test_absent(void)
{
    const CpBoardBox ring[4] = {{{21 * MM, 18 * MM}, {24 * MM, 19 * MM}},
                                {{21 * MM, 21 * MM}, {24 * MM, 22 * MM}},
                                {{21 * MM, 18 * MM}, {22 * MM, 22 * MM}},
                                {{23 * MM, 18 * MM}, {24 * MM, 22 * MM}}};
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(22500, 20000), 500 * UM, "GND");
    mt_via("v1", at_um(22500, 20000), "GND");
    CHECK(mt_open(), "open the board without a plane");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                        1500 * UM);
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_note_has(item, "C1 has no own ground via."), "the note");
    mt_again();
    mt_plane("GND", "In1.Cu", box, ring, 4U);
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(22500, 20000), 500 * UM, "GND");
    mt_via("v1", at_um(22500, 20000), "GND");
    CHECK(mt_open(), "open the board with an island");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
}

/* The obligation without a ground net, and with a net that C1 does not have. */
static void test_other_net(void)
{
    mt_board();
    one_capacitor(22500);
    mt_two_pads("C2", "100n", at_um(50000, 20000), 0, "VDD", "OUT");
    CHECK(mt_open(), "open the board");
    const uint32_t none = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C2 R:=GND", -1,
                                        1500 * UM);
    CHECK(mt_judge(none)->state == CP_OBL_NOT_CHECKED, "a capacitor without a ground pad");
    CHECK(mt_note_has(none, "C2 has no pad on the ground net."), "the note names C2");
    const uint32_t both = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 S:C2 R:=GND", -1,
                                        1500 * UM);
    CHECK(mt_judge(both)->state == CP_OBL_NOT_CHECKED, "one of two was not compared");
    CHECK(mt_judge(both)->measured.examined == 1U && mt_judge(both)->measured.skipped == 1U,
          "the numbers of both");
}

/* ---- Pads on a plane and with a hole ------------------------------------------------------ */

static void test_on_plane(void)
{
    /* The top side is the only ground plane: no via is necessary. */
    mt_board();
    ground_plane("F.Cu");
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "GND", "GND");
    CHECK(mt_open(), "open the board with one plane");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                        1500 * UM);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, " is on the ground plane itself."), "the note");
    /* With a second plane, the capacitor needs a via to it. */
    mt_again();
    ground_plane("F.Cu");
    ground_plane("In1.Cu");
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "GND", "GND");
    CHECK(mt_open(), "open the board with two planes");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    /* A plated hole of the pad reaches the plane. */
    mt_again();
    ground_plane("In1.Cu");
    mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid C1) (at 20 20)\n"
           "(property \"Reference\" \"C1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at -2.5 0) (size 1.6 1.6) (drill 0.8) (layers \"*.Cu\")\n"
           " (net \"VDD\") (uuid C1_1))\n"
           "(pad \"2\" thru_hole circle (at 2.5 0) (size 1.6 1.6) (drill 0.8) (layers \"*.Cu\")\n"
           " (net \"GND\") (uuid C1_2)))\n");
    CHECK(mt_open(), "open the board with a part with holes");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* The via is in the pad of an IC, so the capacitor beside it does not get it. */
static void test_via_in_pad(void)
{
    mt_board();
    ground_plane("In1.Cu");
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_add("(footprint \"T:Q\" (layer \"F.Cu\") (uuid U1) (at 24 20)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U1_9)))\n");
    mt_track("F.Cu", at_um(20800, 20000), at_um(24000, 20000), 500 * UM, "GND");
    mt_via("v1", at_um(23500, 20000), "GND");
    mt_via("v2", at_um(24500, 20000), "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                        5 * MM);
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    mt_again();
    ground_plane("In1.Cu");
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_add("(footprint \"T:Q\" (layer \"F.Cu\") (uuid U1) (at 24 20)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U1_9)))\n");
    mt_track("F.Cu", at_um(20800, 20000), at_um(27000, 20000), 500 * UM, "GND");
    mt_via("v1", at_um(23500, 20000), "GND");
    mt_via("v2", at_um(27000, 20000), "GND");
    CHECK(mt_open(), "open the board with a via behind the pad");
    mt_expect(item, CP_OBL_FAIL, 5500 * UM, WAY);
}

/* ---- Which part gets a via -------------------------------------------------------------- */

typedef struct {
    int32_t x; /* In micrometres, on one wide trace. */
    char uuid[CP_OBL_UUID_CAP];
    int32_t distance; /* In micrometres, or -1 without a via. */
    bool used;
} Spot;

/* The simple form of the definition: all pairs, the shortest first. */
static void match(Spot *pads, size_t pad_count, Spot *vias, size_t via_count)
{
    for (size_t round = 0U; round < pad_count; ++round) {
        Spot *best[2] = {NULL, NULL};
        int32_t least = INT32_MAX;
        for (size_t i = 0U; i < pad_count * via_count; ++i) {
            Spot *pad = &pads[i / via_count];
            Spot *via = &vias[i % via_count];
            const int32_t apart = abs(pad->x - via->x) - (PAD_HALF + VIA_HALF) / UM;
            const int32_t distance = apart > 0 ? apart : 0;
            if (pad->used || via->used || distance > least) {
                continue;
            }
            int order = distance < least || best[0] == NULL ? -1 : strcmp(pad->uuid, best[0]->uuid);
            order = order == 0 && best[1] != NULL ? strcmp(via->uuid, best[1]->uuid) : order;
            if (order < 0) {
                best[0] = pad;
                best[1] = via;
                least = distance;
            }
        }
        if (best[0] != NULL && best[1] != NULL) {
            best[0]->used = true;
            best[1]->used = true;
            best[0]->distance = least;
        }
    }
}

static unsigned random_state = 1U;

static int32_t random_below(int32_t limit)
{
    random_state = random_state * 1103515245U + 12345U;
    return (int32_t)((random_state >> 16U) % (unsigned)limit);
}

/* Capacitors and vias on one trace. The straight distance is then the way along the copper.
 * The positions have a grid, so that some distances are the same. */
static void random_row(unsigned seed)
{
    static Spot pads[ROW];
    static Spot vias[ROW];
    static uint32_t items[ROW];
    const size_t via_count = 4U + (size_t)random_below(ROW - 4);
    mt_board();
    ground_plane("In1.Cu");
    mt_track("F.Cu", at_um(2000, 40000), at_um(98000, 40000), 900 * UM, "GND");
    for (size_t i = 0U; i < (size_t)ROW; ++i) {
        char name[16];
        /* The capacitor is turned by 90 degrees, so only pad 2 is on the trace. */
        (void)snprintf(name, sizeof name, "C%u", 100U + (unsigned)random_below(100) * 24U
                                                      + (unsigned)i);
        pads[i].x = 4000 + (int32_t)i * 3800 + 250 * random_below(8);
        pads[i].distance = -1;
        pads[i].used = false;
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f 40)\n"
               "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 -3) (size 0.8 0.9) (layers \"F.Cu\") (net \"VDD\")\n"
               " (uuid %s_1))\n"
               "(pad \"2\" smd rect (at 0 0) (size 0.8 0.9) (layers \"F.Cu\") (net \"GND\")\n"
               " (uuid %s_2)))\n", name, (double)pads[i].x / 1000.0, name, name, name);
        char text[40];
        (void)snprintf(text, sizeof text, "%s_2", name);
        mt_uuid(text, strlen(text), pads[i].uuid);
        (void)snprintf(text, sizeof text, "S:%s R:=GND", name);
        items[i] = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, text, -1, 90 * MM);
    }
    for (size_t i = 0U; i < via_count; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "v%u", (unsigned)random_below(1000) * 24U + (unsigned)i);
        vias[i].x = 3000 + 250 * random_below(376);
        vias[i].used = false;
        mt_uuid(name, strlen(name), vias[i].uuid);
        mt_via(name, at_um(vias[i].x, 40000), "GND");
        /* A via in a pad belongs to its part: keep the middle outside. */
        for (size_t k = 0U; k < (size_t)ROW; ++k) {
            vias[i].used = (bool)(vias[i].used || abs(vias[i].x - pads[k].x) <= PAD_HALF / UM);
        }
    }
    /* A via with its middle in a pad is the nearest one of this pad. */
    for (size_t i = 0U; i < via_count; ++i) {
        for (size_t k = 0U; vias[i].used && k < (size_t)ROW; ++k) {
            if (abs(vias[i].x - pads[k].x) <= PAD_HALF / UM) {
                pads[k].used = true;
                pads[k].distance = 0;
            }
        }
    }
    match(pads, (size_t)ROW, vias, via_count);
    CHECK(mt_open(), "open a random row");
    for (size_t i = 0U; i < (size_t)ROW; ++i) {
        const CpOblResult *result = mt_judge(items[i]);
        const int64_t wanted = (int64_t)pads[i].distance * UM;
        const bool same = pads[i].distance < 0 ? result->measured.absent
            : (bool)(result->measured.has_value && llabs(result->measured.low - wanted)
                                                              <= WAY);
        CHECK(same, "the via of the pad");
        if (!same) {
            printf("seed %u pad %u at %d: %lld, not %lld\n", seed, (unsigned)i, pads[i].x,
                   (long long)result->measured.low, (long long)wanted);
        }
    }
}

/* ---- The width of the connections -------------------------------------------------------- */

static const char *const thin_objects = "S:C1";

/* C1 with a track of this width from each pad to a via. */
static void with_tracks(int32_t width)
{
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(23000, 20000), width, "GND");
    mt_via("v1", at_um(23000, 20000), "GND");
    mt_track("F.Cu", at_um(19200, 20000), at_um(17000, 20000), 900 * UM, "VDD");
    mt_via("v2", at_um(17000, 20000), "VDD");
}

static void test_thin_track(void)
{
    static const struct {
        int32_t width;
        CpOblState state;
        int64_t count;
    } cases[] = {{250 * UM, CP_OBL_FAIL, 1},     {799 * UM, CP_OBL_FAIL, 1},
                 {800 * UM, CP_OBL_PASS, 0},     {900 * UM, CP_OBL_PASS, 0}};
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, thin_objects, -1, 0);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        with_tracks(cases[i].width);
        CHECK(mt_open(), "open the board");
        mt_expect(item, cases[i].state, cases[i].count * CP_OBL_SCALE, 0);
        CHECK(mt_judge(item)->measured.examined == 2U, "two pads");
    }
    mt_again();
    with_tracks(250 * UM);
    CHECK(mt_open(), "open the first board again");
    CHECK(mt_note_has(item, "The copper from C1.2 to a via of GND is 0.25 mm wide, and the pad"
                            " 0.8 mm."), "the note has both widths");
}

/* A pad of 0.8 mm x 0.9 mm at 40 mm, 40 mm in a zone on the top, with spokes of 0.25 mm. Each
 * bit of spokes is one: right, left, down, up. The via is at 45 mm. */
static void with_spokes(unsigned spokes, int32_t neck)
{
    enum { X = 40 * MM, Y = 40 * MM, HALF = 125 * UM, OUT_X = 700 * UM, OUT_Y = 750 * UM };
    CpBoardBox holes[10];
    size_t count = 0U;
    const CpBoardBox box = {{30 * MM, 30 * MM}, {50 * MM, 50 * MM}};
    const CpBoardBox corners[4] = {
        {{X + HALF, Y + HALF}, {X + OUT_X, Y + OUT_Y}},
        {{X - OUT_X, Y + HALF}, {X - HALF, Y + OUT_Y}},
        {{X + HALF, Y - OUT_Y}, {X + OUT_X, Y - HALF}},
        {{X - OUT_X, Y - OUT_Y}, {X - HALF, Y - HALF}}};
    const CpBoardBox closed[4] = {
        {{X + HALF, Y - HALF}, {X + OUT_X, Y + HALF}},
        {{X - OUT_X, Y - HALF}, {X - HALF, Y + HALF}},
        {{X - HALF, Y + HALF}, {X + HALF, Y + OUT_Y}},
        {{X - HALF, Y - OUT_Y}, {X + HALF, Y - HALF}}};
    for (size_t i = 0U; i < 4U; ++i) {
        holes[count] = corners[i];
        count++;
        if ((spokes & (1U << i)) == 0U) {
            holes[count] = closed[i];
            count++;
        }
    }
    if (neck > 0) {
        /* A cut from top to bottom beside the via, with one opening. */
        const CpBoardBox cuts[2] = {{{43 * MM, 29 * MM}, {43500 * UM, Y - neck / 2}},
                                    {{43 * MM, Y + neck / 2}, {43500 * UM, 51 * MM}}};
        holes[count] = cuts[0];
        holes[count + 1U] = cuts[1];
        count += 2U;
    }
    mt_two_pads("C1", "100n", at_um(39200, 40000), 0, "VDD", "GND");
    mt_plane("GND", "F.Cu", box, holes, count);
    mt_via("v1", at_um(45000, 40000), "GND");
}

static void test_spokes(void)
{
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, thin_objects, -1, 0);
    static const struct {
        unsigned spokes;
        int32_t neck;
        CpOblState state;
        const char *note;
    } cases[] = {{15U, 0, CP_OBL_PASS, ""},
                 {15U, 900 * UM, CP_OBL_PASS, ""},
                 {7U, 0, CP_OBL_FAIL, "is 0.75 mm wide"},
                 {3U, 0, CP_OBL_FAIL, "is 0.5 mm wide"},
                 {8U, 0, CP_OBL_FAIL, "is 0.25 mm wide"},
                 {15U, 600 * UM, CP_OBL_FAIL, "is 0.6 mm wide"},
                 {15U, 100 * UM, CP_OBL_FAIL, "is 0.1 mm wide"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        with_spokes(cases[i].spokes, cases[i].neck);
        CHECK(mt_open(), "open the board");
        mt_expect(item, cases[i].state, cases[i].state == CP_OBL_FAIL ? CP_OBL_SCALE : 0, 0);
        CHECK(mt_note_has(item, cases[i].note), cases[i].note);
        if (!mt_note_has(item, cases[i].note)) {
            printf("%s\n", mt_judge(item)->measured.note);
        }
    }
}

/* Pads without a via do not count, and a pad without a net was not compared. */
static void test_without_via(void)
{
    mt_board();
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(23000, 20000), 200 * UM, "GND");
    CHECK(mt_open(), "open a board without a via");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, thin_objects, -1, 0);
    CHECK(mt_judge(item)->measured.none_found, "no via");
    mt_again();
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "");
    mt_track("F.Cu", at_um(19200, 20000), at_um(17000, 20000), 900 * UM, "VDD");
    mt_via("v2", at_um(17000, 20000), "VDD");
    CHECK(mt_open(), "open a board with an open pad");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "one pad was not compared");
    CHECK(mt_judge(item)->measured.skipped == 1U, "one pad without a net");
}

/* ---- The fixes ------------------------------------------------------------------------------ */

/* The board with the edits of the fix passes with the value that the fix gives. */
static void expect_fixed(uint32_t item, int64_t tolerance)
{
    const int64_t predicted = mt_predicted(item);
    CHECK(mt_fix(item)[0] != '\0', "the check has a fix");
    if (mt_fix(item)[0] != '\0') {
        CHECK(mt_open_fixed(item), "open the board with the edits");
        mt_expect(item, CP_OBL_PASS, predicted, tolerance);
    }
}

/* Three capacitors: one has its own via, one uses the via of the first, and the via of the
 * last one is too far. */
static void test_fix_own(void)
{
    mt_board();
    ground_plane("In1.Cu");
    for (int i = 0; i < 3; ++i) {
        char name[8];
        (void)snprintf(name, sizeof name, "C%d", i + 1);
        mt_two_pads(name, "100n", at_um(20000, 20000 + 1600 * i), 0, "VDD", "GND");
    }
    mt_track("F.Cu", at_um(20800, 20000), at_um(20800, 21600), 500 * UM, "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(22000, 20000), 500 * UM, "GND");
    mt_via("v1", at_um(22000, 20000), "GND");
    mt_track("F.Cu", at_um(20800, 23200), at_um(27000, 23200), 500 * UM, "GND");
    mt_via("v2", at_um(27000, 23200), "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                                        "S:C1 S:C2 S:C3 R:=GND", -1, 1 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "two capacitors fail");
    expect_fixed(item, WAY);
    CHECK(mt_judge(item)->measured.examined == 3U, "three capacitors");
}

/* Without space for a via, or without the edits for all capacitors, there is no fix. */
static void test_no_fix(void)
{
    mt_board();
    ground_plane("In1.Cu");
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_two_pads("C2", "100n", at_um(20000, 30000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(21700, 18000), at_um(21700, 22000), 200 * UM, "SIG");
    mt_track("F.Cu", at_um(20200, 18900), at_um(21700, 18900), 200 * UM, "SIG");
    mt_track("F.Cu", at_um(20200, 21100), at_um(21700, 21100), 200 * UM, "SIG");
    CHECK(mt_open(), "open the board");
    const uint32_t both = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 S:C2 R:=GND",
                                        -1, 1 * MM);
    const uint32_t one = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C2 R:=GND", -1,
                                       1 * MM);
    mt_expect_reason(both, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_fix(both)[0] == '\0', "no place beside C1");
    mt_expect_reason(one, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    expect_fixed(one, WAY);
}

/* Two tracks after each other become wider. Where another net is beside a track, or a spoke is
 * too narrow, the pad gets a new via. */
static void test_fix_thin(void)
{
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, thin_objects, -1, 0);
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(23000, 20000), 250 * UM, "GND");
    mt_track("F.Cu", at_um(23000, 20000), at_um(24000, 21000), 400 * UM, "GND");
    mt_via("v1", at_um(24000, 21000), "GND");
    CHECK(mt_open(), "open the board with two tracks");
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(strstr(mt_fix(item), "set_width") != NULL && strstr(mt_fix(item), "create") == NULL,
          "wider tracks");
    expect_fixed(item, 0);
    mt_again();
    with_tracks(250 * UM);
    mt_track("F.Cu", at_um(22000, 19500), at_um(24000, 19500), 200 * UM, "SIG");
    CHECK(mt_open(), "open the board with a trace of another net");
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(strstr(mt_fix(item), "\"type\":\"via\"") != NULL
          && strstr(mt_fix(item), "set_width") == NULL, "a new via");
    expect_fixed(item, 0);
    for (unsigned spokes = 1U; spokes < 9U; spokes += 7U) {
        mt_again();
        with_spokes(spokes, 0);
        CHECK(mt_open(), "open the board with one spoke");
        mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
        expect_fixed(item, 0);
    }
}

void test_measure_own(void)
{
    test_one();
    test_absent();
    test_other_net();
    test_on_plane();
    test_via_in_pad();
    for (unsigned seed = 1U; seed <= 12U; ++seed) {
        random_state = seed;
        random_row(seed);
    }
    test_thin_track();
    test_spokes();
    test_without_via();
    test_fix_own();
    test_no_fix();
    test_fix_thin();
}
