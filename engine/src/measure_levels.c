#include "measure_return.h"
#include <math.h>
#include "geom_math.h"

/* The copper beneath, above and beside each cross-section of a trace.
 *
 * Lines across the trace on each layer find the openings of the planes and the other copper.
 * What is beside the trace for less than three sections has no effect: it is shorter than
 * about 1 mm, which is 1/30 of a wavelength at 5 GHz in the board. */

enum {
    WINDOW = 3,
    /* A line that only touches a round hole can have such an opening: see measure_crossing.c. */
    SHORT = 25000
};

/* In heights of the trace above its plane. Farther away, an edge adds 0.3 % or less, and other
 * copper changes the impedance by 0.2 % or less. */
static const double edge_reach = 10.0;
static const double beside_reach = 5.0;
/* Nearer than one height, the calculator has no meaning. */
static const double edge_least = 1.0;

/* ---- Lists with one number for each section ----------------------------------------------- */

/* The sections of one track. */
typedef struct {
    uint32_t first;
    uint32_t end;
} Run;

static Run run_from(const CpMeasureField *field, uint32_t first)
{
    Run run = {first, first + 1U};
    while (run.end < field->count
           && field->sections[run.end].track == field->sections[first].track) {
        run.end++;
    }
    return run;
}

/* The largest of some values. */
static double most_of(const double *values, uint32_t first, uint32_t count)
{
    double most = values[first];
    for (uint32_t i = 1U; i < count; ++i) {
        most = fmax(most, values[first + i]);
    }
    return most;
}

/* The value of a section without the small values that fewer than three sections of the track
 * have, one after the other: each of them is in a group of three with a larger value. */
static double value_at(const double *values, Run run, uint32_t section)
{
    const uint32_t count = run.end - run.first;
    const uint32_t size = count < (uint32_t)WINDOW ? count : (uint32_t)WINDOW;
    uint32_t first = section - run.first < size ? run.first : section - size + 1U;
    double value = most_of(values, first, size);
    for (++first; first <= section && first + size <= run.end; ++first) {
        value = fmin(value, most_of(values, first, size));
    }
    return value;
}

static void drop_short(CpMeasureField *field, double *values)
{
    Run run = {0U, 0U};
    for (uint32_t i = 0U; i < field->count; ++i) {
        field->saved[i] = values[i];
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        run = i >= run.end ? run_from(field, i) : run;
        values[i] = value_at(field->saved, run, i);
    }
}

static void fill(CpMeasureField *field, double *values, double value)
{
    for (uint32_t i = 0U; i < field->count; ++i) {
        values[i] = value;
    }
}

/* ---- The openings of a plane -------------------------------------------------------------- */

static CpBoardPoint across(const CpMeasureSection *section, double distance)
{
    const CpBoardPoint point = {
        (int32_t)cp_geom_round((double)section->at.x + section->x * distance),
        (int32_t)cp_geom_round((double)section->at.y + section->y * distance)};
    return point;
}

/* The sections that a step looks at: those on one layer that are still valid. */
static bool is_wanted(const CpMeasureSection *section, uint32_t layer)
{
    return (bool)(section->layer == layer && section->state == CP_MEASURE_SECTION_GOOD);
}

/* The free distance of the plane from the outer edge of the trace on each side, or a number
 * below 0 if the plane has an opening beneath the middle. */
static void add_opening(CpMeasureField *field, const CpMeasureOpen *open, double reach)
{
    const CpMeasureSection *section = &field->sections[open->track];
    const double middle = reach + section->half;
    if (open->end - open->begin < (double)SHORT) {
        return;
    }
    const double left = open->end <= middle ? middle - open->end : -1.0 - section->half;
    const double right = open->begin >= middle ? open->begin - middle : -1.0 - section->half;
    if (left < 0.0 && right < 0.0) {
        field->sides[0][open->track] = -1.0;
        field->sides[1][open->track] = -1.0;
    } else if (left >= 0.0) {
        field->sides[0][open->track] = fmin(field->sides[0][open->track],
                                            fmax(left - section->half, 0.0));
    } else {
        field->sides[1][open->track] = fmin(field->sides[1][open->track],
                                            fmax(right - section->half, 0.0));
    }
}

