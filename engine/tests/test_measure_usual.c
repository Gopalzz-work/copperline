#include <stdio.h>
#include "measure_testing.h"

/* Usual boards that no random board of the other tests has: parts with more than two nets beside a line, resistors in parallel,
 * texts on copper, and a part without a courtyard. The expected values come from the design of each board. */

typedef struct {
    const char *number;
    double x;
    double y;
    double width;
    double height;
    const char *net;
} Pad;

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)(x * 1e6 + 0.5), (int32_t)(y * 1e6 + 0.5)};
    return point;
}

static CpBoardBox box(double left, double top, double right, double bottom)
{
    const CpBoardBox result = {at(left, top), at(right, bottom)};
    return result;
}

/* A part on the top side, without a courtyard. The positions of its pads are on the board. */
static void part(const char *name, const Pad *pads, size_t count, bool holes)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at 0 0)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n", name, name);
    for (size_t i = 0U; i < count; ++i) {
        mt_add("(pad \"%s\" %s (at %.6f %.6f) (size %.6f %.6f)%s (net \"%s\") (uuid %s_%u))\n", pads[i].number,
               holes ? "thru_hole circle" : "smd rect", pads[i].x, pads[i].y, pads[i].width, pads[i].height,
               holes ? " (drill 1) (layers \"*.Cu\" \"*.Mask\")" : " (layers \"F.Cu\" \"F.Mask\")",
               pads[i].net, name, (unsigned)i);
    }
    mt_add(")\n");
}

typedef struct {
    double x;
    double y;
} Corner;

static void line(const char *net, int32_t width, const Corner *corners, size_t count)
{
    for (size_t i = 0U; i + 1U < count; ++i) {
        mt_track("F.Cu", at(corners[i].x, corners[i].y), at(corners[i + 1U].x, corners[i + 1U].y), width, net);
    }
}

/* ---- Parts with more than two nets in a line --------------------------------------------------------- */

/* A connector, a fuse in the line, and a protection diode behind the fuse. A charger has a pin on each side of the fuse. The board
 * does not say if the charger connects its pins, so the way from the connector to the diode is not known. */
static void charger_board(bool first)
{
    static const Pad connector[] = {{"1", 5, 10, 2, 2, "VBUS"}, {"2", 5, 15, 2, 2, "GND"}};
    static const Pad fuse[] = {{"1", 28.3, 34, 1.2, 1.8, "VBUS"}, {"2", 31.7, 34, 1.2, 1.8, "VBUS_F"}};
    static const Pad charger[] = {{"1", 15.3, 10.095, 1.5, 0.6, "VBUS"}, {"2", 15.3, 11.365, 1.5, 0.6, "EN"},
                                  {"3", 15.3, 12.635, 1.5, 0.6, "STAT"}, {"4", 15.3, 13.905, 1.5, 0.6, "GND"},
                                  {"5", 20.7, 13.905, 1.5, 0.6, "PG"}, {"6", 20.7, 12.635, 1.5, 0.6, "BAT"},
                                  {"7", 20.7, 11.365, 1.5, 0.6, "SW"}, {"8", 20.7, 10.095, 1.5, 0.6, "VBUS_F"}};
    static const Pad diode[] = {{"1", 28, 10, 1.4, 1.4, "VBUS_F"}, {"2", 28, 14, 1.4, 1.4, "GND"}};
    static const Corner input[] = {{5, 10}, {5, 34}, {28.3, 34}};
    static const Corner output[] = {{31.7, 34}, {40, 34}, {40, 10}, {28, 10}};
    static const Corner sense_in[] = {{5, 10}, {15.3, 10.095}};
    static const Corner sense_out[] = {{28, 10}, {20.7, 10.095}};
    static const Corner ground[] = {{28, 14}, {28, 16}};
    part("J1", connector, 2U, true);
    if (first) {
        part("U3", charger, 8U, false);
    }
    part("F1", fuse, 2U, false);
    if (!first) {
        part("U3", charger, 8U, false);
    }
    part("D1", diode, 2U, false);
    line("VBUS", MM, input, 3U);
    line("VBUS_F", MM, output, 4U);
    line("VBUS", 300 * UM, sense_in, 2U);
    line("VBUS_F", 300 * UM, sense_out, 2U);
    line("GND", 800 * UM, ground, 2U);
    mt_via("V1", at(28, 16), "GND");
    mt_plane("GND", "B.Cu", box(1, 1, 59, 39), NULL, 0U);
}

static void test_charger_beside_fuse(void)
{
    mt_board();
    for (int first = 0; first < 2; ++first) {
        mt_again();
        charger_board(first != 0);
        CHECK(mt_open(), "a charger with a pin on each side of a fuse");
        const uint32_t distance = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1, 40 * MM);
        const uint32_t width = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1", 800 * UM, -1);
        const uint32_t branch = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1, 30 * MM);
        const uint32_t items[3] = {distance, width, branch};
        for (size_t i = 0U; i < 3U; ++i) {
            CHECK(mt_judge(items[i])->state == CP_OBL_NOT_CHECKED && !mt_judge(items[i])->measured.has_value, "a charger beside a fuse");
            CHECK(mt_note_has(items[i], "can also go through U3"), "the note names the charger");
        }
    }
}

