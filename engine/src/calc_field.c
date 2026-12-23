#include "calc_field.h"

#include <math.h>
#include "calc_field_grid.h"
#include "calc_field_solve.h"

/* The limits of the model, in the order of field_limits. */
enum { SIZE = 0, PERMITTIVITY = 1, CONTRAST = 2, SLOPE = 3, SKIN_DEPTH = 4,
       SKIN_EFFECT = 5, WAVE = 6 };

static const double vacuum_impedance = 376.730313668;
static const double light_speed = 299792458.0;
static const double pi = 3.14159265358979323846;
static const double vacuum_permeability = 1.25663706212e-6;
static const double copper_resistivity = 1.72e-8; /* ohm metre at 20 degC */
static const double nanometre = 1e-9;
static const double grid_error_limit = 0.015;
/* The dispersion is below this factor * size^1.5. The size is that of the cross
 * section in wavelengths. From a separate solution of the full field, and from
 * the equations of Kirschning and Jansen for one trace and for a pair. */
static const double dispersion_factor = 1.0;

static const CpCalcLimit field_limits[] = {
    {"length in the cross section", CP_CALC_METRE, 1e-6, 1e-2},
    {"relative permittivity", CP_CALC_RATIO, 1.0, 20.0},
    {"highest permittivity of a dielectric divided by the lowest", CP_CALC_RATIO,
     1.0, 3.0},
    {"difference of the face widths divided by the trace thickness", CP_CALC_RATIO,
     0.0, 2.0},
    {"skin depth divided by the smallest side of the trace", CP_CALC_RATIO, 0.0,
     1.0 / 3.0},
    {"impedance that the skin effect adds, as a ratio", CP_CALC_RATIO, 0.0, 0.05},
    {"size of the cross section in wavelengths", CP_CALC_RATIO, 0.0, 0.1}
};

static const CpCalcModel field_model = {
    "copperline.field-2d.v1",
    "Static field of the cross section between solid planes, with linear "
    "triangles for the potential and for the flux.",
    "The energy principles of Dirichlet and Thomson for the two bounds; Wheeler "
    "(1942) for the skin effect; Kirschning and Jansen (1982, 1984) for the "
    "dispersion.",
    "Includes the grid, the skin effect of copper at the lowest frequency and the "
    "dispersion at the highest frequency. Does not include the tolerances of the "
    "board, losses, rough copper, the glass in the laminate, or an edge, a slot "
    "or a split in a plane. Vias must connect the copper near the trace: ground "
    "copper on the same layer at 3 heights or less from its edge, and two planes "
    "with different dielectrics at 3 plane distances or less from the trace, and "
    "between the traces of a pair if its gap is more than 8 plane distances. The "
    "impedance is that of the power and the current.",
    CP_CALC_ERROR_ESTIMATE,
    field_limits,
    sizeof field_limits / sizeof field_limits[0]
};

/* The two traces of a pair have an odd mode for the differential signal and an
 * even mode for the common one. */
typedef struct {
    CpFieldMode mode;
    CpFieldRange real; /* With the dielectrics. */
    CpFieldRange air;
    double skin;       /* What the thinner copper adds to the impedance. */
} Solution;

static double height_of(const CpFieldLayer *layers, size_t count)
{
    double height = 0.0;
    for (size_t i = 0U; i < count; ++i) {
        height += (double)layers[i].thickness_nm;
    }
    return height;
}

/* Refuse a length that is not stated, not usable or outside the range. */
static bool check_length(CpCalcResult *result, int32_t length, const char *name)
{
    CpCalcLimit range = field_limits[SIZE];
    range.input = name;
    if (length <= 0) {
        cp_calc_refuse(result, length == 0 ? CP_CALC_REASON_MISSING_INPUT
                                           : CP_CALC_REASON_INVALID_INPUT, name);
        return false;
    }
    return cp_calc_require_range(result, &range, (double)length * nanometre);
}

/* The same for a gap, where 0 means that there is none. */
static bool check_gap(CpCalcResult *result, int32_t gap, const char *name)
{
    return (bool)(gap == 0 || check_length(result, gap, name));
}

/* 0 means that the value is not stated. */
static bool check_permittivity(CpCalcResult *result, double value,
                               const char *name)
{
    CpCalcLimit range = field_limits[PERMITTIVITY];
    range.input = name;
    if (!(value > 0.0) && !(value < 0.0) && !isnan(value)) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT, name);
        return false;
    }
    return cp_calc_require_range(result, &range, value);
}

static bool check_layers(CpCalcResult *result, const CpFieldLayer *layers,
                         size_t count)
{
    if (count > (size_t)CP_FIELD_LAYER_CAP) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "number of layers");
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!check_length(result, layers[i].thickness_nm, "layer thickness")
            || !check_permittivity(result, layers[i].permittivity,
                                   "layer permittivity")) {
            return false;
        }
    }
    return true;
}

