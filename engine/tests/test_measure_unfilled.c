#include <stdio.h>
#include <string.h>
#include "measure_truth.h"

/* A zone without a fill gives no wrong result, for each of the 72 rules.
 *
 * Each board has its zones filled, and all results are known. Then the fill of one zone after the other is missing, and at
 * the end that of all zones. A result without a fill must be that of the filled board for each limit, or the check is NOT
 * CHECKED. The boards have what the reviews found:
 * - an isolation with copper that has no side: a pad without a net, a track or a zone between the sides, and zones of both
 *   sides whose edge is at the barrier,
 * - planes with two nets on a layer, and a layer change or a crystal near the border between them,
 * - a small zone of another net in an opening of the plane,
 * - copper of a net beneath the clock, and the only zone of this net far away. With its fill, the net is a plane.
 * No rule looks for these zones itself, so a new rule has this property without more code.
 *
 * Then the same board has the fills from before an edit. A track that divided a zone is gone, a part moved out of a zone or
 * into it, a slot in a plane is closed or a via is new, so a way can be shorter or longer. A result with an old fill must be that of the new fill too.
 *
 * A zone in the opening is also new on a board whose caller does not know that the fills are old: the plane still has its
 * copper there. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 3, /* One for each group. */
#elif !defined(NDEBUG)
    BOARDS = 12,
#else
    BOARDS = 60,
#endif
    PARTS = 3, /* The boards are in so many groups, one for each start of the program. */
    POURS = 5,
    MORE_ZONES = 5,
    REPORTS = 12
};

typedef struct {
    const char *net;
    const char *layer;
    CpBoardBox box;
} Zone;

typedef struct {
    MaBoard board;
    MaPour pours[POURS];
    size_t pour_count;
    Zone zones[MORE_ZONES];
    size_t zone_count;
    size_t island;       /* The number of the zone in the opening + 1, or 0. */
    CpBoardPoint pad;    /* A pad without a net near the barrier, or 0, 0. */
    int32_t size;        /* Of the pad, in micrometres. */
    CpBoardPoint loose[2]; /* A track of a net without a side. */
    bool drawn;          /* Copper of the net NEW beneath the clock. */
    /* For an edit. */
    Zone area;           /* A zone over two places of its net. */
    CpBoardBox gap;      /* The gap of a track that divides the area. */
    MaDrill via;         /* A new via. */
} Case;

/* The fills and the objects of one form of a board. */
typedef struct {
    size_t hidden; /* The number of the zone without a fill, that of all zones, or a larger one. */
    bool edited;   /* The area and the new via are there. */
    bool divided;  /* The fill of the area has the gap, and the planes have the slot. */
    bool track;    /* The track in the gap is there. */
    bool drilled;  /* The planes have a hole for the new via. */
    bool old;
    bool drawn;    /* The zone in the opening is new: the plane still has its fill from before. */
    int wall;      /* A zone is in the gap: 1 without a fill, and 2 with it. */
    char part;     /* A part with a long pad is in the gap ('F'), or on the other side of the board ('B'), or 0. */
} Form;

static unsigned reports;
static unsigned results[2][CP_OBL_RULE_COUNT]; /* Definite results with all fills, and of them those without a fill. */

static void add_zone(Case *item, const char *net, const char *layer, const int32_t box[4])
{
    if (item->zone_count < (size_t)MORE_ZONES) {
        const Zone zone = {net, layer, {{box[0] * UM, box[1] * UM}, {box[2] * UM, box[3] * UM}}};
        item->zones[item->zone_count] = zone;
        item->zone_count++;
    }
}

static void add_pour(Case *item, const char *net, const char *layer, const int32_t x[2])
{
    if (x[1] - x[0] > 2000) {
        const bool other = (bool)(strcmp(net, "GND_ISO") == 0);
        const MaPour pour = {net, layer, x[0], 700, x[1], other ? 30000 : 79300, {0, 0}, false};
        item->pours[item->pour_count] = pour;
        item->pour_count++;
    }
}