/* Two lines through one part with four pins. The board does not say which pins of the part belong together. */
static void pack_board(const char *name, bool turned)
{
    static const Pad connector[] = {{"1", 5, 20, 1.6, 1.6, "A1"}, {"2", 5, 22.5, 1.6, 1.6, "A2"}, {"3", 5, 27, 1.6, 1.6, "GND"}};
    const Pad pack[] = {{"1", 19, 20.75, 0.9, 0.5, "A1"}, {"2", 19, 21.75, 0.9, 0.5, "A2"},
                        {"3", 21, 21.75, 0.9, 0.5, turned ? "B1" : "B2"}, {"4", 21, 20.75, 0.9, 0.5, turned ? "B2" : "B1"}};
    static const Pad diode[] = {{"1", 40, 20.75, 0.6, 0.6, "B1"}, {"2", 40, 35.25, 0.6, 0.6, "B2"}, {"3", 42, 21.25, 0.6, 0.6, "GND"}};
    static const Corner lines[4][2] = {{{5, 20}, {19, 20.75}}, {{5, 22.5}, {19, 21.75}},
                                       {{21, 20.75}, {40, 20.75}}, {{21, 21.75}, {40, 35.25}}};
    part("J1", connector, 3U, true);
    part(name, pack, 4U, false);
    part("D1", diode, 3U, false);
    line("A1", 200 * UM, lines[0], 2U);
    line("A2", 200 * UM, lines[1], 2U);
    line(turned ? "B2" : "B1", 200 * UM, lines[2], 2U);
    line(turned ? "B1" : "B2", 200 * UM, lines[3], 2U);
    mt_via("V1", at(42, 23), "GND");
    line("GND", 200 * UM, (const Corner[]){{42, 21.25}, {42, 23}}, 2U);
    mt_plane("GND", "B.Cu", box(1, 1, 59, 39), NULL, 0U);
}

static void test_two_lines_in_a_part(void)
{
    static const char *const names[3] = {"RN1", "L1", "FL1"};
    static const CpOblRuleId rules[3] = {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_PROTECTION_SIDE_BRANCH,
                                         CP_OBL_PROTECTION_TRACE_WIDTH};
    for (size_t i = 0U; i < 3U; ++i) {
        mt_board();
        pack_board(names[i], false);
        CHECK(mt_open(), "a part with two lines");
        for (size_t k = 0U; k < 3U; ++k) {
            const bool width = (bool)(k == 2U);
            const uint32_t item = mt_obligation(rules[k], "S:D1.1 S:D1.2 V:J1.1 V:J1.2", width ? 100 * UM : -1,
                                                width ? -1 : 500 * MM);
            const CpOblResult *result = mt_judge(item);
            CHECK(result->state == CP_OBL_NOT_CHECKED && !result->measured.has_value, names[i]);
            CHECK(mt_note_has(item, names[i]), "the note names the part");
        }
    }
}

/* Two fuses in parallel. The current can go through each of them, and the order in the file does not choose one. */
static void test_fuses_in_parallel(void)
{
    static const Pad connector[] = {{"1", 5, 10, 2, 2, "VRAW"}, {"2", 5, 15, 2, 2, "GND"}};
    static const Pad fuses[3][2] = {{{"1", 14, 10, 1.2, 1.8, "VRAW"}, {"2", 17, 10, 1.2, 1.8, "VIN"}},
                                    {{"1", 14, 13, 1.2, 1.8, "VRAW"}, {"2", 17, 13, 1.2, 1.8, "VIN"}},
                                    {{"1", 14, 13, 1.2, 1.8, "VRAW"}, {"2", 17, 13, 1.2, 1.8, "MID"}}};
    static const Pad last[] = {{"1", 19, 13, 0.8, 0.8, "MID"}, {"2", 21, 13, 0.8, 0.8, "VIN"}};
    static const Pad diode[] = {{"1", 28, 10, 1.4, 1.4, "VIN"}, {"2", 28, 14, 1.4, 1.4, "GND"}};
    static const Pad load[] = {{"1", 40, 10, 1.4, 1.4, "VIN"}, {"2", 40, 14, 1.4, 1.4, "GND"}, {"3", 44, 14, 1.4, 1.4, "OUT"}};
    static const CpOblRuleId rules[4] = {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_PROTECTION_SIDE_BRANCH,
                                         CP_OBL_PROTECTION_TRACE_WIDTH, CP_OBL_PROTECTION_PATH_ORDER};
    mt_board();
    for (int i = 0; i < 5; ++i) {
        const bool alone = (bool)(i == 3);
        const bool open = (bool)(i == 4); /* The trace behind the fuses is missing. */
        mt_again();
        part("J1", connector, 2U, true);
        part(i == 1 ? "F2" : "F1", fuses[i == 1 ? 1 : 0], 2U, false);
        if (!alone) {
            part(i == 1 ? "F1" : "F2", fuses[i == 0 || open ? 1 : (i == 1 ? 0 : 2)], 2U, false);
        }
        if (i == 2) {
            part("R1", last, 2U, false);
            line("MID", 500 * UM, (const Corner[]){{17, 13}, {19, 13}}, 2U);
        }
        part("D1", diode, 2U, false);
        part("U1", load, 3U, false);
        line("VRAW", MM, (const Corner[]){{5, 10}, {14, 10}, {14, 13}}, 3U);
        line("VIN", MM, (const Corner[]){{open ? 22 : 17, 10}, {40, 10}}, 2U);
        line("VIN", 500 * UM, i == 2 ? (const Corner[]){{21, 13}, {21, 10}} : (const Corner[]){{17, 13}, {17, 10}}, 2U);
        line("GND", MM, (const Corner[]){{28, 14}, {28, 16}}, 2U);
        mt_via("V1", at(28, 16), "GND");
        mt_plane("GND", "B.Cu", box(1, 1, 59, 39), NULL, 0U);
        CHECK(mt_open(), "fuses in parallel");
        for (size_t k = 0U; k < 4U; ++k) {
            const uint32_t item = mt_obligation(rules[k], "S:D1.1 V:J1.1", k == 2U ? 100 * UM : -1, k == 2U ? -1 : (k == 3U ? 0 : 60 * MM));
            CHECK(mt_judge(item)->state == (alone ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), cp_obl_rule(rules[k])->name);
            CHECK(alone || open || mt_note_has(item, "The line can also go through "), "the note names a fuse");
            CHECK(!open || k != 3U || !mt_judge(item)->measured.has_value, "a fuse is no circuit before the protection part");
        }
    }
}

/* ---- A thermal pad on both sides ----------------------------------------------------------------------------- */

/* The library has parts with an equal copper area on the other side of the board, and plated holes between the two. The part is
 * on one side only: the vias must go to another layer, and the copper on each side cools the pad. */
