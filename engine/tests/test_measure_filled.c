#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_truth.h"
#include "../src/text.h"

/* The statement that KiCad filled all zones of the board: see CpMeasureRevision.
 *
 * The table in measure_proof.c says for each rule if filled copper has an effect. The random boards here have a zone with
 * another fill, without a fill, with copper at random places, or not at all. A rule without an effect must have the same
 * answer on each of them, with and without the statement. A rule with an effect has no result without the statement. Its
 * estimate is then the value that the same copper gives with the statement, and the rest of the reply is the same for each
 * form of the zones: no other part of it comes from a fill. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 6,
#elif !defined(NDEBUG)
    BOARDS = 24,
#else
    BOARDS = 120,
#endif
    PARTS = 3, /* The groups filled_1 to filled_3. */
    FORMS = 4,
    ZONES = 8, /* Of a board with random fills. */
    REPORTS = 20
};

typedef struct {
    CpOblMeasurement value;
    CpOblState state;
    uint64_t reply; /* See reply_of. */
    bool used;
} Answer;

typedef struct {
    Answer rules[CP_OBL_RULE_COUNT];
} Answers;

static const char *const forms[FORMS] = {"the fills of KiCad", "no fills", "random fills", "no zones"};
static unsigned estimates[CP_OBL_RULE_COUNT];
static unsigned values[CP_OBL_RULE_COUNT];
static unsigned reports;

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static CpBoardBox box(double left, double top, double right, double bottom)
{
    const CpBoardBox result = {at(left, top), at(right, bottom)};
    return result;
}

/* ---- Random boards ------------------------------------------------------------------------------ */

/* Two rules need most of the time, so only some boards have their answers. */
static bool is_used(CpOblRuleId rule, uint32_t number)
{
    if (rule == CP_OBL_CURRENT_VOLTAGE_DROP) {
        return (bool)(number % 23U == 0U);
    }
    return (bool)(rule != CP_OBL_IMPEDANCE_DIFFERENTIAL || number % 7U == 0U);
}

/* A number for the complete JSON reply without its estimate. */
static uint64_t reply_of(uint32_t item)
{
    static const char name[] = "\"estimate\":";
    uint64_t hash = 14695981039346656037ULL;
    const char *reply = mt_reply(item);
    const char *found = strstr(reply, name);
    size_t len = found == NULL ? strlen(reply) : (size_t)(found - reply);
    cp_hash_fnv1a_update(&hash, (const unsigned char *)reply, len);
    if (found != NULL) {
        found = strchr(found, '}');
        cp_hash_fnv1a_text(&hash, found == NULL ? "" : &found[2]);
    }
    return hash;
}

static bool read_answers(Answers *answers, uint32_t number)
{
    const bool good = mt_open();
    CHECK(good, "open a random board");
    if (good) {
        ma_flow(tr_item(CP_OBL_CURRENT_VOLTAGE_DROP));
    }
    for (int id = 0; good && id < (int)CP_OBL_RULE_COUNT; ++id) {
        Answer *answer = &answers->rules[id];
        answer->used = (bool)(tr_item((CpOblRuleId)id) != 0U && is_used((CpOblRuleId)id, number));
        if (answer->used) {
            const CpOblResult *result = mt_judge_only(tr_item((CpOblRuleId)id));
            answer->value = result->measured;
            answer->state = result->state;
            answer->reply = reply_of(tr_item((CpOblRuleId)id));
        }
    }
    return good;
}

/* A zone at the copper or at a pad of one rule after the other, with random copper in it. KiCad would not fill it so. */
typedef struct {
    char net[64];
    char layer[16];
    CpBoardBox area;
    CpBoardBox fill;
    bool empty;
} RandomZone;

static RandomZone random_zones[ZONES];

