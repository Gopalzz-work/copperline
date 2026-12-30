#include <stdio.h>
#include <string.h>
#include "measure_truth.h"

/* The same property as in test_measure_planes.c, on many small boards.
 *
 * The large board has a via beside each ground pad, and each way to it has the same width. Here the ground pads of a
 * protection part and of a capacitor have a via at a random distance, with a wide or a narrow track, or none. The ground can
 * have a small area, a large one or more of them on each layer, also on the top. The text about the seeds there is valid here too. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 40,
#elif !defined(NDEBUG)
    BOARDS = 300,
#else
    BOARDS = 1500,
#endif
    ZONES = 12,
    VIAS = 7,
    HOLES = VIAS + 4,
    LAYERS = 4,
    REPORTS = 20,
    COUNTED = 200
};

typedef struct {
    const char *net;
    const char *layer;
    CpBoardBox box;
    CpBoardBox old;
    bool hidden; /* Its fill is missing. */
} Zone;

typedef struct {
    CpBoardPoint at;
    const char *net;
    bool fresh; /* It is newer than the fill. */
} Via;

typedef enum { ALL = 0, NO_EDGE = 1, OPEN_EDGE = 2, CUTOUT = 3, BESIDE = 4, OLD_FILL = 5 } Missing;

typedef struct {
    Zone zones[ZONES];
    size_t zone_count;
    Via vias[VIAS];
    size_t via_count;
    int32_t ways[2];  /* From the ground pad to its via, or 0 without a via. */
    int32_t width[2]; /* Of the track of this way. */
    Missing missing;
} Case;

typedef enum { HIDDEN = 0, KNOWN = 1, GONE = 2, FORMS = 3 } Form;

typedef struct {
    CpOblRuleId rule;
    const char *objects;
    int64_t limit;
    uint32_t number;
    unsigned results;
    unsigned open;
} Rule;

