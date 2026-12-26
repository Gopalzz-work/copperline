#include "measure_return.h"
#include <math.h>
#include "geom_math.h"

/* The copper beneath, above and beside each cross-section of a trace.
 *
 * Lines across the trace on each layer find the openings of the planes and the other copper.
 * What is shorter than about 1 mm along the trace has no effect: see measure_window.c. */

enum {
    /* A line that only touches a round hole can have such an opening: see measure_crossing.c. */
    SHORT = 25000,
    MANY = 1000000, /* All openings along a trace. */
    /* The lines along the trace are not farther apart. The smallest clearance hole is larger. */
    LINES_APART = 200000,
    LINES_MORE = 62
};

/* In heights of the trace above its plane. Farther away, an edge adds 0.3 % or less, and other
 * copper changes the impedance by 0.2 % or less. */
static const double edge_reach = 10.0;
static const double beside_reach = 5.0;
/* Nearer than one height, the calculator has no meaning. */
static const double edge_least = 1.0;

/* ---- Lists with one number for each section ----------------------------------------------- */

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
    const double middle = reach + section->reach[0];
    if (open->end - open->begin < (double)SHORT) {
        return;
    }
    const double left = open->end <= middle ? middle - open->end : -1.0;
    const double right = open->begin >= middle ? open->begin - middle : -1.0;
    if (left < 0.0 && right < 0.0) {
        field->sides[0][open->track] = -1.0;
        field->sides[1][open->track] = -1.0;
    } else if (left >= 0.0) {
        field->sides[0][open->track] = fmin(field->sides[0][open->track],
                                            fmax(left - section->reach[0], 0.0));
    } else {
        field->sides[1][open->track] = fmin(field->sides[1][open->track],
                                            fmax(right - section->reach[1], 0.0));
    }
}

/* The distance from the middle of the trace to line number of count beneath it. */
static double place_of(const CpMeasureSection *section, uint32_t number, uint32_t count)
{
    return -section->reach[0]
        + (section->reach[0] + section->reach[1]) * (double)number / (double)(count - 1U);
}

/* Add the part of the trace that this section stands for, on a line beside its middle. */
static bool add_along(CpMeasure *m, uint32_t number, const CpMeasureLevel *level, double aside)
{
    const CpMeasureSection *section = &m->field.sections[number];
    CpMeasureSection along = *section;
    along.at = across(section, aside);
    along.x = section->y;
    along.y = -section->x;
    const CpMeasureOpen open = {.track = number, .trace = section->trace, .plane = level->plane,
                                .from = across(&along, section->shift - section->length / 2.0),
                                .to = across(&along, section->shift + section->length / 2.0),
                                .end = section->length};
    return cp_measure_open_add(m, &open);
}

/* Find the open part of each section on one line. sides[2] and sides[3] have its start and its end. */
static bool open_line(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                      const CpMeasureLevel *level, const uint32_t line[2])
{
    CpMeasureField *field = &m->field;
    m->opens.count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const CpMeasureSection *section = &field->sections[i];
        if (is_wanted(section, layer)
            && !add_along(m, i, level, place_of(section, line[0], line[1]))) {
            return false;
        }
    }
    m->opens.every = true;
    const bool good = cp_measure_opens_cut(m, traces, level->plane, 0U);
    m->opens.every = false;
    for (uint32_t i = 0U; good && i < m->opens.count; ++i) {
        const CpMeasureOpen *part = &m->opens.list[i];
        field->sides[2][part->track] = fmin(field->sides[2][part->track], part->begin);
        field->sides[3][part->track] = fmax(field->sides[3][part->track], part->end);
    }
    return good;
}

/* The lines across the trace can miss a narrow opening, and one clearance hole is too short for them.
 * So this measures along the trace where the plane is open beneath any part of its width, also in the
 * clearance holes of other nets. If this is longer than 1 mm together, each section with a part of it
 * has no plane. */
