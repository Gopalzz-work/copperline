#include <stdio.h>
#include "measure_testing.h"

/* Edits of the layer table and of the copper on one layer. The number of a layer is its place in
 * the table, so B.Cu gets another number with each new inner layer. */

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * UM, y * UM};
    return point;
}

/* ---- The layer table ----------------------------------------------------------------------- */

/* An empty board with this number of copper layers and an edge. */
static void board_with_layers(int count)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal)");
    for (int i = 1; i <= count - 2; ++i) {
        mt_add(" (%d \"In%d.Cu\" signal)", 2 + 2 * i, i);
    }
    mt_add(" (2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user) (5 \"F.SilkS\" user)"
           " (7 \"B.SilkS\" user) (25 \"Edge.Cuts\" user) (31 \"F.CrtYd\" user)"
           " (35 \"F.Fab\" user))\n");
    mt_add("(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
}

/* A capacitor on the bottom, between VDD and GND. */
static void bottom_capacitor(const char *name, CpBoardPoint at)
{
    mt_add("(footprint \"T:P2\" (layer \"B.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(property \"Value\" \"100n\" (at 0 0) (layer \"F.Fab\"))\n",
           name, (double)at.x / MM, (double)at.y / MM, name);
    for (int i = 0; i < 2; ++i) {
        mt_add("(pad \"%d\" smd rect (at %s 0) (size 0.8 0.9) (layers \"B.Cu\" \"B.Mask\")\n"
               " (net \"%s\") (uuid %s_%d))\n", i + 1, i == 0 ? "-0.8" : "0.8",
               i == 0 ? "VDD" : "GND", name, i + 1);
    }
    mt_add(")\n");
}

/* Two bottom capacitors above a plane on In1.Cu. C2 is nearer to the via of C1 than to its own. */
static void own_vias(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    bottom_capacitor("C1", at_um(20000, 20000));
    bottom_capacitor("C2", at_um(20000, 21000));
    mt_track("B.Cu", at_um(20800, 20200), at_um(22200, 20200), 300 * UM, "GND");
    mt_track("B.Cu", at_um(20800, 21000), at_um(24000, 21000), 300 * UM, "GND");
    mt_track("B.Cu", at_um(24000, 20000), at_um(24000, 21000), 200 * UM, "GND");
    mt_via("V1", at_um(22200, 20200), "GND");
    mt_via("V2", at_um(24000, 21000), "GND");
}

/* The search for own vias starts again if a new layer changes the number of B.Cu. The obligation
 * of C2 comes after the edit, so it uses the search of the first one if that stays. */
static void test_own_vias_after_new_layers(void)
{
    static const int counts[4] = {4, 6, 8, 4};
    uint32_t items[2] = {0U, 0U};
    mt_board();
    for (int i = 0; i < 4; ++i) {
        board_with_layers(counts[i]);
        own_vias();
        CHECK(mt_open(), "open the board");
        if (i < 2) {
            items[i] = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                                     i == 0 ? "S:C1 R:=GND" : "S:C2 R:=GND", -1, 3 * MM);
        }
        for (int k = 0; k < 2 && k <= i; ++k) {
            CHECK(mt_judge(items[k])->state == CP_OBL_PASS, "each capacitor has its own via");
        }
    }
}

/* A layer is a plane layer if its zones fill enough of the board. Here the zone of VDD becomes
 * larger, and the small GND area on the same layer is then a plane for the via of C1. */
static void test_own_via_after_larger_plane(void)
{
    const CpBoardBox small = {{10 * MM, 10 * MM}, {30 * MM, 30 * MM}};
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        const CpBoardBox other = {{40 * MM, 5 * MM}, {(i == 1 ? 95 : 42) * MM, 75 * MM}};
        if (i > 0) {
            mt_again();
        }
        mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
        mt_via("V1", at_um(21500, 20000), "GND");
        mt_track("F.Cu", at_um(20800, 20000), at_um(21500, 20000), 500 * UM, "GND");
        mt_plane("GND", "In1.Cu", small, NULL, 0U);
        mt_plane("VDD", "In1.Cu", other, NULL, 0U);
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1, 3 * MM)
                      : item;
        CHECK((mt_judge(item)->state == CP_OBL_PASS) == (i == 1), "only with the large zone");
    }
}