static Rule rules[] = {
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1 R:=GND", 3 * MM, 0U, 0U, 0U},
    {CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1 R:=GND", 200 * UM, 0U, 0U, 0U},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", 3 * MM, 0U, 0U, 0U},
    {CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", 0, 0U, 0U, 0U},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=CLK R:=GND", 3 * MM, 0U, 0U, 0U},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=CLK R:=GND", 0, 0U, 0U, 0U},
    {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=CLK R:=GND", 0, 0U, 0U, 0U},
    {CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND", MM, 0U, 0U, 0U},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=CLK A:=LINE R:=GND", MM, 0U, 0U, 0U},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=CLK", 2 * MM, 0U, 0U, 0U},
    {CP_OBL_CURRENT_COPPER_WIDTH, "S:=GND V:D1.2 V:C1.2", 200 * UM, 0U, 0U, 0U}};

enum { RULES = sizeof rules / sizeof rules[0] };

static const char *const layer_names[LAYERS] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
static unsigned reports;

static CpBoardPoint at_mm(int x, int y)
{
    const CpBoardPoint at = {x * MM, y * MM};
    return at;
}

/* ---- The board -------------------------------------------------------------------------------- */

static void add_zone(Case *item, const Zone *zone)
{
    if (item->zone_count < (size_t)ZONES) {
        item->zones[item->zone_count] = *zone;
        item->zone_count++;
    }
}

/* Zones beside each other. On the outer layers, only the ground is there, because of the pads. */
static void add_layer(uint32_t *seed, Case *item, int layer)
{
    static const char *const nets[] = {"GND", "GND", "VDD", "AGND"};
    const bool inner = (bool)(layer == 1 || layer == 2);
    const int32_t end = layer == 0 ? 39 : layer == 3 ? 58 : 79;
    int32_t from = 1;
    while (from < 90 && tr_below(seed, inner ? 8U : 3U) != 0U) {
        const int32_t left = from + (tr_below(seed, 3U) == 0U ? tr_from(seed, 1, 30) : 0);
        int32_t right = left + tr_from(seed, 6, 90);
        right = right > 99 ? 99 : right;
        if (right - left < 4) {
            break;
        }
        const CpBoardBox box = {at_mm(left, 1), at_mm(right, end)};
        Zone zone = {nets[inner ? tr_below(seed, 4U) : 0U], layer_names[layer], box, box, false};
        /* Before the edit, the zone was smaller. */
        zone.old.max.x -= tr_below(seed, 2U) == 0U ? tr_from(seed, 0, right - left - 3) * MM : 0;
        add_zone(item, &zone);
        from = right + 1;
    }
}

static void add_vias(uint32_t *seed, Case *item)
{
    static const int places[][2] = {{41, 62}, {77, 57}, {12, 70}, {55, 45}, {90, 20}, {20, 20}, {85, 75}};
    static const int32_t widths[] = {100, 300, 800};
    for (size_t i = 0U; i < 2U; ++i) {
        item->ways[i] = tr_below(seed, 4U) == 0U ? 0 : tr_from(seed, 1000, 15000) * UM;
        item->width[i] = widths[tr_below(seed, 3U)] * UM;
    }
    for (size_t i = 0U; i < 7U && item->via_count < (size_t)VIAS; ++i) {
        const Via via = {at_mm(places[i][0], places[i][1]), "GND", (bool)(tr_below(seed, 4U) == 0U)};
        if (tr_below(seed, 3U) == 0U) {
            item->vias[item->via_count] = via;
            item->via_count++;
        }
    }
}

/* The ground is on the top and on a part of one layer more, and most ground pads have no via. Then the fill of
 * this part decides if a pad is on the only ground plane. */
static void add_few_layers(uint32_t *seed, Case *item)
{
    static const int32_t ends[] = {39, 79, 79, 58};
    const uint32_t layer = 1U + tr_below(seed, 3U);
    const int32_t middle = tr_from(seed, 30, 80);
    const Zone top = {"GND", "F.Cu", {at_mm(1, 1), at_mm(tr_from(seed, 40, 99), 39)}, {{0, 0}, {0, 0}}, false};
    const Zone other = {"VDD", layer_names[layer], {at_mm(1, 1), at_mm(middle, ends[layer])}, {{0, 0}, {0, 0}}, false};
    const Zone ground = {"GND", layer_names[layer], {at_mm(middle + 1, 1), at_mm(99, ends[layer])},
                         {{0, 0}, {0, 0}}, false};
    add_zone(item, &top);
    add_zone(item, &ground);
    add_zone(item, &other);
    for (size_t i = 0U; i < item->zone_count; ++i) {
        item->zones[i].old = item->zones[i].box;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        item->ways[i] = tr_below(seed, 3U) == 0U ? item->ways[i] : 0;
    }
}

static void choose(uint32_t *seed, Case *item)
{
    memset(item, 0, sizeof *item);
    add_vias(seed, item);
    if (tr_below(seed, 4U) == 0U) {
        add_few_layers(seed, item);
    } else {
        for (int layer = 0; layer < (int)LAYERS; ++layer) {
            add_layer(seed, item, layer);
        }
    }
    const uint32_t kind = tr_below(seed, 10U);
    item->missing = kind < 5U ? ALL : (Missing)(kind - 4U);
    const uint32_t bits = 1U + tr_below(seed, 0xFFFU);
    const char *layer = layer_names[tr_below(seed, (uint32_t)LAYERS)];
    const bool whole = (bool)(tr_below(seed, 3U) == 0U);
    for (size_t i = 0U; i < item->zone_count; ++i) {
        const bool some = whole ? (bool)(strcmp(item->zones[i].layer, layer) == 0) : (bool)((bits & (1U << i)) != 0U);
        item->zones[i].hidden = (bool)(some && item->missing != OLD_FILL && (item->missing == ALL || kind % 2U == 0U));
    }
}

static CpBoardBox around(CpBoardPoint at, int32_t distance)
{
    const CpBoardBox box = {{at.x - distance, at.y - distance}, {at.x + distance, at.y + distance}};
    return box;
}

/* The via of the ground pad of the protection part, and of the capacitor. */
static CpBoardPoint way_end(const Case *item, int which)
{
    const CpBoardPoint end = which == 0 ? (CpBoardPoint){30 * MM, 38400 * UM - item->ways[0]}
                                        : (CpBoardPoint){60800 * UM + item->ways[1], 20 * MM};
    return end;
}

static void write_zone(const Case *item, const Zone *zone, bool fill, bool old)
{
    CpBoardBox holes[HOLES];
    size_t count = 0U;
    const bool ground = (bool)(strcmp(zone->net, "GND") == 0);
    holes[count] = around(at_mm(40, 60), 600 * UM);
    count++;
    holes[count] = around(at_mm(78, 60), 600 * UM);
    count++;
    if (strcmp(zone->layer, "F.Cu") == 0) {
        holes[count] = around((CpBoardPoint){59200 * UM, 20 * MM}, 700 * UM);
        count++;
    }
    for (int i = 0; i < 2 && !ground; ++i) {
        if (item->ways[i] != 0) {
            holes[count] = around(way_end(item, i), 600 * UM);
            count++;
        }
    }
    for (size_t i = 0U; i < item->via_count && !ground && count < (size_t)HOLES; ++i) {
        if (!old || !item->vias[i].fresh) {
            holes[count] = around(item->vias[i].at, 600 * UM);
            count++;
        }
    }
    const CpBoardBox *box = old ? &zone->old : &zone->box;
    /* A hole outside of the fill has no effect. */
    size_t inside = 0U;
    for (size_t i = 0U; i < count; ++i) {
        CpBoardBox hole = holes[i];
        hole.min.x = hole.min.x < box->min.x ? box->min.x : hole.min.x;
        hole.min.y = hole.min.y < box->min.y ? box->min.y : hole.min.y;
        hole.max.x = hole.max.x > box->max.x ? box->max.x : hole.max.x;
        hole.max.y = hole.max.y > box->max.y ? box->max.y : hole.max.y;
        if (hole.min.x < hole.max.x && hole.min.y < hole.max.y) {
            holes[inside] = hole;
            inside++;
        }
    }
    mt_zone(zone->net, zone->layer, zone->box, fill ? box : NULL, holes, inside);
}

static void write_parts(const Case *item)
{
    mt_two_pads("J1", "CONN", at_mm(10, 40), 90, "J1X", "LINE");
    mt_two_pads("D1", "TVS", (CpBoardPoint){30 * MM, 39200 * UM}, 90, "LINE", "GND");
    mt_two_pads("U1", "CHIP", at_mm(70, 41), 90, "U1X", "LINE");
    mt_two_pads("C1", "100n", at_mm(60, 20), 0, "VDD", "GND");
    mt_two_pads("R1", "10k", at_mm(10, 60), 0, "R1X", "CLK");
    mt_two_pads("R2", "10k", at_mm(90, 60), 0, "CLK", "R2X");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 60 * MM}, at_mm(40, 60), 200 * UM, "CLK");
    mt_track("B.Cu", at_mm(40, 60), at_mm(78, 60), 200 * UM, "CLK");
    mt_track("F.Cu", at_mm(78, 60), (CpBoardPoint){89200 * UM, 60 * MM}, 200 * UM, "CLK");
    mt_via("K1", at_mm(40, 60), "CLK");
    mt_via("K2", at_mm(78, 60), "CLK");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 40 * MM}, (CpBoardPoint){70 * MM, 40 * MM}, 800 * UM, "LINE");
    const CpBoardPoint starts[2] = {{30 * MM, 38400 * UM}, {60800 * UM, 20 * MM}};
    for (int i = 0; i < 2; ++i) {
        if (item->ways[i] != 0) {
            mt_track("F.Cu", starts[i], way_end(item, i), item->width[i], "GND");
            mt_via(i == 0 ? "W1" : "W2", way_end(item, i), "GND");
        }
    }
    for (size_t i = 0U; i < item->via_count; ++i) {
        static const char *const names[] = {"V1", "V2", "V3", "V4", "V5", "V6", "V7"};
        mt_via(names[i], item->vias[i].at, item->vias[i].net);
    }
}

