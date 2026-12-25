#include "measure_return.h"
#include <math.h>
#include "geom_math.h"
#include "text.h"

/* CP_OBL_IMPEDANCE_SINGLE and _DIFFERENTIAL: the smallest and the largest impedance of all
 * cross-sections of a trace or pair. */

enum {
    MICROMETRE = 1000,
    ROUNDING = 10,
    SHORT = 1000000, /* 1/30 of a wavelength at 5 GHz. */
    TOUCH = 20000,   /* The calculator has no result for copper that almost touches. */
    SPLITS = 16,
    NUMBERS = 4      /* That compare two sections. */
};

/* A split of a group removes the sections with a gap that is so near to the largest one. */
static const double split_part = 0.95;

/* ---- Groups of equal cross-sections ------------------------------------------------------- */

static bool same_key(const CpMeasureSection *one, const CpMeasureSection *two)
{
    return (bool)(one->layer == two->layer && one->lower == two->lower
                  && one->close == two->close && one->far == two->far
                  && one->narrow == two->narrow && one->wide == two->wide
                  && one->bare == two->bare);
}

/* The gap of a pair comes from rounded points. */
static int32_t whole_gap(const CpMeasureSection *section)
{
    return (section->gap + (int32_t)ROUNDING) / (int32_t)MICROMETRE;
}

/* The first number that differs decides. */
static bool is_before(const double one[NUMBERS], const double two[NUMBERS])
{
    uint32_t i = 0U;
    while (i + 1U < (uint32_t)NUMBERS && !(one[i] < two[i]) && !(one[i] > two[i])) {
        i++;
    }
    return (bool)(one[i] < two[i]);
}

/* The impedance grows with each gap. These two functions compare all numbers that
 * cp_measure_group_solve uses of the section, so the order of the tracks has no effect. */
static bool is_lower(const CpMeasureSection *one, const CpMeasureSection *two)
{
    const double first[NUMBERS] = {(double)whole_gap(one), one->ground, one->edge,
                                   (double)one->gap};
    const double second[NUMBERS] = {(double)whole_gap(two), two->ground, two->edge,
                                    (double)two->gap};
    return is_before(first, second);
}

static bool is_higher(const CpMeasureSection *one, const CpMeasureSection *two)
{
    const double first[NUMBERS] = {(double)-whole_gap(one), -one->beside, (double)-one->gap, 0.0};
    const double second[NUMBERS] = {(double)-whole_gap(two), -two->beside, (double)-two->gap, 0.0};
    return is_before(first, second);
}

/* The lowest bound is where the gap and the distance to any other copper are the smallest. */
static bool is_lowest(const CpMeasureSection *one, const CpMeasureSection *two)
{
    const double first[NUMBERS] = {(double)whole_gap(one), one->beside, one->ground, 0.0};
    const double second[NUMBERS] = {(double)whole_gap(two), two->beside, two->ground, 0.0};
    return is_before(first, second);
}

/* The highest bound is where the gap and the distance to the ground copper are the largest, and
 * the plane has the nearest edges. */
static bool is_highest(const CpMeasureSection *one, const CpMeasureSection *two)
{
    const double first[NUMBERS] = {(double)-whole_gap(one), -one->ground, -one->edge,
                                   -one->beside};
    const double second[NUMBERS] = {(double)-whole_gap(two), -two->ground, -two->edge,
                                    -two->beside};
    return is_before(first, second);
}

/* Add the section to a group with the same layers and widths. */
static void add_to_group(const CpMeasureField *field, CpMeasureGroup *group, uint32_t section)
{
    const CpMeasureSection *own = &field->sections[section];
    group->beside_least = fmin(group->beside_least, own->beside);
    group->ground_most = fmax(group->ground_most, own->ground);
    group->edge_most = fmax(group->edge_most, own->edge);
    group->gap_least = own->gap < group->gap_least ? own->gap : group->gap_least;
    group->gap_most = own->gap > group->gap_most ? own->gap : group->gap_most;
    group->low = is_lower(own, &field->sections[group->low]) ? section : group->low;
    group->high = is_higher(own, &field->sections[group->high]) ? section : group->high;
    group->lowest = is_lowest(own, &field->sections[group->lowest]) ? section : group->lowest;
    group->highest = is_highest(own, &field->sections[group->highest]) ? section : group->highest;
}

