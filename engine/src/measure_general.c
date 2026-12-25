#include "measure_pair.h"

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

/* ---- The distance of two objects: what they are --------------------------------------------- */

/* The copper of a footprint that is no pad: its shapes and zones on copper layers. A layout can
 * have an antenna or a coil there. Often it has no net. */
enum {
    DRAWN = 512
};
typedef struct {
    const CpMeasureObject *object;
    uint32_t drawn_count;
    CpBoardRef drawn[DRAWN]; /* Such copper that belongs to the object. */
    bool full;
} Copper;

typedef struct {
    const CpMeasureObject *one;
    const CpMeasureObject *two;
    CpMeasureGap gap;
} Pair;

/* ---- The distance of two objects: drawn copper ----------------------------------------------- */

/* The shapes of a footprint have the first numbers, and its zones the next ones. Return false
 * after the last one. ref has no kind for something that is no copper. */
static bool drawn_next(const CpMeasure *m, const CpBoardFootprint *part, uint32_t i,
                       CpBoardRef *ref)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    *ref = none;
    if (i < part->shape_count) {
        const CpBoardShape *shape = &m->index->shapes[part->first_shape + i];
        if ((uint32_t)shape->layer < m->index->copper_count) {
            ref->kind = CP_BOARD_KIND_SHAPE;
            ref->index = part->first_shape + i;
        }
        return true;
    }
    const uint32_t zone = i - part->shape_count;
    if (zone < part->zone_count && !m->index->zones[part->first_zone + zone].rule_area) {
        ref->kind = CP_BOARD_KIND_ZONE;
        ref->index = part->first_zone + zone;
    }
    return (bool)(zone < part->zone_count);
}

static bool is_drawn(const Copper *copper, CpBoardRef ref)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < copper->drawn_count; ++i) {
        found = (bool)(copper->drawn[i].kind == ref.kind && copper->drawn[i].index == ref.index);
    }
    return found;
}

/* Add the drawn copper of a part: that which touches this object, or all of it for no object. */
static void add_drawn(CpMeasure *m, Copper *copper, uint32_t part, CpBoardRef from)
{
    CpBoardRef ref;
    for (uint32_t i = 0U; drawn_next(m, &m->index->footprints[part], i, &ref); ++i) {
        if (ref.kind == CP_BOARD_KIND_NONE || is_drawn(copper, ref)
            || (from.kind != CP_BOARD_KIND_NONE && !cp_measure_refs_touch(m, from, ref))) {
            continue;
        }
        if (copper->drawn_count >= (uint32_t)DRAWN) {
            copper->full = true;
            return;
        }
        copper->drawn[copper->drawn_count] = ref;
        copper->drawn_count++;
    }
}

/* Drawn copper belongs to a pin or a net if it touches one of its pads, also through other drawn
 * copper. */
static void add_drawn_of_pad(CpMeasure *m, Copper *copper, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const uint32_t part = m->index->pads[pad].footprint;
    uint32_t next = copper->drawn_count;
    if (part == CP_BOARD_NONE) {
        return;
    }
    add_drawn(m, copper, part, ref);
    while (next < copper->drawn_count) {
        add_drawn(m, copper, part, copper->drawn[next]);
        next++;
    }
}

static void find_drawn(CpMeasure *m, const CpMeasureObject *object, Copper *copper)
{
    copper->object = object;
    copper->drawn_count = 0U;
    copper->full = false;
    if (object->object->kind == CP_OBL_OBJECT_PART && object->part != CP_BOARD_NONE) {
        const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
        add_drawn(m, copper, object->part, none);
    } else if (object->object->kind == CP_OBL_OBJECT_PIN) {
        for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
            add_drawn_of_pad(m, copper, pad);
        }
    } else if (object->object->kind == CP_OBL_OBJECT_NET) {
        const CpBoardNet *net = &m->index->nets[object->net];
        for (uint32_t i = 0U; i < net->pad_count; ++i) {
            add_drawn_of_pad(m, copper, m->index->net_items[net->first_item + i].index);
        }
    }
}

/* ---- The distance of two objects: compare --------------------------------------------------- */

/* The first copper of an object: the pads of a part or pin, the items of a net, or the object
 * itself. */
static bool own_next(const CpMeasure *m, const CpMeasureObject *object, uint32_t *i,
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

/* Step through all copper of an object. Start with both fields 0. */
typedef struct {
    uint32_t own;
    uint32_t drawn;
} CopperStep;

static bool copper_next(const CpMeasure *m, const Copper *copper, CopperStep *step,
                        CpBoardRef *ref)
{
    if (step->drawn == 0U && own_next(m, copper->object, &step->own, ref)) {
        step->own++;
        return true;
    }
    const bool found = (bool)(step->drawn < copper->drawn_count);
    *ref = found ? copper->drawn[step->drawn] : *ref;
    step->drawn++;
    return found;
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

/* One piece of copper with all copper of the other object, but not with the copper of the part
 * skip. It can be CP_BOARD_NONE. */
static bool piece_gap(CpMeasure *m, CpBoardRef piece, const Copper *copper, uint32_t skip,
                      CpMeasureGap *gap)
{
    CpBoardRef next = {CP_BOARD_KIND_NONE, 0U};
    CopperStep step = {0U, 0U};
    CpBoardFacts facts;
    CpBoardFacts other;
    bool good = cp_board_facts(m->index, piece, &facts);
    while (good && copper_next(m, copper, &step, &next)) {
        good = cp_board_facts(m->index, next, &other);
        if (good && (skip == CP_BOARD_NONE || other.footprint != skip)
            && !is_far(&facts.box, &other.box, gap)) {
            good = cp_measure_gap(m, piece, next, gap);
        }
    }
    return good;
}

/* All copper of one object with all copper of the other one. */
static bool copper_gap(CpMeasure *m, const Copper coppers[2], CpMeasureGap *gap)
{
    CpBoardRef piece = {CP_BOARD_KIND_NONE, 0U};
    CopperStep step = {0U, 0U};
    bool good = true;
    while (good && copper_next(m, &coppers[0], &step, &piece)) {
        good = piece_gap(m, piece, &coppers[1], (uint32_t)CP_BOARD_NONE, gap);
    }
    return good;
}

/* The part of this drawn copper if it also has a pad of the other net, or CP_BOARD_NONE. */
static uint32_t shared_part(const CpMeasure *m, CpBoardRef drawn, uint32_t net)
{
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, drawn, &facts) || facts.footprint == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
    const CpBoardFootprint *part = &m->index->footprints[facts.footprint];
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        if (m->index->pads[part->first_pad + i].net == net) {
            return facts.footprint;
        }
    }
    return CP_BOARD_NONE;
}

