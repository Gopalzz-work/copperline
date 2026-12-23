#include <stdio.h>
#include <string.h>
#include "measure_testing.h"
#include "../src/measure_work.h"

/* The stores and the lists that the measurements share. An answer depends on the board only: not
 * on the obligations before it, and not on the board before the edit. mt_judge compares each
 * answer with a new measurement that takes the obligations in the other order. */

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * UM, y * UM};
    return point;
}

/* ---- The copper beside a trace ------------------------------------------------------------- */

/* A trace with another trace beside it, above a plane with holes at some vias. */
static void trace_with_holes(int32_t gap, int count)
{
    CpBoardBox holes[3];
    for (int i = 0; i < count; ++i) {
        const CpBoardPoint at = at_um(25000 + 5000 * i, 21400);
        const CpBoardBox hole = {{at.x - 500 * UM, at.y - 500 * UM},
                                 {at.x + 500 * UM, at.y + 500 * UM}};
        char name[8];
        (void)snprintf(name, sizeof name, "V%d", i);
        holes[i] = hole;
        mt_via(name, at, "VDD");
    }
    mt_plane("GND", "In1.Cu", most, holes, (size_t)count);
    mt_track("F.Cu", at_um(20000, 20000), at_um(40000, 20000), 200 * UM, "SIG");
    mt_track("F.Cu", at_um(20000, 20200 + gap), at_um(40000, 20200 + gap), 200 * UM, "D0");
}

/* The clearance holes near the trace have no effect on its impedance. The search in them does not
 * remove the other trace from the list of the copper beside it. */
static void test_copper_beside_holes(void)
{
    static const int32_t gaps[2] = {150, 400};
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 60 * MM, -1);
    for (int i = 0; i < 2; ++i) {
        int64_t low = 0;
        int64_t error = 0;
        for (int count = 0; count < 4; count += count == 0 ? 1 : 2) {
            mt_again();
            trace_with_holes(gaps[i], count);
            CHECK(mt_open(), "open the board");
            const CpOblResult *result = mt_judge(item);
            low = count == 0 ? result->measured.low : low;
            error = count == 0 ? result->measured.error : error;
            CHECK(result->has_value && result->measured.low == low
                  && result->measured.error == error, "the impedance without the holes");
            CHECK(mt_note_has(item, i == 0 ? "with other copper at 0.15 mm"
                                           : "with other copper at 0.4 mm"), "the other trace");
        }
    }
}

/* ---- The look into a clearance hole -------------------------------------------------------- */

/* Two traces above the clearance hole of a pad with its own drawing, and the thermal pad of a part
 * on the same plane. */
static void hole_with_drawing(const char *fill)
{
    const CpBoardBox hole = {{48800 * UM, 38800 * UM}, {51200 * UM, 41200 * UM}};
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 50 40)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole custom (at 0 0) (size 0.8 0.8) (drill 0.3) (layers \"*.Cu\")\n"
           " (options (clearance outline) (anchor circle)) (primitives (gr_poly (pts (xy -0.8 -0.8)"
           " (xy 0.8 -0.8) (xy 0.8 0.8) (xy -0.8 0.8)) (width 0) (fill %s)))\n"
           " (net \"VDD\") (uuid J1_1)))\n", fill);
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 60 60)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"9\" smd rect (at 0 0) (size 2 2) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U1_9)))\n");
    mt_via("V1", at_um(60000, 60000), "GND");
    mt_plane("GND", "In1.Cu", most, &hole, 1U);
    for (int i = 0; i < 2; ++i) {
        const char *net = i == 0 ? "A" : "B";
        const int32_t y = 39700 + 600 * i;
        char part[8];
        (void)snprintf(part, sizeof part, "R%d", 2 * i);
        mt_two_pads(part, "1", at_um(20000 + 5000 * i, y), 0, "X", net);
        (void)snprintf(part, sizeof part, "R%d", 2 * i + 1);
        mt_two_pads(part, "1", at_um(80000 - 5000 * i, y), 0, net, "Y");
        mt_track("F.Cu", at_um(20800 + 5000 * i, y), at_um(79200 - 5000 * i, y), 200 * UM, net);
    }
}