static bool find_many(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                      const CpMeasureLevel *level)
{
    CpMeasureField *field = &m->field;
    double open[CP_MEASURE_TRACES] = {0.0};
    double wide = 0.0;
    fill(field, field->sides[2], HUGE_VAL);
    fill(field, field->sides[3], 0.0);
    for (uint32_t i = 0U; i < field->count; ++i) {
        const CpMeasureSection *section = &field->sections[i];
        wide = is_wanted(section, layer) ? fmax(wide, section->reach[0] + section->reach[1]) : wide;
    }
    const uint32_t lines = 2U + (uint32_t)fmin(wide / (double)LINES_APART, (double)LINES_MORE);
    for (uint32_t i = 0U; i < lines; ++i) {
        if (!open_line(m, traces, layer, level, (const uint32_t[2]){i, lines})) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        open[field->sections[i].trace] += fmax(field->sides[3][i] - field->sides[2][i], 0.0);
    }
    for (uint32_t i = 0U; i < field->count; ++i) {
        if (field->sides[3][i] > field->sides[2][i]
            && open[field->sections[i].trace] > (double)MANY) {
            field->sides[0][i] = -1.0;
            field->sides[1][i] = -1.0;
        }
    }
    return true;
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
        const double from = reach + section->reach[0];
        const double to = reach + section->reach[1];
        const CpMeasureOpen open = {.track = i, .trace = section->trace, .plane = level->plane,
                                    .from = across(section, -from), .to = across(section, to),
                                    .end = from + to};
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
    double *const lists[2] = {field->sides[0], field->sides[1]};
    cp_measure_drop_short(field, lists, reach);
    return find_many(m, traces, layer, level);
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

/* The index has no outline of a text on copper, so the rays cannot find it. The first layer is that
 * of the trace, and the second one is that of the text. */
static void look_for_text(CpMeasure *m, const uint32_t layers[2], double reach)
{
    const CpBoardLayerSet other = cp_measure_layer_set(1U << layers[1]);
    bool found = false;
    for (uint32_t i = 0U; !found && !m->field.text && i < m->field.own_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        const CpBoardBox box = cp_measure_larger_box(wall->box, (int64_t)ceil(reach));
        if (wall->ref.kind == CP_BOARD_KIND_TRACK && wall->layer == layers[0]) {
            cp_measure_reads_area(m, other, box);
            found = cp_measure_text_near(m, other, box);
        }
    }
    if (found) {
        m->field.text = true;
        m->unknown |= (unsigned)CP_MEASURE_STRANGE_TEXT;
        cp_measure_incomplete(m, "A text or another drawing on ");
        cp_measure_say_layer(m, (CpBoardLayer)layers[1]);
        cp_measure_say(m, " is possibly near the trace. Its copper has no outline here, so this "
                          "check does not include it.");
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
    fill(field, field->sides[1], HUGE_VAL);
    look_for_text(m, (const uint32_t[2]){layer, other}, more);
    field->ray_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        if (is_wanted(&field->sections[i], layer)) {
            add_ray(field, i, -field->sections[i].reach[0] - more,
                    field->sections[i].reach[1] + more);
        }
    }
    if (!cp_measure_rays(m, traces, &level)) {
        return false;
    }
    for (uint32_t i = 0U; i < field->ray_count; ++i) {
        field->sides[0][field->rays[i].section] = field->rays[i].hit;
        field->sides[1][field->rays[i].section] = field->rays[i].hit;
    }
    double *const lists[2] = {field->sides[0], field->sides[1]};
    cp_measure_drop_short(field, lists, HUGE_VAL);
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

/* All insulation between the two layers has one permittivity. */
static bool is_uniform(const CpMeasureStack *stack, uint32_t one, uint32_t two)
{
    const uint32_t first = one < two ? one : two;
    const uint32_t last = one < two ? two : one;
    double least = HUGE_VAL;
    double most = 0.0;
    for (uint32_t i = 0U; i < stack->sheet_count; ++i) {
        if (stack->sheets[i].above >= first && stack->sheets[i].above < last) {
            least = fmin(least, stack->sheets[i].permittivity);
            most = fmax(most, stack->sheets[i].permittivity);
        }
    }
    return (bool)(most - least < 1e-6);
}

/* With two materials, the calculation is only valid if both planes have the same potential. Else a
 * wave between the planes takes a part of the signal, and the impedance can differ by 20 % or more.
 * So a section between two planes without a common via near it has no value. */
static bool check_planes(CpMeasure *m, uint32_t layer)
{
    CpMeasureField *field = &m->field;
    for (uint32_t other = 0U; other < m->index->copper_count; ++other) {
        uint32_t lower = CP_BOARD_NONE;
        for (uint32_t i = 0U; i < field->count; ++i) {
            lower = is_wanted(&field->sections[i], layer) && field->sections[i].far == other
                ? field->sections[i].lower : lower;
        }
        if (lower == CP_BOARD_NONE || is_uniform(&m->stack, lower, other)) {
            continue;
        }
        fill(field, field->sides[0], 0.0);
        if (!cp_measure_planes_joined(m, (const uint32_t[2]){lower, other}, field->sides[0])) {
            return false;
        }
        for (uint32_t i = 0U; i < field->count; ++i) {
            CpMeasureSection *section = &field->sections[i];
            section->state = is_wanted(section, layer) && section->far == other
                    && !(field->sides[0][i] > 0.0) ? CP_MEASURE_SECTION_APART : section->state;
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
    look_for_text(m, (const uint32_t[2]){layer, layer}, reach);
    field->ray_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const double *edges = field->sections[i].reach;
        if (is_wanted(&field->sections[i], layer)) {
            add_ray(field, i, -edges[0], -edges[0] - reach);
            add_ray(field, i, edges[1], edges[1] + reach);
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
    double *const nearest[2] = {field->sides[0], field->sides[1]};
    double *const grounds[2] = {field->sides[2], field->sides[3]};
    cp_measure_drop_short(field, nearest, HUGE_VAL);
    cp_measure_drop_short(field, grounds, HUGE_VAL);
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
    m->field.text = false;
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
                || !find_far(m, traces, i, reference) || !check_planes(m, i)
                || !find_beside(m, traces, i, plane))) {
            return false;
        }
    }
    return true;
}
