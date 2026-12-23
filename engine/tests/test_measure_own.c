#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_testing.h"
#include "../src/measure_work.h"

/* The own ground via of a capacitor and the width of its connections. The pads are 0.8 mm x
 * 0.9 mm, and their middle is 0.8 mm beside the middle of the part. */

/* As in test_measure_speed.c: a sanitizer makes the program slower. */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
    || __has_feature(memory_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define SANITIZER 1
#endif
#endif

enum {
#ifdef SANITIZER
    FACTOR = 10,
#else
    FACTOR = 1,
#endif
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
    char name[16];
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

static Spot make_spot(const char *name, const char *pad, int32_t x)
{
    Spot spot = {.x = x, .distance = -1, .used = false};
    char text[24];
    (void)snprintf(spot.name, sizeof spot.name, "%s", name);
    (void)snprintf(text, sizeof text, "%s%s", name, pad);
    mt_uuid(text, strlen(text), spot.uuid);
    return spot;
}

/* A via with its middle in a pad is the nearest one of this pad. */
static void match_inside(Spot *pads, size_t pad_count, Spot *vias, size_t via_count)
{
    for (size_t i = 0U; i < pad_count * via_count; ++i) {
        Spot *pad = &pads[i / via_count];
        Spot *via = &vias[i % via_count];
        if (abs(via->x - pad->x) <= PAD_HALF / UM) {
            pad->used = true;
            pad->distance = 0;
            via->used = true;
        }
    }
}

/* Capacitors and vias on one trace. The straight distance is then the way along the copper. */
static void check_row(Spot *pads, size_t pad_count, Spot *vias, size_t via_count, unsigned seed)
{
    static uint32_t items[ROW];
    mt_board();
    ground_plane("In1.Cu");
    mt_track("F.Cu", at_um(2000, 40000), at_um(98000, 40000), 900 * UM, "GND");
    for (size_t i = 0U; i < pad_count; ++i) {
        const char *name = pads[i].name;
        char text[40];
        /* The capacitor is turned by 90 degrees, so only pad 2 is on the trace. */
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f 40)\n"
               "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 -3) (size 0.8 0.9) (layers \"F.Cu\") (net \"VDD\")\n"
               " (uuid %s_1))\n"
               "(pad \"2\" smd rect (at 0 0) (size 0.8 0.9) (layers \"F.Cu\") (net \"GND\")\n"
               " (uuid %s_2)))\n", name, (double)pads[i].x / 1000.0, name, name, name);
        (void)snprintf(text, sizeof text, "S:%s R:=GND", name);
        items[i] = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, text, -1, 90 * MM);
    }
    for (size_t i = 0U; i < via_count; ++i) {
        mt_via(vias[i].name, at_um(vias[i].x, 40000), "GND");
    }
    match_inside(pads, pad_count, vias, via_count);
    match(pads, pad_count, vias, via_count);
    CHECK(mt_open(), "open a row");
    for (size_t i = 0U; i < pad_count; ++i) {
        const CpOblResult *result = mt_judge(items[i]);
        const int64_t wanted = (int64_t)pads[i].distance * UM;
        const bool same = pads[i].distance < 0 ? result->measured.absent
            : (bool)(result->measured.has_value && llabs(result->measured.low - wanted)
                                                              <= WAY);
        CHECK(same, "the via of the pad");
        if (!same) {
            printf("seed %u %s at %d: %lld, not %lld\n", seed, pads[i].name, pads[i].x,
                   (long long)result->measured.low, (long long)wanted);
        }
    }
}

/* The positions have a grid, so that some distances are the same. */
static void random_row(unsigned seed)
{
    static Spot pads[ROW];
    static Spot vias[ROW];
    const size_t via_count = 4U + (size_t)random_below(ROW - 4);
    for (size_t i = 0U; i < (size_t)ROW; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "C%u", 100U + (unsigned)random_below(100) * 24U
                                                      + (unsigned)i);
        pads[i] = make_spot(name, "_2", 4000 + (int32_t)i * 3800 + 250 * random_below(8));
    }
    for (size_t i = 0U; i < via_count; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "v%u", (unsigned)random_below(1000) * 24U + (unsigned)i);
        vias[i] = make_spot(name, "", 3000 + 250 * random_below(376));
    }
    check_row(pads, (size_t)ROW, vias, via_count, seed);
}