/* An outer trace can have a coat. An inner trace has resin beside it. */
static bool check_cover(CpCalcResult *result, const CpFieldTrace *trace)
{
    const CpFieldCoat *coat = &trace->coat;
    const bool coated = (bool)(coat->laminate_nm != 0 || coat->trace_nm != 0
                               || coat->permittivity > 0.0
                               || coat->permittivity < 0.0
                               || isnan(coat->permittivity));
    if (trace->upper_count > 0U) {
        if (coated) {
            cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT,
                           "solder mask on an inner trace");
            return false;
        }
        return check_permittivity(result, trace->side_permittivity,
                                  "permittivity beside the trace");
    }
    if (trace->upper_plane) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT,
                       "layer below the upper plane");
        return false;
    }
    return (bool)(!coated
                  || (check_length(result, coat->laminate_nm,
                                   "solder mask thickness on the laminate")
                      && check_length(result, coat->trace_nm,
                                      "solder mask thickness on the trace")
                      && check_permittivity(result, coat->permittivity,
                                            "solder mask permittivity")));
}

static CpFieldRange add_layers(CpFieldRange range, const CpFieldLayer *layers,
                               size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        range.low = fmin(range.low, layers[i].permittivity);
        range.high = fmax(range.high, layers[i].permittivity);
    }
    return range;
}

/* The lowest and the highest permittivity of the dielectrics, without the air. */
static CpFieldRange find_permittivity(const CpFieldTrace *trace)
{
    CpFieldLayer beside = trace->lower[0];
    if (trace->upper_count > 0U) {
        beside.permittivity = trace->side_permittivity;
    } else if (trace->coat.permittivity > 0.0) {
        beside.permittivity = trace->coat.permittivity;
    }
    const CpFieldRange first = {beside.permittivity, beside.permittivity};
    return add_layers(add_layers(first, trace->lower, trace->lower_count),
                      trace->upper, trace->upper_count);
}

/* The thickness of the solder mask in nanometres, or 0. */
static double coat_height(const CpFieldTrace *trace)
{
    const int32_t height = trace->coat.laminate_nm > trace->coat.trace_nm
                               ? trace->coat.laminate_nm : trace->coat.trace_nm;
    return trace->upper_count == 0U ? (double)height : 0.0;
}

/* False if the cross section has no solution. */
static bool check_trace(CpCalcResult *result, const CpFieldTrace *trace)
{
    if (trace->lower_count == 0U) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT,
                       "layer above the lower plane");
        return false;
    }
    if (!check_length(result, trace->width_lower_nm, "trace width")
        || !check_length(result, trace->width_upper_nm, "trace width")
        || !check_length(result, trace->thickness_nm, "trace thickness")
        || !check_gap(result, trace->pair_gap_nm, "gap of the pair")
        || !check_gap(result, trace->ground_gap_nm, "gap to ground copper")
        || !check_layers(result, trace->lower, trace->lower_count)
        || !check_layers(result, trace->upper, trace->upper_count)
        || !check_cover(result, trace)) {
        return false;
    }
    const double height = height_of(trace->lower, trace->lower_count)
                          + height_of(trace->upper, trace->upper_count)
                          + coat_height(trace);
    const CpFieldRange permittivity = find_permittivity(trace);
    const double slope = fabs((double)trace->width_lower_nm
                              - (double)trace->width_upper_nm)
                         / (double)trace->thickness_nm;
    return (bool)(cp_calc_require(result, SIZE, height * nanometre)
                  && cp_calc_require(result, SLOPE, slope)
                  && cp_calc_require(result, PERMITTIVITY, permittivity.high)
                  && cp_calc_require(result, CONTRAST,
                                     permittivity.high / permittivity.low));
}

/* The frequencies change the error only. Without them the result is a guide. */
static bool check_frequencies(CpCalcResult *result, const CpFieldTrace *trace)
{
    const double low = trace->frequency_low_hz;
    const double high = trace->frequency_high_hz;
    if (!isfinite(low) || !isfinite(high) || low < 0.0 || high < 0.0
        || (low > high && high > 0.0)) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT,
                       "frequencies of the signal");
        return false;
    }
    if (!(low > 0.0) || !(high > 0.0)) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT,
                       "frequencies of the signal");
    }
    return true;
}

static double smallest_side(const CpFieldTrace *trace)
{
    const int32_t width = trace->width_lower_nm < trace->width_upper_nm
                              ? trace->width_lower_nm : trace->width_upper_nm;
    return (double)(width < trace->thickness_nm ? width : trace->thickness_nm);
}

