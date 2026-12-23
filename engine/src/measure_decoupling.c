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

/* The two largest distances of a capacitor and a pin. */
typedef struct {
    CpMeasureGap worst;
    int64_t next;
} PinGaps;

static void add_gap(PinGaps *gaps, const CpMeasureGap *gap)
{
    if (!gaps->worst.found || gap->distance > gaps->worst.distance) {
        gaps->next = gaps->worst.found ? gaps->worst.distance : 0;
        gaps->worst = *gap;
    } else if (gap->distance > gaps->next) {
        gaps->next = gap->distance;
    }
}

/* All pins that one capacitor serves. */
static void capacitor_gaps(CpMeasure *m, uint32_t capacitor, PinGaps *gaps)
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
            add_gap(gaps, &gap);
        }
    }
}

static void find_pin_gaps(CpMeasure *m, PinGaps *gaps)
{
    const PinGaps none = {{.found = false}, 0};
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
    PinGaps gaps;
    find_pin_gaps(m, &gaps);
    if (!gaps.worst.found) {
        return;
    }
    const CpMeasureRange range = {gaps.worst.distance, gaps.worst.distance,
                                  cp_measure_gap_error(m, &gaps.worst)};
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &gaps.worst);
    cp_measure_say_object(m, gaps.worst.one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, gaps.worst.distance);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, gaps.worst.two);
    cp_measure_say(m, ".");
}

/* Move the farthest capacitor to the pin. */
static void fix_pin_distance(CpMeasure *m, const CpOblLimit *limit)
{
    PinGaps gaps;
    int64_t moved = 0;
    find_pin_gaps(m, &gaps);
    if (gaps.worst.found && limit->has_max
        && cp_measure_fix_move(m, gaps.worst.one.index, gaps.worst.two, limit->max, &moved)) {
        m->fix.predicted = moved > gaps.next ? moved : gaps.next;
    }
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
static bool find_grounds(CpMeasure *m, uint32_t net, Ground *worst)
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
        if (!ground.found) {
            place_ground(m, &ground);
            cp_measure_say_object(m, ref);
            cp_measure_absent(m, " has no own ground via.");
        } else if (!worst->found || ground.own.distance > worst->own.distance) {
            *worst = ground;
        } else {
            /* Another capacitor is worse. */
        }
    }
    return true;
}

static void own_ground_via(CpMeasure *m)
{
    const uint32_t net = cp_measure_ground(m);
    Ground worst;
    if (net == CP_BOARD_NONE) {
        cp_measure_incomplete(m, "The obligation does not name the ground net.");
        return;
    }
    if (!find_grounds(m, net, &worst) || !worst.found) {
        return;
    }
    const CpBoardRef pad = {CP_BOARD_KIND_PAD, worst.pad};
    const CpMeasureRange range = {worst.own.distance, worst.own.distance, worst.own.error};
    cp_measure_value(m, range);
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
            const CpMeasureVia via = {limit->max, {0, 0}, ground.pad, false, true, 0};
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
