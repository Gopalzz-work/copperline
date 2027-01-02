#include "measure_current.h"
#include <math.h>

/* The current density and the temperature of the copper in the path of a current.
 *
 * The density of a branch is its current divided by the cross-section of its copper. The width
 * comes from the copper, and the thickness from the stackup in the board file. A current that
 * divides between branches needs the resistance of each branch. This check does not calculate
 * this. It gives two limits for the highest density, and both are always correct:
 *
 * - At least: all of the current goes through the smallest cross-section that divides the two
 *   ends. The density of one of its parts is not below the mean.
 * - At most: no branch has more than all of the current, also not the thinnest one.
 *
 * Without a second branch at the thinnest place, both limits are the same place. A place is thin
 * if its width times its thickness is small. So a wide track on an inner layer can be thinner
 * than a narrow one on the top. */

enum {
    /* A passage can be narrower than the narrowest one that was found by this error. */
    MARGIN = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM,
    ROUNDED = 10000 /* A density in a note has two decimals. */
};

/* Square nanometres in a square millimetre. */
static const double nm2_per_mm2 = 1e12;
/* A density above this is not real. It fits in int64_t. */
static const double most_density = 1e18;

/* All of the current in this cross-section, in square nanometres. */
static double density_in(const CpMeasureDensity *density, double section)
{
    return section > 0.0 ? fmin(density->current * nm2_per_mm2 / section, most_density)
                         : most_density;
}

/* ---- One net ------------------------------------------------------------------------------- */

/* With only a net, the current is on each path from pad to pad. */
static const CpMeasureTie *ways_of(const CpMeasure *m, const CpMeasureTie *tie)
{
    return m->passages.end_count > 2U ? NULL : tie;
}

static double thickness_at(const CpMeasure *m, const CpMeasureNeck *neck)
{
    return (double)m->stack.copper[neck->layer];
}

/* The largest thickness of these layers. */
static double most_thickness(const CpMeasure *m, uint32_t layers)
{
    int32_t most = 0;
    for (uint32_t i = 0U; i < m->stack.copper_count; ++i) {
        most = ((layers >> i) & 1U) != 0U && m->stack.copper[i] > most ? m->stack.copper[i] : most;
    }
    return (double)most;
}

/* Find the thinnest place of the way with the most copper, and that of all ways. */
static bool find_places(CpMeasure *m, const CpMeasureTie *tie, CpMeasureDensity *density)
{
    const CpMeasureTie *ways = ways_of(m, tie);
    CpMeasureWaysUse use = {0U, false};
    CpMeasureNeck branch;
    cp_measure_passage_neck(m, tie->passage, &density->necks[0]);
    if (!cp_measure_look_at_neck(m, density->net, &density->necks[0], &density->narrow[0])) {
        return false;
    }
    density->place_count = 1U;
    cp_measure_find_ways(m, ways);
    cp_measure_ways_use(m, density->net, ways, &use);
    density->holes = use.holes;
    density->margin = (double)MARGIN * most_thickness(m, use.layers
                                                      | (1U << density->necks[0].layer));
    const double least = (double)(density->narrow[0].width - density->narrow[0].error)
        * thickness_at(m, &density->necks[0]);
    if (!cp_measure_narrow_branch(m, ways, least - density->margin, &branch)) {
        return true;
    }
    density->necks[1] = density->necks[0];
    density->narrow[1] = density->narrow[0];
    density->necks[0] = branch;
    density->place_count = 2U;
    density->other = (bool)(ways == NULL);
    return cp_measure_look_at_neck(m, density->net, &branch, &density->narrow[0]);
}

/* Set the limits. The last place is on the way with the most copper, and the first one is the
 * thinnest of all. section is a cross-section with all of the current, or 0. */