/* The names and the places come from the open board. */
static void choose_zones(uint32_t number, uint32_t seed, unsigned layers)
{
    for (uint32_t i = 0U; i < (uint32_t)ZONES; ++i) {
        RandomZone *zone = &random_zones[i];
        const CpOblRuleId rule = (CpOblRuleId)((number * (uint32_t)ZONES + i) % (uint32_t)CP_OBL_RULE_COUNT);
        const uint32_t layer = tr_below(&seed, 2U) == 0U ? 0U : tr_below(&seed, layers);
        (void)snprintf(zone->net, sizeof zone->net, "%s", tr_net(&seed, rule));
        const CpBoardPoint middle = tr_below(&seed, 2U) == 0U ? tr_place(&seed, rule) : tr_on_net(&seed, zone->net);
        const int32_t x = tr_from(&seed, 400, 6000) * UM;
        const int32_t y = tr_from(&seed, 400, 6000) * UM;
        const int32_t less = tr_from(&seed, 0, 300) * UM;
        (void)snprintf(zone->layer, sizeof zone->layer, layer == 0U ? "F.Cu" : layer + 1U == layers ? "B.Cu" : "In%u.Cu",
                       (unsigned)layer);
        zone->area = (CpBoardBox){{middle.x - x, middle.y - y}, {middle.x + x, middle.y + y}};
        zone->fill = (CpBoardBox){{zone->area.min.x + less, zone->area.min.y}, {zone->area.max.x, zone->area.max.y - less}};
        zone->empty = (bool)(tr_below(&seed, 4U) == 0U);
    }
}

static void write_form(MaBoard board, int form)
{
    board.no_fill = (bool)(form == 1);
    board.no_zones = (bool)(form > 1);
    ma_board(&board);
    for (size_t i = 0U; form == 2 && i < (size_t)ZONES; ++i) {
        const RandomZone *zone = &random_zones[i];
        mt_zone(zone->net, zone->layer, zone->area, zone->empty ? NULL : &zone->fill, NULL, 0U);
    }
}

static void report(uint32_t number, CpOblRuleId rule, const char *form, const char *what)
{
    CHECK(false, cp_obl_rule(rule)->name);
    reports++;
    if (reports <= (unsigned)REPORTS) {
        printf("     board %u with %s: %s\n", (unsigned)number, form, what);
        ma_print(tr_item(rule), form);
    }
}

/* No result, and the value of the same copper as an estimate. */
static bool is_only_estimate(const Answer *open, const Answer *stated)
{
    const CpOblMeasurement *value = &open->value;
    const CpOblMeasurement *full = &stated->value;
    const bool none = (bool)(open->state == CP_OBL_NOT_CHECKED && !value->has_value && value->low == 0 && value->high == 0
                             && value->error == 0 && !value->absent && !value->none_found && !value->not_applicable
                             && value->incomplete);
    return (bool)(none && value->old_fills.found == full->has_value
                  && (!full->has_value || (value->old_fills.low == full->low && value->old_fills.high == full->high)));
}

typedef struct {
    uint32_t number;
    int form;
    bool areas; /* The board has rule areas. */
    bool pads;  /* It has a pad that can lose its copper on a layer, with another shape than on the outer layers. */
} Case;

/* The rule reads pads, or bodies that can have the copper of pads. */
static bool reads_pads(CpOblRuleId rule)
{
    return (bool)(cp_measure_no_fills(rule) != NULL && rule != CP_OBL_DECOUPLING_VALUE_RATIO
                  && rule != CP_OBL_CURRENT_TEMPERATURE && rule != CP_OBL_HEAT_TEMPERATURE);
}

/* The answers with the statement and without it, for one form of the zones. first has the answers for the first form, first
 * with the statement and then without it. */
static void compare(const Case *item, const Answers *stated, const Answers *open, const Answers *const first[2])
{
    const bool zones = (bool)(item->form < 3 || item->areas);
    const char *form = forms[item->form];
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const Answer *one = &stated->rules[id];
        const Answer *two = &open->rules[id];
        const CpOblRuleId rule = (CpOblRuleId)id;
        if (!one->used || !cp_measure_has_checker(rule)) {
            continue;
        }
        CHECK(!one->value.old_fills.found, "no estimate with the statement");
        if (zones && (cp_measure_no_fills(rule) == NULL || (reads_pads(rule) && item->pads))) {
            estimates[id] += two->value.old_fills.found ? 1U : 0U;
            if (!is_only_estimate(two, one)) {
                report(item->number, rule, form, "a result without the statement, or another estimate");
            }
            /* One of the rules has a rule area as its object, and only the first two forms have it. */
            if (item->form < 3 && !one->value.object_missing && two->reply != first[1]->rules[id].reply) {
                report(item->number, rule, form, "another part of the reply comes from a fill");
            }
        } else if (one->state != two->state || !mt_same_value(&one->value, &two->value)) {
            report(item->number, rule, form, "the statement has an effect");
        }
        const Answer *base = &first[0]->rules[id];
        if (cp_measure_no_fills(rule) != NULL && !one->value.object_missing) {
            values[id] += base->value.has_value || base->state != CP_OBL_NOT_CHECKED ? 1U : 0U;
            if (base->state != one->state || !mt_same_value(&base->value, &one->value)) {
                report(item->number, rule, form, "the zones have an effect");
            }
        }
    }
}

