#include "measure_kicad_draw.h"
#include "measure_testing.h"
#include <stdio.h>
#include <string.h>

/* A board that KiCad fills, and the results with and without the statement that its fills are current.
 *
 * The board has the places at which a demonstration board of KiCad gave a wrong PASS: a supply area in the ground plane, with
 * its via, beneath a trace, at a layer change and beneath a crystal. The areas have sizes from 1.6 mm to 9 mm. The program
 * writes the zones without a fill, and KiCad fills them. Then each trace above a supply area is a FAIL. The crystal is not
 * checked, because the nearest layer has a supply area beneath it and only the next one has the complete ground. Without the
 * statement, each check is not checked, and its estimate is the value of the same copper. */

enum {
    AREAS = 6,
    CHECKS = 3 * AREAS + 2
};

static void open_zone(const char *net, const char *layer, CpBoardBox box, int priority)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid zone%u) (hatch edge 0.5)%s\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.1) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n"
           "(polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))\n",
           net, layer, mk_name(), priority > 0 ? " (priority 1)" : "", mk_mm(box.min.x), mk_mm(box.min.y), mk_mm(box.max.x),
           mk_mm(box.min.y), mk_mm(box.max.x), mk_mm(box.max.y), mk_mm(box.min.x), mk_mm(box.max.y));
}

static void pin(CpBoardPoint place, const char *net, char side)
{
    const unsigned name = mk_name();
    mt_add("(footprint \"T:P\" (layer \"%c.Cu\") (uuid TP%u) (at %.6f %.6f)\n"
           "(property \"Reference\" \"TP%u\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.8 0.8) (layers \"%c.Cu\" \"%c.Mask\") (net \"%s\") (uuid p%u)))\n", side,
           name, mk_mm(place.x), mk_mm(place.y), name, side, side, net, name);
}

/* The supply area with its via in the middle. */
static void supply_area(CpBoardPoint middle, int32_t size)
{
    const CpBoardBox box = {{middle.x - size / 2, middle.y - size / 2}, {middle.x + size / 2, middle.y + size / 2}};
    mk_via(middle, "VDD", 600 * UM);
    open_zone("VDD", "In1.Cu", box, 1);
}

void mk_make_fills(void)
{
    static const int32_t sizes[AREAS] = {1600 * UM, 2000 * UM, 2400 * UM, 3000 * UM, 5000 * UM, 9000 * UM};
    const CpBoardBox full = {{MM, MM}, {99 * MM, 79 * MM}};
    const CpBoardPoint crystal = {80 * MM, 74 * MM};
    mt_board();
    for (int i = 0; i < (int)AREAS; ++i) {
        char net[16];
        const CpBoardPoint middle = {50 * MM, (8 + 12 * i) * MM};
        const bool change = (bool)(i % 2 == 1);
        const int32_t y = middle.y + (change ? 0 : 500 * UM); /* Beside the via of the area. */
        const CpBoardPoint from = {20 * MM, y};
        const CpBoardPoint turn = {middle.x - 900 * UM, y};
        const CpBoardPoint to = {80 * MM, change ? y + 2 * MM : y};
        (void)snprintf(net, sizeof net, "LINE%d", i);
        pin(from, net, 'F');
        pin(to, net, change ? 'B' : 'F');
        mt_track("F.Cu", from, turn, 200 * UM, net);
        mt_track(change ? "B.Cu" : "F.Cu", turn, to, 200 * UM, net);
        if (change) {
            const CpBoardPoint ground = {middle.x - sizes[i] / 2 - MM, middle.y + 600 * UM};
            mk_via(turn, net, 600 * UM);
            mk_via(ground, "GND", 600 * UM);
        }
        supply_area(middle, sizes[i]);
    }
    mt_two_pads("Y1", "8M", crystal, 0, "XI", "XO");
    supply_area(crystal, 2 * MM);
    open_zone("GND", "In1.Cu", full, 0);
    open_zone("GND", "In2.Cu", full, 0);
}

/* ---- The comparison ----------------------------------------------------------------------- */

static void add_checks(uint32_t items[CHECKS])
{
    for (int i = 0; i < (int)AREAS; ++i) {
        char objects[32];
        (void)snprintf(objects, sizeof objects, "S:=LINE%d R:=GND", i);
        items[3 * i] = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, objects, -1, 0);
        items[3 * i + 1] = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, objects, -1, 0);
        items[3 * i + 2] = mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, objects, -1, 10 * MM);
    }
    items[CHECKS - 2] = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0);
    items[CHECKS - 1] = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", MM, -1);
}

int mk_compare_fills(const char *path, const char *other)
{
    uint32_t items[CHECKS];
    CpOblEstimate values[CHECKS];
    unsigned counts[2] = {0U, 0U};
    unsigned wrong = 0U;
    mt_start(other);
    mt_board();
    mt_measure_once();
    add_checks(items);
    CHECK(mt_open_file(path), "open the board that KiCad filled");
    for (int i = 0; i < (int)CHECKS; ++i) {
        const CpOblResult *result = mt_judge(items[i]);
        values[i] = (CpOblEstimate){result->measured.has_value, result->measured.low, result->measured.high};
        counts[0] += result->state == CP_OBL_PASS ? 1U : 0U;
        counts[1] += result->state == CP_OBL_FAIL ? 1U : 0U;
        /* The last two checks are for the crystal. Each sixth check before them is for a trace above an area. */
        const CpOblState right = i >= (int)CHECKS - 2 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL;
        if ((i % 6 == 0 || i >= (int)CHECKS - 2) && result->state != right) {
            wrong++;
            printf("check %d: %s, and not %s\n", i, cp_obl_state_name(result->state), cp_obl_state_name(right));
        }
    }
    mt_filled(MT_FILLED_NOT);
    CHECK(mt_open_file(path), "open the same board without the statement");
    for (int i = 0; i < (int)CHECKS; ++i) {
        const CpOblResult *result = mt_judge(items[i]);
        const CpOblEstimate *estimate = &result->measured.old_fills;
        if (result->state != CP_OBL_NOT_CHECKED || result->measured.has_value || estimate->found != values[i].found
            || estimate->low != values[i].low || estimate->high != values[i].high) {
            wrong++;
            printf("check %d without the statement: %s\n", i, cp_obl_state_name(result->state));
        }
    }
    printf("%d checks: %u pass and %u fail. %u wrong\n", (int)CHECKS, counts[0], counts[1], wrong);
    return wrong == 0U && mt_failures() == 0 ? 0 : 1;
}