/* The skin depth of copper in nanometres. */
static double skin_depth(double frequency)
{
    return sqrt(copper_resistivity / (pi * frequency * vacuum_permeability))
           / nanometre;
}

/* The field in the copper adds as much inductance as a movement of each surface
 * by half of the skin depth. */
static CpFieldTrace make_thin(const CpFieldTrace *trace, int32_t depth)
{
    CpFieldTrace thin = *trace;
    thin.width_lower_nm -= depth;
    thin.width_upper_nm -= depth;
    thin.thickness_nm -= depth;
    thin.lower[0].thickness_nm += depth;
    if (thin.upper_plane) {
        thin.upper[0].thickness_nm += depth;
    }
    if (thin.pair_gap_nm > 0) {
        thin.pair_gap_nm += depth;
    }
    if (thin.ground_gap_nm > 0) {
        thin.ground_gap_nm += depth;
    }
    return thin;
}

/* One permittivity in the full cross section, or 0. */
static double uniform_permittivity(const CpFieldTrace *trace)
{
    const CpFieldRange range = find_permittivity(trace);
    return range.high <= range.low && (trace->upper_plane || range.high <= 1.0)
               ? range.high : 0.0;
}

/* The part of the cross section that has most of the field, in metres. */
static double field_size(const CpFieldTrace *trace, CpFieldMode mode)
{
    const double width = (double)(trace->width_lower_nm > trace->width_upper_nm
                                      ? trace->width_lower_nm
                                      : trace->width_upper_nm);
    const double height = 2.0 * height_of(trace->lower, trace->lower_count)
                          + (double)trace->thickness_nm + coat_height(trace)
                          + height_of(trace->upper, trace->upper_count);
    const double across = mode == CP_FIELD_EVEN
                              ? 2.0 * width + (double)trace->pair_gap_nm : width;
    return (across + height) * nanometre;
}

/* Solve all modes. The thin copper needs a grid of its own. */
static bool solve_modes(const CpFieldTrace *trace, double depth,
                        CpFieldWork *work, Solution *solutions, size_t count)
{
    const CpFieldTrace thin = make_thin(trace, (int32_t)depth);
    const double uniform = uniform_permittivity(trace);
    bool good = cp_field_grid_build(trace, &work->grid);
    for (size_t i = 0U; good && i < count; ++i) {
        Solution *s = &solutions[i];
        good = cp_field_solve(trace, s->mode, true, work, &s->air);
        if (uniform > 0.0) {
            s->real.low = uniform * s->air.low;
            s->real.high = uniform * s->air.high;
        } else {
            good = (bool)(good && cp_field_solve(trace, s->mode, false, work,
                                                 &s->real));
        }
    }
    good = (bool)(good && cp_field_grid_build(&thin, &work->grid));
    for (size_t i = 0U; good && i < count; ++i) {
        double upper = 1.0;
        good = cp_field_solve_upper(&thin, solutions[i].mode, work, &upper);
        solutions[i].skin = sqrt(solutions[i].air.high / upper) - 1.0;
    }
    return good;
}

/* The shortest distance from the trace to other copper, in nanometres. */
static double nearest_copper(const CpFieldTrace *trace)
{
    double nearest = height_of(trace->lower, trace->lower_count);
    if (trace->upper_plane) {
        nearest = fmin(nearest, height_of(trace->upper, trace->upper_count));
    }
    if (trace->pair_gap_nm > 0) {
        nearest = fmin(nearest, (double)trace->pair_gap_nm);
    }
    if (trace->ground_gap_nm > 0) {
        nearest = fmin(nearest, (double)trace->ground_gap_nm);
    }
    return nearest;
}

/* The movement of the surfaces, in whole nanometres. More than the limit is not
 * necessary. Without a frequency it is the one that adds about the limit of the
 * skin effect: it then makes the gap wider by two times this ratio. */
static double thin_depth(const CpFieldTrace *trace)
{
    const double most = floor(smallest_side(trace) * field_limits[SKIN_DEPTH].high);
    const double needed = trace->frequency_low_hz > 0.0
        ? ceil(skin_depth(trace->frequency_low_hz))
        : ceil(2.0 * field_limits[SKIN_EFFECT].high * nearest_copper(trace));
    return fmax(fmin(needed, most), 1.0);
}

/* The frequencies between which the model is valid for all modes. The skin depth
 * decreases with the square root of the frequency. */