static void test_pad_on_both_sides(void)
{
    static const struct {
        const char *side;    /* Of the part. */
        const char *plane;   /* The only layer with a zone. */
        CpOblState contact;
    } rows[] = {{"F.Cu", "F.Cu", CP_OBL_FAIL}, {"F.Cu", "B.Cu", CP_OBL_PASS}, {"B.Cu", "B.Cu", CP_OBL_FAIL},
                {"B.Cu", "F.Cu", CP_OBL_PASS}, {"F.Cu", "In1.Cu", CP_OBL_PASS}};
    const CpBoardBox pour = box(10, 10, 50, 50);
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        mt_again();
        mt_add("(footprint \"T:EP\" (layer \"%s\") (uuid U1) (at 30 30)\n"
               "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (zone_connect 2) (uuid U1_f))\n"
               "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"B.Cu\") (net \"GND\") (zone_connect 2) (uuid U1_b))\n", rows[i].side);
        for (int k = 0; k < 4; ++k) {
            mt_add("(pad \"9\" thru_hole circle (at %d %d) (size 0.6 0.6) (drill 0.3) (layers \"*.Cu\") (net \"GND\")"
                   " (zone_connect 2) (uuid U1_%d))\n", k % 2 * 2 - 1, k / 2 * 2 - 1, k);
        }
        mt_add(")\n");
        mt_plane("GND", rows[i].plane, pour, NULL, 0U);
        CHECK(mt_open(), "a thermal pad on both sides");
        const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 1500 * MM, -1);
        const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.9", 4 * MM, -1);
        const uint32_t area = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", 1500 * MM, -1);
        CHECK(mt_judge(contact)->state == rows[i].contact && mt_judge(vias)->state == rows[i].contact, "the other layers");
        CHECK(mt_judge(area)->state == (i == 4U ? CP_OBL_FAIL : CP_OBL_PASS), "the copper on the two sides");
    }
}

/* The pad on the back has nine vias in it, and the zone is only a little larger than the pad. The copper of the vias is in the pad,
 * so it does not count two times, and the filled copper is seen. */
static void test_vias_in_back_pad(void)
{
    mt_board();
    mt_add("(footprint \"T:EP\" (layer \"F.Cu\") (uuid U1) (at 30 30)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (zone_connect 2) (uuid U1_f))\n"
           "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"B.Cu\") (net \"GND\") (zone_connect 2) (uuid U1_b))\n");
    for (int k = 0; k < 9; ++k) {
        mt_add("(pad \"9\" thru_hole circle (at %d %d) (size 0.6 0.6) (drill 0.3) (layers \"*.Cu\") (net \"GND\")"
               " (zone_connect 2) (uuid U1_%d))\n", k % 3 - 1, k / 3 - 1, k);
    }
    mt_add(")\n");
    mt_plane("GND", "B.Cu", box(28.35, 28.35, 31.65, 31.65), NULL, 0U);
    CHECK(mt_open(), "a pad on the back with vias");
    mt_expect(mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 10 * MM, -1), CP_OBL_PASS, 10890 * UM, 50 * UM);
}

/* A thermal via with the number of the pad or another one, in a pad with a usual or a special shape. The relief around the via is no neck
 * for the plane on the back. In some zones, only plated pads have a relief, and the thermal pad on the front has none. */
static void test_via_in_special_pad(void)
{
    static const char *const shapes[2] = {
        "rect (at 0 0) (size 3 3)",
        "custom (at 0 0) (size 1 1) (options (clearance outline) (anchor rect)) (primitives (gr_poly (pts (xy -1.5 -1.5) (xy 1.5 -1.5)"
        " (xy 1.5 1.5) (xy -1.5 1.5)) (width 0) (fill yes)))"};
    const CpBoardBox gaps[4] = {box(29.75, 29.4, 30.25, 29.7), box(29.75, 30.3, 30.25, 30.6), box(29.4, 29.75, 29.7, 30.25),
                                box(30.3, 29.75, 30.6, 30.25)};
    mt_board();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        mt_add("(footprint \"T:EP\" (layer \"F.Cu\") (uuid U1) (at 30 30)\n"
               "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"9\" smd %s (layers \"F.Cu\") (net \"GND\") (uuid U1_9))\n"
               "(pad \"%s\" thru_hole circle (at 0 0) (size 0.6 0.6) (drill 0.3) (layers \"*.Cu\") (net \"GND\") (uuid U1_v)))\n",
               shapes[i / 2], i % 2 == 0 ? "9" : "1");
        if (i % 2 == 1) {
            mt_relief_at_holes();
        }
        mt_plane("GND", "B.Cu", box(10, 10, 50, 50), gaps, 4U);
        if (i % 2 == 1) {
            mt_relief_at_holes();
            mt_plane("GND", "F.Cu", box(10, 10, 50, 40), NULL, 0U);
        }
        CHECK(mt_open(), "a thermal via in a pad with a special shape");
        mt_expect(mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", 1000 * MM, -1), i % 2 == 1 ? CP_OBL_PASS : CP_OBL_FAIL,
                  (i % 2 == 1 ? 1200 : 9) * MM, 0);
        mt_expect(mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.9", MM, -1), CP_OBL_PASS, MM, 0);
        mt_expect(mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 1500 * MM, -1), CP_OBL_PASS, 1599400 * UM, MM);
    }
}

