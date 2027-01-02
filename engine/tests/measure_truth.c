#include "measure_truth.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t items[CP_OBL_RULE_COUNT];

enum {
    MAXIMUM = 0,
    MINIMUM = 1,
    TRIES = 60
};

/* ---- The answers ---------------------------------------------------------------------------- */

void tr_start(void)
{
    mt_measure_once();
    for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
        const MaExample *example = ma_example((CpOblRuleId)rule);
        items[rule] = example != NULL ? ma_add(example, example->objects, MA_LIMIT_NORMAL) : 0U;
    }
}

uint32_t tr_item(CpOblRuleId rule)
{
    return items[rule];
}

static TrAnswer answer_of(CpOblRuleId id, const CpOblResult *result)
{
    const CpOblRule *rule = cp_obl_rule(id);
    const CpOblMeasurement *value = &result->measured;
    const bool open = (bool)(value->object_missing || value->estimate || value->outside_model
                             || value->not_applicable || !value->ran);
    const bool complete = (bool)(!open && !value->incomplete && value->skipped == 0U
                                 && value->examined > 0U);
    const bool uses[2] = {(bool)(rule->bound != CP_OBL_BOUND_MIN), (bool)(rule->bound != CP_OBL_BOUND_MAX)};
    const int64_t worst[2] = {value->high, -value->low};
    TrAnswer answer = {{INT64_MIN, INT64_MIN}, {INT64_MAX, INT64_MAX}, result->reason, result->state, ""};
    for (int i = 0; i < 2; ++i) {
        if (!uses[i] || open) {
            continue;
        }
        if (value->absent) {
            answer.bad[i] = INT64_MAX;
        } else if (value->has_value) {
            answer.bad[i] = worst[i] - value->error;
            answer.good[i] = complete ? worst[i] + value->error : INT64_MAX;
        } else if (value->none_found && rule->none_passes && complete) {
            answer.good[i] = INT64_MIN;
        }
    }
    (void)snprintf(answer.note, sizeof answer.note, "%s", value->note != NULL ? value->note : "");
    return answer;
}

TrAnswer tr_answer(CpOblRuleId rule, uint32_t number)
{
    return answer_of(rule, mt_judge_only(number));
}

/* These calculations need most of the time, so not each board has them. The numbers have no common factor with
 * the number of the groups, so each group has the same part of them. */
static bool is_used(CpOblRuleId rule, uint32_t number)
{
    const bool own = (bool)(number % (uint32_t)CP_OBL_RULE_COUNT == (uint32_t)rule);
    if (rule == CP_OBL_CURRENT_VOLTAGE_DROP) {
        return (bool)(own || number % 23U == 0U);
    }
    return (bool)(rule != CP_OBL_IMPEDANCE_DIFFERENTIAL || own || number % 7U == 0U);
}

bool tr_open(TrAnswers *answers, uint32_t number)
{
    static const TrAnswer none = {{INT64_MIN, INT64_MIN}, {INT64_MAX, INT64_MAX}, CP_OBL_REASON_NONE,
                                  CP_OBL_NOT_CHECKED, ""};
    const bool good = mt_open();
    CHECK(good, "open a board of the comparison");
    if (!good) {
        return false;
    }
    ma_flow(items[CP_OBL_CURRENT_VOLTAGE_DROP]);
    for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
        answers->rules[rule] = is_used((CpOblRuleId)rule, number)
            ? answer_of((CpOblRuleId)rule, mt_judge_only(items[rule])) : none;
    }
    return true;
}

/* A calculation can end some nanometres beside the other one. */
static bool is_above(int64_t bad, int64_t good)
{
    const int64_t size = good == INT64_MIN ? 0 : llabs(good);
    return (bool)(bad != INT64_MIN && good != INT64_MAX
                  && (good == INT64_MIN || bad == INT64_MAX || bad - good > 4 + size / 100000000));
}

bool tr_differs(const TrAnswer *one, const TrAnswer *two)
{
    return (bool)(is_above(one->bad[MAXIMUM], two->good[MAXIMUM])
                  || is_above(two->bad[MAXIMUM], one->good[MAXIMUM])
                  || is_above(one->bad[MINIMUM], two->good[MINIMUM])
                  || is_above(two->bad[MINIMUM], one->good[MINIMUM]));
}

