#include <math.h>
#include <stdio.h>
#include "measure_testing.h"

/* KiCad fills the zones again after an edit, and the text of a zone then has another fill. An
 * answer about the copper in an area stays valid if the copper there is the same. mt_judge compares
 * each answer with a new measurement. */

enum {
    HOLES = 12,
    EDITS = 60,
    NH = 1000000
};

/* What the ground zone has beside its holes. */
typedef struct {
    const char *before; /* Text before and after the fill. */
    const char *after;
    bool filled;
    bool turned; /* The polygons have the other order. */
    int32_t left; /* The left edge of the first polygon. */
} Zone;

static const Zone plain = {"(priority 1)", "", true, false, 0};
static CpBoardPoint holes[HOLES];

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * UM, y * UM};
    return point;
}

static double mm(int32_t value)
{
    return (double)value / (double)MM;
}

/* ---- The board ------------------------------------------------------------------------------ */

/* A fill as KiCad writes it: one outline, and a line from its upper edge to each hole and back. The
 * holes go from the right side to the left one. */
static void add_fill(int32_t left)
{
    bool used[HOLES] = {false};
    mt_add("(filled_polygon\n(layer \"In1.Cu\")\n(pts\n"
           "(xy %.6f 1) (xy %.6f 79) (xy 99 79) (xy 99 1)",
           mm(MM + left), mm(MM + left));
    for (size_t i = 0U; i < (size_t)HOLES; ++i) {
        size_t next = (size_t)HOLES;
        for (size_t k = 0U; k < (size_t)HOLES; ++k) {
            next = !used[k] && (next == (size_t)HOLES || holes[k].x > holes[next].x) ? k : next;
        }
        const CpBoardPoint at = holes[next];
        used[next] = true;
        mt_add("\n(xy %.6f 1) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)"
               " (xy %.6f %.6f) (xy %.6f 1)", mm(at.x), mm(at.x), mm(at.y - 500 * UM),
               mm(at.x + 500 * UM), mm(at.y), mm(at.x), mm(at.y + 500 * UM), mm(at.x - 500 * UM),
               mm(at.y), mm(at.x), mm(at.y - 500 * UM), mm(at.x));
    }
    mt_add("\n)\n)\n");
}

static void add_zone(const Zone *zone)
{
    static const char island[] =
        "(filled_polygon (layer \"In1.Cu\") (island)"
        " (pts (xy 0.2 0.2) (xy 0.8 0.2) (xy 0.8 0.8)))\n";
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid Z1) %s (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 0 0) (xy 100 0) (xy 100 80) (xy 0 80)))\n", zone->before);
    if (zone->filled) {
        mt_add("%s", zone->turned ? island : "");
        add_fill(zone->left);
        mt_add("%s", zone->turned ? "" : island);
    }
    mt_add("%s)\n", zone->after);
}

/* A chip with a capacitor and two ground vias. */
static void add_loop(char side, int32_t x)
{
    char chip[4];
    char part[4];
    char name[8];
    (void)snprintf(chip, sizeof chip, "U%c", side);
    (void)snprintf(part, sizeof part, "C%c", side);
    mt_two_pads(chip, "", at_um(x, 40000), 90, "GND", "VDD");
    mt_two_pads(part, "", at_um(x + 3000, 40000), 90, "GND", "VDD");
    mt_track("F.Cu", at_um(x, 39200), at_um(x + 3000, 39200), 300 * UM, "VDD");
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t pad = x + 3000 * i;
        const int32_t via = pad + (i == 0 ? -1200 : 1200);
        mt_track("F.Cu", at_um(pad, 40800), at_um(via, 40800), 300 * UM, "GND");
        (void)snprintf(name, sizeof name, "v%c%d", side, (int)i);
        mt_via(name, at_um(via, 40800), "GND");
    }
}

static void draw(const Zone *zone)
{
    mt_again();
    add_loop('1', 15000);
    add_loop('2', 80000);
    add_zone(zone);
    CHECK(mt_open(), "open the board");
}

static uint32_t loops[2];