/* Each inner layer has one net, or two with a border near a via of the clock or near the crystal. */
static void choose_planes(uint32_t *seed, Case *item)
{
    static const char *const layers[2] = {"In1.Cu", "In2.Cu"};
    static const int32_t places[] = {33000, 64000, 6000, 20000};
    const int32_t other[2] = {83500 - tr_from(seed, 0, 3000), 99300};
    add_pour(item, "GND_ISO", "In1.Cu", other);
    for (size_t i = 0U; i < 2U; ++i) {
        const int32_t middle = places[tr_below(seed, 4U)] + tr_from(seed, -5000, 5000);
        const int32_t end = 76500 + tr_from(seed, 0, 2500);
        const bool two = (bool)(tr_below(seed, 3U) != 0U);
        const bool ground = (bool)(tr_below(seed, 2U) == 0U);
        const int32_t left[2] = {700, two ? middle - 200 : end};
        const int32_t right[2] = {middle + 200, end};
        add_pour(item, ground || !two ? "GND" : "VDD", layers[i], left);
        if (two) {
            add_pour(item, ground ? "VDD" : "GND", layers[i], right);
        }
    }
    item->board.pours = item->pours;
    item->board.pour_count = item->pour_count;
}

/* The space between the sides is from 76.5 mm to 83.5 mm. */
static void choose_barrier(uint32_t *seed, Case *item)
{
    const int32_t y = tr_from(seed, 4000, 26000);
    if (tr_below(seed, 2U) == 0U) {
        const int32_t first[4] = {74000, y, tr_from(seed, 76000, 79500), y + tr_from(seed, 2000, 9000)};
        add_zone(item, "GND", tr_below(seed, 2U) == 0U ? "F.Cu" : "B.Cu", first);
    }
    if (tr_below(seed, 2U) == 0U) {
        const int32_t second[4] = {tr_from(seed, 80500, 83500), y, 85000, y + tr_from(seed, 2000, 9000)};
        add_zone(item, "GND_ISO", tr_below(seed, 2U) == 0U ? "F.Cu" : "B.Cu", second);
    }
    const uint32_t kind = tr_below(seed, 4U);
    const int32_t x = tr_from(seed, 75000, 85000);
    const int32_t near = y + tr_from(seed, -2000, 8000);
    item->size = tr_from(seed, 400, 3000);
    if (kind < 2U) {
        item->pad = (CpBoardPoint){x * UM, near * UM};
    }
    if (kind == 1U || kind == 2U) {
        item->loose[0] = (CpBoardPoint){x * UM, near * UM};
        item->loose[1] = (CpBoardPoint){(x + tr_from(seed, -3000, 3000)) * UM, (near + 1000) * UM};
    }
    if (kind == 3U) {
        const int32_t box[4] = {x, near, x + tr_from(seed, 500, 3000), near + tr_from(seed, 500, 3000)};
        add_zone(item, "LOOSE", "F.Cu", box);
    }
}

static void choose_opening(uint32_t *seed, Case *item)
{
    const int32_t x = tr_below(seed, 2U) == 0U ? tr_from(seed, 1500, 7000) : tr_from(seed, 28000, 66000);
    const int32_t y = tr_from(seed, 4000, 12000);
    const int32_t slot[4] = {x, y, x + tr_from(seed, 900, 5000), y + tr_from(seed, 900, 5000)};
    const int32_t gap = tr_from(seed, 200, 400);
    const char *layer = tr_below(seed, 3U) == 0U ? "In2.Cu" : "In1.Cu";
    memcpy(item->board.slot, slot, sizeof slot);
    item->board.slot_layer = layer;
    if (!ma_slot_is_free(&item->board)) {
        memset(item->board.slot, 0, sizeof item->board.slot);
        return;
    }
    const int32_t island[4] = {slot[0] + gap, slot[1] + gap, slot[2] - gap, slot[3] - gap};
    if (tr_below(seed, 3U) != 0U) {
        static const char *const nets[] = {"NEW", "VDD", "GND"};
        add_zone(item, nets[tr_below(seed, 3U)], layer, island);
        item->island = item->pour_count + item->zone_count;
    }
}

static void choose(uint32_t *seed, Case *item)
{
    memset(item, 0, sizeof *item);
    tr_board(seed, &item->board);
    item->board.layers = 4U;
    memset(item->board.slot, 0, sizeof item->board.slot);
    choose_planes(seed, item);
    choose_barrier(seed, item);
    if (tr_below(seed, 2U) == 0U) {
        choose_opening(seed, item);
    }
    if (tr_below(seed, 3U) == 0U) {
        const int32_t far[4] = {80000, 40000, 95000, 75000};
        item->drawn = true;
        add_zone(item, "NEW", tr_below(seed, 2U) == 0U ? "In2.Cu" : "In1.Cu", far);
    }
}