static void run(uint32_t number)
{
    static Answers stated[FORMS];
    static Answers open[FORMS];
    const Answers *const first[2] = {&stated[0], &open[0]};
    uint32_t seed = number * 7919U + 23U;
    MaBoard board;
    tr_board(&seed, &board);
    for (int form = 0; form < (int)FORMS; ++form) {
        if (form == 2) {
            choose_zones(number, seed, board.layers);
        }
        write_form(board, form);
        mt_filled(MT_FILLED_EMPTY);
        bool good = read_answers(&stated[form], number);
        write_form(board, form);
        /* An edit after the fill, or no fill at all. */
        mt_filled(number % 2U == 0U ? MT_FILLED_NOT : MT_FILLED_BEFORE);
        good = (bool)(read_answers(&open[form], number) && good);
        if (good) {
            compare(&(Case){number, form, (bool)((board.features & (unsigned)MA_RULE_AREAS) != 0U),
                            (bool)((board.features & (unsigned)MA_CUSTOM_PADS) != 0U)},
                    &stated[form], &open[form], first);
        }
    }
    mt_filled(MT_FILLED_ALL);
}

/* ---- The boards of the reviews ---------------------------------------------------------------------- */

/* On each board, KiCad filled only some zones, or somebody drew a new object after the fill. The old engine gave a PASS or a
 * FAIL that the board does not have after a fill of all zones. */
typedef struct {
    const char *label;
    void (*write)(bool filled);
    CpOblRuleId rule;
    const char *objects;
    int64_t min;
    int64_t max;
    CpOblState state; /* After the fill of all zones. */
} Partial;

static void pad(const char *name, CpBoardPoint place, const char *net)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"%s\") (uuid %s_1)))\n",
           name, place.x / 1e6, place.y / 1e6, name, net, name);
}

/* A track divides the ground zone on the top. KiCad deleted its right part while the zone on the bottom had no fill, because
 * only a via connects the two. This part is then the nearest copper to the other side. */
static void write_island(bool filled)
{
    const CpBoardBox bottom = box(10, 10, 43.1, 30);
    const CpBoardBox parts[2] = {box(1, 1, 39.5, 79), box(40.5, 1, 46, 79)};
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C1) (at 42 60)\n"
           "(property \"Reference\" \"C1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at -8 0) (size 2 2) (layers \"F.Cu\") (net \"GND\") (uuid C1_1))\n"
           "(pad \"2\" smd rect (at 10 0) (size 2 2) (layers \"F.Cu\") (net \"GNDISO\") (uuid C1_2)))\n");
    mt_track("F.Cu", at(40, 1), at(40, 79), 300 * UM, "SIGA");
    mt_via("V1", at(43, 20), "GND");
    mt_via("V2", at(25, 20), "GND");
    mt_plane("GND", "F.Cu", parts[0], NULL, 0U);
    if (filled) {
        mt_plane("GND", "F.Cu", parts[1], NULL, 0U);
    }
    mt_zone("GND", "B.Cu", bottom, filled ? &bottom : NULL, NULL, 0U);
    mt_plane("GNDISO", "F.Cu", box(48, 1, 99, 79), NULL, 0U);
}

static void hole_pad(const char *name, CpBoardPoint place, const char *net)
{
    mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1 1) (drill 0.5) (layers \"*.Cu\" \"*.Mask\") (net \"%s\") (uuid %s_1)))\n",
           name, place.x / 1e6, place.y / 1e6, name, net, name);
}

/* The via has a ring on In1.Cu only if a zone connects to it there. */
static void write_ring(bool filled)
{
    const CpBoardBox zone = box(30, 42, 70, 55);
    hole_pad("U1", at(10, 40), "CLK");
    mt_track("In1.Cu", at(10, 40), at(90, 40), 200 * UM, "CLK");
    hole_pad("U2", at(90, 40), "CLK");
    hole_pad("U3", at(10, 60), "DATA");
    mt_track("F.Cu", at(10, 60), at(50, 42), 200 * UM, "DATA");
    mt_add("(via (at 50 42) (size 1.2) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes)"
           " (keep_end_layers yes)%s (net \"DATA\") (uuid ring))\n", filled ? " (zone_layer_connections \"In1.Cu\")" : "");
    mt_zone("DATA", "In1.Cu", zone, filled ? &zone : NULL, NULL, 0U);
}

