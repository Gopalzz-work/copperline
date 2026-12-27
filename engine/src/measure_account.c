#include "measure_work.h"

/* The account of the objects: each one that the obligation names ends as compared or as skipped.
 *
 * A rule says here what it compared. After the rule, each other object counts as skipped, so the
 * check cannot pass without it. A rule that forgets an object, or that cannot use its kind, thus
 * never gives a pass. */

enum {
    SHOWN = 4,
    NET_BITS = 64
};

/* ---- What a rule compared ------------------------------------------------------------------- */

void cp_measure_compared(CpMeasure *m, const CpMeasureObject *object)
{
    m->objects[object - m->objects].compared = true;
}

void cp_measure_compared_part(CpMeasure *m, unsigned roles, CpBoardRef part)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, roles, &i); ++i) {
        m->objects[i].compared = (bool)(m->objects[i].compared || m->objects[i].part == part.index);
    }
}

void cp_measure_compared_net(CpMeasure *m, uint32_t net)
{
    if (net < m->index->net_count) {
        m->nets_compared[net / (uint32_t)NET_BITS] |= 1ULL << (net % (uint32_t)NET_BITS);
    }
}

void cp_measure_account_start(CpMeasure *m)
{
    cp_measure_zero(m->nets_compared, sizeof m->nets_compared);
}

static bool is_net_compared(const CpMeasure *m, uint32_t net)
{
    return (bool)(net < m->index->net_count
                  && (m->nets_compared[net / (uint32_t)NET_BITS]
                      & (1ULL << (net % (uint32_t)NET_BITS))) != 0U);
}

/* ---- Which object the rule must compare --------------------------------------------------- */

/* The rules that measure from or to what the subject serves. For each other rule, such an object
 * only says that its nets belong to the circuit. */
static bool compares_serves(CpOblRuleId rule)
{
    bool compares = false;
    switch (rule) {
    case CP_OBL_DECOUPLING_PIN_DISTANCE:
    case CP_OBL_DECOUPLING_LOOP_INDUCTANCE:
    case CP_OBL_DECOUPLING_VALUE_RATIO:
    case CP_OBL_DECOUPLING_VALUE_ORDER:
    case CP_OBL_OSCILLATOR_CHIP_DISTANCE:
    case CP_OBL_OSCILLATOR_OTHER_SIDE:
    case CP_OBL_CURRENT_COPPER_WIDTH:
    case CP_OBL_CURRENT_VIA_COUNT:
    case CP_OBL_CURRENT_VOLTAGE_DROP:
    case CP_OBL_CURRENT_DENSITY:
    case CP_OBL_CURRENT_TEMPERATURE:
    case CP_OBL_PROTECTION_CONNECTOR_DISTANCE:
    case CP_OBL_PROTECTION_PATH_ORDER:
    case CP_OBL_PROTECTION_SIDE_BRANCH:
    case CP_OBL_PROTECTION_TRACE_WIDTH:
    case CP_OBL_PROTECTION_FILTER_COUPLING:
    case CP_OBL_SENSE_OFF_PAD_STARTS:
    case CP_OBL_SENSE_UNPAIRED_LENGTH:
    case CP_OBL_SENSE_PARTS_BETWEEN:
    case CP_OBL_GENERAL_DISTANCE:
        compares = true;
        break;
    default:
        break;
    }
    return compares;
}

/* These rules compare the trace with all signals, and a net to stay away from is one of them. */
static bool compares_signals(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_CRITICAL_SPACING || rule == CP_OBL_PAIR_SPACING
                  || rule == CP_OBL_OSCILLATOR_SIGNALS_BENEATH
                  || rule == CP_OBL_OSCILLATOR_SIGNAL_DISTANCE);
}

/* For these rules, a reference net only says that it is no signal. They use the planes of all
 * nets, or the planes of each reference net. */
static bool takes_references(CpOblRuleId rule)
{
    const CpOblFamily family = cp_obl_rule(rule)->family;
    return (bool)(rule == CP_OBL_CRITICAL_SPACING || family == CP_OBL_FAMILY_MATCHING
                  || family == CP_OBL_FAMILY_PAIR || family == CP_OBL_FAMILY_IMPEDANCE
                  || family == CP_OBL_FAMILY_RETURN || family == CP_OBL_FAMILY_STACKUP);
}

