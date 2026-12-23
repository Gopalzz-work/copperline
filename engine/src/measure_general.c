#include "measure_line.h"

/* Rules without a family of their own: CP_OBL_FAMILY_GENERAL.
 *
 * CP_OBL_GENERAL_PERSON_CHECK never has a checker, because only a person can do it. */

/* ---- The nets ------------------------------------------------------------------------ */

static bool has_net(const CpMeasure *m, const CpMeasureObject *part, uint32_t net)
{
    for (uint32_t pad = 0U; cp_measure_pad_next(m, part, &pad); ++pad) {
        if (m->index->pads[pad].net == net) {
            return true;
        }
    }
    return false;
}

/* The net is a subject, or a net of a part that is a subject. */
static bool is_subject(const CpMeasure *m, uint32_t net)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (object->net == net
            || (object->object->kind == CP_OBL_OBJECT_PART && has_net(m, object, net))) {
            return true;
        }
    }
    return false;
}

static bool subject_next(const CpMeasure *m, uint32_t *i, uint32_t *net)
{
    while (cp_measure_member_next(m, i, net)) {
        if (is_subject(m, *net)) {
            return true;
        }
        (*i)++;
    }
    return false;
}

/* A subject such as a pad without a net has no length. */
static bool are_nets(CpMeasure *m, const CpMeasureExtremes *extremes)
{
    if (extremes->count == 0U) {
        cp_measure_incomplete(m, "There is no net that the check can measure.");
        return false;
    }
    return true;
}

/* ---- The length and the vias -------------------------------------------------------------- */

static void say_length(CpMeasure *m, const CpMeasureExtreme *one)
{
    const CpBoardNet *record = &m->index->nets[one->net];
    cp_measure_net_place(m, one->net);
    cp_measure_say_net(m, one->net);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, one->value);
    cp_measure_say(m, " long.");
    if (record->zone_count + record->shape_count > 0U) {
        cp_measure_say(m, "This does not include its zones and shapes.");
    }
}

static void trace_length(CpMeasure *m)
{
    CpMeasureExtremes all = {.count = 0U};
    uint32_t net = 0U;
    for (uint32_t i = 0U; subject_next(m, &i, &net); ++i) {
        CpMeasureLength length;
        if (cp_measure_net_length(m, net, &length)) {
            cp_measure_extremes_add(&all, net, &length);
        }
    }
    if (!are_nets(m, &all)) {
        return;
    }
    const bool differs = (bool)(all.low[0].value != all.low[1].value
                                || all.high[0].value != all.high[1].value);
    uint32_t use = 0U;
    if (!cp_measure_heights(m, differs, &use)) {
        return;
    }
    const CpMeasureRange range = {all.low[use].value, all.high[use].value, all.error};
    cp_measure_value(m, range);
    say_length(m, &all.low[use]);
    if (all.high[use].net != all.low[use].net) {
        say_length(m, &all.high[use]);
    }
}

static void say_vias(CpMeasure *m, const CpMeasureExtreme *one)
{
    cp_measure_net_place(m, one->net);
    cp_measure_say_net(m, one->net);
    cp_measure_say(m, " has ");
    cp_measure_say_count(m, (size_t)one->value, "via");
    cp_measure_say(m, ".");
}

static void via_count(CpMeasure *m)
{
    CpMeasureExtremes all = {.count = 0U};
    uint32_t net = 0U;
    for (uint32_t i = 0U; subject_next(m, &i, &net); ++i) {
        if (cp_measure_net_ready(m, net)) {
            const int64_t count = (int64_t)cp_measure_via_count(m, net);
            const CpMeasureLength vias = {{count, count}, 0};
            cp_measure_extremes_add(&all, net, &vias);
        }
    }
    if (!are_nets(m, &all)) {
        return;
    }
    const CpMeasureRange range = {all.low[0].value * CP_OBL_SCALE,
                                  all.high[0].value * CP_OBL_SCALE, 0};
    cp_measure_value(m, range);
    say_vias(m, &all.low[0]);
    if (all.high[0].net != all.low[0].net) {
        say_vias(m, &all.high[0]);
    }
}

/* ---- The distance of two objects ------------------------------------------------------------ */

typedef struct {
    const CpMeasureObject *one;
    const CpMeasureObject *two;
    CpMeasureGap gap;
} Pair;

/* Step through the copper of an object: the pads of a part or pin, the items of a net, or
 * the object itself. */
static bool copper_next(const CpMeasure *m, const CpMeasureObject *object, uint32_t *i,
                        CpBoardRef *ref)
{
    if (object->object->kind == CP_OBL_OBJECT_NET) {
        const CpBoardNet *record = &m->index->nets[object->net];
        *ref = *i < record->item_count ? m->index->net_items[record->first_item + *i] : *ref;
        return (bool)(*i < record->item_count);
    }
    if (object->object->kind == CP_OBL_OBJECT_PART || object->object->kind == CP_OBL_OBJECT_PIN) {
        ref->kind = CP_BOARD_KIND_PAD;
        const bool found = cp_measure_pad_next(m, object, i);
        ref->index = *i;
        return found;
    }
    *ref = object->ref;
    return (bool)(*i == 0U);
}

/* The other object is not nearer than the result that is there. Boxes are quick to compare. */
static bool is_far(const CpBoardBox *one, const CpBoardBox *two, const CpMeasureGap *gap)
{
    const int64_t left = (int64_t)one->min.x - two->max.x;
    const int64_t right = (int64_t)two->min.x - one->max.x;
    const int64_t above = (int64_t)one->min.y - two->max.y;
    const int64_t below = (int64_t)two->min.y - one->max.y;
    return (bool)(gap->found && (left >= gap->distance || right >= gap->distance
                                 || above >= gap->distance || below >= gap->distance));
}