/* The copper of a hatched drawing is not known. Each answer that needs the hole says so, not only
 * the first one that looks into it. */
static void test_hatched_pad_in_hole(void)
{
    static const char *const fills[3] = {"yes", "hatch", "yes"};
    uint32_t items[4];
    mt_board();
    items[0] = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=A R:=GND", -1, 0);
    items[1] = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=B R:=GND", -1, 0);
    items[2] = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.9", MM, -1);
    items[3] = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 500 * MM, -1);
    for (int i = 0; i < 3; ++i) {
        mt_again();
        hole_with_drawing(fills[i]);
        CHECK(mt_open(), "open the board");
        for (int k = 0; k < 4; ++k) {
            const CpOblResult *result = mt_judge(items[k]);
            CHECK(result->state == (i == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
                  "each answer says that the pad is not known");
        }
    }
}

/* ---- Copper that is not known -------------------------------------------------------------- */

typedef enum {
    NOTHING = 0,
    EMPTY_ZONE = 1,
    HATCHED_SHAPE = 2,
    COUNTERBORE = 3
} Unknown;

/* A piece of ground copper on F.Cu that is not known, around this place. */
static void add_unknown(Unknown kind, double x, double y)
{
    switch (kind) {
    case EMPTY_ZONE:
        mt_add("(zone (net \"GND\") (layer \"F.Cu\") (uuid empty) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
               "(polygon (pts (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f))))\n",
               x - 1.0, y - 1.0, x + 1.0, y - 1.0, x + 1.0, y + 1.0, x - 1.0, y + 1.0);
        break;
    case HATCHED_SHAPE:
        mt_add("(gr_rect (start %.3f %.3f) (end %.3f %.3f) (stroke (width 0.1) (type solid))"
               " (fill hatch) (layer \"F.Cu\") (net \"GND\") (uuid hatched))\n",
               x - 1.0, y - 1.0, x + 1.0, y + 1.0);
        break;
    case COUNTERBORE:
        mt_add("(via (at %.3f %.3f) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
               " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"GND\")"
               " (uuid bored))\n", x, y);
        break;
    case NOTHING:
    default:
        break;
    }
}

/* Two capacitors at x = 20 mm, each with a ground via on its own track to the right. */
static void two_capacitors(void)
{
    mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
    mt_two_pads("C2", "100n", at_um(20000, 22000), 0, "VDD", "GND");
    mt_track("F.Cu", at_um(20800, 20000), at_um(23200, 20000), 900 * UM, "GND");
    mt_track("F.Cu", at_um(20800, 22000), at_um(22200, 22000), 900 * UM, "GND");
    mt_via("V1", at_um(23200, 20000), "GND");
    mt_via("V2", at_um(22200, 22000), "GND");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
}

/* Copper that is not known has an effect only near the way to the via. The answers of the two
 * capacitors come from one search, and each of them says so, in each order. After an edit, far
 * copper that is not known stays without an effect. Only a counterbore also changes the ground
 * plane, and an own ground via needs a plane that is known. */
static void test_unknown_copper_near_vias(void)
{
    static const Unknown kinds[3] = {EMPTY_ZONE, HATCHED_SHAPE, COUNTERBORE};
    uint32_t items[4];
    mt_board();
    for (int i = 0; i < 2; ++i) {
        items[i] = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                                 i == 0 ? "S:C1 R:=GND" : "S:C2 R:=GND", -1, 3 * MM);
        items[2 + i] = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION,
                                     i == 0 ? "S:C1" : "S:C2", -1, 0);
    }
    for (int i = 0; i < 12; ++i) {
        const Unknown kind = i % 2 == 0 ? NOTHING : kinds[i / 4];
        const bool near = (bool)(i % 4 == 1);
        mt_again();
        two_capacitors();
        add_unknown(kind, near ? 21.5 : 70.0, near ? 21.0 : 60.0);
        CHECK(mt_open(), "open the board");
        for (int k = 0; k < 4; ++k) {
            const CpOblResult *result = mt_judge(items[k]);
            const bool known = (bool)(!near && (kind != COUNTERBORE || k >= 2));
            const bool same = (bool)(result->state == (known ? CP_OBL_PASS : CP_OBL_NOT_CHECKED));
            CHECK(same, "only near copper that is not known has an effect");
            if (!same) {
                printf("     board %d, obligation %d: %s\n", i, k, mt_answer(items[k])->note);
            }
        }
    }
}