/* The state after an edit: true for each answer that must stay. */
static void expect_kept(const char *label, const Zone *zone, bool first, bool second)
{
    draw(zone);
    CHECK(mt_is_kept(loops[0]) == first, label);
    CHECK(mt_is_kept(loops[1]) == second, label);
    for (int i = 0; i < 2; ++i) {
        const CpOblResult *result = mt_judge(loops[i]);
        CHECK(result->measured.incomplete == !zone->filled, label);
    }
}

static void start_board(void)
{
    mt_board();
    for (int32_t i = 0; i < (int32_t)HOLES; ++i) {
        holes[i] = at_um(8000 * i + 5000 + 100 * i, i % 3 == 0 ? 40000 : 30000 + 1000 * i);
    }
    draw(&plain);
    loops[0] = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.2 V:U1.2 R:=GND", -1,
                             100 * NH);
    loops[1] = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C2.2 V:U2.2 R:=GND", -1,
                             100 * NH);
    for (int i = 0; i < 2; ++i) {
        CHECK(mt_judge(loops[i])->has_value, "both loops have a value");
    }
}

/* A counterbore beside the place where the first loop reads copper can go into it. */
static void test_counterbore(void)
{
    start_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        add_loop('1', 15000);
        add_loop('2', 80000);
        add_zone(&plain);
        if (i == 1) {
            mt_add("(via (at 21 48) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                   " (front_post_machining counterbore (size 4) (depth 0.1)) (net \"GND\")"
                   " (uuid bored))\n");
        }
        CHECK(mt_open(), "open the board");
        /* A new counterbore makes each answer old. */
        CHECK(mt_is_kept(loops[0]) == (i == 0) && mt_is_kept(loops[1]) == (i == 0), "a counterbore");
        CHECK(mt_judge(loops[0])->measured.incomplete == (i == 1), "the size is not known");
        (void)mt_judge(loops[1]);
    }
}

/* ---- The boxes around the difference -------------------------------------------------------- */

enum { OPENINGS = 4, POINTS = 400, FILLS = 80 };

/* An opening of a plane: a rectangle, or a diamond with these corners. */
typedef struct {
    CpBoardPoint at;
    int32_t x; /* From the middle to a side, or to a corner. */
    int32_t y;
    bool diamond;
} Opening;

static uint32_t next_number(uint32_t *state, uint32_t count)
{
    *state = *state * 1664525U + 1013904223U;
    return (*state >> 8U) % count;
}

/* Each opening has its own quarter of the plane from left to right. */
static void set_opening(Opening *opening, int32_t place, uint32_t *state)
{
    const int32_t x = 200 + (int32_t)next_number(state, 11000U);
    const int32_t y = 200 + (int32_t)next_number(state, 34000U);
    const Opening next = {at_um(14000 + 24000 * place, 40000), x * UM, y * UM,
                          (bool)(next_number(state, 2U) == 0U)};
    *opening = next;
}

static bool is_open(const Opening *openings, CpBoardPoint at)
{
    bool open = false;
    for (int i = 0; i < (int)OPENINGS; ++i) {
        const double x = fabs((double)at.x - openings[i].at.x) / openings[i].x;
        const double y = fabs((double)at.y - openings[i].at.y) / openings[i].y;
        open = (bool)(open || (openings[i].diamond ? x + y < 1.0 : x < 1.0 && y < 1.0));
    }
    return open;
}

static void add_plane(const Opening *openings)
{
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid Z1) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts (xy 1 1) (xy 1 79) (xy 99 79) (xy 99 1)");
    for (int i = (int)OPENINGS - 1; i >= 0; --i) {
        const Opening *own = &openings[i];
        const double x = mm(own->at.x);
        const double y = mm(own->at.y);
        const double wide = mm(own->x);
        const double high = mm(own->y);
        const double corner = own->diamond ? 0.0 : wide;
        mt_add("\n(xy %.6f 1) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)",
               x, x, y - high, x + corner, y - high, x + wide, own->diamond ? y : y + high);
        mt_add(" (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f 1)",
               x - corner, y + high, x - wide, own->diamond ? y : y - high, x, y - high, x);
    }
    mt_add(")))\n");
}