/* A group with one section. */
static CpMeasureGroup start_group(const CpMeasureField *field, uint32_t section)
{
    const CpMeasureSection *own = &field->sections[section];
    const CpMeasureGroup group = {.key = *own, .beside_least = own->beside,
                                  .ground_most = own->ground, .gap_least = own->gap,
                                  .gap_most = own->gap, .edge_most = own->edge, .low = section,
                                  .high = section, .lowest = section, .highest = section};
    return group;
}

static bool make_groups(CpMeasure *m)
{
    CpMeasureField *field = &m->field;
    field->group_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const CpMeasureSection *own = &field->sections[i];
        uint32_t group = 0U;
        if (own->state != CP_MEASURE_SECTION_GOOD) {
            continue;
        }
        while (group < field->group_count && !same_key(&field->groups[group].key, own)) {
            group++;
        }
        if (group >= (uint32_t)CP_MEASURE_GROUPS) {
            cp_measure_incomplete(m, "The traces have more than 64 different cross-sections.");
            return false;
        }
        if (group == field->group_count) {
            field->groups[group] = start_group(field, i);
            field->group_count++;
        }
        add_to_group(field, &field->groups[group], i);
    }
    return true;
}

/* The distance of a section to the nearest other copper on its layer, also of its pair. */
static double nearest_of(double beside, int32_t gap)
{
    return gap > 0 ? fmin(beside, (double)gap) : beside;
}

/* The calculator refuses the group. Remove the sections where copper almost touches. Without
 * them, remove those with the largest gap of the pair, or all sections of one trace. Return false
 * if no section stays. */
static bool split_group(CpMeasureField *field, CpMeasureGroup *group)
{
    const CpMeasureSection key = group->key;
    const bool touch = (bool)(nearest_of(group->beside_least, group->gap_least) < (double)TOUCH);
    const double most = (double)group->gap_most * split_part;
    bool found = false;
    for (uint32_t i = 0U; i < field->count; ++i) {
        CpMeasureSection *own = &field->sections[i];
        if (own->state != CP_MEASURE_SECTION_GOOD || !same_key(own, &key)) {
            continue;
        }
        if (touch ? nearest_of(own->beside, own->gap) < (double)TOUCH
                  : (double)own->gap >= most) {
            own->state = CP_MEASURE_SECTION_MODEL;
        } else if (found) {
            add_to_group(field, group, i);
        } else {
            *group = start_group(field, i);
            found = true;
        }
    }
    return found;
}

/* Solve the group, or the part of it that the calculator accepts. */
static bool solve_group(CpMeasure *m, CpMeasureGroup *group)
{
    bool solved = cp_measure_group_solve(m, group);
    bool left = true;
    for (uint32_t i = 0U; !solved && left && i < (uint32_t)SPLITS; ++i) {
        left = split_group(&m->field, group);
        solved = (bool)(left && cp_measure_group_solve(m, group));
    }
    return solved;
}

/* A group that the calculator refuses also after the splits. */
static void refuse_group(CpMeasureField *field, const CpMeasureGroup *group)
{
    for (uint32_t i = 0U; i < field->count; ++i) {
        CpMeasureSection *own = &field->sections[i];
        if (own->state == CP_MEASURE_SECTION_GOOD && same_key(own, &group->key)) {
            own->state = CP_MEASURE_SECTION_MODEL;
        }
    }
}

/* ---- The result --------------------------------------------------------------------------- */

/* The bounds of the smallest and of the largest impedance, and the groups with these. */
typedef struct {
    double smallest[2];
    double largest[2];
    const CpMeasureGroup *low;
    const CpMeasureGroup *high;
} Extremes;

static double middle(const double *bounds)
{
    return (bounds[0] + bounds[1]) / 2.0;
}

static void solve_groups(CpMeasure *m, Extremes *all)
{
    const Extremes none = {{HUGE_VAL, HUGE_VAL}, {0.0, 0.0}, NULL, NULL};
    *all = none;
    for (uint32_t i = 0U; i < m->field.group_count; ++i) {
        CpMeasureGroup *group = &m->field.groups[i];
        if (!solve_group(m, group)) {
            refuse_group(&m->field, group);
            continue;
        }
        if (all->low == NULL || middle(group->smallest) < middle(all->low->smallest)) {
            all->low = group;
        }
        if (all->high == NULL || middle(group->largest) > middle(all->high->largest)) {
            all->high = group;
        }
        for (int k = 0; k < 2; ++k) {
            all->smallest[k] = fmin(all->smallest[k], group->smallest[k]);
            all->largest[k] = fmax(all->largest[k], group->largest[k]);
        }
    }
}