/* A plane with many clearance holes needs memory for about the corners of its copper, and not for many times more. */
static void test_many_holes(void)
{
    enum { HOLES = 400, IN_ROW = 20, VERTICES = 12000 };
    static const Pad pads[] = {{"1", 5, 5, 3, 3, "GND"}, {"2", 5, 8, 1, 1, "OUT"}};
    static CpBoardBox holes[HOLES];
    mt_board();
    part("U1", pads, 2U, false);
    for (int i = 0; i < (int)HOLES; ++i) {
        const CpBoardPoint via = at(10 + 2 * (i % (int)IN_ROW), 10 + 1.25 * (i / (int)IN_ROW));
        char name[16];
        (void)snprintf(name, sizeof name, "V%d", i);
        mt_via(name, via, "SIG");
        holes[i] = (CpBoardBox){{via.x - 500 * UM, via.y - 500 * UM}, {via.x + 500 * UM, via.y + 500 * UM}};
    }
    mt_plane("GND", "F.Cu", box(1, 1, 59, 39), holes, HOLES);
    mt_small_memory(VERTICES);
    CHECK(mt_open(), "a plane with many holes");
    mt_expect(mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.1", 1000 * MM, -1), CP_OBL_PASS, 1804 * MM, MM);
}

/* The ring of the via is as wide as the thermal pad, and it is on the edge of the plane. Its ring on the plane is sufficient. The same is
 * true for an oval ring, and for a via in the plane that has no ring there. */
static void test_ring_at_edge(void)
{
    static const char *const vias[4] = {"(size 0.6 0.6)", "(size 0.5 0.7)", "(size 0.7 0.5)",
                                        "(size 0.6 0.6) (remove_unused_layers yes) (keep_end_layers no)"};
    static const int32_t areas[4] = {1596800, 1596800, 1596800, 1600000};
    static const Pad pads[] = {{"1", 30, 30, 1, 0.6, "GND"}, {"2", 30, 33, 1, 0.6, "OUT"}};
    const CpBoardBox opening = box(29.8, 29, 31.5, 31);
    mt_board();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        part("U1", pads, 2U, false);
        mt_add("(footprint \"T:VIA\" (layer \"F.Cu\") (uuid U2) (at 30 30)\n"
               "(property \"Reference\" \"U2\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"1\" thru_hole oval (at 0 0) %s (drill 0.3) (layers \"*.Cu\") (net \"GND\") (uuid U2_1)))\n", vias[i]);
        mt_plane("GND", "B.Cu", box(10, 10, 50, 50), i < 3 ? &opening : NULL, i < 3 ? 1U : 0U);
        CHECK(mt_open(), "a via on the edge of the plane");
        mt_expect(mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.1", MM, -1), CP_OBL_PASS, MM, 0);
        mt_expect(mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.1", 1500 * MM, -1), CP_OBL_PASS, areas[i] * (int64_t)UM, MM);
    }
}

static const CpOblRuleId line_rules[4] = {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_PROTECTION_SIDE_BRANCH,
                                          CP_OBL_PROTECTION_TRACE_WIDTH, CP_OBL_PROTECTION_PATH_ORDER};

/* A connector at (5, 10), a part in the line, a fuse, and a protection diode at (45, 10). */
static void end_line(const char *first, const char *last)
{
    const Pad connector[] = {{"1", 5, 10, 2, 2, first}, {"2", 5, 15, 2, 2, "GND"}};
    const Pad fuse[] = {{"1", 33, 10, 1.2, 1.8, last}, {"2", 36, 10, 1.2, 1.8, "LINE"}};
    static const Pad diode[] = {{"1", 45, 10, 1.4, 1.4, "LINE"}, {"2", 45, 14, 1.4, 1.4, "GND"}};
    static const Pad load[] = {{"1", 52, 10, 1.4, 1.4, "LINE"}, {"2", 52, 14, 1.4, 1.4, "GND"}, {"3", 56, 14, 1.4, 1.4, "OUT"}};
    part("J1", connector, 2U, true);
    part("F1", fuse, 2U, false);
    part("D1", diode, 2U, false);
    part("U1", load, 3U, false);
    line("LINE", MM, (const Corner[]){{36, 10}, {52, 10}}, 2U);
    line("GND", MM, (const Corner[]){{45, 14}, {45, 16}}, 2U);
    mt_via("V1", at(45, 16), "GND");
    mt_plane("GND", "B.Cu", box(1, 1, 59, 39), NULL, 0U);
}

/* No rule for the line has a value, and each note names this part. */
static void expect_more_ways(const char *name)
{
    static char text[64];
    (void)snprintf(text, sizeof text, "can also go through %s", name);
    for (size_t k = 0U; k < 4U; ++k) {
        const uint32_t item = mt_obligation(line_rules[k], "S:D1.1 V:J1.1", k == 2U ? 100 * UM : -1, k == 2U ? -1 : (k == 3U ? 0 : 90 * MM));
        const CpOblResult *judged = mt_judge(item);
        CHECK(judged->state == CP_OBL_NOT_CHECKED && !judged->measured.has_value, cp_obl_rule(line_rules[k])->name);
        CHECK(mt_note_has(item, text), text);
    }
}

/* A choke with a capacitor from each side of it to the shield. The only way through parts with two nets is through the two
 * capacitors, but the line goes through the choke. A transistor with a resistor beside it is the same. */
static void test_ways_around_part(void)
{
    static const Pad choke[] = {{"1", 18, 10, 1, 1, "A1"}, {"2", 22, 10, 1, 1, "B1"}, {"3", 22, 12, 1, 1, "B2"}, {"4", 18, 12, 1, 1, "A2"}};
    static const Pad before[] = {{"1", 14, 10, 1, 1, "A1"}, {"2", 14, 6, 1, 1, "PE"}};
    static const Pad behind[] = {{"1", 26, 6, 1, 1, "PE"}, {"2", 26, 10, 1, 1, "B1"}};
    static const Pad transistor[] = {{"1", 20, 12, 1, 1, "GATE"}, {"2", 18, 10, 1, 1, "A1"}, {"3", 22, 10, 1, 1, "B1"}};
    static const Pad resistor[] = {{"1", 18, 6, 1, 1, "A1"}, {"2", 22, 6, 1, 1, "B1"}};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        end_line("A1", "B1");
        part(i == 0 ? "L1" : "Q1", i == 0 ? choke : transistor, i == 0 ? 4U : 3U, false);
        line("A1", MM, (const Corner[]){{5, 10}, {18, 10}}, 2U);
        line("B1", MM, (const Corner[]){{22, 10}, {33, 10}}, 2U);
        if (i == 0) {
            part("C1", before, 2U, false);
            part("C2", behind, 2U, false);
            line("PE", 500 * UM, (const Corner[]){{14, 6}, {26, 6}}, 2U);
        } else {
            part("R1", resistor, 2U, false);
            line("A1", 500 * UM, (const Corner[]){{18, 10}, {18, 6}}, 2U);
            line("B1", 500 * UM, (const Corner[]){{22, 6}, {22, 10}}, 2U);
        }
        CHECK(mt_open(), "two ways around a part");
        expect_more_ways(i == 0 ? "L1" : "Q1");
    }
}

/* A capacitor from each side of a fuse to ground is no second way, also with a resistor before the first one. */
static void test_capacitors_to_ground(void)
{
    static const Pad before[2][2] = {{{"1", 14, 10, 1, 1, "A1"}, {"2", 14, 6, 1, 1, "GND"}}, {{"1", 14, 3, 1, 1, "MID"}, {"2", 18, 3, 1, 1, "GND"}}};
    static const Pad resistor[] = {{"1", 14, 10, 1, 1, "A1"}, {"2", 14, 6, 1, 1, "MID"}};
    static const Pad behind[] = {{"1", 40, 10, 1, 1, "LINE"}, {"2", 40, 6, 1, 1, "GND"}};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        end_line("A1", "A1");
        part("C1", before[i], 2U, false);
        part("C2", behind, 2U, false);
        if (i == 1) {
            part("R1", resistor, 2U, false);
            line("MID", 500 * UM, (const Corner[]){{14, 6}, {14, 3}}, 2U);
        }
        line("A1", MM, (const Corner[]){{5, 10}, {33, 10}}, 2U);
        mt_via("V2", i == 0 ? at(14, 6) : at(18, 3), "GND");
        mt_via("V3", at(40, 6), "GND");
        CHECK(mt_open(), "capacitors before and behind a fuse");
        for (size_t k = 0U; k < (i == 0 ? 4U : 3U); ++k) {
            const uint32_t item = mt_obligation(line_rules[k], "S:D1.1 V:J1.1", k == 2U ? 100 * UM : -1, k == 2U ? -1 : (k == 3U ? 0 : 60 * MM));
            CHECK(mt_judge(item)->state == CP_OBL_PASS, cp_obl_rule(line_rules[k])->name);
        }
    }
}