/* Find these distances up to ten heights for the plane on one layer. */
static bool find_sides(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                       const CpMeasureLevel *level)
{
    CpMeasureField *field = &m->field;
    const double reach = edge_reach
        * (double)cp_measure_stack_between(&m->stack, layer, level->plane);
    fill(field, field->sides[0], reach);
    fill(field, field->sides[1], reach);
    m->opens.count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const CpMeasureSection *section = &field->sections[i];
        const double half = reach + section->half;
        const CpMeasureOpen open = {.track = i, .trace = section->trace, .plane = level->plane,
                                    .from = across(section, -half), .to = across(section, half),
                                    .end = 2.0 * half};
        if (is_wanted(section, layer) && !cp_measure_open_add(m, &open)) {
            return false;
        }
    }
    if (!cp_measure_opens_cut(m, traces, level->plane, 0U)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->opens.count; ++i) {
        add_opening(field, &m->opens.list[i], reach);
    }
    drop_short(field, field->sides[0]);
    drop_short(field, field->sides[1]);
    return true;
}

/* The part that the edges of a plane add to the impedance. The numbers are above all results of
 * a separate calculation with line charges, for 10 traces of 0.1 to 10 heights and edges at 1 to
 * 10 heights: for example 13.5 % for two edges at one height, and 0.3 % for two at ten heights.
 * A thick trace has its field higher above the plane. */
static double edge_effect(double left, double right)
{
    const double nearest = 0.042 * pow(fmin(left, right), -1.35);
    const double both = 0.112 * pow(left * right, -0.675);
    return fmax(nearest, fmin(both, nearest + 0.19 / (left * right)));
}

/* The height of the field, for the edges. */
static double field_height(const CpMeasure *m, uint32_t layer, uint32_t plane)
{
    return (double)cp_measure_stack_between(&m->stack, layer, plane)
        + 0.7 * (double)m->stack.copper[layer];
}

/* ---- The planes --------------------------------------------------------------------------- */

static uint32_t lowest_bit(uint32_t bits)
{
    uint32_t bit = 0U;
    while (bit < 32U && ((bits >> bit) & 1U) == 0U) {
        bit++;
    }
    return bit;
}

/* The nearest plane layer. */
static bool find_lower(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                       uint32_t plane)
{
    CpMeasureField *field = &m->field;
    const CpMeasureLevel level = {plane, plane};
    const double height = (double)cp_measure_stack_between(&m->stack, layer, plane);
    if (!find_sides(m, traces, layer, &level)) {
        return false;
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        CpMeasureSection *section = &field->sections[i];
        if (!is_wanted(section, layer)) {
            continue;
        }
        section->lower = plane;
        if (fmin(field->sides[0][i], field->sides[1][i]) < edge_least * height) {
            section->state = CP_MEASURE_SECTION_EDGE;
        } else {
            section->edge = edge_effect(field->sides[0][i] / field_height(m, layer, plane),
                                        field->sides[1][i] / field_height(m, layer, plane));
        }
    }
    return true;
}

/* A line across the section, to the nearest copper from one side to the other. */
static void add_ray(CpMeasureField *field, uint32_t section, double from, double to)
{
    const CpMeasureSection *own = &field->sections[section];
    const double sign = to >= from ? 1.0 : -1.0;
    const CpMeasureRay ray = {.section = section, .from = across(own, from), .x = sign * own->x,
                              .y = sign * own->y, .reach = fabs(to - from), .hit = HUGE_VAL,
                              .ground = HUGE_VAL};
    if (field->ray_count < (uint32_t)CP_MEASURE_RAYS) {
        field->rays[field->ray_count] = ray;
        field->ray_count++;
    }
}