/* The distances of the first pad to two vias, or of two pads to the first via, are the same. The
 * smaller UUID decides, and another pad shows which one it was. */
static void test_ties(void)
{
    static const char *const pad_names[2] = {"C1", "C2"};
    static const char *const via_names[2] = {"v1", "v2"};
    for (size_t turn = 0U; turn < 2U; ++turn) {
        Spot two_vias[2] = {make_spot(via_names[turn], "", 40000),
                            make_spot(via_names[1U - turn], "", 50000)};
        Spot one[2] = {make_spot("C5", "_2", 45000), make_spot("C6", "_2", 30000)};
        check_row(one, 2U, two_vias, 2U, (unsigned)turn);
        Spot two_pads[2] = {make_spot(pad_names[turn], "_2", 40000),
                            make_spot(pad_names[1U - turn], "_2", 50000)};
        Spot other[2] = {make_spot("v5", "", 45000), make_spot("v6", "", 65000)};
        check_row(two_pads, 2U, other, 2U, (unsigned)turn);
    }
}

/* Each pad gets the farther one of its two vias, because the next pad has the nearer one. So an
 * edit of the first pad changes the via of the last one, and the kept answer must not stay. */
static void test_edit_of_rival(void)
{
    static const int32_t vias[] = {22800, 28700, 35000};
    static const int32_t pads[] = {20000, 25700, 31800};
    static const int64_t before[] = {2100 * UM, 2300 * UM, 2500 * UM};
    static const int64_t after[] = {54300 * UM, 2200 * UM, 2400 * UM};
    uint32_t items[3] = {0U, 0U, 0U};
    mt_board();
    for (int step = 0; step < 2; ++step) {
        mt_again();
        ground_plane("In1.Cu");
        mt_track("F.Cu", at_um(2000, 40000), at_um(98000, 40000), 900 * UM, "GND");
        for (int i = 0; i < 3; ++i) {
            char text[24];
            char name[8];
            (void)snprintf(name, sizeof name, "v%d", i);
            mt_via(name, at_um(vias[i], 40000), "GND");
            (void)snprintf(name, sizeof name, "C%d", i);
            mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f 40)\n"
                   "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
                   "(pad \"2\" smd rect (at 0 0) (size 0.8 0.9) (layers \"F.Cu\") (net \"GND\")"
                   " (uuid %s_2)))\n", name,
                   step == 1 && i == 0 ? 90.0 : (double)pads[i] / 1000.0, name, name);
            (void)snprintf(text, sizeof text, "S:%s R:=GND", name);
            if (step == 0) {
                items[i] = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, text, -1, 90 * MM);
            }
        }
        CHECK(mt_open(), "open a row with three pads");
        for (int i = 2; i >= 0; --i) {
            mt_expect(items[i], CP_OBL_PASS, step == 0 ? before[i] : after[i], WAY);
        }
    }
}

/* ---- A large area of copper ----------------------------------------------------------------- */

typedef struct {
    CpBoardPoint at;
    bool used;
    size_t inside; /* A via: the number of pads that have it in them. */
    double distance; /* In millimetres, or -1 without a via. */
    uint32_t item;
} Pin;

/* The distance of a pad with a side of 0.6 mm to a via of 0.5 mm. It is less than 0 for a via in
 * the pad, which comes before one that touches the pad. */
static double pin_distance(const Pin *pad, const Pin *via)
{
    const double x = fabs((double)pad->at.x - via->at.x) / MM - 0.3;
    const double y = fabs((double)pad->at.y - via->at.y) / MM - 0.3;
    if (x <= 0.0 && y <= 0.0) {
        return -1.0;
    }
    return fmax(0.0, hypot(fmax(0.0, x), fmax(0.0, y)) - 0.25);
}

/* The pads and vias of one board. */
typedef struct {
    Pin *pads;
    size_t pad_count;
    Pin *vias;
    size_t via_count;
} Pins;

/* A via in a pad belongs to the part of this pad. */
static bool can_pair(const Pin *pad, const Pin *via)
{
    return (bool)(!pad->used && !via->used
                  && (via->inside == 0U || pin_distance(pad, via) < 0.0));
}