/* A choke of which only one line is used has two nets. Its two other pads have no net, so they carry no line. */
static void test_choke_with_one_line(void)
{
    static const Pad choke[] = {{"1", 18, 10, 1, 1, "A1"}, {"2", 22, 10, 1, 1, "B1"}, {"3", 22, 12, 1, 1, ""}, {"4", 18, 12, 1, 1, ""}};
    mt_board();
    end_line("A1", "B1");
    part("L1", choke, 4U, false);
    line("A1", MM, (const Corner[]){{5, 10}, {18, 10}}, 2U);
    line("B1", MM, (const Corner[]){{22, 10}, {33, 10}}, 2U);
    CHECK(mt_open(), "a choke with one line");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1, 60 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_PASS && !mt_note_has(item, "more than two nets"), "the way through the choke is known");
}

/* The pad of a resistor is on the edge of a wide trace, beside the shortest route. It comes first if it is before the place
 * where the branch to the protection part starts. */
static void test_pad_on_wide_trace(void)
{
    static const double places[5] = {15.0, 24.0, 25.2, 26.5, 32.0};
    static const Pad connector[] = {{"1", 5, 10, 2, 2, "LINE"}, {"2", 5, 15, 2, 2, "GND"}};
    static const Pad diode[] = {{"1", 25, 5, 1, 1, "LINE"}, {"2", 25, 2.5, 1, 1, "GND"}};
    mt_board();
    for (int i = 0; i < 5; ++i) {
        const Pad resistor[] = {{"1", places[i], 11, 0.6, 0.6, "LINE"}, {"2", places[i], 13, 0.6, 0.6, "OUT"}};
        mt_again();
        part("J1", connector, 2U, true);
        part("D1", diode, 2U, false);
        part("R1", resistor, 2U, false);
        line("LINE", 1500 * UM, (const Corner[]){{5, 10}, {40, 10}}, 2U);
        line("LINE", 500 * UM, (const Corner[]){{25, 10}, {25, 5}}, 2U);
        mt_plane("GND", "B.Cu", box(1, 1, 59, 39), NULL, 0U);
        CHECK(mt_open(), "a resistor on a wide trace");
        mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0), i < 2 ? CP_OBL_FAIL : CP_OBL_PASS, i < 2 ? MM : 0, 0);
    }
}

/* ---- A via beside a pad with a thermal relief -------------------------------------------------------------- */

/* The relief of a diode is between two strips of the plane that are narrower than the thermal pad. A relief is no neck, also if
 * the ring of a via beside the pad goes into the gap. Two traces from the pad divide the gap, and one part of it does not touch
 * the pad. With a via of another net in the gap, it is not clear if the opening is a neck. The same is true for the plane that a
 * thermal pad on the back reaches with its via. */
