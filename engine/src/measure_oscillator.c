#include "measure_oscillator.h"

/* Oscillators: CP_OBL_FAMILY_OSCILLATOR.
 *
 * The subjects are the crystal or the oscillator module, its other parts and its nets. The
 * copper that they name is "the oscillator copper" in layout_obligation.h. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES,
    ALL_ROLES = (1 << CP_OBL_ROLE_COUNT) - 1
};

static const CpMeasureGap no_gap = {.found = false};

bool cp_osc_is_part(const CpMeasureObject *object)
{
    return (bool)(object->object->kind == CP_OBL_OBJECT_PART
                  || object->object->kind == CP_OBL_OBJECT_PIN);
}

/* ---- The nets of the oscillator ------------------------------------------------------- */

static bool names_net(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)ALL_ROLES, &i); ++i) {
        found = (bool)(found || (m->objects[i].object->kind == CP_OBL_OBJECT_NET
                                 && m->objects[i].net == net));
    }
    return found;
}

/* No other fitted pin has the net, and the net has no copper but its pads: a trace to the place of a part that is not
 * fitted is still a part of the oscillator. Two pads of one part with the same number are one pin. */
static bool is_lonely(CpMeasure *m, uint32_t pad)
{
    const CpBoardPad *own = &m->index->pads[pad];
    const CpBoardNet *record = &m->index->nets[own->net];
    bool lonely = (bool)(record->item_count == record->pad_count);
    cp_measure_reads_net(m, own->net);
    for (uint32_t i = 0U; lonely && i < record->pad_count; ++i) {
        const uint32_t next = m->index->net_items[record->first_item + i].index;
        const CpBoardPad *other = &m->index->pads[next];
        lonely = (bool)(!cp_measure_is_pin(m, next)
                        || (other->footprint == own->footprint
                            && cp_board_text_equal(m->index, other->number, own->number)));
    }
    return lonely;
}

static bool has_power_pin(const CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    bool power = false;
    for (uint32_t i = 0U; !power && i < record->pad_count; ++i) {
        const CpBoardPad *pad =
            &m->index->pads[m->index->net_items[record->first_item + i].index];
        power = (bool)(cp_board_text_is(m->index, pad->pin_type, "power_in")
                       || cp_board_text_is(m->index, pad->pin_type, "power_out"));
    }
    return power;
}

/* The obligations for the board edge and the connectors do not always name the ground net. No
 * net is a ground net or a supply net then. But a signal of an oscillator has no power pin, so
 * a net with one is no part of the oscillator. */
static bool is_power(CpMeasure *m, uint32_t net)
{
    const uint32_t ground = cp_measure_ground(m);
    return (bool)(net == ground || cp_measure_is_supply(m, net, ground)
                  || (ground == CP_BOARD_NONE && has_power_pin(m, net)));
}

static bool needs_no_name(CpMeasure *m, uint32_t pad)
{
    const uint32_t net = m->index->pads[pad].net;
    return (bool)(net == CP_BOARD_NONE || names_net(m, net) || is_lonely(m, pad)
                  || is_power(m, net));
}

static void check_names(CpMeasure *m)
{
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    m->last_mark++;
    while (cp_measure_copper_next(m, &step, &ref)) {
        const uint32_t net = ref.kind == CP_BOARD_KIND_PAD ? m->index->pads[ref.index].net
                                                           : CP_BOARD_NONE;
        if (net == CP_BOARD_NONE || m->net_marks[net] == m->last_mark
            || needs_no_name(m, ref.index)) {
            continue;
        }
        m->net_marks[net] = m->last_mark;
        cp_measure_incomplete(m, "The obligation does not name the net ");
        cp_measure_say_net(m, net);
        cp_measure_say(m, " of ");
        cp_measure_say_object(m, ref);
        cp_measure_say(m, ".");
    }
}

void cp_osc_check_nets(CpMeasure *m)
{
    check_names(m);
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (m->objects[i].object->kind == CP_OBL_OBJECT_NET) {
            (void)cp_measure_routed(m, m->objects[i].net);
        }
        if (cp_measure_has_copper_of(m, i)) {
            cp_measure_compared(m, &m->objects[i]); /* The rule steps through this copper. */
        }
    }
}

/* ---- The distance to the chip --------------------------------------------------------- */

/* Step through the pads of a part on one net. Start with *pin = 0, and add 1 after each step. */
static bool net_pad_next(const CpMeasure *m, const CpBoardFootprint *part, uint32_t net,
                         uint32_t *pin)
{
    while (*pin < part->pad_count && m->index->pads[part->first_pad + *pin].net != net) {
        (*pin)++;
    }
    return (bool)(*pin < part->pad_count);
}