/* Another pair with the same pad or via is as good within the error of the measurement. */
static bool is_unclear(const Pins *pins, const Pin *one, const Pin *two)
{
    const double error = 0.02;
    const double least = pin_distance(one, two);
    bool found = false;
    for (size_t i = 0U; least >= 0.0 && i < pins->pad_count * pins->via_count; ++i) {
        const Pin *pad = &pins->pads[i / pins->via_count];
        const Pin *via = &pins->vias[i % pins->via_count];
        found = (bool)(found || ((pad == one) != (via == two) && can_pair(pad, via)
                                 && pin_distance(pad, via) < least + error));
    }
    return found;
}

/* All pairs, the shortest first. Return false if more than one answer is correct. */
static bool match_pins(const Pins *pins)
{
    bool clear = true;
    for (size_t round = 0U; round < pins->pad_count; ++round) {
        Pin *best[2] = {NULL, NULL};
        for (size_t i = 0U; i < pins->pad_count * pins->via_count; ++i) {
            Pin *pad = &pins->pads[i / pins->via_count];
            Pin *via = &pins->vias[i % pins->via_count];
            if (can_pair(pad, via)
                && (best[0] == NULL || pin_distance(pad, via) < pin_distance(best[0], best[1]))) {
                best[0] = pad;
                best[1] = via;
            }
        }
        if (best[0] == NULL || best[1] == NULL) {
            break;
        }
        clear = (bool)(clear && !is_unclear(pins, best[0], best[1]));
        best[0]->distance = fmax(0.0, pin_distance(best[0], best[1]));
        best[0]->used = true;
        best[1]->used = true;
    }
    return clear;
}

/* Write pads and vias of GND on one area of the top side, above the ground plane. Some pads have a
 * hole of their own, and need no via. A via that would be in such a pad, or in two pads, is not on
 * the board. */
static void write_pour(const Pins *pins, bool holes)
{
    Pin *pads = pins->pads;
    Pin *vias = pins->vias;
    ground_plane("In1.Cu");
    ground_plane("F.Cu");
    for (size_t i = 0U; i < pins->pad_count; ++i) {
        const bool hole = (bool)(holes && i % 8U == 7U);
        pads[i].used = hole;
        pads[i].distance = hole ? 0.0 : -1.0;
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid C%u) (at %.6f %.6f)\n"
               "(property \"Reference\" \"C%u\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"2\" %s rect (at 0 0) (size 0.6 0.6) %s) (net \"GND\") (uuid p%u)))\n",
               (unsigned)i, (double)pads[i].at.x / 1e6, (double)pads[i].at.y / 1e6, (unsigned)i,
               hole ? "thru_hole" : "smd", hole ? "(drill 0.3) (layers \"*.Cu\""
                                                : "(layers \"F.Cu\"", (unsigned)i);
    }
    for (size_t i = 0U; i < pins->via_count; ++i) {
        vias[i].inside = 0U;
        vias[i].used = false;
        for (size_t k = 0U; k < pins->pad_count; ++k) {
            const bool in = (bool)(pin_distance(&pads[k], &vias[i]) < 0.0);
            vias[i].inside += in ? 1U : 0U;
            vias[i].used = (bool)(vias[i].used || (in && pads[k].used) || vias[i].inside > 1U);
        }
        if (vias[i].used) {
            continue;
        }
        mt_add("(via (at %.6f %.6f) (size 0.5) (drill 0.2) (layers \"F.Cu\" \"B.Cu\")"
               " (net \"GND\") (uuid z%u))\n", (double)vias[i].at.x / 1e6,
               (double)vias[i].at.y / 1e6, (unsigned)i);
    }
}

static CpBoardPoint random_place(int32_t across, int32_t down)
{
    const int32_t x = random_below(across);
    return at_um(3000 + x, 3000 + random_below(down));
}

/* Compare each pad with the answer of all pairs. */
static void compare_pour(const Pins *pins)
{
    for (size_t i = 0U; i < pins->pad_count; ++i) {
        const Pin *pad = &pins->pads[i];
        const CpOblResult *result = mt_judge(pad->item);
        const double value = result->measured.absent ? -1.0 : (double)result->measured.high / MM;
        const bool same = (bool)(fabs(value - pad->distance) <= 0.02);
        CHECK(same, "the same as all pairs");
        if (!same) {
            printf("C%u at %d, %d: %.4f, not %.4f\n", (unsigned)i, pad->at.x, pad->at.y, value,
                   pad->distance);
        }
    }
}