static void line(int x1, int y1, int x2, int y2)
{
    mt_add("(gr_line (start %d %d) (end %d %d) (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\")"
           " (uuid e%d_%d_%d))\n", x1, y1, x2, y2, x1, y1, x2);
}

static void rectangle(int x1, int y1, int x2, int y2)
{
    line(x1, y1, x2, y1);
    line(x2, y1, x2, y2);
    line(x2, y2, x1, y2);
    line(x1, y2, x1, y1);
}

static void write_edge(Missing missing)
{
    if (missing == ALL || missing == OLD_FILL) {
        rectangle(0, 0, 100, 80);
    } else if (missing == OPEN_EDGE) {
        line(0, 0, 100, 0);
        line(100, 0, 100, 80);
        line(100, 80, 0, 80);
    } else if (missing == CUTOUT) {
        rectangle(94, 70, 97, 75);
    } else if (missing == BESIDE) {
        rectangle(80, 2, 99, 78);
    } else {
        /* The board has no edge. */
    }
}

static bool open_form(const Case *item, Form form)
{
    const bool hidden = (bool)(form == HIDDEN);
    const bool old = (bool)(hidden && item->missing == OLD_FILL);
    mt_again_without_edge();
    write_parts(item);
    for (size_t i = 0U; i < item->zone_count; ++i) {
        const Zone *zone = &item->zones[i];
        if (form != GONE || !zone->hidden) {
            write_zone(item, zone, (bool)(!hidden || !zone->hidden), old);
        }
    }
    write_edge(hidden ? item->missing : ALL);
    mt_filled(old ? MT_FILLED_NOT : MT_FILLED_ALL);
    return mt_open();
}

