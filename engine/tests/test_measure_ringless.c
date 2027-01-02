#include <stdio.h>
#include <string.h>
#include "measure_testing.h"

/* Vias and pins without a ring on some layers or on all of them ("connected layers only" in KiCad).
 * The wall of the hole is copper on each layer. */

#define NO_INNER "(remove_unused_layers yes) (keep_end_layers yes)"
#define NO_RINGS "(remove_unused_layers yes) (keep_end_layers no)"

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * UM, y * UM};
    return point;
}

static void bare_via(const char *name, CpBoardPoint at, const char *net, const char *rings)
{
    mt_add("(via (at %.6f %.6f) (size 1) (drill 0.5) (layers \"F.Cu\" \"B.Cu\") %s"
           " (net \"%s\") (uuid %s))\n", (double)at.x / (double)MM, (double)at.y / (double)MM,
           rings, net, name);
}

/* CLK goes through a via or a pin to the back. With part, R1 has both nets, so its fan-out does not
 * count: the traces and the via do. SIG is beside the hole on an inner layer, at x = 20.6
 * or 20.9. The holes have 0.5 mm and 1 mm, and SIG has a width of 0.2 mm. */
static void trace_beside_hole(bool pin, bool part, const char *signal)
{
    const char *clock = strcmp(signal, "SIG") == 0 ? "CLK" : "CK_N";
    mt_track("F.Cu", at_um(10000, 10000), at_um(20000, 10000), 200 * UM, clock);
    mt_track("B.Cu", at_um(20000, 10000), at_um(20000, 30000), 200 * UM, clock);
    if (pin) {
        mt_add("(footprint \"T:J\" (layer \"F.Cu\") (uuid J1) (at 20 10)\n"
               "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 1) (layers \"*.Cu\")"
               " " NO_INNER " (net \"%s\") (uuid J1_1)))\n", clock);
    } else {
        bare_via("V1", at_um(20000, 10000), clock, NO_INNER);
    }
    if (part) {
        mt_two_pads("R1", "1k", at_um(50000, 50000), 0, clock, signal);
    }
    mt_track("In1.Cu", at_um(pin ? 20900 : 20600, 5000), at_um(pin ? 20900 : 20600, 15000),
             200 * UM, signal);
}

/* The correct values are 0.6 - 0.1 - 0.25 = 0.25 mm and 0.9 - 0.1 - 0.5 = 0.3 mm. */
static void test_spacing_at_hole(void)
{
    static const char *const objects[2] = {"S:=CLK", "S:=SIG"};
    for (int i = 0; i < 8; ++i) {
        const bool pin = (bool)(i % 2 == 1);
        const int64_t gap = (pin ? 300 : 250) * UM;
        mt_board();
        trace_beside_hole(pin, i >= 4, "SIG");
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, objects[i / 2 % 2], 400 * UM,
                                            -1);
        mt_expect(item, CP_OBL_FAIL, gap, 0);
        CHECK(mt_answer(item)->value.place_count > 0U
                  && strcmp(mt_answer(item)->places[0].layer, "In1.Cu") == 0, "the inner layer");
    }
}

static void test_pair_at_hole(void)
{
    mt_board();
    trace_beside_hole(false, false, "OTHER");
    mt_track("F.Cu", at_um(10000, 10400), at_um(19000, 10400), 200 * UM, "CK_P");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_SPACING, "S:=CK_P S:=CK_N", 400 * UM, -1);
    mt_expect(item, CP_OBL_FAIL, 250 * UM, 0);
}

/* The input goes through a via without rings on the inner layers. The guard ring is only on the two
 * outer layers, so the two inner layers have a gap each. */
static void test_guard_ring(void)
{
    static const int corners[5][2] = {{7, 7}, {33, 7}, {33, 13}, {7, 13}, {7, 7}};
    static const char *const layers[4] = {"F.Cu", "B.Cu", "In1.Cu", "In2.Cu"};
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        mt_track("F.Cu", at_um(10000, 10000), at_um(20000, 10000), 200 * UM, "IN");
        mt_track("B.Cu", at_um(20000, 10000), at_um(30000, 10000), 200 * UM, "IN");
        bare_via("V1", at_um(20000, 10000), "IN", NO_INNER);
        for (int k = 0; k < (i == 0 ? 2 : 4); ++k) {
            for (int side = 0; side < 4; ++side) {
                mt_track(layers[k], at_um(corners[side][0] * 1000, corners[side][1] * 1000),
                         at_um(corners[side + 1][0] * 1000, corners[side + 1][1] * 1000),
                         300 * UM, "GUARD");
            }
        }
        mt_via("V2", at_um(7000, 7000), "GUARD");
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD", -1, 0)
                      : item;
        mt_expect(item, i == 0 ? CP_OBL_FAIL : CP_OBL_PASS, i == 0 ? 2 * CP_OBL_SCALE : 0, 0);
    }
}

/* Each place for a new ground via beside pad 2 but one has a via of another net without any ring.
 * The new via keeps its distance to these holes. */
static void test_new_via(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    const CpBoardPoint holes[3] = {{22000 * UM, 20000 * UM}, {20800 * UM, 21000 * UM},
                                   {20800 * UM, 19000 * UM}};
    for (int i = 0; i < 2; ++i) {
        char name[8];
        mt_board();
        mt_two_pads("C1", "100n", at_um(20000, 20000), 0, "VDD", "GND");
        for (int k = 0; k < 3 - i; ++k) {
            (void)snprintf(name, sizeof name, "V%d", k);
            bare_via(name, holes[k], "SIG", NO_RINGS);
        }
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1,
                                            1 * MM);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "no own via");
        CHECK(i == 0 || strstr(mt_fix(item), "\"y_nm\":19") != NULL, "only the third side is free");
        CHECK(i == 1 || mt_fix(item)[0] == '\0', "no side is free");
    }
}

void test_measure_ringless(void)
{
    test_spacing_at_hole();
    test_pair_at_hole();
    test_guard_ring();
    test_new_via();
}