/* ---- The note ----------------------------------------------------------------------------- */

static void say_ohm(CpMeasure *m, double impedance)
{
    const uint64_t tenths = (uint64_t)llround(impedance * 10.0);
    cp_text_uint(&m->note, tenths / 10U);
    cp_text_char(&m->note, '.');
    cp_text_uint(&m->note, tenths % 10U);
    cp_text_add(&m->note, " ohm");
}

/* Whole micrometres. */
static void say_length(CpMeasure *m, double length)
{
    cp_measure_say_mm(m, (int64_t)llround(length / (double)MICROMETRE) * MICROMETRE);
}

/* One end of the range, or both, with its cross-section. */
static void say_section(CpMeasure *m, uint32_t section, const char *name, const double range[2])
{
    const CpMeasureSection *own = &m->field.sections[section];
    cp_measure_say(m, name);
    cp_measure_say(m, " impedance is ");
    say_ohm(m, range[0]);
    if (llround(range[0] * 10.0) != llround(range[1] * 10.0)) {
        cp_measure_say(m, " to ");
        say_ohm(m, range[1]);
    }
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, (CpBoardLayer)own->layer);
    cp_measure_say(m, ": the trace is ");
    cp_measure_say_mm(m, own->wide);
    cp_measure_say(m, " wide and ");
    say_length(m, (double)cp_measure_stack_between(&m->stack, own->layer, own->lower));
    cp_measure_say(m, " from ");
    cp_measure_say_layer(m, (CpBoardLayer)own->lower);
    if (own->gap > 0) {
        cp_measure_say(m, ", with a gap of ");
        say_length(m, (double)own->gap);
    }
    if (own->beside < HUGE_VAL) {
        cp_measure_say(m, own->gap > 0 ? " and other copper at " : ", with other copper at ");
        say_length(m, own->beside);
    }
    cp_measure_say(m, ".");
}