/* Step through the pads of the chip on one net. Start with {net, 0, 0}, and add 1 to pin after
 * each step. */
typedef struct {
    uint32_t net;
    uint32_t object;
    uint32_t pin; /* Of the part. */
} ChipStep;

static bool chip_pin_next(const CpMeasure *m, ChipStep *step, CpBoardRef *pad)
{
    while (cp_measure_object_next(m, (unsigned)SERVES, &step->object)) {
        const CpMeasureObject *object = &m->objects[step->object];
        if (cp_osc_is_part(object)
            && net_pad_next(m, &m->index->footprints[object->part], step->net, &step->pin)) {
            pad->kind = CP_BOARD_KIND_PAD;
            pad->index = m->index->footprints[object->part].first_pad + step->pin;
            return true;
        }
        step->pin = 0U;
        step->object++;
    }
    return false;
}

/* The nearest pin of the chip on this net. */
static void chip_gap(CpMeasure *m, CpBoardRef pad, uint32_t net, CpMeasureGap *gap)
{
    ChipStep step = {net, 0U, 0U};
    CpBoardRef pin = {CP_BOARD_KIND_NONE, 0U};
    for (; chip_pin_next(m, &step, &pin); ++step.pin) {
        cp_measure_skipped(m, cp_measure_gap(m, pad, pin, gap) ? 0U : 1U);
    }
}

/* The other net of a fitted resistor with two pads. CP_BOARD_NONE for each other part. */
static uint32_t across_resistor(const CpMeasure *m, uint32_t pad)
{
    const uint32_t part = m->index->pads[pad].footprint;
    if (part == CP_BOARD_NONE || m->index->footprints[part].pad_count != 2U
        || !cp_measure_reference_is(m, part, "R,") || !cp_measure_is_fitted(m, part)) {
        return CP_BOARD_NONE;
    }
    const uint32_t first = m->index->footprints[part].first_pad;
    return m->index->pads[first == pad ? pad + 1U : first].net;
}

static bool has_net(const CpMeasure *m, const CpBoardFootprint *part, uint32_t net)
{
    uint32_t pin = 0U;
    return net_pad_next(m, part, net, &pin);
}

/* The resistor is beside the crystal or the chip: another part has pads on both nets of it. A
 * second resistor beside it does not count. */
static bool is_beside(const CpMeasure *m, uint32_t pad, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[m->index->pads[pad].net];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t other = m->index->net_items[record->first_item + i].index;
        const uint32_t part = m->index->pads[other].footprint;
        if (part != CP_BOARD_NONE && part != m->index->pads[pad].footprint
            && cp_measure_is_fitted(m, part) && across_resistor(m, other) != net
            && has_net(m, &m->index->footprints[part], net)) {
            return true;
        }
    }
    return false;
}

/* The pin of the chip behind a resistor in series. A resistor to the ground net or to a supply
 * is not in series, and also not the one across the crystal. The state of a net contains the parts
 * on it, so the answer does not need the name of the resistor. */
static void series_gap(CpMeasure *m, CpBoardRef pad, CpMeasureGap *gap)
{
    const CpBoardPad *own = &m->index->pads[pad.index];
    const CpBoardNet *record = &m->index->nets[own->net];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t other = m->index->net_items[record->first_item + i].index;
        const uint32_t net = across_resistor(m, other);
        if (net != CP_BOARD_NONE && net != own->net && !is_power(m, net)
            && !is_beside(m, other, net)) {
            chip_gap(m, pad, net, gap);
        }
    }
}

/* The other pads do not go to a pin of the chip for the clock. */
static bool goes_to_chip(CpMeasure *m, uint32_t pad)
{
    const uint32_t net = m->index->pads[pad].net;
    return (bool)(net != CP_BOARD_NONE && !is_lonely(m, pad) && !is_power(m, net));
}

static void pin_gap(CpMeasure *m, uint32_t pad, CpMeasureGap *gap)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    *gap = no_gap;
    chip_gap(m, ref, m->index->pads[pad].net, gap);
    if (!gap->found) {
        series_gap(m, ref, gap);
    }
}

