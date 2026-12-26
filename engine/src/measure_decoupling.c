#include "measure_work.h"

/* Decoupling capacitors: CP_OBL_FAMILY_DECOUPLING.
 *
 * The subjects are the capacitors or their pads. Several subjects of one part are one
 * capacitor. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES
};

/* ---- The distance to the pin ------------------------------------------------------ */

/* The nearest pads of an object of the capacitor and of the pin that are on one net. */
static bool pad_gap(CpMeasure *m, const CpMeasureObject *object, const CpMeasureObject *pin,
                    CpMeasureGap *gap)
{
    bool good = true;
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        uint32_t other = 0U;
        while (m->index->pads[pad].net == pin->net && cp_measure_pad_next(m, pin, &other)) {
            const CpBoardRef from = {CP_BOARD_KIND_PAD, pad};
            const CpBoardRef to = {CP_BOARD_KIND_PAD, other};
            good = (bool)(cp_measure_gap(m, from, to, gap) && good);
            other++;
        }
    }
    return good;
}

/* The smallest distance from the pads of one capacitor to the pin. */
static bool pin_gap(CpMeasure *m, uint32_t capacitor, const CpMeasureObject *pin,
                    CpMeasureGap *gap)
{
    bool good = true;
    for (uint32_t i = capacitor; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (m->objects[i].part == m->objects[capacitor].part) {
            good = (bool)(pad_gap(m, &m->objects[i], pin, gap) && good);
        }
    }
    return good;
}

/* The largest distance, and the limits of all of them. */
typedef struct {
    CpMeasureGap worst;
    CpMeasureSpread all;
} Gaps;

/* All pins that one capacitor serves. */
static void capacitor_gaps(CpMeasure *m, uint32_t capacitor, Gaps *gaps)
{
    const CpBoardRef part = {CP_BOARD_KIND_FOOTPRINT, m->objects[capacitor].part};
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        CpMeasureGap gap = {.found = false};
        if (m->objects[i].object->kind != CP_OBL_OBJECT_PIN) {
            cp_measure_incomplete(m, "The distance needs the pin that the capacitor serves.");
        } else if (!pin_gap(m, capacitor, &m->objects[i], &gap) || !gap.found) {
            cp_measure_skipped(m, 1U);
            cp_measure_say_object(m, part);
            cp_measure_say(m, " has no pad on the net of the pin.");
        } else {
            cp_measure_examined(m, 1U);
            cp_measure_compared(m, &m->objects[i]);
            cp_measure_compared_part(m, (unsigned)SUBJECT, part);
            cp_measure_spread_add(&gaps->all, gap.distance, cp_measure_gap_error(m, &gap));
            gaps->worst = !gaps->worst.found || gap.distance > gaps->worst.distance ? gap
                                                                                    : gaps->worst;
        }
    }
}

/* The largest distance of a capacitor and a pin. */
static void find_pin_gap(CpMeasure *m, Gaps *gaps)
{
    const Gaps none = {.worst = {.found = false}};
    *gaps = none;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (m->objects[i].part != CP_BOARD_NONE
            && cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            capacitor_gaps(m, i, gaps);
        }
    }
}

static void pin_distance(CpMeasure *m)
{
    Gaps gaps;
    find_pin_gap(m, &gaps);
    const CpMeasureGap worst = gaps.worst;
    if (!worst.found) {
        return;
    }
    cp_measure_value(m, cp_measure_spread_largest(&gaps.all));
    cp_measure_gap_place(m, &worst);
    cp_measure_say_object(m, worst.one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, worst.distance);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, worst.two);
    cp_measure_say(m, ".");
}

/* The first subject of this part. */
static uint32_t subject_of(const CpMeasure *m, uint32_t part)
{
    uint32_t i = 0U;
    while (cp_measure_object_next(m, (unsigned)SUBJECT, &i) && m->objects[i].part != part) {
        ++i;
    }
    return i;
}