/* ---- Fills that are older than the edit ---------------------------------------------------- */

static void thermal_part(const char *name, int32_t x)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid %s) (at %.3f 40)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"9\" smd rect (at 0 0) (size 2 2) (layers \"F.Cu\") (net \"GND\")"
           " (uuid %s_9)))\n", name, (double)x / UM, name, name);
    mt_via(name[1] == '1' ? "V1" : "V2", at_um(x, 40000), "GND");
}

/* An old fill has an effect only on the answers that read its layer: not on the copper area of a
 * pad on F.Cu if the only zone is on In1.Cu. Two pads have the same result, because the second one
 * takes the groups of the objects from the first one. */
static void test_old_fill_on_other_layer(void)
{
    const CpBoardBox patch = {{70 * MM, 60 * MM}, {90 * MM, 70 * MM}};
    uint32_t items[4];
    mt_board();
    for (int i = 0; i < 2; ++i) {
        items[i] = mt_obligation(CP_OBL_HEAT_COPPER_AREA, i == 0 ? "S:U1.9" : "S:U2.9", MM, -1);
        items[2 + i] = mt_obligation(CP_OBL_HEAT_PAD_VIAS, i == 0 ? "S:U1.9" : "S:U2.9", MM, -1);
    }
    for (int i = 0; i < 3; ++i) {
        mt_again();
        thermal_part("U1", 30000);
        thermal_part("U2", 50000);
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        if (i == 2) {
            mt_plane("GND", "F.Cu", patch, NULL, 0U);
        }
        mt_fills_old((bool)(i > 0));
        CHECK(mt_open(), "open the board");
        for (int k = 0; k < 4; ++k) {
            const bool reads = (bool)(i == 2 || (i == 1 && k >= 2));
            CHECK(mt_judge(items[k])->state == (reads ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
                  "only a fill on a layer of the check has an effect");
        }
    }
    mt_fills_old(false);
}

/* ---- Objects behind the nearest one -------------------------------------------------------- */

static void zone_at(const char *net, int32_t y, bool filled)
{
    mt_add("(zone (net \"%s\") (layer \"F.Cu\") (uuid %s_zone) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 20 %.3f) (xy 40 %.3f) (xy 40 %.3f) (xy 20 %.3f)))\n",
           net, net, (double)y / UM, (double)y / UM, (double)y / UM + 1.0, (double)y / UM + 1.0);
    if (filled) {
        mt_add("(filled_polygon (layer \"F.Cu\") (pts (xy 20 %.3f) (xy 40 %.3f) (xy 40 %.3f)"
               " (xy 20 %.3f)))\n",
               (double)y / UM, (double)y / UM, (double)y / UM + 1.0, (double)y / UM + 1.0);
    }
    mt_add(")\n");
}

/* A search for the nearest object compares other objects before it finds that one. Which ones
 * depends on the order in the file, so a farther object has no effect: not on the number of the
 * objects, and not if its copper is not known. */
static void test_objects_behind_nearest(void)
{
    uint32_t items[2];
    size_t examined[2] = {0U, 0U};
    mt_board();
    items[0] = mt_obligation(CP_OBL_PAIR_SPACING, "S:=USB_P S:=USB_N R:=GND", MM / 2, -1);
    items[1] = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=USB_N R:=GND", MM / 10, -1);
    for (int i = 0; i < 6; ++i) {
        const int32_t far = i % 2 == 0 ? 1500 : 30000;
        mt_again();
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        mt_track("F.Cu", at_um(20000, 20000), at_um(40000, 20000), 200 * UM, "USB_P");
        mt_track("F.Cu", at_um(20000, 20400), at_um(40000, 20400), 200 * UM, "USB_N");
        if (i < 2) {
            mt_track("F.Cu", at_um(20000, 20600 + far), at_um(40000, 20600 + far), 200 * UM, "D0");
            mt_track("F.Cu", at_um(20000, 21600), at_um(40000, 21600), 200 * UM, "D1");
        } else {
            zone_at("D0", 20500 + far, (bool)(i < 4));
            zone_at("D1", 21500, true);
        }
        CHECK(mt_open(), "open the board");
        for (int k = 0; k < 2; ++k) {
            const CpOblResult *result = mt_judge(items[k]);
            examined[k] = i == 0 ? result->measured.examined : examined[k];
            CHECK(result->state == CP_OBL_PASS && result->measured.examined == examined[k],
                  "only the nearest object has an effect");
        }
    }
}

/* A supply way with two thin tracks, and a long way of the ground on the top side only. */
static void slow_loop(void)
{
    const CpBoardPoint ground[6] = {{50 * MM, 40800 * UM}, {46 * MM, 44500 * UM},
                                    {39500 * UM, 44500 * UM}, {39500 * UM, 48100 * UM},
                                    {53 * MM, 48100 * UM}, {53 * MM, 40800 * UM}};
    mt_two_pads("U1", "", (CpBoardPoint){53 * MM, 40 * MM}, 90, "GND", "VDD");
    mt_two_pads("C1", "", (CpBoardPoint){50 * MM, 40 * MM}, 90, "GND", "VDD");
    mt_track("F.Cu", (CpBoardPoint){50 * MM, 39200 * UM}, (CpBoardPoint){48500 * UM, 36 * MM},
             100 * UM, "VDD");
    mt_track("F.Cu", (CpBoardPoint){48500 * UM, 36 * MM}, (CpBoardPoint){45600 * UM, 38 * MM},
             100 * UM, "VDD");
    mt_via("V1", (CpBoardPoint){45600 * UM, 38 * MM}, "VDD");
    mt_track("F.Cu", (CpBoardPoint){53 * MM, 39200 * UM}, (CpBoardPoint){55 * MM, 39200 * UM},
             100 * UM, "VDD");
    mt_via("V2", (CpBoardPoint){55 * MM, 39200 * UM}, "VDD");
    for (int i = 0; i < 5; ++i) {
        mt_track("F.Cu", ground[i], ground[i + 1], i % 4 == 0 ? 800 * UM : 3 * MM, "GND");
    }
    mt_plane("VDD", "In1.Cu", most, NULL, 0U);
}

/* The correction is the same if other checks have read the ground net before or not. */
static void test_correction_after_other_checks(void)
{
    static char first[CP_MEASURE_FIX_CAP];
    for (int i = 0; i < 2; ++i) {
        mt_board();
        slow_loop();
        CHECK(mt_open(), "open the board");
        if (i == 1) {
            (void)mt_judge(mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=GND", -1, 90 * MM));
            (void)mt_judge(mt_obligation(CP_OBL_RETURN_UNCONNECTED_COPPER, "S:=GND", -1, 0));
        }
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                            "S:C1.2 V:U1.2 R:=GND", -1, 1 * MM);
        const char *fix = mt_fix(item);
        CHECK(fix[0] != '\0', "there is a correction");
        CHECK(i == 0 || strcmp(fix, first) == 0, "it is the same");
        (void)snprintf(first, sizeof first, "%s", fix);
    }
}

void test_measure_edits_stores(void)
{
    test_correction_after_other_checks();
    test_objects_behind_nearest();
    test_old_fill_on_other_layer();
    test_unknown_copper_near_vias();
    test_copper_beside_holes();
    test_hatched_pad_in_hole();
}