/* The last round has a box on In1.Cu with this point. */
static bool is_logged(const CpMeasureHistory *history, CpBoardPoint at)
{
    bool found = false;
    for (uint32_t i = 0U; i < history->logged && i < (uint32_t)CP_MEASURE_LOG; ++i) {
        const CpMeasureLogRow *row = &history->log[i];
        found = (bool)(found || (row->round == history->round
                                 && cp_board_layer_has(row->layers, 1U)
                                 && at.x >= row->box.min.x && at.x <= row->box.max.x
                                 && at.y >= row->box.min.y && at.y <= row->box.max.y));
    }
    return found;
}

/* Each point with other copper is in a box, also far from the sides. Most of the other points are
 * not: a box can have a corner without a difference. */
static void test_random_openings(void)
{
    Opening openings[2][OPENINGS];
    uint32_t state = 11U;
    unsigned changed = 0U;
    unsigned lost = 0U;
    unsigned more = 0U;
    mt_board();
    mt_measure_once();
    for (int k = 0; k < (int)OPENINGS; ++k) {
        set_opening(&openings[0][k], k, &state);
        openings[1][k] = openings[0][k];
    }
    for (int i = 0; i < (int)FILLS; ++i) {
        Opening *now = openings[i % 2];
        const Opening *before = openings[1 - i % 2];
        for (int k = 0; k < (int)OPENINGS; ++k) {
            now[k] = before[k];
        }
        const uint32_t place = next_number(&state, (uint32_t)OPENINGS);
        set_opening(&now[place], (int32_t)place, &state);
        mt_again();
        add_loop('1', 15000);
        add_plane(now);
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            loops[0] = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, "S:=GND", -1, 9 * MM);
        }
        const CpMeasureHistory *history = &mt_work(loops[0])->history;
        for (int k = 0; i > 0 && k < (int)POINTS; ++k) {
            const CpBoardPoint at = at_um(1000 + (int32_t)next_number(&state, 98000U),
                                          1000 + (int32_t)next_number(&state, 78000U));
            const bool other = (bool)(is_open(now, at) != is_open(before, at));
            const bool logged = is_logged(history, at);
            changed += other ? 1U : 0U;
            lost += other && !logged ? 1U : 0U;
            more += !other && logged ? 1U : 0U;
        }
    }
    CHECK(lost == 0U && changed > 1000U, "each point with other copper is in a box");
    CHECK(more < changed, "the boxes are not much too large");
    if (lost > 0U || more >= changed) {
        printf("     %u changed, %u not in a box, %u without a change\n", changed, lost, more);
    }
}

/* ---- The tests ------------------------------------------------------------------------------ */

static void test_places(void)
{
    start_board();
    expect_kept("the same board", &plain, true, true);
    holes[6].y += 100 * UM;
    expect_kept("a hole between the loops", &plain, true, true);
    holes[1] = at_um(17000, 42000);
    expect_kept("a hole at the first loop", &plain, false, true);
    holes[1] = at_um(17000, 42010);
    expect_kept("the hole moves a little", &plain, false, true);
    holes[1] = at_um(81000, 43000);
    expect_kept("the hole moves to the second loop", &plain, false, false);
    holes[1] = at_um(50000, 12000);
    expect_kept("the hole moves away", &plain, true, false);
}

/* Another setting of the zone can have an effect at each place, and also its first fill. */
static void test_settings(void)
{
    Zone zone = plain;
    start_board();
    zone.turned = true;
    expect_kept("another order", &zone, true, true);
    zone.before = "(priority 2)";
    expect_kept("another priority", &zone, false, false);
    zone.before = "(priority 2) (name \"(filled_polygon (x\\\" (\")";
    expect_kept("another name", &zone, false, false);
    zone.before = "(priority 2) (name \"(filled_polygon (y\\\" (\")";
    expect_kept("another name that looks like a fill", &zone, false, false);
    for (int32_t i = 0; i < (int32_t)HOLES; ++i) {
        holes[i] = at_um(70000 + 2000 * i, 30000);
    }
    expect_kept("no hole at the first loop", &zone, true, false);
    holes[2].y = 36 * MM;
    expect_kept("a hole of a zone with this name", &zone, true, false);
    holes[2].y = 30 * MM;
    zone.after = "(locked yes)";
    expect_kept("a setting after the fill", &zone, false, false);
    zone.filled = false;
    expect_kept("no fill", &zone, false, false);
    zone.filled = true;
    expect_kept("a fill again", &zone, false, false);
    zone.left = 9 * MM;
    expect_kept("a border near the first loop", &zone, false, true);
}