bool tr_passes_alone(const TrAnswer *one, const TrAnswer *other)
{
    return (bool)((one->good[MAXIMUM] != INT64_MAX && other->good[MAXIMUM] == INT64_MAX)
                  || (one->good[MINIMUM] != INT64_MAX && other->good[MINIMUM] == INT64_MAX));
}

static bool is_near(int64_t one, int64_t two)
{
    const bool ends = (bool)(one == INT64_MIN || one == INT64_MAX || two == INT64_MIN || two == INT64_MAX);
    return ends ? (bool)(one == two) : (bool)(!is_above(one, two) && !is_above(two, one));
}

bool tr_is_equal(const TrAnswer *one, const TrAnswer *two)
{
    return (bool)(is_near(one->bad[MAXIMUM], two->bad[MAXIMUM]) && is_near(one->good[MAXIMUM], two->good[MAXIMUM])
                  && is_near(one->bad[MINIMUM], two->bad[MINIMUM])
                  && is_near(one->good[MINIMUM], two->good[MINIMUM]));
}

bool tr_decides(const TrAnswer *answer)
{
    return (bool)(answer->bad[MAXIMUM] != INT64_MIN || answer->bad[MINIMUM] != INT64_MIN
                  || answer->good[MAXIMUM] != INT64_MAX || answer->good[MINIMUM] != INT64_MAX);
}

bool tr_can_pass(const TrAnswer *answer)
{
    return (bool)(answer->good[MAXIMUM] != INT64_MAX || answer->good[MINIMUM] != INT64_MAX);
}

bool tr_can_fail(const TrAnswer *answer)
{
    return (bool)(answer->bad[MAXIMUM] > 0 || answer->bad[MINIMUM] != INT64_MIN);
}

void tr_print(const char *label, const TrAnswer *answer)
{
    printf("     %s: %s %s", label, cp_obl_state_name(answer->state), cp_obl_reason_name(answer->reason));
    for (int i = 0; i < 2; ++i) {
        const double sign = i == (int)MINIMUM ? -1e-6 : 1e-6;
        if (answer->bad[i] != INT64_MIN) {
            printf(", worst %s %.6f", i == (int)MINIMUM ? "low" : "high", sign * (double)answer->bad[i]);
        }
        if (answer->good[i] != INT64_MAX) {
            printf(", good to %.6f", sign * (double)answer->good[i]);
        }
    }
    printf("\n       %s\n", answer->note);
}

bool tr_names(CpOblRuleId rule, const char *name)
{
    const char *objects = ma_example(rule)->objects;
    const size_t len = strlen(name);
    for (const char *at = strstr(objects, name); at != NULL; at = strstr(at + 1, name)) {
        const bool start = (bool)(at > objects && at[-1] == ':');
        const char end = at[len];
        if (start && (end == '\0' || end == ' ' || end == '.')) {
            return true;
        }
    }
    return false;
}

bool tr_follows_ground(CpOblRuleId rule)
{
    static const CpOblRuleId rules[] = {
        CP_OBL_CRITICAL_GUARD_RING_GAPS, CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_HEAT_COPPER_AREA, CP_OBL_HEAT_PAD_VIAS,
        CP_OBL_HEAT_PLANE_CONTACT, CP_OBL_IMPEDANCE_DIFFERENTIAL, CP_OBL_IMPEDANCE_SINGLE,
        CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CP_OBL_OSCILLATOR_GROUND_GAPS, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
        CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
        CP_OBL_PROTECTION_TRACE_WIDTH, CP_OBL_RETURN_GROUND_SPLITS, CP_OBL_RETURN_GROUND_VIA_DISTANCE,
        CP_OBL_RETURN_MISSING_GROUND_VIA, CP_OBL_RETURN_PLANE_CROSSINGS, CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
        CP_OBL_SWITCHING_LOOP_LAYERS, CP_OBL_SWITCHING_LOOP_LENGTH};
    bool found = false;
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        found = (bool)(found || rules[i] == rule);
    }
    return found;
}

