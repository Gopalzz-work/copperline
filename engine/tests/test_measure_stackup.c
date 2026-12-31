#include <string.h>
#include "measure_testing.h"

/* The build of the board. All numbers come from the stackup in the board text: the default
 * board of the harness has 0.035, 0.2, 0.0175, 1.065, 0.0175, 0.2 and 0.035 mm from the top
 * to the bottom. */

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}}; /* 95.55 % of the board. */

static CpBoardPoint at_mm(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * MM, y * MM};
    return point;
}

static uint32_t distance_rule(void)
{
    return mt_obligation(CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND", -1, 300 * UM);
}

static uint32_t symmetry_rule(void)
{
    return mt_obligation(CP_OBL_STACKUP_ASYMMETRY, "R:=GND", -1, 0);
}

/* A stackup with other layers. copper and sheets are in micrometres, from the top. */
typedef struct {
    int count;
    int copper[6];
    int sheets[5];
} Build;

static void other_board(const Build *build, bool stackup)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal)");
    for (int i = 1; i + 1 < build->count; ++i) {
        mt_add(" (%d \"In%d.Cu\" signal)", 2 * i + 2, i);
    }
    mt_add(" (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))\n(setup");
    for (int i = 0; stackup && i < build->count; ++i) {
        const bool last = (bool)(i + 1 == build->count);
        if (i == 0) {
            mt_add(" (stackup\n(layer \"F.Cu\"");
        } else if (last) {
            mt_add("(layer \"B.Cu\"");
        } else {
            mt_add("(layer \"In%d.Cu\"", i);
        }
        mt_add(" (type \"copper\") (thickness %.6f))\n", build->copper[i] / 1e3);
        if (!last) {
            mt_add("(layer \"dielectric %d\" (type \"core\") (thickness %.6f) (epsilon_r 4.4))\n",
                   i + 1, build->sheets[i] / 1e3);
        }
    }
    mt_add("%s)\n(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n", stackup ? ")" : "");
}

/* ---- The distance to a plane --------------------------------------------------------- */

/* SIG is on the top. Its plane is on In1 or on In2. */
static void board_with_plane(const char *layer)
{
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
    mt_plane("GND", layer, most, NULL, 0U);
}

static void test_far_plane(void)
{
    mt_board();
    board_with_plane("In2.Cu");
    CHECK(mt_open(), "open");
    const uint32_t item = distance_rule();
    /* 0.2 + 0.0175 + 1.065 mm. */
    mt_expect(item, CP_OBL_FAIL, 1282500, 0);
    CHECK(mt_judge(item)->measured.error == 0 && mt_judge(item)->measured.examined == 1U,
          "one layer, without an error");
    CHECK(mt_note_has(item, "F.Cu has traces of signals and is 1.2825 mm from the nearest plane "
                            "layer In2.Cu. In2.Cu has filled copper on 95 % of the board."),
          "the note");
    CHECK(mt_place_near(item, at_mm(10, 20), 0), "a trace on the layer");
    CHECK(mt_answer(item)->facts.has_plane_height && mt_answer(item)->facts.plane_height == 1282500,
          "the fact for other families");
    mt_again();
    board_with_plane("In1.Cu");
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 200 * UM, 0);
}

/* The worst layer decides, and a layer is never its own plane. */
static void test_worst_layer(void)
{
    mt_board();
    board_with_plane("In1.Cu");
    mt_track("In1.Cu", at_mm(10, 79), at_mm(30, 79), 200 * UM, "SIG");
    CHECK(mt_open(), "open");
    const uint32_t item = distance_rule();
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_note_has(item, "There is no plane layer for the traces of signals on In1.Cu."),
          "the only plane is on the layer of the trace");
    mt_again();
    board_with_plane("In1.Cu");
    mt_plane("GND", "B.Cu", most, NULL, 0U);
    mt_track("In1.Cu", at_mm(10, 79), at_mm(30, 79), 200 * UM, "SIG");
    CHECK(mt_open(), "open with a second plane");
    /* From In1 to B: 1.065 + 0.0175 + 0.2 mm. */
    mt_expect(item, CP_OBL_FAIL, 1282500, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "two layers");
}

/* Ground traces, supply traces and tracks without a net are no signals. */
static void test_no_signal(void)
{
    mt_board();
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_two_pads("C1", "100n", at_mm(10, 10), 0, "VDD", "GND");
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 20 10)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"VDD\")"
           " (pintype \"power_in\") (uuid U1_1)))\n");
    mt_track("B.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "GND");
    mt_track("B.Cu", at_mm(10, 30), at_mm(30, 30), 200 * UM, "VDD");
    CHECK(mt_open(), "open");
    const uint32_t item = distance_rule();
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "No layer has a trace of a signal."), "the note");
    /* Without a ground net in the obligation, no net is a supply net. */
    const uint32_t all = mt_obligation(CP_OBL_STACKUP_PLANE_DISTANCE, "", -1, 300 * UM);
    mt_expect(all, CP_OBL_FAIL, 1282500, 0);
}

