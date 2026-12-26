#include "measure_return.h"
#include <math.h>
#include <stdlib.h>
#include "text.h"

/* The impedance of a group of cross-sections, from calc_field.h.
 *
 * Not all of a cross-section is known. So each group has two: one with everything that makes the
 * impedance lower, and one with everything that makes it higher. The calculator needs about
 * 50 ms for a cross-section, so a store keeps each result. */

enum {
    LOWER = 0,
    HIGHER = 1,
    ROUNDING = 10,    /* The gaps are from rounded points. */
    MICROMETRE = 1000,
    HASH_MIX = 32
};

static const double frequency_low = 200e6;
static const double frequency_high = 5e9;
/* The mask of most boards has a permittivity of 3.3 to 3.8. */
static const double mask_permittivity[2] = {4.0, 3.0};
/* Ground copper with a via at 3 mm changes the impedance by about this part at 5 GHz: it is 5 %
 * at 10 GHz with a via at 5 mm, and grows with the square of both. */
static const double via_effect = 0.005;
/* Copper beside the trace that is farther away than five heights. */
static const double far_effect = 0.002;

/* ---- The layers --------------------------------------------------------------------------- */

/* Add a layer, or make the last one thicker if the material is the same. */
static bool add_layer(CpFieldLayer *layers, size_t *count, CpFieldLayer layer)
{
    CpFieldLayer *last = *count > 0U ? &layers[*count - 1U] : NULL;
    if (last != NULL && fabs(last->permittivity - layer.permittivity) < 1e-9
        && last->thickness_nm <= INT32_MAX - layer.thickness_nm) {
        last->thickness_nm += layer.thickness_nm;
        return true;
    }
    if (*count >= (size_t)CP_FIELD_LAYER_CAP) {
        return false;
    }
    layers[*count] = layer;
    *count += 1U;
    return true;
}

/* The insulation from one copper layer to the next one, in this order. */
static bool add_sheets(const CpMeasureStack *stack, CpMeasureLevel step, CpFieldLayer *layers,
                       size_t *count)
{
    const uint32_t above = step.layer < step.plane ? step.layer : step.plane;
    for (uint32_t i = 0U; i < stack->sheet_count; ++i) {
        const uint32_t place = step.layer < step.plane ? i : stack->sheet_count - 1U - i;
        const CpMeasureSheet *sheet = &stack->sheets[place];
        const CpFieldLayer layer = {sheet->thickness, sheet->permittivity};
        if (sheet->above == above && !add_layer(layers, count, layer)) {
            return false;
        }
    }
    return true;
}

/* The permittivity of the sheet beside a copper layer, on the side of the layer next. */
static double sheet_at(const CpMeasureStack *stack, uint32_t layer, uint32_t next)
{
    double permittivity = 0.0;
    for (uint32_t i = 0U; i < stack->sheet_count; ++i) {
        const CpMeasureSheet *sheet = &stack->sheets[i];
        const bool below = (bool)(next > layer && sheet->above == layer);
        const bool above = (bool)(next < layer && sheet->above == next);
        if (above || (below && !(permittivity > 0.0))) {
            permittivity = sheet->permittivity;
        }
    }
    return permittivity;
}

/* The resin beside the copper of a layer comes from the sheet above it or below it. */
static double resin_at(int side, const CpMeasureStack *stack, uint32_t layer)
{
    const double one = sheet_at(stack, layer, layer - 1U);
    const double two = sheet_at(stack, layer, layer + 1U);
    return side == LOWER ? fmax(one, two) : fmin(one, two);
}

/* All layers from the trace to another copper layer. A copper layer between them has no copper
 * here, so resin fills it. */