/* Copy a text of the board. */
static void copy_text(CpBoardText text, char *out, size_t cap)
{
    (void)cp_board_text_copy(mt_index(), text, out, cap);
}

/* ---- Random boards ------------------------------------------------------------------------------ */

uint32_t tr_below(uint32_t *seed, uint32_t count)
{
    uint32_t mixed = *seed + 0x9E3779B9U;
    *seed = mixed;
    mixed = (mixed ^ (mixed >> 16U)) * 0x21F0AAADU;
    mixed = (mixed ^ (mixed >> 15U)) * 0x735A2D97U;
    return (mixed ^ (mixed >> 15U)) % count;
}

int32_t tr_from(uint32_t *seed, int32_t low, int32_t high)
{
    return low + (int32_t)tr_below(seed, (uint32_t)(high - low + 1));
}

void tr_board(uint32_t *seed, MaBoard *board)
{
    static const char *const movable[] = {"C1", "C2", "C3", "C4", "C6", "C7", "R1", "R2", "R3", "D1", "Y1",
                                          "L1", "R4", "TP1"};
    static const unsigned layers[] = {4U, 4U, 4U, 8U, 4U, 2U};
    /* Not MA_COPPER_TEXT: a text on copper is one of the changes. */
    static const unsigned most = (unsigned)MA_ALL_FEATURES & ~(unsigned)MA_COPPER_TEXT;
    const MaBoard none = {.layers = layers[tr_below(seed, 6U)]};
    *board = none;
    if (tr_below(seed, 3U) == 0U) {
        board->features = tr_below(seed, (uint32_t)MA_ALL_FEATURES + 1U) & most;
    }
    if (tr_below(seed, 2U) == 0U) {
        board->moved = movable[tr_below(seed, (uint32_t)(sizeof movable / sizeof movable[0]))];
        board->by.x = tr_from(seed, -200, 200) * UM;
        board->by.y = tr_from(seed, -200, 200) * UM;
    }
    if (tr_below(seed, 3U) == 0U) {
        const int32_t x = tr_from(seed, 2000, 72000);
        const int32_t y = tr_from(seed, 2000, 30000);
        const int32_t slot[4] = {x, y, x + tr_from(seed, 200, 4000), y + tr_from(seed, 200, 6000)};
        memcpy(board->slot, slot, sizeof slot);
        if (!ma_slot_is_free(board)) {
            memcpy(board->slot, none.slot, sizeof slot);
        }
    }
    if (tr_below(seed, 8U) == 0U) {
        board->gone_track = 1U + tr_below(seed, (uint32_t)MA_TRACKS);
    }
}

/* A net that an object of the rule has: its own one, that of the pin, or one of the part. */
static uint32_t net_of(uint32_t *seed, const CpOblObject *object, const char *name)
{
    const CpBoardIndex *index = mt_index();
    if (object->kind == CP_OBL_OBJECT_NET) {
        return mt_net(name + 1);
    }
    uint32_t found[64];
    uint32_t count = 0U;
    const size_t len = strcspn(name, ".");
    for (uint32_t i = 0U; i < index->counts.pads && count < 64U; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        char full[48];
        char part[24];
        char number[16];
        if (pad->net == CP_BOARD_NONE || pad->footprint == CP_BOARD_NONE) {
            continue;
        }
        copy_text(index->footprints[pad->footprint].reference, part, sizeof part);
        copy_text(pad->number, number, sizeof number);
        (void)snprintf(full, sizeof full, "%s.%s", part, number);
        if (strcmp(full, name) == 0 || (name[len] == '\0' && strcmp(part, name) == 0)) {
            found[count] = pad->net;
            count++;
        }
    }
    return count == 0U ? CP_BOARD_NONE : found[tr_below(seed, count)];
}

