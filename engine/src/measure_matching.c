#include "measure_line.h"

/* Nets with the same length: CP_OBL_FAMILY_MATCHING.
 *
 * The members of a group are the nets of the obligation. The lengths are those of KiCad: see
 * cp_measure_length. */

/* ---- Members --------------------------------------------------------------------------- */

/* A difference needs two nets. */
static bool are_two(CpMeasure *m, const CpMeasureExtremes *extremes)
{
    if (extremes->count < 2U) {
        cp_measure_incomplete(m, "The check needs two nets that it can compare.");
        return false;
    }
    return true;
}

/* KiCad does not count filled zones and shapes. */
static void say_other_copper(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    if (record->zone_count + record->shape_count > 0U) {
        cp_measure_say(m, "The length of ");
        cp_measure_say_net(m, net);
        cp_measure_say(m, " does not include its zones and shapes.");
    }
}

/* "D1 is 2.5 mm shorter than D3: 17.5 mm and 20 mm." */
static void say_shorter(CpMeasure *m, const CpMeasureExtreme *low, const CpMeasureExtreme *high)
{
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, high->value - low->value);
    cp_measure_say(m, " shorter than ");
    cp_measure_say_net(m, high->net);
    cp_measure_say(m, ": ");
    cp_measure_say_mm(m, low->value);
    cp_measure_say(m, " and ");
    cp_measure_say_mm(m, high->value);
    cp_measure_say(m, ".");
}

/* ---- The spread of a group ---------------------------------------------------------------- */

/* The lengths for the note. A long list does not help a reader. */
enum {
    SAID_MAX = 8
};
typedef struct {
    uint32_t count; /* Of all nets. */
    uint32_t nets[SAID_MAX];
    CpMeasureLength lengths[SAID_MAX];
} Said;

static void add_said(Said *said, uint32_t net, const CpMeasureLength *length)
{
    if (said->count < (uint32_t)SAID_MAX) {
        said->nets[said->count] = net;
        said->lengths[said->count] = *length;
    }
    said->count++;
}

/* All lengths, so that a person or an agent can change all nets in one step. */
static void say_lengths(CpMeasure *m, const Said *said, uint32_t setting)
{
    if (said->count < 3U || said->count > (uint32_t)SAID_MAX) {
        return;
    }
    cp_measure_say(m, "The lengths are:");
    for (uint32_t i = 0U; i < said->count; ++i) {
        cp_measure_say(m, i == 0U ? " " : ", ");
        cp_measure_say_net(m, said->nets[i]);
        cp_measure_say(m, " ");
        cp_measure_say_mm(m, said->lengths[i].routed[setting]);
    }
    cp_measure_say(m, ".");
}

static void group_spread(CpMeasure *m)
{
    CpMeasureExtremes all = {.count = 0U};
    Said said = {.count = 0U};
    uint32_t net = 0U;
    for (uint32_t i = 0U; cp_measure_member_next(m, &i, &net); ++i) {
        CpMeasureLength length;
        if (cp_measure_net_length(m, net, &length)) {
            cp_measure_extremes_add(&all, net, &length);
            add_said(&said, net, &length);
            say_other_copper(m, net);
        }
    }
    if (!are_two(m, &all)) {
        return;
    }
    const int64_t spreads[2] = {all.high[0].value - all.low[0].value,
                                all.high[1].value - all.low[1].value};
    uint32_t use = 0U;
    if (!cp_measure_heights(m, (bool)(spreads[0] != spreads[1]), &use)) {
        return;
    }
    const int64_t spread = spreads[use];
    const CpMeasureRange range = {spread, spread, 2 * all.error};
    cp_measure_value(m, range);
    if (spread > 0) {
        cp_measure_net_place(m, all.low[use].net);
        cp_measure_net_place(m, all.high[use].net);
        cp_measure_say_net(m, all.low[use].net);
        say_shorter(m, &all.low[use], &all.high[use]);
    } else {
        cp_measure_say(m, "All nets have the same length.");
    }
    say_lengths(m, &said, use);
}

/* ---- The skew of a pair -------------------------------------------------------------------- */

/* The sum of the lengths of the nets of a line. */
static bool line_length(CpMeasure *m, const CpMeasureLineNets *line, CpMeasureLength *sum)
{
    const CpMeasureLength none = {{0, 0}, 0};
    bool good = true;
    *sum = none;
    for (uint32_t i = 0U; i < line->count; ++i) {
        CpMeasureLength one;
        if (cp_measure_net_length(m, line->nets[i], &one)) {
            sum->routed[0] += one.routed[0];
            sum->routed[1] += one.routed[1];
            sum->error += one.error;
            say_other_copper(m, line->nets[i]);
        } else {
            good = false;
        }
    }
    return good;
}