/* ---- The board ---------------------------------------------------------------------------------- */

static void write_loose(const Case *item)
{
    if (item->pad.x != 0) {
        const double size = item->size / 1e3;
        mt_add("(footprint \"T:FID\" (layer \"F.Cu\") (uuid loosepad) (at %.3f %.3f)\n"
               "(property \"Reference\" \"FID9\" (at 0 0) (layer \"F.Fab\") (uuid loosepad_r))\n"
               "(pad \"\" smd circle (at 0 0) (size %.3f %.3f) (layers \"F.Cu\" \"F.Mask\") (uuid loosepad_1)))\n",
               item->pad.x / 1e6, item->pad.y / 1e6, size, size);
    }
    if (item->loose[0].x != 0) {
        mt_track("F.Cu", item->loose[0], item->loose[1], 300 * UM, "LOOSE");
    }
    if (item->drawn) {
        mt_add("(gr_rect (start 45 7) (end 58 12) (stroke (width 0) (type solid)) (fill yes) (layer \"%s\")"
               " (net \"NEW\") (uuid drawn))\n", item->zones[item->zone_count - 1U].layer);
    }
}

static void write_edit(const Case *item, const Form *form)
{
    const CpBoardBox gap = item->gap;
    mt_zone(item->area.net, item->area.layer, item->area.box, &item->area.box, &gap, form->divided ? 1U : 0U);
    if (form->track) {
        const bool wide = (bool)(gap.max.x - gap.min.x > gap.max.y - gap.min.y);
        const CpBoardPoint middle = {(gap.min.x + gap.max.x) / 2, (gap.min.y + gap.max.y) / 2};
        const CpBoardPoint from = wide ? (CpBoardPoint){gap.min.x, middle.y} : (CpBoardPoint){middle.x, gap.min.y};
        const CpBoardPoint to = wide ? (CpBoardPoint){gap.max.x, middle.y} : (CpBoardPoint){middle.x, gap.max.y};
        mt_track("F.Cu", from, to, 100 * UM, "DIVIDE");
    }
    if (form->wall > 0) {
        const CpBoardBox wall = cp_measure_larger_box(gap, -(int64_t)100 * UM);
        mt_priority(1U);
        mt_zone("DIVIDE", "F.Cu", wall, form->wall == 1 ? NULL : &wall, NULL, 0U);
    }
    if (form->part != '\0') {
        const CpBoardBox pad = cp_measure_larger_box(gap, -(int64_t)100 * UM);
        const double x = (pad.min.x + (double)pad.max.x) / 2e6;
        const double y = (pad.min.y + (double)pad.max.y) / 2e6;
        mt_add("(footprint \"T:LINK\" (layer \"%c.Cu\") (uuid moved) (at %.6f %.6f)\n"
               "(property \"Reference\" \"W9\" (at 0 0) (layer \"%c.Fab\") (uuid moved_r))\n"
               "(pad \"1\" smd rect (at 0 0) (size %.6f %.6f) (layers \"%c.Cu\" \"%c.Mask\") (net \"DIVIDE\") (uuid moved_1)))\n",
               form->part, x, y, form->part, (pad.max.x - pad.min.x) / 1e6, (pad.max.y - pad.min.y) / 1e6, form->part,
               form->part);
    }
    mt_via("newvia", (CpBoardPoint){item->via.x * UM, item->via.y * UM}, item->via.net);
}

static bool open_board(const Case *item, const Form *form, uint32_t number, TrAnswers *answers)
{
    const size_t hidden = form->hidden;
    const size_t all = item->pour_count + item->zone_count;
    MaBoard board = item->board;
    board.pours = item->pours;
    board.empty_zone = hidden < item->pour_count ? (unsigned)hidden + 1U : 0U;
    board.no_fill = (bool)(hidden == all);
    if (form->edited) {
        board.drills = &item->via;
        board.drill_count = form->drilled ? 1U : 0U;
        board.slot_layer = form->divided || form->wall > 0 ? board.slot_layer : "none";
    }
    if (form->drawn) {
        board.slot_layer = "none";
    }
    ma_board(&board);
    write_loose(item);
    if (form->edited) {
        write_edit(item, form);
    }
    mt_fills_old(form->old);
    for (size_t i = 0U; i < item->zone_count; ++i) {
        const Zone *zone = &item->zones[i];
        const bool open = (bool)(hidden == all || hidden == item->pour_count + i);
        mt_priority(form->drawn && open ? 1U : 0U);
        mt_zone(zone->net, zone->layer, zone->box, open ? NULL : &zone->box, NULL, 0U);
    }
    return tr_open(answers, number);
}