/* Step through the pads of the subjects, each one time. */
static bool subject_pad_next(const CpMeasure *m, uint32_t *object, uint32_t *pad)
{
    while (cp_measure_object_next(m, (unsigned)SUBJECT, object)) {
        const bool more = cp_measure_pad_next(m, &m->objects[*object], pad);
        bool repeated = false;
        for (uint32_t i = 0U; more && cp_measure_object_next(m, (unsigned)SUBJECT, &i)
             && i < *object; ++i) {
            uint32_t same = *pad;
            repeated = (bool)(repeated || (m->objects[i].part == m->objects[*object].part
                                           && cp_measure_pad_next(m, &m->objects[i], &same)
                                           && same == *pad));
        }
        if (more && !repeated) {
            return true;
        }
        *pad = more ? *pad + 1U : 0U;
        *object += more ? 0U : 1U;
    }
    return false;
}

/* The longest distance, and the limits of all of them. */
typedef struct {
    CpMeasureGap worst;
    CpMeasureSpread all;
} Longest;

/* If skip is a part, its pads do not count. */
static void longest_gap(CpMeasure *m, uint32_t skip, Longest *longest)
{
    const Longest none = {.worst = {.found = false}};
    uint32_t pad = 0U;
    *longest = none;
    for (uint32_t i = 0U; subject_pad_next(m, &i, &pad); ++pad) {
        CpMeasureGap gap = no_gap;
        if (m->index->pads[pad].footprint == skip || !goes_to_chip(m, pad)) {
            continue;
        }
        pin_gap(m, pad, &gap);
        if (!gap.found) {
            const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
            cp_measure_skipped(m, 1U);
            cp_measure_say_object(m, ref);
            cp_measure_say(m, " has no pin of the chip on its net.");
            continue;
        }
        cp_measure_examined(m, 1U);
        /* The obligation can also name the nets at both ends. */
        cp_measure_compared(m, &m->objects[i]);
        const CpBoardRef chip = {CP_BOARD_KIND_FOOTPRINT,
                                 m->index->pads[gap.two.index].footprint};
        cp_measure_compared_part(m, (unsigned)SERVES, chip);
        cp_measure_compared_net(m, m->index->pads[pad].net);
        cp_measure_compared_net(m, m->index->pads[gap.two.index].net);
        cp_measure_spread_add(&longest->all, gap.distance, cp_measure_gap_error(&gap));
        longest->worst = !longest->worst.found || gap.distance > longest->worst.distance
            ? gap : longest->worst;
    }
}

void cp_osc_say_gap(CpMeasure *m, const CpMeasureGap *gap)
{
    cp_measure_say_object(m, gap->one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, gap->distance);
    cp_measure_say(m, " from ");
}

void cp_osc_give_gap(CpMeasure *m, const CpMeasureGap *gap, int64_t error)
{
    const CpMeasureRange range = {gap->distance, gap->distance, error};
    cp_measure_value(m, range);
    cp_measure_gap_place(m, gap);
}

static bool has_chip(CpMeasure *m)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        found = (bool)(found || cp_osc_is_part(&m->objects[i]));
    }
    if (!found) {
        cp_measure_incomplete(m, "The obligation does not name the chip.");
    }
    return found;
}

static void chip_distance(CpMeasure *m)
{
    Longest longest;
    if (!has_chip(m)) {
        return;
    }
    longest_gap(m, CP_BOARD_NONE, &longest);
    const CpMeasureGap worst = longest.worst;
    if (worst.found) {
        cp_osc_give_gap(m, &worst, cp_measure_spread_largest(&longest.all).error);
        cp_osc_say_gap(m, &worst);
        cp_measure_say_object(m, worst.two);
        cp_measure_say(m, ".");
    }
}

/* Add all pins of the chip on this net as targets. */
static bool add_targets(CpMeasure *m, uint32_t net)
{
    ChipStep step = {net, 0U, 0U};
    CpBoardRef pin = {CP_BOARD_KIND_NONE, 0U};
    bool good = true;
    for (; good && chip_pin_next(m, &step, &pin); ++step.pin) {
        good = cp_measure_all_shapes(m, pin, &m->shapes);
    }
    return good;
}

/* Collect the pads of the part that go to the chip, with their pins there. */
static bool make_pull(CpMeasure *m, uint32_t part, CpMeasurePull *pull)
{
    uint32_t nets[CP_MEASURE_PULLS] = {0U};
    uint32_t pad = 0U;
    for (uint32_t i = 0U; subject_pad_next(m, &i, &pad); ++pad) {
        CpMeasureGap gap = no_gap;
        if (m->index->pads[pad].footprint != part || !goes_to_chip(m, pad)) {
            continue;
        }
        pin_gap(m, pad, &gap);
        if (!gap.found || pull->count >= (uint32_t)CP_MEASURE_PULLS) {
            return false;
        }
        pull->pads[pull->count] = pad;
        nets[pull->count] = m->index->pads[gap.two.index].net;
        pull->count++;
    }
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; i < pull->count; ++i) {
        pull->first[i] = m->shapes.shape_count;
        if (!add_targets(m, nets[i])) {
            return false;
        }
    }
    pull->first[pull->count] = m->shapes.shape_count;
    return true;
}