/* The plane gets an opening around the first loop, after a rule area that KiCad only uses in the
 * next fill. The edges of the opening are far from the copper that the loop reads. The second loop
 * keeps its answer. Then the opening goes away again. */
static void test_large_opening(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    const CpBoardBox opening = {{4 * MM, 26 * MM}, {34 * MM, 56 * MM}};
    int64_t values[6] = {0};
    start_board();
    for (int i = 0; i < 6; ++i) {
        const bool open = (bool)(i == 2 || i == 3);
        mt_again();
        add_loop('1', 15000);
        add_loop('2', 80000);
        mt_track("F.Cu", at_um(15000, 40800), at_um(18000, 40800), 300 * UM, "GND");
        if (i > 0 && i < 4) {
            mt_add("(zone (layer \"In1.Cu\") (uuid keep) (hatch edge 0.5)\n"
                   "(connect_pads (clearance 0)) (min_thickness 0.2)\n"
                   "(keepout (tracks allowed) (vias allowed) (pads allowed)"
                   " (copperpour not_allowed) (footprints allowed))\n"
                   "(polygon (pts (xy 4 26) (xy 34 26) (xy 34 56) (xy 4 56))))\n");
        }
        mt_plane("GND", "In1.Cu", most, &opening, open ? 1U : 0U);
        CHECK(mt_open(), "open the board");
        CHECK(mt_is_kept(loops[1]) == (i > 0), "the second loop is far away");
        CHECK(!open || i == 3 || !mt_is_kept(loops[0]), "the plane is not beneath the loop");
        values[i] = mt_judge(loops[0])->measured.high;
        (void)mt_judge(loops[1]);
    }
    CHECK(values[2] > values[0] + values[0] / 4 && values[3] == values[2]
          && values[1] == values[0] && values[5] == values[0], "the plane has an effect");
}

/* A zone of the board with its fill. An opening is around the first loop, with a line to it from the
 * left edge, as KiCad writes it. */
static void full_zone(const char *net, const char *layer, const char *more)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid %s_%c) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
           "(filled_polygon (layer \"%s\") (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)%s)))\n",
           net, layer, net, layer[0], layer, more);
}

static const char opening_text[] = " (xy 1 40) (xy 4 40) (xy 4 56) (xy 34 56) (xy 34 26) (xy 4 26)"
                                   " (xy 4 40) (xy 1 40)";

/* The zones change their places in the file, and then one of them gets an opening. Only the last
 * answer has a comparison, because the comparison starts the memory again. */
static void test_other_order_of_zones(void)
{
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        const char *more = i == 2 ? opening_text : "";
        mt_again();
        add_loop('1', 15000);
        mt_track("F.Cu", at_um(15000, 40800), at_um(18000, 40800), 300 * UM, "GND");
        if (i == 0) {
            full_zone("GND", "In1.Cu", more);
        }
        full_zone("VDD", "B.Cu", "");
        if (i > 0) {
            full_zone("GND", "In1.Cu", more);
        }
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.2 V:U1.2 R:=GND",
                                      -1, 100 * NH) : item;
        CHECK(mt_is_kept(item) == (i == 1), "only the opening has an effect");
        (void)mt_judge_only(item);
    }
    (void)mt_judge(item);
}

/* One zone is on two layers, and its opening goes from one to the other one. */
static void test_opening_on_other_layer(void)
{
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        add_loop('1', 15000);
        mt_track("F.Cu", at_um(15000, 40800), at_um(18000, 40800), 300 * UM, "GND");
        mt_add("(zone (net \"GND\") (layers \"In1.Cu\" \"In2.Cu\") (uuid Z1) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
               "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n");
        for (int k = 0; k < 2; ++k) {
            mt_add("(filled_polygon (layer \"In%d.Cu\") (pts (xy 1 1) (xy 99 1) (xy 99 79)"
                   " (xy 1 79)%s))\n", k + 1, i == k ? opening_text : "");
        }
        mt_add(")\n");
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.2 V:U1.2 R:=GND",
                                      -1, 100 * NH) : item;
        CHECK(!mt_is_kept(item), "both layers have an effect");
        (void)mt_judge(item);
    }
}