/* A supply strip divides the ground plane. The new zone on the top connects its right part, which is then the largest one.
 * The via of C1 is in the left part. */
static void write_strip(bool filled)
{
    const CpBoardBox zone = box(74, 14, 78, 16);
    mt_two_pads("C1", "100n", at(10, 30), 0, "VCC", "GND");
    mt_track("F.Cu", at(10.8, 30), at(11.6, 30), 200 * UM, "GND");
    mt_via("V1", at(11.6, 30), "GND");
    mt_via("V2", at(77, 15), "GND");
    mt_two_pads("C9", "100n", at(74, 15), 180, "GND", "VCC");
    mt_plane("GND", "In1.Cu", box(1, 1, 39, 79), NULL, 0U);
    mt_plane("VCC", "In1.Cu", box(39.5, 1, 40.5, 79), NULL, 0U);
    if (filled) {
        mt_plane("GND", "In1.Cu", box(41, 1, 99, 79), NULL, 0U);
    }
    mt_zone("GND", "F.Cu", zone, filled ? &zone : NULL, NULL, 0U);
}

/* A drawing of the ground is beneath the trace. The second zone connects it to the plane, 35 mm from the trace. */
static void write_drawing(bool filled)
{
    const CpBoardBox zone = box(65, 2, 95, 14);
    pad("U1", at(10, 8), "CLK");
    mt_track("F.Cu", at(10, 8), at(30, 8), 200 * UM, "CLK");
    pad("U2", at(30, 8), "CLK");
    mt_add("(gr_rect (start 1 1) (end 70 19) (stroke (width 0) (type solid)) (fill yes) (layer \"In1.Cu\") (net \"GND\")"
           " (uuid area))\n");
    mt_plane("GND", "In1.Cu", box(1, 20, 99, 79), NULL, 0U);
    mt_zone("GND", "In1.Cu", zone, filled ? &zone : NULL, NULL, 0U);
}

/* A new rule area without copper pour is above the filled plane. */
static void write_rule_area(bool filled)
{
    const CpBoardBox hole = box(18, 5, 24, 11);
    pad("U1", at(10, 8), "CLK");
    mt_track("F.Cu", at(10, 8), at(30, 8), 200 * UM, "CLK");
    pad("U2", at(30, 8), "CLK");
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), &hole, filled ? 1U : 0U);
    mt_add("(zone (layer \"In1.Cu\") (uuid keep) (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.2)\n"
           "(keepout (tracks allowed) (vias allowed) (pads allowed) (copperpour not_allowed) (footprints allowed))\n"
           "(polygon (pts (xy 18 5) (xy 24 5) (xy 24 11) (xy 18 11))))\n");
}