static void test_via_at_relief(void)
{
    static const Pad thermal[] = {{"1", 10, 5, 3, 3, "GND"}, {"2", 10, 20, 1, 1, "OUT"}};
    static const Pad diode[] = {{"2", 30, 5, 2, 2, "GND"}};
    const CpBoardBox gaps[4] = {box(29.2, 3.7, 30.8, 4), box(29.2, 6, 30.8, 6.3), box(28.7, 4.2, 29, 5.8), box(31, 4.2, 31.3, 5.8)};
    static const Corner forks[2][4] = {{{29.75, 3.5}, {30, 4.2}, {30.1, 3.92}, {30.25, 3.5}},
                                       {{29.75, 6.5}, {30, 5.8}, {30.1, 6.08}, {30.25, 6.5}}};
    static const char *const nets[4] = {NULL, "GND", "SIG", NULL};
    mt_board();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        part("U1", thermal, 2U, false);
        part("D1", diode, 1U, false);
        mt_plane("GND", "F.Cu", box(1, 1, 59, 9), gaps, 4U);
        if (nets[i] != NULL) {
            mt_via("V1", at(30, i == 1 ? 3.5 : 3.8), nets[i]);
            mt_via("V2", at(30, i == 1 ? 6.5 : 6.2), nets[i]);
        }
        for (int k = 0; i == 3 && k < 2; ++k) {
            line("GND", 200000, forks[k], 4U);
        }
        mt_add("(footprint \"T:EP\" (layer \"B.Cu\") (uuid U2) (at 18 5)\n"
               "(property \"Reference\" \"U2\" (at 0 0) (layer \"B.Fab\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 3 3) (layers \"B.Cu\") (net \"GND\") (uuid U2_1)))\n");
        mt_via("V3", at(18, 5), "GND");
        CHECK(mt_open(), "a via beside a pad with a relief");
        const uint32_t items[2] = {mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.1", 450 * MM, -1),
                                   mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U2.1", 450 * MM, -1)};
        for (size_t k = 0U; k < 2U; ++k) {
            CHECK(mt_judge(items[k])->state == (i == 2 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS), i == 2 ? "an opening" : "a relief is no neck");
            CHECK(i != 2 || mt_note_has(items[k], "It is not clear if this copper is a neck"), "the note says why");
        }
    }
}

/* A trace is no copper for the heat. So the copper area is the same with and without traces from D1 across its relief: around D1,
 * around pads of more sizes with an area that ends at different places of the relief, and with a relief that joins a larger
 * opening. */
static void test_traces_across_relief(void)
{
    static const Pad diode[] = {{"2", 30, 5, 2, 2, "GND"}};
    static const Corner forks[2][3] = {{{29.75, 3.5}, {30, 4.2}, {30.25, 3.5}}, {{29.75, 6.5}, {30, 5.8}, {30.25, 6.5}}};
    static const char *const subjects[2] = {"S:U1.1", "S:D1.2"};
    double areas[2] = {0.0, 0.0};
    mt_board();
    for (int i = 0; i < 48; ++i) {
        const double size = 3.2 + 0.4 * (double)(i / 4);
        const Pad thermal[] = {{"1", 10, 5, size, size, "GND"}};
        const CpBoardBox gaps[4] = {box(29.2, i / 2 % 2 != 0 ? 2.5 : 3.7, 30.8, 4), box(29.2, 6, 30.8, 6.3), box(28.7, 4.2, 29, 5.8),
                                    box(31, 4.2, 31.3, 5.8)};
        mt_again();
        part("U1", thermal, 1U, false);
        part("D1", diode, 1U, false);
        mt_plane("GND", "F.Cu", box(1, 1, 59, 9), gaps, 4U);
        for (int k = 0; i % 2 != 0 && k < 2; ++k) {
            line("GND", 200000, forks[k], 3U);
        }
        CHECK(mt_open(), "traces across a relief");
        for (int k = 0; k < 2; ++k) {
            const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, subjects[k], 1 * MM, -1);
            CHECK(mt_judge(item)->state == CP_OBL_PASS, "the area is known");
            const double area = (double)mt_answer(item)->value.low;
            CHECK(i % 2 == 0 || fabs(areas[k] - area) <= 1000.0, "traces do not change the copper area");
            areas[k] = area;
        }
    }
}

/* A trace beneath the relief of a pad goes along the gap. Two traces from the pad to the plane make a small opening there that
 * does not touch the pad. The same opening far from a pad is a gap, and also an opening where the reliefs of two pads
 * overlap, one without a trace, and one that goes farther than the gap. */
static void test_gap_between_traces(void)
{
    static const Pad pads[] = {{"1", 40, 40, 2, 2, "GND"}, {"2", 40, 37.5, 2, 2, "GND"}};
    static const Corner beside[2] = {{40.2, 38.4}, {40.2, 39.1}};
    static const Corner fork[3] = {{39.75, 38.5}, {40, 39.2}, {40.25, 38.5}};
    const CpBoardBox gaps[4] = {box(39.2, 38.7, 40.8, 39), box(39.2, 41, 40.8, 41.3), box(38.7, 39.2, 39, 40.8), box(41, 39.2, 41.3, 40.8)};
    const CpBoardBox both = box(39.9, 38.6, 40.1, 38.9);
    const CpBoardBox tall = box(39.9, 37.9, 40.1, 38.9);
    mt_board();
    for (int i = 0; i < 7; ++i) {
        mt_again();
        if (i != 2) {
            part("C1", pads, i == 3 || i == 4 ? 2U : 1U, false);
        }
        if (i == 1 || i == 4 || i == 6) {
            line("GND", 200000, i == 1 ? fork : beside, i == 1 ? 3U : 2U);
        }
        mt_plane("GND", "F.Cu", box(1, 1, 99, 79), i > 2 ? (i == 6 ? &tall : &both) : gaps, i > 2 ? 1U : 4U);
        mt_track("B.Cu", at(20, 38.8), at(60, 38.8), 200 * UM, "SIG");
        CHECK(mt_open(), "a trace beneath a relief");
        const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
        CHECK(mt_judge(item)->state == (i >= 2 ? CP_OBL_FAIL : CP_OBL_PASS), i >= 2 ? "a gap" : "a relief is no gap");
    }
}

/* ---- A mounting hole in a plane --------------------------------------------------------------------------- */

/* The opening around an unplated hole is the same as that around a pin: only a large one is an edge of the plane. */
static void test_mounting_hole(void)
{
    mt_board();
    for (int large = 0; large < 2; ++large) {
        const double half = large != 0 ? 1.6 : 1.4;
        const CpBoardBox opening = box(48 - half, 40 - half, 48 + half, 40 + half);
        mt_again();
        mt_two_pads("Y1", "16MHz", at(40, 40), 0, "XI", "XO");
        mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 48 40)\n"
               "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"\" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers \"*.Cu\" \"*.Mask\") (uuid H1_p)))\n");
        mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), &opening, 1U);
        CHECK(mt_open(), "a mounting hole near a crystal");
        const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", 20 * MM, -1);
        CHECK(mt_judge(item)->state == (large != 0 ? CP_OBL_FAIL : CP_OBL_PASS), "the edge of the plane");
    }
}