/* A quarter of the board: 100 mm x 80 mm / 4 = 2000 mm2. */
static void test_quarter(void)
{
    const CpBoardBox enough = {{10 * MM, 10 * MM}, {60 * MM, 50 * MM}};
    const CpBoardBox less = {{10 * MM, 10 * MM}, {60 * MM, 49 * MM}};
    mt_board();
    mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", enough, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = distance_rule();
    mt_expect(item, CP_OBL_PASS, 200 * UM, 0);
    mt_again();
    mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", less, NULL, 0U);
    CHECK(mt_open(), "open with less copper");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    /* The copper of all nets counts together. */
    mt_again();
    mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", less, NULL, 0U);
    mt_plane("VDD", "In1.Cu", (CpBoardBox){{61 * MM, 10 * MM}, {71 * MM, 20 * MM}}, NULL, 0U);
    CHECK(mt_open(), "open with two nets");
    mt_expect(item, CP_OBL_PASS, 200 * UM, 0);
}

/* KiCad reports two zones of one net with equal priorities that overlap, but the board can have them. The common copper is one
 * area. So the layer is a plane layer only if the copper is sufficient without it. */
static void test_common_copper(void)
{
    static const struct {
        CpBoardBox small;
        unsigned priority;
        CpOblState state;
    } rows[] = {
        {{{20 * MM, 20 * MM}, {40 * MM, 40 * MM}}, 0U, CP_OBL_NOT_CHECKED},
        {{{20 * MM, 20 * MM}, {40 * MM, 40 * MM}}, 1U, CP_OBL_PASS},
        {{{60 * MM, 10 * MM}, {71 * MM, 30 * MM}}, 0U, CP_OBL_PASS}};
    const CpBoardBox large = {{10 * MM, 10 * MM}, {60 * MM, 46 * MM}};
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof rows / sizeof rows[0]; ++i) {
        const bool first = (bool)(i % 2U == 0U);
        const CpBoardBox boxes[2] = {first ? large : rows[i / 2U].small, first ? rows[i / 2U].small : large};
        mt_again();
        mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
        mt_priority(first ? 0U : rows[i / 2U].priority);
        mt_plane("GND", "In1.Cu", boxes[0], NULL, 0U);
        mt_priority(first ? rows[i / 2U].priority : 0U);
        mt_plane("GND", "In1.Cu", boxes[1], NULL, 0U);
        CHECK(mt_open(), "two zones of one net");
        const uint32_t item = distance_rule();
        CHECK(mt_judge(item)->state == rows[i / 2U].state, "the common copper counts one time");
        CHECK(i > 1U || mt_note_has(item, "Give them different priorities."), "the note");
    }
}

/* Three zones in one another. Without the common copper of one pair the copper is still sufficient, but not without that of all
 * three pairs. */
static void test_common_copper_of_three(void)
{
    static const CpBoardBox boxes[3] = {
        {{10 * MM, 10 * MM}, {60 * MM, 52 * MM}}, {{12 * MM, 12 * MM}, {27 * MM, 27 * MM}}, {{12 * MM, 12 * MM}, {27 * MM, 27 * MM}}};
    mt_board();
    for (unsigned order = 0U; order < 3U; ++order) {
        mt_again();
        mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
        for (unsigned i = 0U; i < 3U; ++i) {
            mt_plane("GND", "In1.Cu", boxes[(i + order) % 3U], NULL, 0U);
        }
        CHECK(mt_open(), "three zones of one net");
        CHECK(mt_judge(distance_rule())->state == CP_OBL_NOT_CHECKED, "the common copper of all pairs");
    }
}

static void add_empty_zone(int size)
{
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy %d 1) (xy %d %d) (xy 1 %d)"
           ")))\n", size, size, size, size);
}