/* A board with many pads in and around a wide field of vias, or with some pads around a narrow
 * field. */
static Pins random_pins(bool wide)
{
    enum { PADS = 40, VIAS = 80 };
    static Pin pads[PADS];
    static Pin vias[VIAS];
    const Pins pins = {pads, wide ? (size_t)PADS : (size_t)PADS / 4U, vias,
                       wide ? 1U + (size_t)random_below(VIAS) : 8U + (size_t)random_below(16)};
    const int32_t across = 500 + random_below(wide ? 80000 : 6000);
    const int32_t down = 500 + random_below(wide ? 60000 : 6000);
    mt_board();
    for (size_t i = 0U; i < pins.pad_count; ++i) {
        const bool far = (bool)(!wide || i % 3U == 0U);
        char text[24];
        pads[i].at = random_place(far ? 90000 : across, far ? 70000 : down);
        (void)snprintf(text, sizeof text, "S:C%u R:=GND", (unsigned)i);
        pads[i].item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, text, -1, 120 * MM);
    }
    for (size_t i = 0U; i < pins.via_count; ++i) {
        vias[i].at = random_place(across, down);
    }
    return pins;
}

/* The search looks at the nearest vias only. Its answer is that of a comparison of all pairs, also
 * after an edit. Return the number of boards that had only one correct answer. */
static int random_pour(bool wide)
{
    const Pins pins = random_pins(wide);
    int clear = 0;
    for (int step = 0; step < 3; ++step) {
        mt_again();
        write_pour(&pins, true);
        CHECK(mt_open(), "open a random area");
        if (match_pins(&pins)) {
            compare_pour(&pins);
            clear++;
        }
        pins.pads[random_below((int32_t)pins.pad_count)].at = random_place(90000, 70000);
        if (step == 0) {
            pins.vias[0].at = random_place(90000, 70000);
        }
    }
    return clear;
}

/* The middle of a large via is farther than that of the other vias, but its edge is nearer. */
static void test_large_via(void)
{
    mt_board();
    ground_plane("In1.Cu");
    ground_plane("F.Cu");
    mt_two_pads("C1", "100n", at_um(39500, 40000), 0, "VDD", "GND");
    for (int i = 0; i < 150; ++i) {
        mt_add("(via (at %.6f %.6f) (size 0.5) (drill 0.2) (layers \"F.Cu\" \"B.Cu\")"
               " (net \"GND\") (uuid z%d))\n", 43.0 + 0.8 * (i % 15), 40.0 + 0.8 * (i / 15), i);
    }
    mt_add("(via (at 48 40) (size 12) (drill 0.2) (layers \"F.Cu\" \"B.Cu\") (net \"GND\")"
           " (uuid large))\n");
    CHECK(mt_open(), "open the board with a large via");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                        2 * MM);
    /* C1.2 ends at 40.7 mm, and the large via starts at 42 mm. */
    mt_expect(item, CP_OBL_PASS, 1300 * UM, 4 * WAY);
}