const char *tr_net(uint32_t *seed, CpOblRuleId rule)
{
    static char name[32];
    static CpOblObject list[CP_OBL_OBJECTS_EACH];
    char word[32] = "";
    const CpBoardIndex *index = mt_index();
    const char *objects = ma_example(rule)->objects;
    const size_t count = mt_read_objects(objects, list);
    uint32_t net = CP_BOARD_NONE;
    if (count > 0U && tr_below(seed, 3U) != 0U) {
        size_t wanted = tr_below(seed, (uint32_t)count);
        const char *at = strchr(objects, ':');
        const size_t number = wanted;
        for (; wanted > 0U && at != NULL; --wanted) {
            at = strchr(at + 1, ':');
        }
        if (at != NULL) {
            (void)snprintf(word, sizeof word, "%.*s", (int)strcspn(at + 1, " "), at + 1);
            net = net_of(seed, &list[number], word);
        }
    }
    while (net == CP_BOARD_NONE || index->nets[net].item_count == 0U) {
        net = tr_below(seed, index->net_count);
    }
    copy_text(index->nets[net].name, name, sizeof name);
    return name;
}

CpBoardPoint tr_on_net(uint32_t *seed, const char *net)
{
    const CpBoardIndex *index = mt_index();
    const CpBoardNet *record = &index->nets[mt_net(net)];
    const CpBoardRef ref = index->net_items[record->first_item + tr_below(seed, record->item_count)];
    CpBoardFacts facts;
    CpBoardPoint at = {0, 0};
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        const CpBoardSegment *track = &index->tracks[ref.index];
        const double part = (double)tr_below(seed, 101U) / 100.0;
        at.x = track->start.x + (int32_t)(part * (double)(track->end.x - track->start.x));
        at.y = track->start.y + (int32_t)(part * (double)(track->end.y - track->start.y));
    } else if (cp_board_facts(index, ref, &facts)) {
        at.x = (int32_t)(((int64_t)facts.box.min.x + facts.box.max.x) / 2);
        at.y = (int32_t)(((int64_t)facts.box.min.y + facts.box.max.y) / 2);
    }
    /* Whole micrometres. */
    at.x -= at.x % UM;
    at.y -= at.y % UM;
    return at;
}

CpBoardPoint tr_place(uint32_t *seed, CpOblRuleId rule)
{
    const CpOblMeasurement *value = &mt_judge_only(items[rule])->measured;
    CpBoardPoint at = tr_on_net(seed, tr_net(seed, rule));
    if (value->place_count > 0U && tr_below(seed, 4U) != 0U) {
        const CpOblPlace *place = &value->places[tr_below(seed, (uint32_t)value->place_count)];
        at = place->has_point ? (CpBoardPoint){place->x, place->y} : at;
    }
    if (tr_below(seed, 3U) == 0U) {
        at.x += tr_from(seed, -2500, 2500) * UM;
        at.y += tr_from(seed, -2500, 2500) * UM;
    }
    return at;
}

/* ---- Free places ----------------------------------------------------------------------------------- */

enum {
    CLEAR = 200000 /* 0.2 mm in nanometres. */
};

/* The net of the new copper. Copper without a net has no other copper of its net. */
static uint32_t own_net = CP_BOARD_NONE;

static bool is_other(uint32_t net)
{
    return (bool)(net == CP_BOARD_NONE || net != own_net);
}

/* The distance from a point to the rectangle. */
static double beside(double x, double y, CpBoardBox box)
{
    const double dx = fmax(0.0, fmax((double)box.min.x - x, x - (double)box.max.x));
    const double dy = fmax(0.0, fmax((double)box.min.y - y, y - (double)box.max.y));
    return hypot(dx, dy);
}

static bool line_is_beside(CpBoardPoint from, CpBoardPoint to, double width, CpBoardBox box)
{
    enum { STEPS = 200 };
    for (int i = 0; i <= (int)STEPS; ++i) {
        const double part = (double)i / (double)STEPS;
        const double x = (double)from.x + part * ((double)to.x - (double)from.x);
        const double y = (double)from.y + part * ((double)to.y - (double)from.y);
        const double step = hypot((double)to.x - (double)from.x, (double)to.y - (double)from.y) / (double)STEPS;
        if (beside(x, y, box) < width / 2.0 + (double)CLEAR + step) {
            return false;
        }
    }
    return true;
}