static const Partial partials[] = {
    {"an island far from the empty zone", write_island, CP_OBL_ISOLATION_CLEARANCE, "S:C1 R:=GND R:=GNDISO", 3 * MM, -1, CP_OBL_FAIL},
    {"an island far from the empty zone", write_island, CP_OBL_ISOLATION_CREEPAGE, "S:C1 R:=GND R:=GNDISO", 3 * MM, -1, CP_OBL_FAIL},
    {"a ring that comes with the fill", write_ring, CP_OBL_CRITICAL_SPACING, "S:=CLK", 1500 * UM, -1, CP_OBL_FAIL},
    {"the right part of a plane", write_strip, CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1.2 R:=GND", -1, 2 * MM, CP_OBL_FAIL},
    {"the right part of a plane", write_strip, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:C1.2 R:=GND", -1, 2 * MM, CP_OBL_FAIL},
    {"a drawing below a trace", write_drawing, CP_OBL_RETURN_PLANE_CROSSINGS, "S:=CLK R:=GND", -1, 0, CP_OBL_PASS},
    {"a new rule area", write_rule_area, CP_OBL_RETURN_PLANE_CROSSINGS, "S:=CLK R:=GND", -1, 0, CP_OBL_FAIL}};

static void test_partial_fills(void)
{
    for (size_t i = 0U; i < sizeof partials / sizeof partials[0]; ++i) {
        const Partial *want = &partials[i];
        mt_board();
        want->write(true);
        mt_filled(MT_FILLED_EMPTY);
        CHECK(mt_open(), want->label);
        const uint32_t item = mt_obligation(want->rule, want->objects, want->min, want->max);
        CHECK(mt_judge(item)->state == want->state, want->label);
        mt_again();
        want->write(false);
        mt_filled(MT_FILLED_BEFORE);
        CHECK(mt_open(), want->label);
        const CpOblResult *result = mt_judge(item);
        CHECK(result->state == CP_OBL_NOT_CHECKED && !result->measured.has_value, want->label);
        CHECK(mt_note_has(item, "Fill all zones in KiCad, then measure again."), "the note says what to do");
    }
    mt_filled(MT_FILLED_ALL);
}

/* DP and DN have gaps that only a fill closes, and a zone of IN is nearer to them than its trace. The table must say that these rules depend on fills, because the random boards
 * seldom show it. */
static void write_gaps(bool filled)
{
    static const char *const nets[2] = {"DP", "DN"};
    mt_two_pads("J1", "In", at(10, 20.8), 270, "DP", "DN");
    mt_two_pads("U1", "Chip", at(50, 20.8), 270, "DP", "DN");
    mt_two_pads("D1", "TVS", at(30, 18.4), 270, "GND", "DP");
    mt_track("F.Cu", at(30, 19.2), at(30, 20), 200 * UM, "DP");
    const CpBoardBox line = box(28, 44, 32, 50.5);
    mt_track("F.Cu", at(10, 50), at(50, 50), 200 * UM, "IN");
    mt_zone("IN", "F.Cu", line, filled ? &line : NULL, NULL, 0U);
    for (int i = 0; i < 2; ++i) {
        const double y = 20 + 1.6 * i;
        const CpBoardBox gap = box(38, y - 0.3, 42, y + 0.3);
        const CpBoardBox near = box(18, y - 0.3, 22, y + 0.3);
        mt_track("F.Cu", at(10, y), at(19, y), 200 * UM, nets[i]);
        mt_track("F.Cu", at(21, y), at(39, y), 200 * UM, nets[i]);
        mt_via(i == 0 ? "V1" : "V2", at(35, y), nets[i]);
        mt_track("F.Cu", at(41, y), at(50, y), 200 * UM, nets[i]);
        mt_zone(nets[i], "F.Cu", gap, filled ? &gap : NULL, NULL, 0U);
        mt_zone(nets[i], "F.Cu", near, filled ? &near : NULL, NULL, 0U);
    }
}

static void test_gaps(void)
{
    static const struct {
        CpOblRuleId rule;
        const char *objects;
    } rows[] = {{CP_OBL_MATCHING_GROUP_SPREAD, "S:=DP S:=DN"}, {CP_OBL_MATCHING_PAIR_SKEW, "S:=DP S:=DN"},
                {CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=DP S:=DN"}, {CP_OBL_PAIR_UNPAIRED_VIAS, "S:=DP S:=DN"},
                {CP_OBL_GENERAL_TRACE_LENGTH, "S:=DP"}, {CP_OBL_GENERAL_VIA_COUNT, "S:=DP"},
                {CP_OBL_CURRENT_VIA_COUNT, "S:=DP V:J1.1 V:U1.1"}, {CP_OBL_GENERAL_DISTANCE, "S:=DP A:=IN"},
                {CP_OBL_PROTECTION_PATH_ORDER, "S:D1.2 V:J1.1 R:=GND"}, {CP_OBL_SWITCHING_LOOP_LAYERS, "S:J1.1 S:U1.1 S:U1.2 S:J1.2"}};
    static CpOblMeasurement values_of[2][sizeof rows / sizeof rows[0]];
    static CpOblState states[2][sizeof rows / sizeof rows[0]];
    mt_board();
    mt_filled(MT_FILLED_EMPTY);
    for (int filled = 0; filled < 2; ++filled) {
        mt_again();
        write_gaps((bool)(filled == 1));
        CHECK(mt_open(), "open traces with gaps");
        for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
            const CpOblBound bound = cp_obl_rule(rows[i].rule)->bound;
            const CpOblResult *result = mt_judge(mt_obligation(rows[i].rule, rows[i].objects, bound == CP_OBL_BOUND_MAX ? -1 : MM,
                                                               bound == CP_OBL_BOUND_MIN ? -1 : 1000 * (int64_t)MM));
            values_of[filled][i] = result->measured;
            states[filled][i] = result->state;
        }
    }
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const char *name = cp_obl_rule(rows[i].rule)->name;
        CHECK(states[0][i] != states[1][i] || !mt_same_value(&values_of[0][i], &values_of[1][i]), name);
        CHECK(cp_measure_no_fills(rows[i].rule) == NULL, name);
    }
    mt_filled(MT_FILLED_ALL);
}

/* A mistake in the table is not always visible on the boards above. So a rule that does not depend on fills is also in this
 * list. Add a rule only with a proof that no fill can change its value. */
static void test_rules_without_fills(void)
{
    static const CpOblRuleId list[] = {
        CP_OBL_DECOUPLING_PIN_DISTANCE, CP_OBL_DECOUPLING_VALUE_RATIO, CP_OBL_DECOUPLING_VALUE_ORDER,
        CP_OBL_OSCILLATOR_CHIP_DISTANCE, CP_OBL_OSCILLATOR_OTHER_SIDE, CP_OBL_CURRENT_TEMPERATURE,
        CP_OBL_HEAT_SENSITIVE_DISTANCE, CP_OBL_HEAT_TEMPERATURE, CP_OBL_MECHANICS_LOCK_OFFSET,
        CP_OBL_MECHANICS_HEIGHT, CP_OBL_MECHANICS_COURTYARD_OVERLAPS, CP_OBL_MECHANICS_POLARITY};
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        bool listed = false;
        for (size_t i = 0U; i < sizeof list / sizeof list[0]; ++i) {
            listed = (bool)(listed || list[i] == rule);
        }
        CHECK(!cp_measure_has_checker(rule) || (cp_measure_no_fills(rule) != NULL) == listed, cp_obl_rule(rule)->name);
    }
}