static void place_section(CpMeasure *m, uint32_t section)
{
    const CpMeasureSection *own = &m->field.sections[section];
    const CpMeasurePlace place = {own->at, (CpBoardLayer)own->layer,
                                  {CP_BOARD_KIND_TRACK, own->track}, {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_place(m, &place);
}

static const char *reason_of(CpMeasureSectionState state)
{
    const char *reason = "";
    switch (state) {
    case CP_MEASURE_SECTION_NO_PLANE:
        reason = "no other layer is a plane layer.";
        break;
    case CP_MEASURE_SECTION_EDGE:
        reason = "the nearest plane has an opening beneath the trace or less than one height "
                 "beside it.";
        break;
    case CP_MEASURE_SECTION_BETWEEN:
        reason = "other copper is between the trace and its plane.";
        break;
    case CP_MEASURE_SECTION_MODEL:
        reason = "the cross-section is outside the range of the calculator.";
        break;
    case CP_MEASURE_SECTION_APART:
        reason = "the two planes have different materials between them, and no via connects them "
                 "near the trace.";
        break;
    case CP_MEASURE_SECTION_GOOD:
    default:
        break;
    }
    return reason;
}

/* ---- Parts without a valid cross-section -------------------------------------------------- */

/* The length of these parts for one trace, and the first of them. */
typedef struct {
    double length;
    size_t count;
    uint32_t first;
} Invalid;

static Invalid invalid_of(const CpMeasureField *field, uint32_t trace)
{
    Invalid invalid = {0.0, 0U, 0U};
    for (uint32_t i = 0U; i < field->count; ++i) {
        const CpMeasureSection *own = &field->sections[i];
        if (own->trace == trace && own->state != CP_MEASURE_SECTION_GOOD) {
            invalid.first = invalid.count == 0U ? i : invalid.first;
            invalid.length += own->length;
            invalid.count++;
        }
    }
    return invalid;
}

/* A trace that has not more than 1 mm of such parts is still complete: they are too short for an
 * effect below 5 GHz. */
static void add_invalid(CpMeasure *m, const CpMeasureTraces *traces)
{
    for (uint32_t i = 0U; i < traces->count; ++i) {
        const Invalid invalid = invalid_of(&m->field, i);
        if (invalid.length <= (double)SHORT) {
            continue;
        }
        cp_measure_skipped(m, invalid.count);
        say_length(m, invalid.length);
        cp_measure_say(m, " of ");
        cp_measure_say_net(m, traces->list[i].net);
        cp_measure_say(m, " have no value: ");
        cp_measure_say(m, reason_of(m->field.sections[invalid.first].state));
        place_section(m, invalid.first);
    }
}

/* ---- The rules ---------------------------------------------------------------------------- */

/* The impedance needs the thickness and the material of each layer. */
static bool stack_is_known(CpMeasure *m)
{
    bool known = m->stack.stated;
    for (uint32_t i = 0U; known && i < m->stack.sheet_count; ++i) {
        known = (bool)(m->stack.sheets[i].permittivity > 0.0);
    }
    if (!m->stack.stated) {
        cp_measure_incomplete(m, "The board file has no stackup, so the impedance is not known.");
    } else if (!known) {
        cp_measure_incomplete(m, "The stackup has a dielectric without epsilon_r, so the "
                                 "impedance is not known.");
    }
    return known;
}

/* The obligation has more than one net. */
static bool has_pair(CpMeasure *m, const CpMeasureTraces *traces)
{
    if (traces->count > 1U) {
        return true;
    }
    cp_measure_incomplete(m, "The obligation does not name the net beside ");
    cp_measure_say_net(m, traces->list[0].net);
    cp_measure_say(m, ", so there is no pair to compare.");
    return false;
}

static void answer(CpMeasure *m, const CpMeasureTraces *traces)
{
    Extremes all;
    solve_groups(m, &all);
    if (all.low == NULL || all.high == NULL) {
        cp_measure_examined(m, m->field.count);
        cp_measure_outside_model(m, "The impedance cannot be calculated: ");
        cp_measure_say(m, reason_of(m->field.sections[0].state));
        place_section(m, 0U);
        return;
    }
    size_t good = 0U;
    for (uint32_t i = 0U; i < m->field.count; ++i) {
        good += m->field.sections[i].state == CP_MEASURE_SECTION_GOOD ? 1U : 0U;
    }
    const double low = middle(all.smallest);
    const double high = middle(all.largest);
    const double error = fmax(all.smallest[1] - low, all.largest[1] - high);
    const CpMeasureRange range = {llround(low * (double)CP_OBL_SCALE),
                                  llround(high * (double)CP_OBL_SCALE),
                                  llround(ceil(error * (double)CP_OBL_SCALE)) + 1};
    cp_measure_examined(m, good);
    cp_measure_value(m, range);
    const uint32_t places[2] = {all.low->lowest, all.high->highest};
    if (places[0] == places[1]) {
        say_section(m, places[0], "The", (const double[2]){low, high});
    } else {
        say_section(m, places[0], "The smallest", (const double[2]){low, low});
        say_section(m, places[1], "The largest", (const double[2]){high, high});
    }
    cp_measure_say(m, "This is for signals of 200 MHz to 5 GHz.");
    place_section(m, places[0]);
    if (places[0] != places[1]) {
        place_section(m, places[1]);
    }
    add_invalid(m, traces);
}

void cp_measure_impedances(CpMeasure *m, bool pair)
{
    CpMeasureTraces traces;
    CpMeasureReference reference;
    if (!cp_measure_traces(m, &traces) || (pair && !has_pair(m, &traces))) {
        return;
    }
    for (uint32_t i = 0U; i < traces.count; ++i) {
        (void)cp_measure_net_routed(m, traces.list[i].net);
    }
    cp_measure_skip_areas(m, &traces);
    if (!stack_is_known(m) || !cp_measure_reference(m, &reference)
        || !cp_measure_walls_own(m, &traces) || !cp_measure_sections(m, &traces, pair)
        || !cp_measure_levels(m, &traces, &reference) || !make_groups(m)) {
        return;
    }
    if (m->field.count > 0U) {
        answer(m, &traces);
    } else if (pair) {
        cp_measure_say(m, "The two traces are parallel on no layer. "
                          "See pair.uncoupled_length.");
    }
}