/* A zone that nobody filled can be a plane, so nothing is absent. If KiCad filled the board, the zone has no copper. */
static void test_unfilled(void)
{
    mt_board();
    mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    add_empty_zone(79);
    CHECK(mt_open(), "open");
    const uint32_t item = distance_rule();
    const uint32_t other = symmetry_rule();
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    mt_expect_reason(other, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    CHECK(mt_note_has(item, "Fill all zones in KiCad"), "the note");
    mt_filled(MT_FILLED_EMPTY);
    mt_again();
    mt_track("F.Cu", at_mm(10, 20), at_mm(30, 20), 200 * UM, "SIG");
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    add_empty_zone(79);
    CHECK(mt_open(), "open with the statement");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    mt_expect(other, CP_OBL_PASS, 0, 0);
}

static void test_no_edge(void)
{
    mt_board();
    mt_again_without_edge();
    board_with_plane("In1.Cu");
    CHECK(mt_open(), "open");
    const uint32_t item = distance_rule();
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
    CHECK(mt_note_has(item, "The board has no edge"), "the note");
}

/* Without a stackup, the thickness of the board gives 1.6 - 0.07 - 0.02 mm on two layers. */
static void test_no_stackup(void)
{
    static const Build two = {2, {35, 35}, {1510}};
    static const Build four = {4, {35, 35, 35, 35}, {480, 480, 480}};
    mt_board();
    other_board(&two, false);
    board_with_plane("B.Cu");
    CHECK(mt_open(), "open two layers");
    const uint32_t item = distance_rule();
    const uint32_t other = symmetry_rule();
    const uint32_t near = mt_obligation(CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND A:=SIG", -1,
                                        1550 * UM);
    mt_expect(item, CP_OBL_FAIL, 1510 * UM, 0);
    mt_expect_reason(near, CP_OBL_NOT_CHECKED, CP_OBL_REASON_UNDECIDED);
    mt_expect_reason(other, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    other_board(&four, false);
    board_with_plane("In1.Cu");
    CHECK(mt_open(), "open four layers");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_ESTIMATE_ONLY);
}

/* ---- The two halves of the board ----------------------------------------------------- */

static void test_symmetry(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = symmetry_rule();
    /* In1 is a plane layer and In2 is not, so both have no equal layer. */
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 4U, "four layers");
    CHECK(mt_note_has(item, "In1.Cu is not equal to In2.Cu: only one of the two is a plane layer."),
          "the note");
    const CpOblPlace *place = mt_answer(item)->value.places;
    CHECK(place != NULL && !place->has_point && strcmp(place->layer, "In1.Cu") == 0,
          "the layer is the place");
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("VDD", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with two planes");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* An outer layer with traces of signals is no plane layer. Without them it is one. */
static void test_outer_layers(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "F.Cu", (CpBoardBox){{20 * MM, MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = symmetry_rule();
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "F.Cu", (CpBoardBox){{20 * MM, MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    mt_track("F.Cu", at_mm(10, 20), at_mm(10, 30), 200 * UM, "SIG");
    CHECK(mt_open(), "open with a trace");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* This is only for the outer layers. */
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "In1.Cu", (CpBoardBox){{20 * MM, MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    mt_track("In1.Cu", at_mm(10, 20), at_mm(10, 30), 200 * UM, "SIG");
    CHECK(mt_open(), "open with a trace on an inner layer");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
}

static void test_builds(void)
{
    /* The inner copper has two thicknesses. */
    static const Build thick = {4, {35, 35, 18, 35}, {200, 1000, 200}};
    /* One sheet is thicker: both inner layers are not at the same distance. */
    static const Build moved = {4, {35, 35, 35, 35}, {200, 1000, 300}};
    /* The numbers in a stackup are rounded. */
    static const Build nearly = {4, {35, 35, 35, 35}, {200, 1000, 201}};
    static const Build two = {2, {35, 70}, {1500}};
    static const Build six = {6, {35, 18, 18, 18, 18, 35}, {100, 400, 200, 400, 100}};
    mt_board();
    other_board(&thick, true);
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open with thick copper");
    const uint32_t item = symmetry_rule();
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    other_board(&moved, true);
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open with a thick sheet");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_note_has(item, "In1.Cu has no layer at the same distance from the middle"),
          "the note");
    other_board(&nearly, true);
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open with a rounded sheet");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    other_board(&two, true);
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open with two layers");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_note_has(item, "F.Cu is not equal to B.Cu: its copper has another thickness."),
          "the note of the thickness");
    other_board(&six, true);
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    mt_plane("GND", "In3.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with six layers");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* On two layers, a plane on one side only is no asymmetry. */
static void test_two_layers(void)
{
    static const Build two = {2, {35, 35}, {1500}};
    mt_board();
    other_board(&two, true);
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "B.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = symmetry_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "two layers");
}

void test_measure_stackup(void)
{
    test_far_plane();
    test_worst_layer();
    test_no_signal();
    test_quarter();
    test_common_copper();
    test_common_copper_of_three();
    test_unfilled();
    test_no_edge();
    test_no_stackup();
    test_symmetry();
    test_outer_layers();
    test_builds();
    test_two_layers();
}