/* ---- When the statement is necessary -------------------------------------------------------------------- */

static void area(const char *layer, const char *pour)
{
    mt_add("(zone (layer \"%s\") (uuid keep) (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.2)\n"
           "(keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour %s) (footprints allowed))\n"
           "(polygon (pts (xy 60 60) (xy 70 60) (xy 70 70) (xy 60 70))))\n", layer, pour);
}

/* A board without a zone on copper needs no statement. A rule area without copper pour can come before its zone. */
static void test_need(void)
{
    static const struct {
        const char *label;
        const char *layer; /* Of a rule area. */
        const char *pour;
        const char *ring; /* The layers where a zone gave a via or a pin its ring, before somebody deleted the zone. */
        bool pin;
        bool zone;
        bool needs;
    } rows[] = {{"no zone", NULL, "", NULL, false, false, false},
                {"a zone", NULL, "", NULL, false, true, true},
                {"a rule area without copper pour", "F.Cu", "not_allowed", NULL, false, false, true},
                {"a rule area without traces", "F.Cu", "allowed", NULL, false, false, false},
                {"a rule area on another layer", "F.SilkS", "not_allowed", NULL, false, false, false},
                {"a via without a ring", NULL, "", "", false, false, false},
                {"a via with the ring of an old zone", NULL, "", " (zone_layer_connections \"In1.Cu\")", false, false, true},
                {"a pin without a ring", NULL, "", "", true, false, false},
                {"a pin with the ring of an old zone", NULL, "", " (zone_layer_connections \"In1.Cu\")", true, false, true}};
    mt_board();
    mt_filled(MT_FILLED_NOT);
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        mt_again();
        pad("U1", at(10, 14), "CLK");
        mt_track("F.Cu", at(10, 14), at(30, 14), 200 * UM, "CLK");
        pad("U2", at(30, 14), "CLK");
        mt_track("F.Cu", at(10, 10), at(30, 10), 200 * UM, "SIG");
        if (rows[i].zone) {
            mt_plane("GND", "B.Cu", box(60, 60, 70, 70), NULL, 0U);
        } else if (rows[i].layer != NULL) {
            area(rows[i].layer, rows[i].pour);
        } else if (rows[i].pin) {
            mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid J1) (at 40 40)\n"
                   "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.Fab\"))\n"
                   "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 0.9) (layers \"*.Cu\")"
                   " (remove_unused_layers yes) (keep_end_layers yes)%s (net \"GND\") (uuid J1_1)))\n", rows[i].ring);
        } else if (rows[i].ring != NULL) {
            mt_add("(via (at 40 40) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes)"
                   " (keep_end_layers yes)%s (net \"GND\") (uuid V1))\n", rows[i].ring);
        }
        CHECK(mt_open(), rows[i].label);
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", MM, -1);
        CHECK(mt_judge(item)->state == (rows[i].needs ? CP_OBL_NOT_CHECKED : CP_OBL_PASS), rows[i].label);
    }
    mt_filled(MT_FILLED_ALL);
}