static void set_limits(const CpMeasure *m, double section, CpMeasureDensity *density)
{
    const uint32_t last = density->place_count - 1U;
    const double copper = thickness_at(m, &density->necks[last]);
    const double alone = (double)density->narrow[last].width * copper;
    const double error = (double)density->narrow[last].error * copper + 2.0 * density->margin;
    density->margin += (double)density->narrow[0].error * thickness_at(m, &density->necks[0]);
    density->low = section > 0.0 ? density_in(density, section) : 0.0;
    density->high = density_in(density, (double)density->narrow[0].width
                                            * thickness_at(m, &density->necks[0])
                                            - density->margin);
    density->unsure = (bool)(last > 0U || !(section > 0.0) || section > alone + error);
    density->value = density_in(density, alone);
    density->low = fmin(density->low, density->value);
    density->high = fmax(density->high, density->value);
    density->found = true;
}

static bool measure_net(CpMeasure *m, uint32_t net, double current, CpMeasureDensity *density)
{
    const CpMeasureDensity empty = {.net = net, .current = current};
    CpGeomNet *geom = cp_measure_current_copper(m, net);
    *density = empty;
    if (geom == NULL || !cp_measure_current_sections(m, net, geom)) {
        return false;
    }
    const CpMeasureTie tie = *cp_measure_narrowest_tie(&m->passages);
    density->pads[0] = m->passages.ends[tie.one].pad;
    density->pads[1] = m->passages.ends[tie.two].pad;
    if (!find_places(m, &tie, density)) {
        return false;
    }
    set_limits(m, cp_measure_section(m, net, &tie), density);
    return true;
}

/* ---- All nets of the path ------------------------------------------------------------------- */

bool cp_measure_has_thickness(CpMeasure *m)
{
    bool known = m->stack.stated;
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_STACK);
    for (uint32_t i = 0U; i < m->stack.copper_count; ++i) {
        known = (bool)(known && m->stack.copper[i] > 0);
    }
    if (!known) {
        cp_measure_incomplete(m, "The board file does not give the thickness of each copper "
                                 "layer, and this rule needs it.");
    }
    return known;
}

double cp_measure_read_current(CpMeasure *m)
{
    const CpOblInput *input = cp_obl_input(m->set, m->item, CP_OBL_INPUT_CURRENT);
    if (input == NULL || input->value <= 0) {
        cp_measure_incomplete(m, "The obligation gives no current.");
        return 0.0;
    }
    return (double)input->value;
}

bool cp_measure_find_density(CpMeasure *m, CpMeasureDensity *worst)
{
    CpMeasureCurrentNets list;
    const CpMeasureDensity none = {.found = false};
    const double current = cp_measure_read_current(m);
    *worst = none;
    if (!(current > 0.0) || !cp_measure_has_thickness(m)) {
        return false;
    }
    cp_measure_current_nets(m, &list);
    for (uint32_t i = 0U; i < list.count; ++i) {
        CpMeasureDensity next;
        if (!measure_net(m, list.nets[i], current, &next)) {
            continue;
        }
        /* The highest density of all nets is not below the lower limit of each net. */
        const double low = fmax(next.low, worst->low);
        const bool holes = (bool)(next.holes || worst->holes);
        if (!worst->found || next.high > worst->high) {
            *worst = next;
        }
        worst->low = low;
        worst->unsure = (bool)(worst->unsure || low > worst->value);
        worst->holes = holes;
    }
    if (worst->unsure) {
        worst->value = 0.5 * (worst->low + worst->high);
    }
    return worst->found;
}

/* ---- The answer --------------------------------------------------------------------------- */

static void say_density(CpMeasure *m, double density)
{
    const double rounded = round(density / (double)ROUNDED) * (double)ROUNDED;
    cp_measure_say_value(m, (int64_t)rounded, " A/mm2");
}

/* One place of the current: "a width of 1 mm in a track of VIN on F.Cu". */
static void say_place(CpMeasure *m, const CpMeasureNeck *neck, const CpMeasureNarrowest *narrow)
{
    cp_measure_say(m, "a width of ");
    cp_measure_say_mm(m, narrow->width);
    if (neck->end != CP_BOARD_NONE) {
        cp_measure_say(m, " at the edge of a pad");
    } else if (narrow->object.kind != CP_BOARD_KIND_NONE) {
        cp_measure_say(m, " in ");
        cp_measure_say_object(m, narrow->object);
    }
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, neck->layer);
    cp_measure_say(m, " with ");
    cp_measure_say_mm(m, m->stack.copper[neck->layer]);
    cp_measure_say(m, " of copper");
}