/* ---- The comparison ----------------------------------------------------------------------------- */

static void report(uint32_t number, const Case *item, size_t hidden, CpOblRuleId rule, const TrAnswer *answers[2])
{
    CHECK(false, cp_obl_rule(rule)->name);
    reports++;
    if (reports > (unsigned)REPORTS) {
        return;
    }
    const unsigned all = (unsigned)(item->pour_count + item->zone_count);
    if (hidden == (size_t)all + 2U) {
        printf("     board %u with a new zone in the plane\n", (unsigned)number);
    } else if (hidden == (size_t)all + 3U) {
        printf("     board %u with a new zone in %s at %.3f %.3f to %.3f %.3f, gap %.3f %.3f to %.3f %.3f\n", (unsigned)number,
               item->area.net, item->area.box.min.x / 1e6, item->area.box.min.y / 1e6, item->area.box.max.x / 1e6,
               item->area.box.max.y / 1e6, item->gap.min.x / 1e6, item->gap.min.y / 1e6, item->gap.max.x / 1e6,
               item->gap.max.y / 1e6);
    } else if (hidden > (size_t)all) {
        printf("     board %u with old fills, %s at %.3f %.3f to %.3f %.3f, gap %.3f %.3f, via %d %d\n", (unsigned)number,
               item->area.net, item->area.box.min.x / 1e6, item->area.box.min.y / 1e6, item->area.box.max.x / 1e6,
               item->area.box.max.y / 1e6, item->gap.min.x / 1e6, item->gap.min.y / 1e6, (int)item->via.x,
               (int)item->via.y);
    } else {
        printf("     board %u without the fill of zone %u of %u, pad %.3f %.3f\n", (unsigned)number, (unsigned)hidden, all,
               item->pad.x / 1e6, item->pad.y / 1e6);
    }
    for (size_t i = 0U; i < item->pour_count; ++i) {
        printf("       %s %s from %d to %d\n", item->pours[i].net, item->pours[i].layer, (int)item->pours[i].min_x,
               (int)item->pours[i].max_x);
    }
    for (size_t i = 0U; i < item->zone_count; ++i) {
        const Zone *zone = &item->zones[i];
        printf("       %s %s from %.3f %.3f to %.3f %.3f\n", zone->net, zone->layer, zone->box.min.x / 1e6,
               zone->box.min.y / 1e6, zone->box.max.x / 1e6, zone->box.max.y / 1e6);
    }
    tr_print("without", answers[0]);
    tr_print("filled ", answers[1]);
}

/* The hole of a via at the edge of a random zone can cross the edge. KiCad does not write such a fill, and nothing is
 * known beside it. */
static bool is_broken(const TrAnswer *filled)
{
    return (bool)(strstr(filled->note, "crosses itself") != NULL);
}

static void compare(uint32_t number, const Case *item, size_t hidden, const TrAnswers *open, const TrAnswers *filled)
{
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const TrAnswer *answers[2] = {&open->rules[id], &filled->rules[id]};
        if (tr_differs(answers[0], answers[1])
            || (tr_passes_alone(answers[0], answers[1]) && !is_broken(answers[1]))) {
            report(number, item, hidden, (CpOblRuleId)id, answers);
        }
        const bool one = (bool)(hidden <= item->pour_count + item->zone_count && tr_decides(answers[1]));
        results[0][id] += one ? 1U : 0U;
        results[1][id] += one && tr_decides(answers[0]) ? 1U : 0U;
    }
}