static void find_band(const CpFieldTrace *trace, double depth,
                      const Solution *solutions, size_t count, CpFieldLine *line)
{
    const double wave = light_speed / sqrt(find_permittivity(trace).high);
    double deepest = smallest_side(trace) * field_limits[SKIN_DEPTH].high;
    double largest = 0.0;
    for (size_t i = 0U; i < count; ++i) {
        const double skin = solutions[i].skin;
        if (skin > 0.0) {
            deepest = fmin(deepest, depth * field_limits[SKIN_EFFECT].high / skin);
        }
        largest = fmax(largest, field_size(trace, solutions[i].mode));
    }
    const double ratio = skin_depth(1.0) / deepest;
    line->band_low_hz = ratio * ratio;
    line->band_high_hz = field_limits[WAVE].high * wave / largest;
}

/* Store the impedance of one mode and its delay. The voltage between the traces
 * of a pair is two times that of one trace. The common current goes into both. */
static void finish_mode(const CpFieldTrace *trace, const Solution *s,
                        double depth, CpCalcResult *impedance, CpCalcResult *delay)
{
    double scale = 1.0;
    if (s->mode != CP_FIELD_SINGLE) {
        scale = s->mode == CP_FIELD_ODD ? 2.0 : 0.5;
    }
    const double low = scale * vacuum_impedance / sqrt(s->real.high * s->air.high);
    const double high = scale * vacuum_impedance / sqrt(s->real.low * s->air.low);
    double added = 0.0;
    double spread = 0.0;
    if (impedance->state == CP_CALC_OPEN) {
        const double needed = skin_depth(trace->frequency_low_hz);
        const double size = field_size(trace, s->mode) * trace->frequency_high_hz
                            * sqrt(find_permittivity(trace).high) / light_speed;
        added = s->skin * needed / depth;
        spread = uniform_permittivity(trace) > 0.0
                     ? 0.0 : dispersion_factor * size * sqrt(size);
        (void)cp_calc_require(impedance, SKIN_DEPTH, needed / smallest_side(trace));
        (void)cp_calc_require(impedance, SKIN_EFFECT, added);
        (void)cp_calc_require(impedance, WAVE, size);
    }
    if (!(high - low <= 2.0 * grid_error_limit * low)) {
        cp_calc_refuse(impedance, CP_CALC_REASON_NOT_CONVERGED, "grid");
    }
    if (delay != NULL) {
        const double first = sqrt(s->real.low / s->air.high) / light_speed;
        const double last = sqrt(s->real.high / s->air.low) / light_speed;
        *delay = *impedance;
        delay->unit = CP_CALC_SECOND_PER_METRE;
        (void)cp_calc_finish(delay, (first + last) / 2.0, first,
                             last * (1.0 + added + spread));
    }
    (void)cp_calc_finish(impedance, (low + high) / 2.0, low * (1.0 - spread),
                         high * (1.0 + added + spread));
}

static void calculate(const CpFieldTrace *trace, CpFieldWork *work,
                      CpFieldLine *line)
{
    Solution solutions[2] = {{.mode = CP_FIELD_SINGLE}, {.mode = CP_FIELD_EVEN}};
    const size_t count = line->pair ? 2U : 1U;
    const double depth = thin_depth(trace);
    if (line->pair) {
        solutions[0].mode = CP_FIELD_ODD;
    }
    if (!solve_modes(trace, depth, work, solutions, count)) {
        cp_calc_refuse(&line->impedance, CP_CALC_REASON_NOT_CONVERGED, "grid");
        return;
    }
    find_band(trace, depth, solutions, count, line);
    if (line->pair) {
        line->common = line->impedance;
        finish_mode(trace, &solutions[1], depth, &line->common, NULL);
    }
    finish_mode(trace, &solutions[0], depth, &line->impedance, &line->delay);
}

bool cp_field_line(const CpFieldTrace *trace, CpFieldWork *work,
                   CpFieldLine *line)
{
    static const CpFieldLine empty = {.pair = false};
    if (line == NULL) {
        return false;
    }
    *line = empty;
    cp_calc_start(&line->impedance, &field_model, CP_CALC_OHM);
    if (trace == NULL || work == NULL) {
        cp_calc_refuse(&line->impedance, CP_CALC_REASON_INVALID_INPUT, "trace");
    } else {
        line->pair = (bool)(trace->pair_gap_nm != 0);
        if (check_trace(&line->impedance, trace)
            && check_frequencies(&line->impedance, trace)) {
            calculate(trace, work, line);
        }
    }
    if (line->delay.model == NULL) {
        line->delay = line->impedance;
        line->delay.unit = CP_CALC_SECOND_PER_METRE;
    }
    if (line->pair && line->common.model == NULL) {
        line->common = line->impedance;
    }
    return (bool)(line->impedance.state == CP_CALC_CALCULATED
                  && line->delay.state == CP_CALC_CALCULATED
                  && (!line->pair || line->common.state == CP_CALC_CALCULATED));
}