/* Drawn copper of one net with the other net. If a part has both nets, a trace can be in its
 * fan-out or behind it, so a smaller distance is then not certain, and the result is false. Drawn
 * copper that touches pads of both nets connects them, as in a net tie. */
static bool drawn_gap(CpMeasure *m, CpBoardRef drawn, const Copper *other, CpMeasureGap *gap)
{
    const uint32_t part = shared_part(m, drawn, other->object->net);
    CpMeasureGap next = *gap;
    if (part != CP_BOARD_NONE && is_drawn(other, drawn)) {
        return true;
    }
    if (!piece_gap(m, drawn, other, part, &next)) {
        return false;
    }
    const bool nearer = (bool)(next.found && (!gap->found || next.distance < gap->distance));
    *gap = next;
    return (bool)(part == CP_BOARD_NONE || !nearer);
}

/* Two nets. The fan-out of a part does not count between them. */
static bool net_gap(CpMeasure *m, const Copper coppers[2], CpMeasureGap *gap)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    const CpMeasureNetSearch search = {coppers[0].object->net, all, all, false, 0U};
    bool good = true;
    (void)cp_measure_net_gap(m, &search, coppers[1].object->net, gap);
    for (uint32_t i = 0U; good && i < coppers[0].drawn_count; ++i) {
        good = drawn_gap(m, coppers[0].drawn[i], &coppers[1], gap);
    }
    for (uint32_t i = 0U; good && i < coppers[1].drawn_count; ++i) {
        good = drawn_gap(m, coppers[1].drawn[i], &coppers[0], gap);
    }
    return good;
}

/* ---- The distance of two objects: text on copper -------------------------------------------- */

/* The index has no outline of a text or a text box on copper. If one can be nearer than the result,
 * the result is not certain. */

/* The place of a text box or a table is not in the index. */
static bool has_text_box(const CpMeasure *m, uint32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->counts.others; ++i) {
        const CpBoardOther *other = &m->index->others[i];
        found = (bool)(other->footprint == part && cp_measure_has_copper(m->index, other));
    }
    return found;
}

/* The letters of this text can be nearer to the object than the gap. */
static bool is_label_near(const CpMeasure *m, const CpBoardLabel *label, const Copper *other,
                          const CpMeasureGap *gap)
{
    const CpBoardBox box = cp_measure_text_box(m->index, label);
    CpBoardRef next = {CP_BOARD_KIND_NONE, 0U};
    CopperStep step = {0U, 0U};
    CpBoardFacts facts;
    bool near = false;
    if (label->hidden || (uint32_t)label->layer >= m->index->copper_count) {
        return false;
    }
    while (!near && copper_next(m, other, &step, &next)) {
        near = (bool)(cp_board_facts(m->index, next, &facts) && !is_far(&box, &facts.box, gap));
    }
    return near;
}

/* The object with this number is a part with such a text. */
static bool is_text_near(const CpMeasure *m, const Copper coppers[2], uint32_t number,
                         const CpMeasureGap *gap)
{
    const Copper *part = &coppers[number];
    const Copper *other = &coppers[1U - number];
    if (part->object->object->kind != CP_OBL_OBJECT_PART) {
        return false;
    }
    const CpBoardFootprint *record = &m->index->footprints[part->object->part];
    bool near = has_text_box(m, part->object->part);
    for (uint32_t i = 0U; !near && i < record->label_count; ++i) {
        near = is_label_near(m, &m->index->labels[record->first_label + i], other, gap);
    }
    return near;
}

static void say_name(CpMeasure *m, const CpMeasureObject *object)
{
    if (object->object->kind == CP_OBL_OBJECT_NET) {
        cp_measure_say_net(m, object->net);
    } else {
        cp_measure_say_object(m, object->ref);
    }
}

static bool find_gap(CpMeasure *m, Pair *pair)
{
    const bool incomplete = m->answer->value.incomplete;
    const bool nets = (bool)(pair->one->object->kind == CP_OBL_OBJECT_NET
                             && pair->two->object->kind == CP_OBL_OBJECT_NET);
    Copper coppers[2];
    m->answer->value.incomplete = false;
    find_drawn(m, pair->one, &coppers[0]);
    find_drawn(m, pair->two, &coppers[1]);
    if (coppers[0].full || coppers[1].full
        || !(nets ? net_gap(m, coppers, &pair->gap) : copper_gap(m, coppers, &pair->gap))
        || is_text_near(m, coppers, 0U, &pair->gap) || is_text_near(m, coppers, 1U, &pair->gap)) {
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
        cp_measure_compared(m, subject);
        cp_measure_compared(m, next.two);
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