/* Look for any copper on a layer that is not a plane, not farther from the trace than the layer
 * itself. The result is in the first list: the distance, or HUGE_VAL without copper. */
static bool find_copper(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                        uint32_t other)
{
    CpMeasureField *field = &m->field;
    const CpMeasureLevel level = {other, CP_BOARD_NONE};
    const double more = (double)cp_measure_stack_between(&m->stack, layer, other);
    fill(field, field->sides[0], HUGE_VAL);
    field->ray_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        if (is_wanted(&field->sections[i], layer)) {
            const double half = field->sections[i].half + more;
            add_ray(field, i, -half, half);
        }
    }
    if (!cp_measure_rays(m, traces, &level)) {
        return false;
    }
    for (uint32_t i = 0U; i < field->ray_count; ++i) {
        field->sides[0][field->rays[i].section] = field->rays[i].hit;
    }
    drop_short(field, field->sides[0]);
    return true;
}

/* Copper between the trace and its plane. */
static bool find_between(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                         uint32_t plane)
{
    CpMeasureField *field = &m->field;
    const uint32_t first = layer < plane ? layer : plane;
    const uint32_t last = layer < plane ? plane : layer;
    for (uint32_t other = first + 1U; other < last; ++other) {
        if (!find_copper(m, traces, layer, other)) {
            return false;
        }
        for (uint32_t i = 0U; i < field->count; ++i) {
            const bool hit = (bool)(is_wanted(&field->sections[i], layer)
                                    && field->sides[0][i] < HUGE_VAL);
            field->sections[i].state = hit ? CP_MEASURE_SECTION_BETWEEN : field->sections[i].state;
        }
    }
    return true;
}

/* A complete plane on the other side of the trace. It has only a part of the return current,
 * so its edges have only this part of their effect. */
static bool try_far(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer, uint32_t other)
{
    CpMeasureField *field = &m->field;
    const CpMeasureLevel level = {other, other};
    const double height = (double)cp_measure_stack_between(&m->stack, layer, other);
    if (!find_sides(m, traces, layer, &level)) {
        return false;
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        CpMeasureSection *section = &field->sections[i];
        if (!is_wanted(section, layer) || section->far != CP_BOARD_NONE) {
            continue;
        }
        const double near = (double)cp_measure_stack_between(&m->stack, layer, section->lower);
        section->close = section->close == CP_BOARD_NONE ? other : section->close;
        if (fmin(field->sides[0][i], field->sides[1][i]) >= edge_least * height) {
            section->far = other;
            section->edge += edge_effect(field->sides[0][i] / field_height(m, layer, other),
                                         field->sides[1][i] / field_height(m, layer, other))
                * near / (near + height);
        }
    }
    return true;
}

static bool try_close(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                      uint32_t other)
{
    CpMeasureField *field = &m->field;
    if (!find_copper(m, traces, layer, other)) {
        return false;
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        CpMeasureSection *section = &field->sections[i];
        if (is_wanted(section, layer) && section->far == CP_BOARD_NONE
            && section->close == CP_BOARD_NONE && field->sides[0][i] < HUGE_VAL) {
            section->close = other;
        }
    }
    return true;
}

/* A section has no complete plane on this side yet. */
static bool needs_far(const CpMeasureField *field, uint32_t layer)
{
    bool needs = false;
    for (uint32_t i = 0U; !needs && i < field->count; ++i) {
        needs = (bool)(is_wanted(&field->sections[i], layer)
                       && field->sections[i].far == CP_BOARD_NONE);
    }
    return needs;
}

/* The copper on the side of an inner trace that is away from its nearest plane, from the trace
 * to the outside. */
static bool find_far(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                     const CpMeasureReference *reference)
{
    const bool up = (bool)(lowest_bit(reference->near[layer]) > layer);
    const uint32_t count = up ? layer : m->index->copper_count - layer - 1U;
    for (uint32_t i = 1U; i <= count && needs_far(&m->field, layer); ++i) {
        const uint32_t other = up ? layer - i : layer + i;
        const bool good = (reference->planes & (1U << other)) != 0U
            ? try_far(m, traces, layer, other) : try_close(m, traces, layer, other);
        if (!good) {
            return false;
        }
    }
    return true;
}