/* The store of the objects has the layers of each object from the round that read it. The table
 * gets two layers more, the answer uses the new numbers, and then the wide track at the pad goes
 * away. A comparison starts the memory again, so this test has none. */
static void test_removed_track_after_new_layers(void)
{
    static const int counts[4] = {2, 4, 4, 2};
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    uint32_t item = 0U;
    mt_board();
    mt_measure_once();
    for (int i = 0; i < 4; ++i) {
        const bool wide = (bool)(i != 2);
        board_with_layers(counts[i]);
        mt_plane("GND", "F.Cu", most, NULL, 0U);
        bottom_capacitor("C1", at_um(20000, 20000));
        mt_via("V1", at_um(22000, 20000), "GND");
        mt_via("V2", at_um(60000, 60000), "GND");
        mt_track("B.Cu", at_um(60000, 60000), at_um(65000, 60000), 300 * UM, "GND");
        mt_track("B.Cu", at_um(20800, 20000), at_um(22000, 20000), 300 * UM, "GND");
        if (wide) {
            mt_track("B.Cu", at_um(20800, 20000), at_um(22000, 20000), 900 * UM, "GND");
        }
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1", -1, 0) : item;
        CHECK(mt_judge(item)->state == (wide ? CP_OBL_PASS : CP_OBL_FAIL),
              "only the thin track is a neck");
    }
}

/* ---- A counterbore ------------------------------------------------------------------------- */

/* A blind via with a counterbore goes from F.Cu to In1.Cu. On the first board the planes are not
 * measured before, and on the others the edit is only on the other layers of the net. */
static void test_counterbore_on_other_layers(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    uint32_t items[2] = {0U, 0U};
    mt_board();
    for (int i = 0; i < 4; ++i) {
        const bool bored = (bool)(i % 2 == 0);
        mt_again();
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        mt_plane("VDD", "In2.Cu", most, NULL, 0U);
        mt_track("B.Cu", at_um(10000, 40000), at_um(40000, 40000), 200 * UM, "SIG");
        mt_track("F.Cu", at_um(10000, 40000), at_um(40000, 40000), 200 * UM, "D0");
        if (bored) {
            mt_add("(via blind (at 30 45) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
                   " (front_post_machining counterbore (size 0.5) (depth 0.1)) (net \"%s\")"
                   " (uuid bored))\n", i == 0 ? "VDD" : "GND");
        }
        CHECK(mt_open(), "open the board");
        for (int k = 0; k < 2 && i == 0; ++k) {
            items[k] = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS,
                                     k == 0 ? "S:=SIG R:=GND" : "S:=D0 R:=GND", -1, 0);
        }
        /* The answers read the area of the planes on all layers. The depth of a counterbore is not known,
         * so one of VDD or of GND has an effect on both. */
        for (int k = 0; k < 2; ++k) {
            CHECK(mt_judge(items[k])->state == (bored ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
                  "a counterbore of one of the two nets");
        }
    }
}

/* ---- Other nets ---------------------------------------------------------------------------- */

/* Copper that comes first in the file gives each other net and via another number in the index.
 * The meshes stay with their nets. The obligation of C2 comes after the edit and uses the planes
 * from before: mt_judge compares the names of its via and its pad with a new measurement. */