/* One check on a large area took 11 s before the vias had a grid, and 0.6 s after it. */
static void test_time_of_pour(void)
{
    enum { PADS = 2000, VIAS = 1000, LIMIT = 3 };
    static Pin pads[PADS];
    static Pin vias[VIAS];
    const Pins pins = {pads, (size_t)PADS, vias, (size_t)VIAS};
    random_state = 5U;
    for (size_t i = 0U; i < pins.pad_count; ++i) {
        pads[i].at = at_um(3000 + 2000 * (int32_t)(i % 46U), 3000 + 1700 * (int32_t)(i / 46U));
    }
    for (size_t i = 0U; i < pins.via_count; ++i) {
        vias[i].at = random_place(94000, 74000);
    }
    mt_board();
    write_pour(&pins, false);
    CHECK(mt_open(), "open a large area");
    (void)mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C0 R:=GND", -1, 3 * MM);
    const double time = mt_time_all();
    CHECK(time <= (double)LIMIT * (double)FACTOR, "the time of one check");
    printf("one check on a large area: %.2f s\n", time);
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

/* ---- Fixes with more than one new object -------------------------------------------------- */

/* The smallest distance between two objects of different nets. All copper is on the top side or on
 * all layers, so the distance in the plane is the correct one. */
static int64_t least_space(uint32_t item)
{
    CpMeasure *m = mt_work(item);
    const CpBoardIndex *index = m->index;
    const uint32_t counts[3] = {index->counts.pads, index->counts.tracks, index->counts.vias};
    static const CpBoardKind kinds[3] = {CP_BOARD_KIND_PAD, CP_BOARD_KIND_TRACK, CP_BOARD_KIND_VIA};
    CpBoardRef list[64];
    uint32_t nets[64];
    uint32_t count = 0U;
    CpMeasureGap gap = {.found = false};
    for (uint32_t kind = 0U; kind < 3U; ++kind) {
        for (uint32_t i = 0U; i < counts[kind] && count < 64U; ++i) {
            const CpBoardRef ref = {kinds[kind], i};
            CpBoardFacts facts;
            CHECK(cp_board_facts(index, ref, &facts), "the net of an object");
            list[count] = ref;
            nets[count] = facts.net;
            count++;
        }
    }
    for (uint32_t i = 0U; i < count * count; ++i) {
        if (i / count < i % count && nets[i / count] != nets[i % count]) {
            CHECK(cp_measure_gap(m, list[i / count], list[i % count], &gap), "a distance");
        }
    }
    CHECK(count < 64U && gap.found, "all objects");
    return gap.distance;
}

/* The fix is good, and no copper of the board is then nearer than 0.2 mm to another net. */
static void expect_space(uint32_t item)
{
    expect_fixed(item, 0);
    const int64_t space = least_space(item);
    CHECK(space >= 200 * UM, "0.2 mm between two nets");
    if (space < 200 * UM) {
        printf("%lld nm between two nets\n", (long long)space);
    }
}

static CpBoardPoint at_mm(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return result;
}

/* A part with two pads of width x height, apart from its middle. */
static void wide_pads(const char *name, CpBoardPoint at, CpBoardPoint size, int32_t apart)
{
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name);
    for (int i = 0; i < 2; ++i) {
        mt_add("(pad \"%d\" smd rect (at %.6f 0) (size %.6f %.6f) (layers \"F.Cu\")"
               " (net \"%s\") (uuid %s_%d))\n", i + 1, (i == 0 ? -1.0 : 1.0) * (double)apart / 1e6,
               (double)size.x / 1e6, (double)size.y / 1e6, i == 0 ? "VDD" : "GND", name, i + 1);
    }
    mt_add(")\n");
}

/* The traces of the two pads are thin and go up beside each other. The fix cannot give both the
 * width of a pad if they are too near. */
static void test_two_traces(void)
{
    static const double places[] = {0.9, 1.0, 1.15, 1.19, 1.2, 1.4};
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        const double half = places[i] / 2.0;
        mt_board();
        ground_plane("In1.Cu");
        wide_pads("C1", at_mm(20, 20), at_mm(1, 1), 1 * MM);
        for (int side = -1; side < 2; side += 2) {
            const char *net = side < 0 ? "VDD" : "GND";
            mt_track("F.Cu", at_mm(20 + side, 20), at_mm(20 + side * half, 17), 250 * UM, net);
            mt_track("F.Cu", at_mm(20 + side * half, 17), at_mm(20 + side * half, 12), 250 * UM,
                     net);
            mt_track("F.Cu", at_mm(20 + side * half, 12), at_mm(20 + 3 * side, 9), 250 * UM, net);
            mt_via(side < 0 ? "v1" : "v2", at_mm(20 + 3 * side, 9), net);
        }
        CHECK(mt_open(), "open the board with two traces");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, thin_objects, -1, 0);
        mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
        expect_space(item);
    }
}

/* C1.2 of GND is opposite to C2.1 of VDD, and a trace beside each thin connection does not permit
 * a wide one. So each pad gets a new via, and they have to find their places beside each other. */