/* ---- Resistors in parallel in a sense line --------------------------------------------------------------- */

/* The trace to R10 starts on the pad of the shunt and is beside the other line. The trace to R11 starts on the load trace. */
static void sense_board(int order)
{
    static const Pad shunt[] = {{"1", 20, 22, 3, 1.6, "ISP"}, {"2", 20, 18, 3, 1.6, "ISN"}};
    static const Pad load[] = {{"1", 8, 22, 2, 2, "ISP"}, {"2", 8, 18, 2, 2, "ISN"}};
    static const Pad amplifier[] = {{"1", 50, 20.5, 1, 0.4, "SF"}, {"2", 50, 19.5, 1, 0.4, "ISN"}};
    static const Pad near[] = {{"1", 44, 20.55, 0.5, 0.5, "ISP"}, {"2", 45, 20.55, 0.5, 0.5, "SF"}};
    static const Pad far[] = {{"1", 29.5, 30, 0.5, 0.5, "ISP"}, {"2", 30.5, 30, 0.5, 0.5, "SF"}};
    static const Corner good_in[] = {{20, 22}, {24, 20.35}, {44, 20.35}};
    static const Corner good_out[] = {{45, 20.35}, {48, 20.35}, {50, 20.5}};
    static const Corner other[] = {{20, 18}, {24, 19.65}, {48, 19.65}, {50, 19.5}};
    static const Corner bad_in[] = {{14, 22}, {14, 30}, {29.5, 30}};
    static const Corner bad_out[] = {{30.5, 30}, {52, 30}, {52, 20.5}, {50, 20.5}};
    part("R1", shunt, 2U, false);
    part("J5", load, 2U, false);
    part("U5", amplifier, 2U, false);
    mt_track("F.Cu", at(8, 22), at(20, 22), 1200 * UM, "ISP");
    mt_track("F.Cu", at(8, 18), at(20, 18), 1200 * UM, "ISN");
    line("ISP", 200 * UM, good_in, 3U);
    line("SF", 200 * UM, good_out, 3U);
    line("ISN", 200 * UM, other, 4U);
    if (order != 0) {
        line("ISP", 200 * UM, bad_in, 3U);
        line("SF", 200 * UM, bad_out, 4U);
        part(order == 1 ? "R10" : "R11", order == 1 ? near : far, 2U, false);
    }
    part(order == 1 ? "R11" : "R10", order == 1 ? far : near, 2U, false);
}

static void test_parallel_sense_resistors(void)
{
    static const CpOblRuleId rules[3] = {CP_OBL_SENSE_OFF_PAD_STARTS, CP_OBL_SENSE_UNPAIRED_LENGTH, CP_OBL_SENSE_PARTS_BETWEEN};
    mt_board();
    for (int order = 0; order < 3; ++order) {
        mt_again();
        sense_board(order);
        CHECK(mt_open(), "resistors in parallel in a sense line");
        for (size_t i = 0U; i < 3U; ++i) {
            const uint32_t item = mt_obligation(rules[i], "S:R1.1 S:R1.2 V:U5.1 V:U5.2", -1, i == 0U ? 0 : 200 * MM);
            const CpOblResult *result = mt_judge(item);
            CHECK(result->state == (order == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), "one way or two ways");
            CHECK(result->measured.has_value == (order == 0), "a value only for one way");
        }
    }
}

/* ---- Texts on copper between two sides -------------------------------------------------------------------- */

/* A loose rectangle and a text are in the barrier. Each letter of the text can be a piece of copper of its own. */
static void test_text_in_barrier(void)
{
    static const struct {
        const char *text;
        double x;
        double y;
        bool known;
    } rows[] = {
        {NULL, 0, 0, true},
        {"A", 25, 17.6, false},
        {"A", 25, 10, false},
        {"ISOLATION", 28, 20, false},
        {"A", 10, 45, true}
    };
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        static const Pad coupler[] = {{"1", 19, 33, 1, 1, "GNDA"}, {"2", 31, 33, 1, 1, "GNDB"}};
        mt_again();
        part("U1", coupler, 2U, false);
        mt_plane("GNDA", "F.Cu", box(1, 1, 19, 39), NULL, 0U);
        mt_plane("GNDB", "F.Cu", box(31, 1, 49, 39), NULL, 0U);
        mt_add("(gr_rect (start 24 19) (end 26 21) (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (uuid loose))\n");
        if (rows[i].text != NULL) {
            mt_add("(gr_text \"%s\" (at %.6f %.6f 0) (layer \"F.Cu\") (uuid text)"
                   " (effects (font (size 1 1) (thickness 0.15))))\n", rows[i].text, rows[i].x, rows[i].y);
        }
        CHECK(mt_open(), "a text in the barrier");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GNDA R:=GNDB", -1, MM);
        CHECK(mt_judge(item)->state == (rows[i].known ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), "the number of pieces");
    }
}

/* ---- A part without a courtyard ---------------------------------------------------------------------------- */

/* The pins of a header have solder on the bottom, so the test can reach them there. A part on the bottom hides them, and also a
 * part on the top with a courtyard on the bottom, such as a clip that goes around the board. */