static bool add_way(const CpMeasureStack *stack, CpMeasureLevel way, int side,
                    CpFieldLayer *layers, size_t *count)
{
    uint32_t layer = way.layer;
    bool fits = true;
    while (fits && layer != way.plane) {
        const uint32_t next = way.plane > layer ? layer + 1U : layer - 1U;
        const CpMeasureLevel step = {layer, next};
        fits = add_sheets(stack, step, layers, count);
        if (fits && next != way.plane) {
            const CpFieldLayer resin = {stack->copper[next], resin_at(side, stack, next)};
            fits = add_layer(layers, count, resin);
        }
        layer = next;
    }
    return fits;
}

/* ---- One cross-section -------------------------------------------------------------------- */

/* The distances of a cross-section. A distance of HUGE_VAL is no copper. */
typedef struct {
    int32_t width;
    int32_t gap;
    double beside;
} Gaps;

static CpMeasureSheet mask_of(int side, const CpMeasureStack *stack, uint32_t layer)
{
    CpMeasureSheet mask = stack->mask[layer == 0U ? 0 : 1];
    mask.permittivity = mask.permittivity > 0.0 ? mask.permittivity : mask_permittivity[side];
    return mask;
}

/* What is above the trace: the mask of an outer trace, or the layers to the next plane or to the
 * outside. */
static bool set_upper(const CpMeasureStack *stack, const CpMeasureSection *key, int side,
                      CpFieldTrace *trace)
{
    const uint32_t last = stack->copper_count - 1U;
    const uint32_t outer = key->lower > key->layer ? 0U : last;
    if (key->layer == 0U || key->layer == last) {
        const CpMeasureSheet mask = mask_of(side, stack, key->layer);
        if (!key->bare && mask.thickness > 0) {
            const CpFieldCoat coat = {mask.thickness, mask.thickness, mask.permittivity};
            trace->coat = coat;
        }
        return true;
    }
    const uint32_t plane = side == LOWER ? key->close : key->far;
    const CpMeasureLevel way = {key->layer, plane == CP_BOARD_NONE ? outer : plane};
    const CpMeasureSheet mask = mask_of(side, stack, outer);
    const CpFieldLayer cover = {mask.thickness, mask.permittivity};
    trace->upper_plane = (bool)(plane != CP_BOARD_NONE);
    trace->side_permittivity = resin_at(side, stack, key->layer);
    return (bool)(add_way(stack, way, side, trace->upper, &trace->upper_count)
                  && (trace->upper_plane || mask.thickness <= 0
                      || add_layer(trace->upper, &trace->upper_count, cover)));
}

/* A distance to copper beside the trace, and the height of the trace above its plane. */
typedef struct {
    double gap;
    double height;
} Beside;

/* Fewer different numbers need fewer calculations. The steps are 1.6 % of the gap or less, and
 * larger where the copper has less effect. side tells the direction of the rounding. */
static int32_t round_gap(int side, Beside beside)
{
    const double gap = beside.gap;
    int64_t step = MICROMETRE;
    double top = 64.0 * (double)MICROMETRE;
    if (!(gap <= 5.0 * beside.height)) {
        return 0;
    }
    top = gap > beside.height ? top / 2.0 : top;
    top = gap > 2.0 * beside.height ? top / 4.0 : top;
    while (top < gap && step < (int64_t)INT32_MAX) {
        top *= 2.0;
        step *= 2;
    }
    const double count = side == LOWER ? floor((gap + (double)ROUNDING) / (double)step)
                                       : ceil((gap - (double)ROUNDING) / (double)step);
    return (int32_t)(fmax(count, 1.0) * (double)step);
}

/* The gap of a pair on a diagonal differs by some nanometres from that of the other parts, because
 * the points are rounded. */
static int32_t round_pair(int32_t gap)
{
    const int32_t near = (gap + (int32_t)MICROMETRE / 2) / (int32_t)MICROMETRE
        * (int32_t)MICROMETRE;
    return near > 0 && abs(gap - near) <= (int32_t)ROUNDING ? near : gap;
}