/* The pad of the capacitor for each pin that it serves, with the pads of this pin. */
static bool make_pull(CpMeasure *m, uint32_t capacitor, CpMeasurePull *pull)
{
    uint32_t pins[CP_MEASURE_PULLS] = {0U};
    bool good = true;
    for (uint32_t i = 0U; good && cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        CpMeasureGap gap = {.found = false};
        good = (bool)(pull->count < (uint32_t)CP_MEASURE_PULLS
                      && pin_gap(m, capacitor, &m->objects[i], &gap) && gap.found);
        if (good) {
            pull->pads[pull->count] = gap.one.index;
            pins[pull->count] = i;
            pull->count++;
        }
    }
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; good && i < pull->count; ++i) {
        pull->first[i] = m->shapes.shape_count;
        for (uint32_t pad = 0U; good && cp_measure_pad_next(m, &m->objects[pins[i]], &pad); ++pad) {
            const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
            good = cp_measure_all_shapes(m, ref, &m->shapes);
        }
    }
    pull->first[pull->count] = m->shapes.shape_count;
    return good;
}

/* Move the farthest capacitor near all pins that it serves, and measure all of them again. The
 * next step moves the next capacitor. */
static bool move_capacitors(CpMeasure *m, int64_t most)
{
    Gaps gaps;
    for (uint32_t i = 0U; i <= (uint32_t)CP_MEASURE_EDITS; ++i) {
        CpMeasurePull pull = {.count = 0U};
        int64_t moved = 0;
        find_pin_gap(m, &gaps);
        const CpMeasureGap worst = gaps.worst;
        if (!worst.found) {
            return false;
        }
        pull.most = most - cp_measure_spread_largest(&gaps.all).error;
        if (worst.distance <= pull.most) {
            m->fix.predicted = worst.distance;
            return true;
        }
        const uint32_t part = m->index->pads[worst.one.index].footprint;
        if (!make_pull(m, subject_of(m, part), &pull)
            || !cp_measure_fix_pull(m, &pull, &moved)) {
            return false;
        }
    }
    return false;
}

static void fix_pin_distance(CpMeasure *m, const CpOblLimit *limit)
{
    m->parts_moved = true;
    const bool good = (bool)(limit->has_max && move_capacitors(m, limit->max));
    m->parts_moved = false;
    m->fix.count = good ? m->fix.count : 0U;
}

/* ---- The own ground via ------------------------------------------------------------- */

/* The ground pad of one capacitor with the shortest way to its own via. */
typedef struct {
    bool found;
    uint32_t pad;
    CpMeasureOwnVia own;
} Ground;

/* pad stays CP_BOARD_NONE for a capacitor without a ground pad. */
static bool find_ground(CpMeasure *m, const CpBoardFootprint *record, uint32_t net, Ground *best)
{
    const Ground none = {.found = false, .pad = CP_BOARD_NONE};
    *best = none;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = record->first_pad + i;
        CpMeasureOwnVia own;
        if (m->index->pads[pad].net != net) {
            continue;
        }
        if (!cp_measure_own_via(m, pad, &own)) {
            return false;
        }
        if (best->pad == CP_BOARD_NONE
            || (own.found && (!best->found || own.distance < best->own.distance))) {
            best->found = own.found;
            best->pad = pad;
            best->own = own;
        }
    }
    return true;
}

static void place_ground(CpMeasure *m, const Ground *ground)
{
    const CpBoardRef pad = {CP_BOARD_KIND_PAD, ground->pad};
    const CpMeasurePlace place = {m->index->pads[ground->pad].position, ground->own.layer, pad,
                                  ground->own.via};
    cp_measure_place(m, &place);
}

/* Each capacitor. Return false if the search cannot go on. */
static bool find_grounds(CpMeasure *m, uint32_t net, Ground *worst, CpMeasureSpread *all)
{
    const Ground none = {.found = false, .pad = CP_BOARD_NONE};
    *worst = none;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        Ground ground;
        const uint32_t part = m->objects[i].part;
        const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
        if (part == CP_BOARD_NONE || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            continue;
        }
        if (!find_ground(m, &m->index->footprints[part], net, &ground)) {
            return false;
        }
        if (ground.pad == CP_BOARD_NONE) {
            cp_measure_skipped(m, 1U);
            cp_measure_say_object(m, ref);
            cp_measure_say(m, " has no pad on the ground net.");
            continue;
        }
        cp_measure_examined(m, 1U);
        cp_measure_compared_part(m, (unsigned)SUBJECT, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
        if (m->answer->value.incomplete) {
            return false; /* With copper that is not known, a nearer via is possibly there. */
        }
        if (!ground.found) {
            place_ground(m, &ground);
            cp_measure_say_object(m, ref);
            cp_measure_absent(m, " has no own ground via.");
        } else {
            cp_measure_spread_add(all, ground.own.distance, ground.own.error);
            *worst = !worst->found || ground.own.distance > worst->own.distance ? ground : *worst;
        }
    }
    return true;
}