static void test_pins_of_header(void)
{
    static const Pad header[] = {{"1", 20, 20, 1.7, 1.7, "N1"}, {"2", 22.54, 20, 1.7, 1.7, "N2"}};
    static const Pad load[] = {{"1", 34, 20, 0.8, 0.8, "N1"}, {"2", 36, 20, 0.8, 0.8, "N2"}};
    mt_board();
    for (int hidden = 0; hidden < 3; ++hidden) {
        mt_again();
        part("J1", header, 2U, true);
        part("R1", load, 2U, false);
        if (hidden != 0) {
            mt_add("(footprint \"T:B\" (layer \"%s\") (uuid U2) (at 21 20)\n"
                   "(property \"Reference\" \"U2\" (at 0 0) (layer \"B.Fab\"))\n"
                   "(fp_rect (start -4 -3) (end 4 3) (stroke (width 0.05) (type solid)) (fill no) (layer \"B.CrtYd\") (uuid U2_c))\n"
                   "(pad \"1\" smd rect (at 0 2.5) (size 0.5 0.5) (layers \"B.Cu\") (net \"N1\") (uuid U2_1)))\n",
                   hidden == 1 ? "B.Cu" : "F.Cu");
        }
        CHECK(mt_open(), "a pin header without a courtyard");
        const uint32_t item = mt_obligation(CP_OBL_MECHANICS_TEST_ACCESS, "S:=N1 S:=N2", -1, 0);
        mt_expect(item, hidden != 0 ? CP_OBL_FAIL : CP_OBL_PASS, hidden != 0 ? 2 * MM : 0, 0);
    }
}

/* ---- A limit in plane heights --------------------------------------------------------------------------------- */

/* The starter rules give the clock edge a limit in heights above the plane. */
static void test_heights_of_clock(void)
{
    static const CpOblLimit limit = {.scale = CP_OBL_PLANE_HEIGHTS, .has_min = true, .min = 20 * MM};
    static const CpOblRuleId rules[2] = {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, CP_OBL_CRITICAL_SPACING};
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    mt_board();
    for (int near = 0; near < 2; ++near) {
        const double y = near != 0 ? 1.0 : 20.0;
        mt_again();
        mt_track("F.Cu", at(20, y), at(60, y), 200 * UM, "CLK");
        mt_track("F.Cu", at(20, y + (near != 0 ? 0.5 : 12.0)), at(60, y + (near != 0 ? 0.5 : 12.0)), 200 * UM, "SIG");
        mt_plane("GND", "In1.Cu", box(0.5, 0.5, 99.5, 79.5), NULL, 0U);
        CHECK(mt_open(), "a clock above a plane");
        for (size_t i = 0U; i < 2U; ++i) {
            const size_t count = mt_read_objects("S:=CLK", objects);
            const uint32_t item = mt_obligation_of(rules[i], objects, count, &limit);
            CHECK(item != 0U, "a limit in plane heights");
            CHECK(mt_judge(item)->state == (near != 0 ? CP_OBL_FAIL : CP_OBL_PASS), cp_obl_rule(rules[i])->name);
        }
    }
}

/* A power area is on the complete back, and the ground zone beneath it has a lower priority. KiCad fills only a disc beneath the ring of
 * each ground via. Such a disc adds no copper, so the results are those of the board without the ground zone. A larger area is a plane. */
static void test_discs_beneath_vias(void)
{
    static const Pad connector[] = {{"1", 5, 10, 2, 2, "VIN"}, {"2", 5, 15, 2, 2, "SHIELD"}};
    static const Pad diode[] = {{"1", 20, 10, 1.4, 1.4, "VIN"}, {"2", 20, 14, 1.4, 1.4, "GND"}};
    static const Pad capacitor[] = {{"1", 30, 10, 1.4, 1.4, "VIN"}, {"2", 30, 14, 1.4, 1.4, "GND"}};
    static const double sizes[5] = {0.0, 0.4, 0.48, 0.52, 0.4};
    mt_board();
    for (int i = 0; i < 5; ++i) {
        /* The last area goes from one via to another one. Its corners are beneath the rings, but its middle is not. */
        const double more = i == 4 ? 1.5 : 0.0;
        const bool plane = (bool)(i >= 3);
        mt_again();
        part("J1", connector, 2U, true);
        part("D1", diode, 2U, false);
        part("C1", capacitor, 2U, false);
        line("VIN", MM, (const Corner[]){{5, 10}, {30, 10}}, 2U);
        for (int k = 0; k < 2; ++k) {
            const double x = 20 + 10 * k;
            line("GND", 500 * UM, (const Corner[]){{x, 14}, {x, 16}}, 2U);
            mt_via(k == 0 ? "V1" : "V2", at(x, 16), "GND");
            if (i == 4) {
                mt_via(k == 0 ? "V3" : "V4", at(x + more, 16), "GND");
            }
            if (sizes[i] > 0.0) {
                const CpBoardBox fill = box(x - 0.5 * sizes[i], 16 - 0.5 * sizes[i], x + more + 0.5 * sizes[i], 16 + 0.5 * sizes[i]);
                mt_zone("GND", "B.Cu", box(1, 1, 99, 79), &fill, NULL, 0U);
            }
        }
        mt_priority(1U);
        mt_plane("VIN", "B.Cu", box(1, 1, 99, 79), NULL, 0U);
        CHECK(mt_open(), "discs of a ground zone beneath vias");
        const uint32_t own = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1.2 R:=GND", -1, 3 * MM);
        const uint32_t ground = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1, 3 * MM);
        const uint32_t width = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1 R:=GND", 300 * UM, -1);
        CHECK(mt_judge(own)->state == (plane ? CP_OBL_PASS : CP_OBL_FAIL), "the own via of a capacitor");
        CHECK(mt_judge(ground)->state == (plane ? CP_OBL_PASS : CP_OBL_FAIL), "the ground via of a diode");
        CHECK(mt_judge(width)->state == (plane ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), "the width to the ground plane");
    }
}

void test_measure_usual(void)
{
    test_discs_beneath_vias();
    test_charger_beside_fuse();
    test_two_lines_in_a_part();
    test_fuses_in_parallel();
    test_ways_around_part();
    test_capacitors_to_ground();
    test_pad_on_wide_trace();
    test_choke_with_one_line();
    test_pad_on_both_sides();
    test_vias_in_back_pad();
    test_via_in_special_pad();
    test_ring_at_edge();
    test_many_holes();
    test_via_at_relief();
    test_traces_across_relief();
    test_gap_between_traces();
    test_mounting_hole();
    test_parallel_sense_resistors();
    test_text_in_barrier();
    test_pins_of_header();
    test_heights_of_clock();
}