static bool set_trace(const CpMeasureStack *stack, const CpMeasureSection *key, const Gaps *gaps,
                      int side, CpFieldTrace *trace)
{
    const CpFieldTrace empty = {.lower_count = 0U};
    const CpMeasureLevel way = {key->layer, key->lower};
    const Beside beside = {
        gaps->beside, (double)cp_measure_stack_between(stack, key->layer, key->lower)};
    *trace = empty;
    trace->width_lower_nm = gaps->width;
    trace->width_upper_nm = gaps->width;
    trace->thickness_nm = stack->copper[key->layer];
    trace->pair_gap_nm = round_pair(gaps->gap);
    trace->ground_gap_nm = round_gap(side, beside);
    return (bool)(add_way(stack, way, side, trace->lower, &trace->lower_count)
                  && set_upper(stack, key, side, trace));
}

/* ---- The store ---------------------------------------------------------------------------- */

static void mix(uint64_t *hash, int64_t value)
{
    const uint64_t bits = (uint64_t)value;
    unsigned char bytes[8];
    for (unsigned i = 0U; i < 8U; ++i) {
        bytes[i] = (unsigned char)((bits >> (8U * i)) & 0xffU);
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* The permittivities come from numbers with six decimals. */
static int64_t whole(double permittivity)
{
    return (int64_t)llround(permittivity * 1e6);
}

static uint32_t slot_of(const CpFieldTrace *trace)
{
    uint64_t hash = 14695981039346656037ULL;
    mix(&hash, trace->width_lower_nm);
    mix(&hash, trace->thickness_nm);
    mix(&hash, trace->pair_gap_nm);
    mix(&hash, trace->ground_gap_nm);
    mix(&hash, trace->upper_plane ? 1 : 0);
    mix(&hash, whole(trace->side_permittivity));
    mix(&hash, trace->coat.laminate_nm);
    mix(&hash, whole(trace->coat.permittivity));
    for (size_t i = 0U; i < trace->lower_count; ++i) {
        mix(&hash, trace->lower[i].thickness_nm);
        mix(&hash, whole(trace->lower[i].permittivity));
    }
    for (size_t i = 0U; i < trace->upper_count; ++i) {
        mix(&hash, trace->upper[i].thickness_nm);
        mix(&hash, whole(trace->upper[i].permittivity));
    }
    return (uint32_t)((hash ^ (hash >> HASH_MIX)) % (uint64_t)CP_MEASURE_LINES);
}

static bool same_layers(const CpFieldLayer *one, const CpFieldLayer *two, size_t count)
{
    bool same = true;
    for (size_t i = 0U; same && i < count; ++i) {
        same = (bool)(one[i].thickness_nm == two[i].thickness_nm
                      && whole(one[i].permittivity) == whole(two[i].permittivity));
    }
    return same;
}

static bool same_trace(const CpFieldTrace *one, const CpFieldTrace *two)
{
    return (bool)(one->width_lower_nm == two->width_lower_nm
                  && one->thickness_nm == two->thickness_nm
                  && one->pair_gap_nm == two->pair_gap_nm
                  && one->ground_gap_nm == two->ground_gap_nm
                  && one->upper_plane == two->upper_plane
                  && whole(one->side_permittivity) == whole(two->side_permittivity)
                  && one->coat.laminate_nm == two->coat.laminate_nm
                  && whole(one->coat.permittivity) == whole(two->coat.permittivity)
                  && one->lower_count == two->lower_count && one->upper_count == two->upper_count
                  && same_layers(one->lower, two->lower, one->lower_count)
                  && same_layers(one->upper, two->upper, one->upper_count));
}

/* ---- The calculation ---------------------------------------------------------------------- */

/* One permittivity between two planes: the impedance does not change with the frequency. */
static bool is_uniform(const CpFieldTrace *trace)
{
    const int64_t first = whole(trace->lower[0].permittivity);
    bool uniform = (bool)(trace->upper_plane && whole(trace->side_permittivity) == first);
    for (size_t i = 0U; i < trace->lower_count; ++i) {
        uniform = (bool)(uniform && whole(trace->lower[i].permittivity) == first);
    }
    for (size_t i = 0U; i < trace->upper_count; ++i) {
        uniform = (bool)(uniform && whole(trace->upper[i].permittivity) == first);
    }
    return uniform;
}

/* The band that the calculator gives is narrower than that of the signals, so use its limits. At
 * the lower one the skin effect adds 5 % or less, which decreases with the square root of the
 * frequency. At the upper one the cross-section has 0.1 wavelengths, and the dispersion is this
 * size to the power of 1.5. */
static void use_band(const CpFieldTrace *trace, const CpFieldLine *result, CpMeasureLine *line)
{
    const double low = fmax(result->band_low_hz, frequency_low);
    const double high = fmin(result->band_high_hz, frequency_high);
    line->valid = (bool)(result->impedance.has_value && result->band_low_hz > 0.0 && high > low
                         && result->impedance.reason == CP_CALC_REASON_MISSING_INPUT);
    if (line->valid) {
        const double skin = 0.05 * sqrt(result->band_low_hz / low);
        const double spread = is_uniform(trace)
            ? 0.0 : pow(0.1 * high / result->band_high_hz, 1.5);
        line->low = result->impedance.low * (1.0 - spread);
        line->high = result->impedance.high * (1.0 + skin + spread);
    }
}

static void calculate(CpMeasure *m, const CpFieldTrace *trace, CpMeasureLine *line)
{
    CpFieldTrace signal = *trace;
    CpFieldLine result;
    const CpMeasureLine empty = {.used = true, .trace = *trace};
    *line = empty;
    signal.frequency_low_hz = frequency_low;
    signal.frequency_high_hz = frequency_high;
    /* The common impedance of a pair has a smaller range, and it is not necessary here. */
    if (cp_field_line(&signal, &m->field.work, &result)
        || result.impedance.state == CP_CALC_CALCULATED) {
        line->valid = true;
        line->low = result.impedance.low;
        line->high = result.impedance.high;
    } else if (result.impedance.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE) {
        (void)cp_field_line(trace, &m->field.work, &result);
        use_band(trace, &result, line);
    }
}

/* The impedance on one side of a group. Return false if the calculator refuses it. */
static bool solve(CpMeasure *m, const CpMeasureSection *key, const Gaps *gaps, int side,
                  double *impedance)
{
    CpFieldTrace trace;
    if (!set_trace(&m->stack, key, gaps, side, &trace)) {
        return false;
    }
    CpMeasureLine *line = &m->field.lines[slot_of(&trace)];
    if (!line->used || !same_trace(&line->trace, &trace)) {
        calculate(m, &trace, line);
    }
    const double beside = trace.ground_gap_nm != 0 ? via_effect : far_effect;
    *impedance = side == LOWER ? line->low * (1.0 - beside) : line->high * (1.0 + beside);
    return line->valid;
}

/* The smallest impedance is not below that of the smallest distances together, and not above
 * that of any section. The same is true for the largest one. */
bool cp_measure_group_solve(CpMeasure *m, CpMeasureGroup *group)
{
    const CpMeasureSection *low = &m->field.sections[group->low];
    const CpMeasureSection *high = &m->field.sections[group->high];
    const Gaps least = {group->key.wide, group->gap_least, group->beside_least};
    const Gaps small = {low->narrow, low->gap, low->ground};
    const Gaps large = {high->wide, high->gap, high->beside};
    const Gaps most = {group->key.narrow, group->gap_most, group->ground_most};
    if (!solve(m, &group->key, &least, LOWER, &group->smallest[0])
        || !solve(m, &group->key, &small, HIGHER, &group->smallest[1])
        || !solve(m, &group->key, &large, LOWER, &group->largest[0])
        || !solve(m, &group->key, &most, HIGHER, &group->largest[1])) {
        return false;
    }
    group->smallest[1] *= 1.0 + low->edge;
    group->largest[1] *= 1.0 + group->edge_most;
    return true;
}