static void pair_skew(CpMeasure *m)
{
    CpMeasureLineNets lines[2];
    CpMeasureLength lengths[2];
    if (!cp_measure_two_lines(m, lines)) {
        return;
    }
    const bool first = line_length(m, &lines[0], &lengths[0]);
    if (!line_length(m, &lines[1], &lengths[1]) || !first) {
        return;
    }
    const int64_t more[2] = {lengths[0].routed[0] - lengths[1].routed[0],
                             lengths[0].routed[1] - lengths[1].routed[1]};
    uint32_t use = 0U;
    if (!cp_measure_heights(m, (bool)(more[0] != more[1]), &use)) {
        return;
    }
    const uint32_t shorter = more[use] < 0 ? 0U : 1U;
    const CpMeasureExtreme low = {lines[shorter].nets[0], lengths[shorter].routed[use]};
    const CpMeasureExtreme high = {lines[1U - shorter].nets[0],
                                   lengths[1U - shorter].routed[use]};
    const CpMeasureRange range = {high.value - low.value, high.value - low.value,
                                  lengths[0].error + lengths[1].error};
    cp_measure_value(m, range);
    if (range.low > 0) {
        cp_measure_net_place(m, low.net);
        cp_measure_net_place(m, high.net);
        cp_measure_say_line(m, &lines[shorter]);
        say_shorter(m, &low, &high);
    } else {
        cp_measure_say(m, "Both lines have the same length.");
    }
}

/* ---- Vias and layers ------------------------------------------------------------------------ */

static void via_difference(CpMeasure *m)
{
    CpMeasureExtremes all = {.count = 0U};
    uint32_t net = 0U;
    for (uint32_t i = 0U; cp_measure_member_next(m, &i, &net); ++i) {
        if (cp_measure_net_ready(m, net)) {
            const int64_t count = (int64_t)cp_measure_via_count(m, net);
            const CpMeasureLength vias = {{count, count}, 0};
            cp_measure_extremes_add(&all, net, &vias);
        }
    }
    if (!are_two(m, &all)) {
        return;
    }
    const CpMeasureExtreme *low = &all.low[0];
    const CpMeasureExtreme *high = &all.high[0];
    cp_measure_count(m, (size_t)(high->value - low->value));
    if (high->value > low->value) {
        cp_measure_net_place(m, high->net);
        cp_measure_net_place(m, low->net);
        cp_measure_say_net(m, high->net);
        cp_measure_say(m, " has ");
        cp_measure_say_count(m, (size_t)high->value, "via");
        cp_measure_say(m, ", and ");
        cp_measure_say_net(m, low->net);
        cp_measure_say(m, " has ");
        cp_measure_say_count(m, (size_t)low->value, "via");
        cp_measure_say(m, ".");
    }
}

static void group_layers(CpMeasure *m)
{
    uint32_t layers = 0U;
    uint32_t net = 0U;
    uint32_t count = 0U;
    size_t used = 0U;
    for (uint32_t i = 0U; cp_measure_member_next(m, &i, &net); ++i) {
        layers |= cp_measure_net_ready(m, net) ? cp_measure_used_layers(m, net) : 0U;
        count++;
    }
    if (count == 0U || m->answer->value.examined == 0U) {
        cp_measure_incomplete(m, "The check needs a net with all its connections.");
        return;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        used += (layers >> i) & 1U;
    }
    cp_measure_count(m, used);
    cp_measure_say(m, "The traces use ");
    cp_measure_say_count(m, used, "copper layer");
    for (uint32_t i = 0U, said = 0U; i < m->index->copper_count; ++i) {
        if (((layers >> i) & 1U) != 0U) {
            cp_measure_say(m, said == 0U ? ": " : ", ");
            cp_measure_say_layer(m, (CpBoardLayer)i);
            said++;
        }
    }
    cp_measure_say(m, ".");
}

/* ---- The rules ------------------------------------------------------------------------- */

void cp_measure_matching(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_MATCHING_GROUP_SPREAD:
        group_spread(m);
        break;
    case CP_OBL_MATCHING_PAIR_SKEW:
        pair_skew(m);
        break;
    case CP_OBL_MATCHING_VIA_DIFFERENCE:
        via_difference(m);
        break;
    case CP_OBL_MATCHING_LAYERS:
        group_layers(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

/* A longer trace needs a new shape around all other copper, so there is no simple edit. */
void cp_measure_fix_matching(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    (void)m;
    (void)rule;
    (void)limit;
}