/* A zone without a fill around a complete loop: the note does not say that the loop is not
 * complete. The same zone far away has no effect. */
static void test_zone_without_fill(void)
{
    static const int places[2] = {60, 10};
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        add_loop('1', 15000);
        mt_track("F.Cu", at_um(15000, 40800), at_um(18000, 40800), 300 * UM, "GND");
        full_zone("GND", "In1.Cu", "");
        mt_add("(zone (net \"GND\") (layer \"F.Cu\") (uuid Z9) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
               "(polygon (pts (xy %d 30) (xy %d 30) (xy %d 50) (xy %d 50))))\n",
               places[i], places[i] + 20, places[i] + 20, places[i]);
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.2 V:U1.2 R:=GND",
                                      -1, 100 * NH) : item;
        CHECK((mt_judge(item)->state == CP_OBL_PASS) == (i == 0), "only the near zone counts");
        CHECK(!mt_note_has(item, "no complete loop"), "the loop is complete");
        CHECK(i == 0 || mt_note_has(item, "zone without a fill"), "the reason");
    }
}

/* The outline of a fill on another layer crosses itself, or no longer does. A check that uses one
 * layer does not see it. */
static void test_crossed_outline(void)
{
    static const char twice[] =
        " (xy 1 20) (xy 4 20) (xy 4 26) (xy 14 26) (xy 14 16) (xy 4 16) (xy 4 20) (xy 1 20)"
        " (xy 1 20) (xy 4 20) (xy 4 26) (xy 14 26) (xy 14 16) (xy 4 16) (xy 4 20) (xy 1 20)";
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        mt_two_pads("C1", "", at_um(50000, 40000), 90, "GND", "VDD");
        mt_track("F.Cu", at_um(50000, 40800), at_um(52000, 40800), 300 * UM, "GND");
        mt_track("F.Cu", at_um(50000, 39200), at_um(52000, 39200), 300 * UM, "VDD");
        mt_via("V1", at_um(52000, 40800), "GND");
        mt_via("V2", at_um(52000, 39200), "VDD");
        mt_plane("GND", "F.Cu", (CpBoardBox){{45 * MM, 42 * MM}, {55 * MM, 45 * MM}}, NULL, 0U);
        full_zone("GND", "In1.Cu", i % 2 == 0 ? twice : "");
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1 R:=GND", -1, 0)
                      : item;
        mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    }
}

/* A change that goes back is a change too, and each answer is that of a new measurement. */
static void test_random_fills(void)
{
    uint32_t state = 7U;
    unsigned kept = 0U;
    start_board();
    for (int i = 0; i < (int)EDITS; ++i) {
        state = state * 1664525U + 1013904223U;
        CpBoardPoint *hole = &holes[(state >> 8U) % (uint32_t)HOLES];
        const CpBoardPoint old = *hole;
        *hole = at_um(4000 + (int32_t)((state >> 12U) % 92000U),
                      28000 + (int32_t)((state >> 4U) % 24000U));
        for (int k = 0; k < 2; ++k) {
            draw(&plain);
            kept += (mt_is_kept(loops[0]) ? 1U : 0U) + (mt_is_kept(loops[1]) ? 1U : 0U);
            (void)mt_judge(loops[0]);
            (void)mt_judge(loops[1]);
            *hole = i % 4 == 0 && k == 0 ? old : *hole;
        }
    }
    CHECK(kept > 2U * (unsigned)EDITS && kept < 4U * (unsigned)EDITS, "some answers stay valid");
}

void test_measure_fills(void)
{
    test_places();
    test_settings();
    test_large_opening();
    test_other_order_of_zones();
    test_opening_on_other_layer();
    test_zone_without_fill();
    test_crossed_outline();
    test_random_openings();
    test_random_fills();
    test_counterbore();
}