static bool is_context(const CpMeasure *m, const CpMeasureObject *object)
{
    const CpOblRole role = object->object->role;
    const bool net = (bool)(object->object->kind == CP_OBL_OBJECT_NET);
    if (role == CP_OBL_ROLE_SERVES) {
        return (bool)!compares_serves(m->item->rule);
    }
    if (role == CP_OBL_ROLE_REFERENCE) {
        return (bool)(net && (object->net == cp_measure_ground(m)
                              || takes_references(m->item->rule)));
    }
    return (bool)(role == CP_OBL_ROLE_AWAY_FROM && net && compares_signals(m->item->rule)
                  && m->index->nets[object->net].item_count > 0U);
}

/* A subject has this net. */
static bool is_subject_net(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (object->object->role != CP_OBL_ROLE_SUBJECT || !object->found) {
            continue;
        }
        found = (bool)(object->net == net);
        for (uint32_t pad = 0U; !found && object->object->kind == CP_OBL_OBJECT_PART
             && cp_measure_pad_next(m, object, &pad); ++pad) {
            found = (bool)(m->index->pads[pad].net == net);
        }
    }
    return found;
}

/* A rule about nets compares each net of a subject part. A part that the subject serves counts only
 * through a net of the subject: another net that the rule compared, such as the ground, says nothing
 * about the way to this part. */
static bool are_nets_compared(const CpMeasure *m, const CpMeasureObject *object)
{
    if (object->object->role != CP_OBL_ROLE_SUBJECT
        && object->object->role != CP_OBL_ROLE_SERVES) {
        return false; /* A distance to its net is another comparison. */
    }
    const bool each = (bool)(object->object->role != CP_OBL_ROLE_SERVES);
    uint32_t compared = 0U;
    uint32_t missing = 0U;
    if (object->object->kind != CP_OBL_OBJECT_PART) {
        return is_net_compared(m, object->net);
    }
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        const uint32_t net = m->index->pads[pad].net;
        const bool wanted = (bool)(net != CP_BOARD_NONE && net != cp_measure_ground(m));
        const bool found = (bool)(is_net_compared(m, net)
                                  && (each || (wanted && is_subject_net(m, net))));
        compared += found ? 1U : 0U;
        missing += !found && wanted ? 1U : 0U;
    }
    return (bool)(compared > 0U && (!each || missing == 0U));
}

/* ---- The account --------------------------------------------------------------------------- */

static void say_unused(CpMeasure *m, const CpMeasureObject *object)
{
    if (object->object->kind == CP_OBL_OBJECT_NET) {
        cp_measure_say_net(m, object->net);
    } else {
        cp_measure_say_object(m, object->ref);
    }
}

void cp_measure_account(CpMeasure *m)
{
    const CpOblMeasurement *value = &m->answer->value;
    size_t count = 0U;
    if (value->incomplete || value->skipped > 0U || !value->ran) {
        return; /* The rule itself says what is missing. */
    }
    for (uint32_t i = 0U; i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (!object->found || object->compared || is_context(m, object)
            || are_nets_compared(m, object)) {
            continue;
        }
        count++;
        if (count <= (size_t)SHOWN) {
            cp_measure_say(m, count == 1U ? "This check did not compare " : ", ");
            say_unused(m, object);
        }
    }
    if (count == 0U) {
        return;
    }
    cp_measure_skipped(m, count);
    if (count > (size_t)SHOWN) {
        cp_measure_say(m, " and ");
        cp_measure_say_count(m, count - (size_t)SHOWN, "other object");
    }
    cp_measure_incomplete(m, ".");
}

/* ---- Parts that are not fitted -------------------------------------------------------------- */

/* These rules measure the copper of a net or of a barrier. A part of the obligation only names its nets, and
 * this copper is the same without the part. Each other rule is about a circuit, a body or a place, so it passes
 * only if all its named parts are there. The reference of a part never decides this. */
static bool names_copper(CpOblRuleId rule)
{
    const CpOblFamily family = cp_obl_rule(rule)->family;
    return (bool)(family == CP_OBL_FAMILY_MATCHING || family == CP_OBL_FAMILY_PAIR
                  || family == CP_OBL_FAMILY_IMPEDANCE || family == CP_OBL_FAMILY_RETURN
                  || family == CP_OBL_FAMILY_STACKUP || family == CP_OBL_FAMILY_CRITICAL
                  || family == CP_OBL_FAMILY_ISOLATION || rule == CP_OBL_MECHANICS_TEST_ACCESS
                  || rule == CP_OBL_GENERAL_TRACE_LENGTH || rule == CP_OBL_GENERAL_VIA_COUNT);
}