/* A zone over two places of a net, with a gap between them, and a via near the clock. */
static void choose_edit(uint32_t *seed, Case *item)
{
    static const char *const nets[] = {"VBUS", "VOUT", "VDD", "GND", "SW", "OUT", "XO", "CLK", "GND_ISO", "FB"};
    static const char *const vias[] = {"GND", "EN", "VDD"};
    const char *net = nets[tr_below(seed, (uint32_t)(sizeof nets / sizeof nets[0]))];
    const CpBoardPoint one = tr_on_net(seed, net);
    const CpBoardPoint two = tr_on_net(seed, net);
    const int32_t more = tr_from(seed, 300, 1500) * UM;
    CpBoardBox box = {{(one.x < two.x ? one.x : two.x) - more, (one.y < two.y ? one.y : two.y) - more},
                      {(one.x < two.x ? two.x : one.x) + more, (one.y < two.y ? two.y : one.y) + more}};
    const bool wide = (bool)(box.max.x - box.min.x > box.max.y - box.min.y);
    CpBoardBox gap = box;
    if (wide) {
        gap.min.x = box.min.x + (box.max.x - box.min.x) / 10 * (int32_t)(2U + tr_below(seed, 6U));
        gap.max.x = gap.min.x + 300 * UM;
        gap.max.y -= tr_below(seed, 2U) == 0U ? 400 * UM : 0;
    } else {
        gap.min.y = box.min.y + (box.max.y - box.min.y) / 10 * (int32_t)(2U + tr_below(seed, 6U));
        gap.max.y = gap.min.y + 300 * UM;
        gap.max.x -= tr_below(seed, 2U) == 0U ? 400 * UM : 0;
    }
    item->area = (Zone){net, "F.Cu", box};
    item->gap = gap;
    item->via = (MaDrill){vias[tr_below(seed, 3U)], tr_from(seed, 30000, 67000), tr_from(seed, 11000, 14000), 300};
}

/* The fills of the objects are from before the edit. The edit makes the ways in the area shorter, or longer. */
static void run_old(uint32_t number, const Case *item, size_t all)
{
    static TrAnswers fresh;
    static TrAnswers old;
    for (int i = 0; i < 4; ++i) {
        const bool longer = (bool)(i == 1 || i == 3);
        const bool track = (bool)(i == 1);
        const char part = i == 2 ? 'B' : 'F'; /* It moves away from the gap, or into it. */
        const Form now = {all + 1U, true, longer, track, true, false, false, 0, i < 2 ? '\0' : part};
        const Form before = {all + 1U, true, !longer, track, false, true, false, 0, i < 2 ? '\0' : part};
        const bool good = (bool)(open_board(item, &now, number, &fresh) && open_board(item, &before, number, &old));
        CHECK(good, "open a board with an old fill");
        if (good) {
            compare(number, item, all + 1U, &old, &fresh);
        }
    }
    /* A new zone divides the area, and the caller does not know that the fills are old. */
    const Form now = {all + 1U, true, true, false, true, false, false, 2, '\0'};
    const Form before = {all + 1U, true, false, false, true, false, false, 1, '\0'};
    const bool good = (bool)(open_board(item, &now, number, &fresh) && open_board(item, &before, number, &old));
    CHECK(good, "open a board with a new zone in an area");
    if (good) {
        compare(number, item, all + 3U, &old, &fresh);
    }
}

static void run(uint32_t number)
{
    static TrAnswers filled;
    static TrAnswers open;
    uint32_t seed = number * 7919U + 523U;
    Case item;
    choose(&seed, &item);
    const size_t all = item.pour_count + item.zone_count;
    Form form = {all + 1U, false, true, false, false, false, false, 0, '\0'};
    bool good = open_board(&item, &form, number, &filled);
    if (good) {
        choose_edit(&seed, &item);
    }
    for (form.hidden = 0U; good && form.hidden <= all; ++form.hidden) {
        good = open_board(&item, &form, number, &open);
        if (good) {
            compare(number, &item, form.hidden, &open, &filled);
        }
    }
    if (good && item.island > 0U) {
        const Form drawn = {item.island - 1U, false, true, false, false, false, true, 0, '\0'};
        good = open_board(&item, &drawn, number, &open);
        compare(number, &item, all + 2U, &open, &filled);
    }
    CHECK(good, "open a board with a zone without a fill");
    if (good) {
        run_old(number, &item, all);
    }
}

void test_measure_unfilled(unsigned part)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
    /* Without board 0: the voltage drop on it needs more time than 50 other boards with a sanitizer. */
    for (uint32_t i = part + 1U; i <= (uint32_t)BOARDS; i += (uint32_t)PARTS) {
        run(i);
    }
    unsigned filled = 0U;
    unsigned open = 0U;
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        printf("     %-34s %4u of %4u results without a fill\n", cp_obl_rule((CpOblRuleId)id)->name, results[1][id],
               results[0][id]);
        filled += results[0][id];
        open += results[1][id];
    }
    printf("     all rules %u of %u\n", open, filled);
    CHECK(open > 0U, "some results do not need the fill");
}