static void test_opposite_vias(void)
{
    static const double places[] = {4.4, 4.8, 5.0, 5.4, 6.0, 7.0};
    static const double height[] = {0.0, 0.3};
    static const char *const vias[] = {"v1", "v2", "v3", "v4"};
    for (size_t i = 0U; i < 12U; ++i) {
        mt_board();
        ground_plane("In1.Cu");
        const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
        mt_plane("VDD", "In2.Cu", box, NULL, 0U);
        for (int k = 0; k < 4; ++k) {
            const CpBoardPoint at = at_mm(20 + (k / 2) * places[i % 6U], 20 + (k / 2)
                                                                             * height[i / 6U]);
            const double x = (double)at.x / MM + (k % 2 == 0 ? -1.2 : 1.2);
            const double y = (double)at.y / MM;
            const double down = k % 2 == 0 ? -4.0 : 4.0;
            const char *net = k % 2 == 0 ? "VDD" : "GND";
            if (k % 2 == 0) {
                wide_pads(k == 0 ? "C1" : "C2", at, at_mm(1.2, 1.2), 1200 * UM);
            }
            mt_track("F.Cu", at_mm(x, y), at_mm(x, y + down), 150 * UM, net);
            mt_via(vias[k], at_mm(x, y + down), net);
            mt_track("F.Cu", at_mm(x + 0.45, y + down / 3), at_mm(x + 0.45, y + 0.8 * down),
                     100 * UM, "SIG");
        }
        CHECK(mt_open(), "open the board with two capacitors");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1 S:C2", -1, 0);
        mt_expect(item, CP_OBL_FAIL, 4 * CP_OBL_SCALE, 0);
        expect_space(item);
    }
}

/* The new track does not go over another via of the net, because the pad would then use this via. A
 * via that is nearer to another pad of its copper belongs to this pad. So the value after the fix
 * is always the one that the fix gives. */
static void test_fix_beside_ground(void)
{
    enum { SEEDS = 60 };
    int fixes = 0;
    for (unsigned seed = 1U; seed <= (unsigned)SEEDS; ++seed) {
        random_state = seed;
        mt_board();
        ground_plane("In1.Cu");
        mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
        for (unsigned i = 0U; i < 6U; ++i) {
            char name[8];
            (void)snprintf(name, sizeof name, "v%u", i);
            mt_via(name, at_um(20000 + random_below(4000), 18000 + random_below(4000)), "GND");
        }
        const CpBoardPoint pad = at_um(20600 + random_below(3500), 18500 + random_below(3000));
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid R1) (at %.6f %.6f)\n"
               "(property \"Reference\" \"R1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"GND\")"
               " (uuid R1_1)))\n", (double)pad.x / 1e6, (double)pad.y / 1e6);
        mt_track("F.Cu", at_um(20800, 20000), pad, 300 * UM, "GND");
        CHECK(mt_open(), "open the board with other ground copper");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                            2 * MM);
        if (mt_judge(item)->state != CP_OBL_PASS && mt_fix(item)[0] != '\0') {
            fixes++;
            expect_fixed(item, WAY);
        }
    }
    CHECK(fixes >= (int)SEEDS / 10, "some boards have a fix");
}

/* The limit is not longer than the way to the new via with its error. */
static void test_fix_at_limit(void)
{
    static const int64_t limits[] = {249 * UM, 250 * UM, 280 * UM, 290 * UM, 500 * UM, 530 * UM};
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        mt_board();
        ground_plane("In1.Cu");
        mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, ground_objects, -1,
                                            limits[i]);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "no via");
        CHECK((mt_fix(item)[0] != '\0') == (limits[i] >= 290 * UM), "a fix that meets the limit");
        if (mt_fix(item)[0] != '\0') {
            expect_fixed(item, WAY);
        }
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
    test_ties();
    test_edit_of_rival();
    int clear = 0;
    for (unsigned seed = 1U; seed <= 8U; ++seed) {
        random_state = seed;
        clear += random_pour((bool)(seed % 2U == 0U));
    }
    test_large_via();
    CHECK(clear >= 8, "most random areas have one answer");
    test_time_of_pour();
    test_thin_track();
    test_spokes();
    test_without_via();
    test_fix_own();
    test_no_fix();
    test_fix_thin();
    test_two_traces();
    test_opposite_vias();
    test_fix_beside_ground();
    test_fix_at_limit();
}