/* One piece of copper with all copper of the other object. */
static bool piece_gap(CpMeasure *m, CpBoardRef piece, const CpMeasureObject *object,
                      CpMeasureGap *gap)
{
    CpBoardRef next = {CP_BOARD_KIND_NONE, 0U};
    CpBoardFacts facts;
    CpBoardFacts other;
    bool good = cp_board_facts(m->index, piece, &facts);
    for (uint32_t i = 0U; good && copper_next(m, object, &i, &next); ++i) {
        good = cp_board_facts(m->index, next, &other);
        if (good && !is_far(&facts.box, &other.box, gap)) {
            good = cp_measure_gap(m, piece, next, gap);
        }
    }
    return good;
}

/* All copper of one object with all copper of the other one. */
static bool copper_gap(CpMeasure *m, Pair *pair)
{
    CpBoardRef piece = {CP_BOARD_KIND_NONE, 0U};
    bool good = true;
    for (uint32_t i = 0U; good && copper_next(m, pair->one, &i, &piece); ++i) {
        good = piece_gap(m, piece, pair->two, &pair->gap);
    }
    return good;
}

static void say_name(CpMeasure *m, const CpMeasureObject *object)
{
    if (object->object->kind == CP_OBL_OBJECT_NET) {
        cp_measure_say_net(m, object->net);
    } else {
        cp_measure_say_object(m, object->ref);
    }
}

/* The fan-out of a part does not count between two nets. */
static bool find_gap(CpMeasure *m, Pair *pair)
{
    const bool incomplete = m->answer->value.incomplete;
    m->answer->value.incomplete = false;
    if (pair->one->object->kind == CP_OBL_OBJECT_NET
        && pair->two->object->kind == CP_OBL_OBJECT_NET) {
        const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
        const CpMeasureNetSearch search = {pair->one->net, all, all, false, 0U};
        (void)cp_measure_net_gap(m, &search, pair->two->net, &pair->gap);
    } else if (!copper_gap(m, pair)) {
        pair->gap.found = false;
    }
    /* With missing copper, the real distance can be smaller. */
    if (!pair->gap.found || m->answer->value.incomplete) {
        cp_measure_skipped(m, 1U);
        cp_measure_incomplete(m, "");
        say_name(m, pair->one);
        cp_measure_say(m, " and ");
        say_name(m, pair->two);
        cp_measure_say(m, " could not be compared.");
        return false;
    }
    m->answer->value.incomplete = incomplete;
    return true;
}

static void say_pair(CpMeasure *m, const Pair *pair)
{
    cp_measure_gap_place(m, &pair->gap);
    say_name(m, pair->one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, pair->gap.distance);
    cp_measure_say(m, " from ");
    say_name(m, pair->two);
    cp_measure_say(m, ".");
}

typedef struct {
    Pair low;
    Pair high;
} Extremes;

static void answer_distance(CpMeasure *m, const Extremes *all)
{
    const int64_t errors[2] = {cp_measure_gap_error(m, &all->low.gap),
                               cp_measure_gap_error(m, &all->high.gap)};
    const CpMeasureRange range = {all->low.gap.distance, all->high.gap.distance,
                                  errors[0] > errors[1] ? errors[0] : errors[1]};
    cp_measure_value(m, range);
    say_pair(m, &all->low);
    if (all->low.one != all->high.one || all->low.two != all->high.two) {
        say_pair(m, &all->high);
    }
}

/* The ground net only says which net is the ground of the design. */
static bool is_other(const CpMeasureObject *object)
{
    return (bool)(object->object->role != CP_OBL_ROLE_REFERENCE
                  || object->object->kind != CP_OBL_OBJECT_NET);
}

/* Compare one subject with all other objects. */
static void compare_others(CpMeasure *m, const CpMeasureObject *subject, Extremes *all)
{
    static const unsigned others = (1U << CP_OBL_ROLE_AWAY_FROM) | (1U << CP_OBL_ROLE_SERVES)
        | (1U << CP_OBL_ROLE_REFERENCE);
    for (uint32_t i = 0U; cp_measure_object_next(m, others, &i); ++i) {
        Pair next = {.one = subject, .two = &m->objects[i]};
        if (!is_other(next.two) || !find_gap(m, &next)) {
            continue;
        }
        cp_measure_examined(m, 1U);
        const bool first = (bool)(all->low.one == NULL);
        all->low = first || next.gap.distance < all->low.gap.distance ? next : all->low;
        all->high = first || next.gap.distance > all->high.gap.distance ? next : all->high;
    }
}

static void distance(CpMeasure *m)
{
    Extremes all = {.low = {.one = NULL}};
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        compare_others(m, &m->objects[i], &all);
    }
    if (all.low.one == NULL) {
        cp_measure_incomplete(m, "There are no two objects that the check can compare.");
        return;
    }
    answer_distance(m, &all);
}

/* ---- The rules ------------------------------------------------------------------------------- */

void cp_measure_general(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_GENERAL_TRACE_LENGTH:
        trace_length(m);
        break;
    case CP_OBL_GENERAL_VIA_COUNT:
        via_count(m);
        break;
    case CP_OBL_GENERAL_DISTANCE:
        distance(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

/* The rules are for each kind of object, so no single edit is always good. */
void cp_measure_fix_general(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    (void)m;
    (void)rule;
    (void)limit;
}
