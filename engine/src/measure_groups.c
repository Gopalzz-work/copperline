#include "measure_return.h"
#include <math.h>
#include "geom_math.h"
#include "text.h"

/* CP_OBL_IMPEDANCE_SINGLE and _DIFFERENTIAL: the smallest and the largest impedance of all
 * cross-sections of a trace or pair. */

enum {
    MICROMETRE = 1000,
    ROUNDING = 10,
    SHORT = 1000000 /* 1/30 of a wavelength at 5 GHz. */
};

/* ---- Groups of equal cross-sections ------------------------------------------------------- */

static bool same_key(const CpMeasureSection *one, const CpMeasureSection *two)
{
    return (bool)(one->layer == two->layer && one->lower == two->lower
                  && one->close == two->close && one->far == two->far
                  && one->narrow == two->narrow && one->wide == two->wide
                  && one->bare == two->bare);
}

static CpMeasureGroup *group_of(CpMeasure *m, uint32_t section)
{
    CpMeasureField *field = &m->field;
    const CpMeasureSection *own = &field->sections[section];
    for (uint32_t i = 0U; i < field->group_count; ++i) {
        if (same_key(&field->groups[i].key, own)) {
            return &field->groups[i];
        }
    }
    if (field->group_count >= (uint32_t)CP_MEASURE_GROUPS) {
        cp_measure_incomplete(m, "The traces have more than 64 different cross-sections.");
        return NULL;
    }
    const CpMeasureGroup group = {.key = *own, .beside_least = own->beside,
                                  .ground_most = own->ground, .gap_least = own->gap,
                                  .gap_most = own->gap, .edge_most = own->edge, .low = section,
                                  .high = section};
    field->groups[field->group_count] = group;
    field->group_count++;
    return &field->groups[field->group_count - 1U];
}

/* The gap of a pair comes from rounded points. */
static int32_t whole_gap(const CpMeasureSection *section)
{
    return (section->gap + (int32_t)ROUNDING) / (int32_t)MICROMETRE;
}

/* The impedance grows with each gap. */
static bool is_lower(const CpMeasureSection *one, const CpMeasureSection *two)
{
    const int32_t first = whole_gap(one);
    const int32_t second = whole_gap(two);
    return (bool)(first < second || (first == second && one->ground < two->ground));
}

static bool is_higher(const CpMeasureSection *one, const CpMeasureSection *two)
{
    const int32_t first = whole_gap(one);
    const int32_t second = whole_gap(two);
    return (bool)(first > second || (first == second && one->beside > two->beside));
}

static bool make_groups(CpMeasure *m)
{
    CpMeasureField *field = &m->field;
    field->group_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const CpMeasureSection *own = &field->sections[i];
        if (own->state != CP_MEASURE_SECTION_GOOD) {
            continue;
        }
        CpMeasureGroup *group = group_of(m, i);
        if (group == NULL) {
            return false;
        }
        group->beside_least = fmin(group->beside_least, own->beside);
        group->ground_most = fmax(group->ground_most, own->ground);
        group->edge_most = fmax(group->edge_most, own->edge);
        group->gap_least = own->gap < group->gap_least ? own->gap : group->gap_least;
        group->gap_most = own->gap > group->gap_most ? own->gap : group->gap_most;
        group->low = is_lower(own, &field->sections[group->low]) ? i : group->low;
        group->high = is_higher(own, &field->sections[group->high]) ? i : group->high;
    }
    return true;
}

/* A group that the calculator refuses. */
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
        if (!cp_measure_group_solve(m, group)) {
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

/* One end of the range, with its cross-section. */
static void say_section(CpMeasure *m, uint32_t section, const char *name, double impedance)
{
    const CpMeasureSection *own = &m->field.sections[section];
    cp_measure_say(m, name);
    cp_measure_say(m, " impedance is ");
    say_ohm(m, impedance);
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

/* Each net has the other net of its pair. */
static bool has_pairs(CpMeasure *m, const CpMeasureTraces *traces)
{
    bool pairs = true;
    for (uint32_t i = 0U; pairs && i < traces->count; ++i) {
        pairs = (bool)(traces->list[i].pair[0] != CP_BOARD_NONE);
        if (!pairs) {
            cp_measure_incomplete(m, "The obligation does not name the net beside ");
            cp_measure_say_net(m, traces->list[i].net);
            cp_measure_say(m, ", so there is no pair to compare.");
        }
    }
    return pairs;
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
    if (all.low->low == all.high->high) {
        say_section(m, all.low->low, "The", low);
    } else {
        say_section(m, all.low->low, "The smallest", low);
        say_section(m, all.high->high, "The largest", high);
    }
    cp_measure_say(m, "This is for signals of 200 MHz to 5 GHz.");
    place_section(m, all.low->low);
    if (all.low->low != all.high->high) {
        place_section(m, all.high->high);
    }
    add_invalid(m, traces);
}

void cp_measure_impedances(CpMeasure *m, bool pair)
{
    CpMeasureTraces traces;
    CpMeasureReference reference;
    if (!cp_measure_traces(m, &traces) || (pair && !has_pairs(m, &traces))) {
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