/* ---- Beside the trace --------------------------------------------------------------------- */

static bool find_beside(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                        uint32_t plane)
{
    CpMeasureField *field = &m->field;
    const CpMeasureLevel level = {layer, plane};
    const double reach = beside_reach * (double)cp_measure_stack_between(&m->stack, layer, plane);
    for (uint32_t i = 0U; i < 4U; ++i) {
        fill(field, field->sides[i], HUGE_VAL);
    }
    field->ray_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const double half = field->sections[i].half;
        if (is_wanted(&field->sections[i], layer)) {
            add_ray(field, i, -half, -half - reach);
            add_ray(field, i, half, half + reach);
        }
    }
    if (!cp_measure_rays(m, traces, &level)) {
        return false;
    }
    for (uint32_t i = 0U; i < field->ray_count; ++i) {
        const CpMeasureRay *ray = &field->rays[i];
        field->sides[i % 2U][ray->section] = ray->hit;
        field->sides[2U + i % 2U][ray->section] = ray->ground;
    }
    for (uint32_t i = 0U; i < 4U; ++i) {
        drop_short(field, field->sides[i]);
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        if (is_wanted(&field->sections[i], layer)) {
            field->sections[i].beside = fmin(field->sides[0][i], field->sides[1][i]);
            field->sections[i].ground = fmax(field->sides[2][i], field->sides[3][i]);
        }
    }
    return true;
}

/* ---- All layers --------------------------------------------------------------------------- */

/* The layers that this check reads for the traces on one layer, without the planes. */
static uint32_t layers_to_read(const CpMeasure *m, const CpMeasureReference *reference,
                               uint32_t layer)
{
    const uint32_t all = m->index->copper_count >= 32U ? UINT32_MAX
                                                       : (1U << m->index->copper_count) - 1U;
    return (all & ~reference->planes) | (1U << layer);
}

/* The layers of the sections, and the largest distance of copper that has an effect. */
static uint32_t find_layers(CpMeasure *m, const CpMeasureReference *reference, int64_t *margin)
{
    uint32_t layers = 0U;
    *margin = 0;
    for (uint32_t i = 0U; i < m->field.count; ++i) {
        CpMeasureSection *section = &m->field.sections[i];
        const uint32_t near = reference->near[section->layer];
        if (near == 0U) {
            section->state = CP_MEASURE_SECTION_NO_PLANE;
        } else if ((layers & (1U << section->layer)) == 0U) {
            const int64_t height = cp_measure_stack_between(&m->stack, section->layer,
                                                            lowest_bit(near));
            const int64_t more = (int64_t)(beside_reach * (double)height);
            const int64_t depth = cp_measure_stack_between(&m->stack, 0U,
                                                           m->index->copper_count - 1U);
            layers |= 1U << section->layer;
            *margin = more > *margin ? more : *margin;
            *margin = depth > *margin ? depth : *margin;
        }
    }
    return layers;
}

bool cp_measure_levels(CpMeasure *m, const CpMeasureTraces *traces,
                       const CpMeasureReference *reference)
{
    int64_t margin = 0;
    uint32_t wanted = 0U;
    const uint32_t layers = find_layers(m, reference, &margin);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        wanted |= (layers & (1U << i)) != 0U ? layers_to_read(m, reference, i) : 0U;
    }
    if (!cp_measure_walls_near(m, traces, wanted, margin)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const uint32_t plane = lowest_bit(reference->near[i]);
        if ((layers & (1U << i)) != 0U
            && (!find_lower(m, traces, i, plane) || !find_between(m, traces, i, plane)
                || !find_far(m, traces, i, reference) || !find_beside(m, traces, i, plane))) {
            return false;
        }
    }
    return true;
}