static void say_worst(CpMeasure *m, const CpMeasureDensity *worst)
{
    cp_measure_say_net(m, worst->net);
    cp_measure_say(m, " carries ");
    cp_measure_say_value(m, (int64_t)worst->current, " A");
    if (worst->other) {
        cp_measure_say(m, " on each path between two pads");
    } else {
        cp_measure_say(m, " between ");
        cp_measure_say_object(m, worst->pads[0]);
        cp_measure_say(m, " and ");
        cp_measure_say_object(m, worst->pads[1]);
    }
    cp_measure_say(m, ". The smallest cross-section has ");
    say_place(m, &worst->necks[0], &worst->narrow[0]);
    cp_measure_say(m, ".");
    if (worst->unsure) {
        cp_measure_say(m, "The check does not calculate which part of the current goes through "
                          "this place. The highest density in the copper is ");
        if (worst->low > 0.0) {
            cp_measure_say(m, "at least ");
            say_density(m, worst->low);
            cp_measure_say(m, ", and ");
        }
        cp_measure_say(m, "at most ");
        say_density(m, worst->high);
    } else {
        cp_measure_say(m, "The density there is ");
        say_density(m, worst->value);
    }
    cp_measure_say(m, ".");
}

void cp_measure_density(CpMeasure *m)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    CpMeasureDensity worst;
    if (!cp_measure_find_density(m, &worst)) {
        return;
    }
    const int64_t value = (int64_t)round(worst.value);
    const double error = fmax(worst.high - worst.value, worst.value - worst.low);
    const CpMeasureRange range = {value, value, (int64_t)ceil(error) + 1};
    cp_measure_value(m, range);
    say_worst(m, &worst);
    for (uint32_t i = 0U; i < worst.place_count; ++i) {
        const CpMeasureNeck *neck = &worst.necks[i];
        const CpMeasurePlace place = {cp_measure_middle(neck->from, neck->to), neck->layer,
                                      worst.narrow[i].object, none};
        cp_measure_place(m, &place);
    }
    if (worst.holes) {
        cp_measure_incomplete(m, "The current also goes through holes to another layer. The "
                                 "board file does not give the thickness of their plating, so "
                                 "the check cannot calculate the density there.");
    }
}

/* ---- The temperature ------------------------------------------------------------------------- */

/* A calculation of the temperature needs the cooling of the board and the heat that it conducts.
 * Neither the board file nor the obligation gives them, and a guess would decide the result. So
 * the only certain answer is that nothing here is colder than the ambient temperature. */
void cp_measure_least_temperature(CpMeasure *m)
{
    const CpOblInput *ambient = cp_obl_input(m->set, m->item, CP_OBL_INPUT_AMBIENT);
    if (ambient == NULL) {
        cp_measure_incomplete(m, "The obligation gives no ambient temperature.");
        return;
    }
    const CpMeasureRange range = {ambient->value, ambient->value, 0};
    cp_measure_value(m, range);
    cp_measure_say(m, "The copper is not colder than the ambient temperature of ");
    cp_measure_say_value(m, ambient->value, " degC");
    cp_measure_incomplete(m, ". The check does not calculate how much hotter it is: this needs "
                             "the cooling of the two sides and the conductivity of the board, "
                             "and neither the board file nor the obligation gives them.");
}

void cp_measure_copper_temperature(CpMeasure *m)
{
    CpMeasureCurrentNets list;
    cp_measure_current_nets(m, &list);
    if (!(cp_measure_read_current(m) > 0.0) || list.count == 0U) {
        return;
    }
    for (uint32_t i = 0U; i < list.count; ++i) {
        cp_measure_reads_net(m, list.nets[i]);
    }
    cp_measure_examined(m, list.count);
    cp_measure_least_temperature(m);
}