/* Move the part with the longest distance. The other parts stay, so they must be good. */
static void fix_chip_distance(CpMeasure *m, const CpOblLimit *limit)
{
    Longest longest;
    Longest others;
    CpMeasurePull pull = {.most = limit->max - (int64_t)CP_GEOM_ROUND_ERROR_NM};
    int64_t moved = 0;
    longest_gap(m, CP_BOARD_NONE, &longest);
    const CpMeasureGap worst = longest.worst;
    if (!worst.found || !limit->has_max) {
        return;
    }
    const uint32_t part = m->index->pads[worst.one.index].footprint;
    longest_gap(m, part, &others);
    const CpMeasureGap rest = others.worst;
    if ((!rest.found || rest.distance <= pull.most) && make_pull(m, part, &pull)
        && cp_measure_fix_pull(m, &pull, &moved)) {
        m->fix.predicted = rest.found && rest.distance > moved ? rest.distance : moved;
    }
}

/* ---- The side of the chip ---------------------------------------------------------------- */

/* The first part of the chip. The answer is incomplete if the obligation has two chips on
 * different sides. */
static uint32_t find_chip(CpMeasure *m)
{
    uint32_t chip = CP_BOARD_NONE;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        const uint32_t part = cp_osc_is_part(&m->objects[i]) ? m->objects[i].part : CP_BOARD_NONE;
        if (part != CP_BOARD_NONE && chip != CP_BOARD_NONE
            && m->index->footprints[part].bottom != m->index->footprints[chip].bottom) {
            cp_measure_incomplete(m, "The obligation has chips on both sides of the board.");
        }
        chip = chip == CP_BOARD_NONE ? part : chip;
        if (part != CP_BOARD_NONE) {
            cp_measure_compared(m, &m->objects[i]);
        }
    }
    return chip;
}

static void other_side(CpMeasure *m)
{
    size_t wrong = 0U;
    size_t examined = 0U;
    if (!has_chip(m)) {
        return;
    }
    const uint32_t chip = find_chip(m);
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        /* The nets of the oscillator have no side: each part is on its own side. */
        cp_measure_compared(m, object);
        if (!cp_osc_is_part(object) || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            continue;
        }
        examined++;
        const CpBoardFootprint *part = &m->index->footprints[object->part];
        if (part->bottom != m->index->footprints[chip].bottom) {
            const uint32_t layer = part->bottom ? m->index->copper_count - 1U : 0U;
            const CpMeasurePlace place = {
                part->position, (CpBoardLayer)layer, {CP_BOARD_KIND_FOOTPRINT, object->part},
                {CP_BOARD_KIND_FOOTPRINT, chip}};
            cp_measure_place(m, &place);
            cp_measure_say_object(m, place.one);
            cp_measure_say(m, " is not on the side of ");
            cp_measure_say_object(m, place.two);
            cp_measure_say(m, ".");
            wrong++;
        }
    }
    cp_measure_examined(m, examined);
    if (examined > 0U) {
        cp_measure_count(m, wrong);
    }
}

/* ---- The rules ----------------------------------------------------------------------------- */

void cp_measure_oscillator(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_OSCILLATOR_CHIP_DISTANCE:
        chip_distance(m);
        break;
    case CP_OBL_OSCILLATOR_OTHER_SIDE:
        other_side(m);
        break;
    case CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE:
        cp_osc_board_edge(m);
        break;
    case CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE:
        cp_osc_connector(m);
        break;
    case CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE:
        cp_osc_plane_edge(m);
        break;
    case CP_OBL_OSCILLATOR_GROUND_GAPS:
        cp_osc_ground_gaps(m);
        break;
    case CP_OBL_OSCILLATOR_SIGNALS_BENEATH:
        cp_osc_signals_beneath(m);
        break;
    case CP_OBL_OSCILLATOR_SIGNAL_DISTANCE:
        cp_osc_signal_distance(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_oscillator(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    switch (rule) {
    case CP_OBL_OSCILLATOR_CHIP_DISTANCE:
        fix_chip_distance(m, limit);
        break;
    case CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE:
        cp_osc_fix_board_edge(m, limit);
        break;
    case CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE:
        cp_osc_fix_connector(m, limit);
        break;
    default:
        break;
    }
}