/* The rules for pads need no statement. But if KiCad can remove the copper of a pad on all layers, a fill can give it back. */
static void test_pad_without_ring(void)
{
    static const char *const modes[3] = {"", " (remove_unused_layers yes) (keep_end_layers yes)",
                                         " (remove_unused_layers yes) (keep_end_layers no)"};
    mt_board();
    mt_filled(MT_FILLED_NOT);
    for (int i = 0; i < 3; ++i) {
        mt_again();
        mt_two_pads("C1", "100n", at(10, 10), 0, "VDD", "GND");
        mt_two_pads("C2", "1u", at(6, 10), 0, "VDD", "GND");
        mt_add("(footprint \"T:J\" (layer \"F.Cu\") (uuid J1) (at 14 10)\n"
               "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\" \"*.Mask\")%s (net \"VDD\")"
               " (uuid J1_1)))\n", modes[i]);
        mt_plane("GND", "B.Cu", box(60, 60, 70, 70), NULL, 0U);
        CHECK(mt_open(), "a part with a hole");
        const uint32_t items[2] = {mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 V:J1.1", -1, 10 * MM),
                                   mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1.1 S2:C2.1 V:J1.1", -1, 0)};
        for (size_t k = 0U; k < 2U; ++k) {
            CHECK(mt_judge(items[k])->state == (i == 2 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS), modes[i]);
            CHECK(mt_judge(items[k])->measured.old_fills.found == (i == 2), "an estimate");
        }
    }
    mt_filled(MT_FILLED_ALL);
}

/* The area of a part without a courtyard has the copper of its pads, and the largest pad of J1 has copper only after a fill. */
static void test_body_without_ring(void)
{
    static const char *const modes[2] = {"", " (remove_unused_layers yes) (keep_end_layers no)"};
    mt_board();
    mt_filled(MT_FILLED_NOT);
    for (int i = 0; i < 4; ++i) {
        const bool zone = (bool)(i >= 2);
        const bool unknown = (bool)(i == 3);
        mt_again();
        mt_add("(footprint \"T:J\" (layer \"F.Cu\") (uuid J1) (at 20 20)\n"
               "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.Fab\"))\n"
               "(property \"Height\" \"9\" (at 0 0) (layer \"F.Fab\"))\n"
               "(fp_line (start -0.8 -0.4) (end -0.8 0.4) (stroke (width 0.12) (type solid)) (layer \"F.SilkS\") (uuid J1_s))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 4 4) (drill 1) (layers \"*.Cu\" \"*.Mask\")%s (net \"GND\")"
               " (uuid J1_1)))\n", modes[i % 2]);
        mt_add("(footprint \"T:Q\" (layer \"F.Cu\") (uuid Q1) (at 21.9 20)\n"
               "(property \"Reference\" \"Q1\" (at 0 0) (layer \"F.Fab\"))\n"
               "(property \"Height\" \"3\" (at 0 0) (layer \"F.Fab\"))\n"
               "(fp_rect (start -0.6 -0.6) (end 0.6 0.6) (stroke (width 0.05) (type solid)) (fill no) (layer \"F.CrtYd\")"
               " (uuid Q1_c))\n"
               "(pad \"1\" smd rect (at 0 0) (size 0.3 0.3) (layers \"F.Cu\" \"F.Mask\") (net \"D\") (uuid Q1_1)))\n");
        mt_add("(zone (net \"\") (layers \"F.Cu\") (uuid low) (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.2)\n"
               "(keepout (tracks allowed) (vias allowed) (pads allowed) (copperpour allowed) (footprints not_allowed))\n"
               "(polygon (pts (xy 21.7 15) (xy 24 15) (xy 24 25) (xy 21.7 25))))\n");
        if (zone) {
            mt_plane("GND", "B.Cu", box(60, 60, 70, 70), NULL, 0U);
        }
        CHECK(mt_open(), "a pad that can get its copper from a zone");
        const uint32_t items[3] = {mt_obligation(CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "", -1, 0),
                                   mt_obligation(CP_OBL_MECHANICS_HEIGHT, "S:#low", -1, 5 * MM),
                                   mt_obligation(CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:Q1 A:J1", 500 * UM, -1)};
        for (size_t k = 0U; k < 3U; ++k) {
            const CpOblResult *result = mt_judge(items[k]);
            CHECK((result->state == CP_OBL_NOT_CHECKED) == unknown, modes[i % 2]);
            CHECK(result->measured.old_fills.found == unknown, "an estimate of the bodies");
            CHECK(unknown || result->state == (i == 1 ? CP_OBL_PASS : CP_OBL_FAIL), "the copper of the pad counts");
        }
    }
    mt_filled(MT_FILLED_ALL);
}

/* ---- Only an estimate comes from a fill ------------------------------------------------------------------------ */

/* A limit in plane heights, and the place that is free for a larger distance, need the planes too. Without the statement, no part
 * of the reply has a value from the copper in the file. */
static void test_reply_with_heights(void)
{
    static const struct {
        CpOblRuleId rule;
        const char *objects;
        CpOblLimit limit;
    } rows[] = {
        {CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND", {.scale = CP_OBL_PLANE_HEIGHTS, .has_min = true, .min = 3 * MM}},
        {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=P", {.scale = CP_OBL_PLANE_HEIGHTS, .has_min = true, .min = 20 * MM}},
        {CP_OBL_CRITICAL_SPACING, "S:=P", {.scale = CP_OBL_PLANE_HEIGHTS, .has_min = true, .min = 3 * MM}},
        {CP_OBL_STACKUP_PLANE_DISTANCE, "S:=P R:=GND", {.scale = CP_OBL_ABSOLUTE, .has_max = true, .max = 300 * UM}}};
    static uint64_t replies[4][sizeof rows / sizeof rows[0]];
    const CpBoardBox most = box(1, 1, 99, 79);
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    mt_board();
    for (int form = 0; form < 4; ++form) {
        mt_again();
        mt_filled(MT_FILLED_NOT);
        mt_track("F.Cu", at(20, 30), at(60, 30), 200 * UM, "P");
        mt_track("F.Cu", at(20, 30.4), at(60, 30.4), 200 * UM, "N");
        mt_track("F.Cu", at(20, 32.4), at(60, 32.4), 200 * UM, "CLK");
        mt_zone("GND", "B.Cu", most, form % 2 == 1 ? &most : NULL, NULL, 0U);
        mt_zone("GND", "In1.Cu", most, form >= 2 ? &most : NULL, NULL, 0U);
        CHECK(mt_open(), "a pair above two zones");
        for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
            const size_t count = mt_read_objects(rows[i].objects, objects);
            const uint32_t item = mt_obligation_of(rows[i].rule, objects, count, &rows[i].limit);
            const char *name = cp_obl_rule(rows[i].rule)->name;
            CHECK(item != 0U, name);
            CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && mt_judge(item)->reason == CP_OBL_REASON_OLD_FILLS, name);
            replies[form][i] = reply_of(item);
            CHECK(replies[form][i] == replies[0][i], name);
        }
    }
    mt_filled(MT_FILLED_ALL);
}

/* ---- The tests ------------------------------------------------------------------------------------------ */

void test_measure_filled(unsigned part)
{
    if (part == 0U) {
        test_partial_fills();
        test_gaps();
        test_rules_without_fills();
        test_need();
        test_pad_without_ring();
        test_body_without_ring();
        test_reply_with_heights();
    }
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
    for (uint32_t i = part; i < (uint32_t)BOARDS; i += (uint32_t)PARTS) {
        run(i);
    }
#if defined(NDEBUG) && !defined(MT_SANITIZER)
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        const bool shown = (bool)(!cp_measure_has_checker(rule) || rule == CP_OBL_CURRENT_VOLTAGE_DROP
                                  || (cp_measure_no_fills(rule) == NULL ? estimates[id] : values[id]) > 0U);
        CHECK(shown, "each rule has a value on some boards");
        if (!shown) {
            printf("     %s\n", cp_obl_rule(rule)->name);
        }
    }
#endif
}