/* ---- The comparison ------------------------------------------------------------------------------ */

static void report(uint32_t number, const Case *item, size_t rule, const TrAnswer *answers)
{
    CHECK(false, cp_obl_rule(rules[rule].rule)->name);
    reports++;
    if (reports > (unsigned)REPORTS) {
        return;
    }
    printf("     board %u, missing %d, ways %.3f and %.3f\n", (unsigned)number, (int)item->missing,
           item->ways[0] / 1e6, item->ways[1] / 1e6);
    for (size_t i = 0U; i < item->zone_count; ++i) {
        const Zone *zone = &item->zones[i];
        printf("       %s %s from %d to %d, before to %d%s\n", zone->net, zone->layer, (int)(zone->box.min.x / MM),
               (int)(zone->box.max.x / MM), (int)(zone->old.max.x / MM), zone->hidden ? ", without its fill" : "");
    }
    tr_print("missing ", &answers[HIDDEN]);
    tr_print("complete", &answers[KNOWN]);
    tr_print("no zone ", &answers[GONE]);
}

static void run(uint32_t number)
{
    static TrAnswer answers[RULES][FORMS];
    uint32_t seed = number * 7919U + 307U;
    Case item;
    bool good = true;
    choose(&seed, &item);
    for (int form = 0; good && form < (int)FORMS; ++form) {
        good = open_form(&item, (Form)form);
        CHECK(good, "open a small board");
        for (size_t i = 0U; good && i < (size_t)RULES; ++i) {
            answers[i][form] = tr_answer(rules[i].rule, rules[i].number);
        }
    }
    for (size_t i = 0U; good && i < (size_t)RULES; ++i) {
        const TrAnswer *hidden = &answers[i][HIDDEN];
        const bool wrong = (bool)(tr_differs(hidden, &answers[i][KNOWN]) || tr_passes_alone(hidden, &answers[i][KNOWN])
                                  || tr_differs(hidden, &answers[i][GONE])
                                  || tr_passes_alone(hidden, &answers[i][GONE]));
        if (wrong) {
            report(number, &item, i, answers[i]);
        }
        rules[i].results += tr_decides(hidden) ? 1U : 0U;
        rules[i].open += tr_decides(hidden) ? 0U : 1U;
    }
}

void test_measure_small_planes(void)
{
    mt_board();
    mt_measure_once();
    for (size_t i = 0U; i < (size_t)RULES; ++i) {
        const bool least = (bool)(cp_obl_rule(rules[i].rule)->bound == CP_OBL_BOUND_MIN);
        rules[i].number = mt_obligation(rules[i].rule, rules[i].objects, least ? rules[i].limit : -1,
                                        least ? -1 : rules[i].limit);
        CHECK(rules[i].number != 0U, cp_obl_rule(rules[i].rule)->name);
        if (rules[i].number != 0U) {
            ma_inputs(rules[i].number, rules[i].rule);
        }
    }
    for (uint32_t i = 0U; i < (uint32_t)BOARDS; ++i) {
        run(i);
    }
    mt_filled(MT_FILLED_ALL);
    for (size_t i = 0U; i < (size_t)RULES; ++i) {
        printf("     %-34s %4u results, %4u without one\n", cp_obl_rule(rules[i].rule)->name, rules[i].results,
               rules[i].open);
        CHECK((unsigned)BOARDS < (unsigned)COUNTED || (rules[i].results > 0U && rules[i].open > 0U),
              cp_obl_rule(rules[i].rule)->name);
    }
}