static void own_ground_via(CpMeasure *m)
{
    const uint32_t net = cp_measure_ground(m);
    CpMeasureSpread all = {.found = false};
    Ground worst;
    if (net == CP_BOARD_NONE) {
        cp_measure_incomplete(m, "The obligation does not name the ground net.");
        return;
    }
    if (!cp_measure_planes_known(m) || !find_grounds(m, net, &worst, &all)
        || !worst.found) {
        return;
    }
    const CpBoardRef pad = {CP_BOARD_KIND_PAD, worst.pad};
    cp_measure_value(m, cp_measure_spread_largest(&all));
    place_ground(m, &worst);
    cp_measure_say_object(m, pad);
    if (worst.own.via.kind == CP_BOARD_KIND_NONE) {
        cp_measure_say(m, " is on the ground plane itself.");
        return;
    }
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, worst.own.distance);
    cp_measure_say(m, " along the copper from its own ground via.");
}

/* Add a via beside the ground pad of each capacitor that has none, or whose own via is too
 * far. A part of the fix helps nobody. */
static void fix_own_ground_via(CpMeasure *m, const CpOblLimit *limit)
{
    const uint32_t net = cp_measure_ground(m);
    int64_t worst = 0;
    bool good = (bool)(net != CP_BOARD_NONE && limit->has_max);
    for (uint32_t i = 0U; good && cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        Ground ground = {.found = false, .pad = CP_BOARD_NONE};
        if (part == CP_BOARD_NONE || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            continue;
        }
        good = find_ground(m, &m->index->footprints[part], net, &ground);
        int64_t distance = ground.own.distance;
        if (good && ground.pad != CP_BOARD_NONE
            && (!ground.found || distance + ground.own.error > limit->max)) {
            const int64_t most = limit->max - cp_measure_fix_way(m, ground.pad);
            const CpMeasureVia via = {most, {0, 0}, ground.pad, false, true, 0};
            good = cp_measure_fix_via(m, &via, &distance);
        }
        worst = ground.pad != CP_BOARD_NONE && distance > worst ? distance : worst;
    }
    if (!good) {
        m->fix.count = 0U;
    }
    m->fix.predicted = worst;
}

/* ---- The rules ----------------------------------------------------------------------- */

void cp_measure_decoupling(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_DECOUPLING_PIN_DISTANCE:
        pin_distance(m);
        break;
    case CP_OBL_DECOUPLING_LOOP_INDUCTANCE:
        cp_measure_loop(m);
        break;
    case CP_OBL_DECOUPLING_OWN_GROUND_VIA:
        own_ground_via(m);
        break;
    case CP_OBL_DECOUPLING_THIN_CONNECTION:
        cp_measure_thin(m);
        break;
    case CP_OBL_DECOUPLING_VALUE_RATIO:
        cp_measure_value_ratio(m);
        break;
    case CP_OBL_DECOUPLING_VALUE_ORDER:
        cp_measure_value_order(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_decoupling(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    if (rule == CP_OBL_DECOUPLING_PIN_DISTANCE) {
        fix_pin_distance(m, limit);
    } else if (rule == CP_OBL_DECOUPLING_LOOP_INDUCTANCE) {
        cp_measure_fix_loop(m, limit);
    } else if (rule == CP_OBL_DECOUPLING_OWN_GROUND_VIA) {
        fix_own_ground_via(m, limit);
    } else if (rule == CP_OBL_DECOUPLING_THIN_CONNECTION) {
        cp_measure_fix_thin(m, limit);
    } else if (rule == CP_OBL_DECOUPLING_VALUE_ORDER) {
        cp_measure_fix_order(m, limit);
    } else {
        /* No edit helps the ratio of the values. */
    }
}