/* The roles in which each object has a value of its own, and the result is the worst one of them. Then the value of
 * the other parts is also a value of the board, so their fault stays a fault. For each other rule or role, a part
 * has an effect on the value of another one, such as in a path or in an order. The oscillator rules about a plane
 * are such rules: all parts together choose the plane. So is switching.feedback_distance, because the inductor
 * says which net is the output, and mechanics.lock_offset, because the given position is that of one part. */
static unsigned separate_roles(CpOblRuleId rule)
{
    static const unsigned subject = 1U << (unsigned)CP_OBL_ROLE_SUBJECT;
    static const unsigned serves = 1U << (unsigned)CP_OBL_ROLE_SERVES;
    static const unsigned away = 1U << (unsigned)CP_OBL_ROLE_AWAY_FROM;
    const CpOblFamily family = cp_obl_rule(rule)->family;
    if (rule == CP_OBL_GENERAL_DISTANCE) {
        return subject | serves | away;
    }
    if (rule == CP_OBL_HEAT_SENSITIVE_DISTANCE || rule == CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE) {
        return subject | away;
    }
    if (rule == CP_OBL_CURRENT_TEMPERATURE) {
        return subject | serves; /* The value is that of the air. */
    }
    const bool separate = (bool)(family == CP_OBL_FAMILY_HEAT
                                 || (family == CP_OBL_FAMILY_MECHANICS && rule != CP_OBL_MECHANICS_LOCK_OFFSET)
                                 || rule == CP_OBL_DECOUPLING_PIN_DISTANCE || rule == CP_OBL_DECOUPLING_LOOP_INDUCTANCE
                                 || rule == CP_OBL_DECOUPLING_OWN_GROUND_VIA
                                 || rule == CP_OBL_DECOUPLING_THIN_CONNECTION
                                 || rule == CP_OBL_OSCILLATOR_CHIP_DISTANCE || rule == CP_OBL_OSCILLATOR_OTHER_SIDE
                                 || rule == CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE
                                 || rule == CP_OBL_PROTECTION_GROUND_VIA_DISTANCE);
    return separate ? subject : 0U;
}

/* Say each part one time. */
void cp_measure_say_left_out(CpMeasure *m)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        bool earlier = false;
        for (uint32_t k = 0U; object->left_out && k < i; ++k) {
            earlier = (bool)(earlier || (m->objects[k].left_out && m->objects[k].part == object->part));
        }
        if (object->left_out && !earlier) {
            count++;
            cp_measure_incomplete(m, "");
            cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, object->part});
            cp_measure_say(m, " is marked as not fitted.");
        }
    }
    cp_measure_skipped(m, count);
}

/* Say that the copper of the part counts. */
static void say_copper(CpMeasure *m, unsigned roles)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, roles, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part != CP_BOARD_NONE && cp_measure_first_of_part(m, roles, i) && !cp_measure_is_fitted(m, part)) {
            cp_measure_reads_part(m, part);
            cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
            cp_measure_say(m, " is marked as not fitted, but its copper counts.");
        }
    }
}

bool cp_measure_leave_unfitted(CpMeasure *m)
{
    static const unsigned roles = (1U << (unsigned)CP_OBL_ROLE_SUBJECT)
        | (1U << (unsigned)CP_OBL_ROLE_SERVES) | (1U << (unsigned)CP_OBL_ROLE_AWAY_FROM);
    const unsigned separate = separate_roles(m->item->rule);
    unsigned left_out = 0U;
    unsigned there = 0U;
    if (names_copper(m->item->rule)) {
        say_copper(m, roles);
        return true;
    }
    for (uint32_t i = 0U; cp_measure_object_next(m, roles, &i); ++i) {
        CpMeasureObject *object = &m->objects[i];
        const unsigned role = 1U << (unsigned)object->object->role;
        if (object->part != CP_BOARD_NONE && !cp_measure_is_fitted(m, object->part)) {
            cp_measure_reads_part(m, object->part);
            object->left_out = true;
            object->found = false;
            left_out |= role;
        } else {
            there |= role;
        }
    }
    /* A role without an object is another question than the one of the obligation. */
    return (bool)((left_out & ~(separate & there)) == 0U);
}