static bool polygon_is_beside(const CpBoardPolygon *polygon, CpBoardBox box)
{
    const CpBoardPoint *points = &mt_index()->points[polygon->first_point];
    const double x = ((double)box.min.x + (double)box.max.x) / 2.0;
    const double y = ((double)box.min.y + (double)box.max.y) / 2.0;
    bool inside = false;
    for (uint32_t i = 0U; i < polygon->point_count; ++i) {
        const CpBoardPoint one = points[i];
        const CpBoardPoint two = points[(i + 1U) % polygon->point_count];
        if (!line_is_beside(one, two, 0.0, box)) {
            return false;
        }
        if ((one.y > y) != (two.y > y)
            && x < (double)one.x + ((double)two.x - (double)one.x) * (y - (double)one.y)
                       / ((double)two.y - (double)one.y)) {
            inside = !inside;
        }
    }
    return (bool)!inside;
}

static bool objects_are_beside(CpBoardKind kind, uint32_t count, CpBoardLayer layer, CpBoardBox box)
{
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardRef ref = {kind, i};
        CpBoardFacts facts;
        if (!cp_board_facts(mt_index(), ref, &facts) || !cp_board_layer_has(facts.layers, layer)
            || !is_other(facts.net)) {
            continue;
        }
        const CpBoardBox wide = {{facts.box.min.x - CLEAR, facts.box.min.y - CLEAR},
                                 {facts.box.max.x + CLEAR, facts.box.max.y + CLEAR}};
        if (wide.min.x < box.max.x && wide.max.x > box.min.x && wide.min.y < box.max.y
            && wide.max.y > box.min.y) {
            return false;
        }
    }
    return true;
}

static bool is_free(CpBoardLayer layer, CpBoardBox box)
{
    const CpBoardIndex *index = mt_index();
    const CpBoardCounts *counts = &index->counts;
    if (!objects_are_beside(CP_BOARD_KIND_PAD, counts->pads, layer, box)
        || !objects_are_beside(CP_BOARD_KIND_VIA, counts->vias, layer, box)
        || !objects_are_beside(CP_BOARD_KIND_SHAPE, counts->shapes, layer, box)) {
        return false;
    }
    for (uint32_t i = 0U; i < counts->tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        if (track->layer == layer && is_other(track->net)
            && !line_is_beside(track->start, track->end, (double)track->width + (track->arc ? 1e6 : 0.0), box)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < counts->zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        for (uint32_t k = 0U; k < zone->fill_count && is_other(zone->net); ++k) {
            const CpBoardPolygon *fill = &index->polygons[zone->first_polygon + zone->outline_count + k];
            if (fill->layer == layer && !polygon_is_beside(fill, box)) {
                return false;
            }
        }
    }
    return true;
}

bool tr_is_free(const char *net, CpBoardLayer layer, CpBoardBox box)
{
    own_net = net[0] != '\0' ? mt_net(net) : CP_BOARD_NONE;
    return is_free(layer, box);
}

bool tr_free(uint32_t *seed, const char *net, CpBoardLayer layer, CpBoardBox box, CpBoardBox *out)
{
    const int32_t wide = (box.max.x - box.min.x) / UM;
    const int32_t high = (box.max.y - box.min.y) / UM;
    own_net = net[0] != '\0' ? mt_net(net) : CP_BOARD_NONE;
    for (int i = 0; i < (int)TRIES; ++i) {
        const int32_t shrink = 1 + i / 20;
        const int32_t x = tr_from(seed, 0, wide - 100);
        const int32_t y = tr_from(seed, 0, high - 100);
        const CpBoardBox found = {
            {box.min.x + x * UM, box.min.y + y * UM},
            {box.min.x + (x + tr_from(seed, 100, (wide - x) / shrink + 100)) * UM,
             box.min.y + (y + tr_from(seed, 100, (high - y) / shrink + 100)) * UM}};
        const bool inside = (bool)(found.min.x > 500 * UM && found.min.y > 500 * UM && found.max.x < 99500 * UM
                                   && found.max.y < 79500 * UM && found.max.x <= box.max.x
                                   && found.max.y <= box.max.y);
        if (inside && is_free(layer, found)) {
            *out = found;
            return true;
        }
    }
    return false;
}