static void test_other_numbers(void)
{
    uint32_t items[3] = {0U, 0U, 0U};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        for (int k = 0; k < 2 * i; ++k) {
            static const char *const nets[4] = {"A0", "A1", "A2", "A3"};
            char name[8];
            (void)snprintf(name, sizeof name, "N%d", k);
            mt_via(name, at_um(70000 + 1000 * k, 60000), nets[k]);
        }
        own_vias();
        mt_two_pads("R1", "1", at_um(40000, 40000), 0, "SIG", "IN");
        mt_two_pads("R2", "1", at_um(50000, 40000), 0, "SIG", "OUT");
        mt_track("F.Cu", at_um(39200, 40000), at_um(39200, 43000), 200 * UM, "SIG");
        mt_track("F.Cu", at_um(39200, 43000), at_um(49200, 43000), 200 * UM, "SIG");
        mt_track("F.Cu", at_um(49200, 43000), at_um(49200, 40000), 200 * UM, "SIG");
        CHECK(mt_open(), "open the board");
        if (i < 2) {
            items[i] = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                                     i == 0 ? "S:C1 R:=GND" : "S:C2 R:=GND", -1, 3 * MM);
        }
        items[2] = i == 0 ? mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=SIG", -1, 20 * MM)
                          : items[2];
        mt_expect(items[2], CP_OBL_PASS, 16 * MM, UM);
        for (int k = 0; k < 2 && k <= i; ++k) {
            CHECK(mt_judge(items[k])->state == CP_OBL_PASS, "each capacitor has its own via");
        }
    }
}

/* A capacitor far away makes the net beside the trace a supply. The copper near the trace is the
 * same, but another signal is now the nearest one. */
static void test_pins_of_other_net(void)
{
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        mt_two_pads("R1", "1", at_um(40000, 40000), 0, "CLK", "GND");
        mt_track("F.Cu", at_um(39200, 40000), at_um(20000, 40000), 200 * UM, "CLK");
        mt_track("F.Cu", at_um(20000, 40500), at_um(35000, 40500), 200 * UM, "V5");
        mt_track("F.Cu", at_um(20000, 38800), at_um(35000, 38800), 200 * UM, "D0");
        mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 80 60)\n"
               "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"V5\")\n"
               " (pintype \"power_in\") (uuid U1_1)))\n");
        if (i == 1) {
            mt_two_pads("C1", "100n", at_um(80000, 65000), 0, "V5", "GND");
        }
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK R:=GND", MM / 10, -1)
                      : item;
        mt_expect(item, CP_OBL_PASS, (i == 1 ? 1000 : 300) * UM, UM);
    }
}

/* ---- Copper without a net ------------------------------------------------------------------ */

/* A track, a via and a rule area without a net are objects of obligations. Each of them can move
 * alone. */
static void test_moved_copper_without_net(void)
{
    static const char *const objects[3] = {"S:C1 A:@v0", "S:C1 A:-t0", "S:-t0 A:=GND"};
    uint32_t items[3] = {0U, 0U, 0U};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        const int32_t x = i == 1 ? 40000 : 25000;
        mt_again();
        mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
        mt_add("(via (at %.3f 20) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (uuid v0))\n"
               "(segment (start %.3f 20) (end %.3f 20) (width 0.6) (layer \"F.Cu\") (uuid t0))\n",
               x / 1000.0, x / 1000.0, x / 1000.0 + 2.0);
        CHECK(mt_open(), "open the board");
        for (int k = 0; k < 3; ++k) {
            items[k] = i == 0 ? mt_obligation(CP_OBL_GENERAL_DISTANCE, objects[k], 5 * MM, -1)
                              : items[k];
            /* The right side of C1 is at 21.2 mm, and that of a round end is 0.3 mm less. */
            mt_expect(items[k], i == 1 ? CP_OBL_PASS : CP_OBL_FAIL, (x - 21500) * UM, UM);
        }
    }
}

/* A second object can get the UUID of the object that an obligation names, on another net and at
 * another place. Then it is not clear which of them the obligation means. */
static void test_second_object_with_uuid(void)
{
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
        mt_via("v0", at_um(25000, 20000), "GND");
        if (i == 1) {
            mt_via("v0", at_um(60000, 60000), "D0");
        }
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:C1 A:@v0", MM, -1) : item;
        CHECK(mt_judge(item)->state == (i == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "one object has the UUID");
    }
}

void test_measure_edits_layers(void)
{
    test_second_object_with_uuid();
    test_counterbore_on_other_layers();
    test_moved_copper_without_net();
    test_other_numbers();
    test_pins_of_other_net();
    test_own_vias_after_new_layers();
    test_own_via_after_larger_plane();
    test_removed_track_after_new_layers();
}
