#include "calc_return.h"

#include <math.h>
#include <stddef.h>

static const double nanometre = 1e-9;
static const double pi = 3.14159265358979323846;
static const double vacuum_permeability = 1.25663706212e-6;
static const double copper_resistivity = 1.72e-8; /* ohm metre at 20 degC */

enum { SIZE = 0, SPREAD = 1, DISTANCE = 2, OFFSETS = 32 };

static const CpCalcLimit return_limits[] = {
    {"length in the cross section", CP_CALC_METRE, 1e-6, 1e-2},
    {"spread in the plane divided by the height", CP_CALC_RATIO, 0.0, 0.5},
    {"distance from the trace", CP_CALC_METRE, 1e-6, 1.0}
};

static const char return_error[] =
    "Includes the position of the current in the trace and the resistance of the "
    "copper plane at the lowest frequency. Does not include an edge, a slot or a "
    "split in a plane, or vias between the planes.";

static const CpCalcModel plane_model = {
    "copperline.return-planes.v1",
    "Static field of a trace between two wide planes: each plane has a share that "
    "is proportional to the distance to the other plane.",
    "Ott (2009), 10.6.",
    return_error,
    CP_CALC_ERROR_ESTIMATE,
    return_limits,
    2U
};

static const CpCalcModel within_model = {
    "copperline.return-spread.v1",
    "Static field of a trace above a wide plane or between two: (2 / pi) "
    "atan(x / h) for one plane.",
    "Ott (2009), 10.6; the method of images.",
    return_error,
    CP_CALC_ERROR_ESTIMATE,
    return_limits,
    3U
};

/* One thin wire that stands for a part of the trace. All in metres. */
typedef struct {
    double height; /* Above the plane. */
    double planes; /* Between the planes. 0: only one plane. */
    double offset; /* From the centre of the trace. */
} Wire;

static bool check_length(CpCalcResult *result, int32_t length, const char *name)
{
    if (length <= 0) {
        cp_calc_refuse(result, length == 0 ? CP_CALC_REASON_MISSING_INPUT
                                           : CP_CALC_REASON_INVALID_INPUT, name);
        return false;
    }
    CpCalcLimit range = return_limits[SIZE];
    range.input = name;
    return (bool)(cp_calc_require_range(result, &range, (double)length * nanometre)
                  && cp_calc_require(result, SIZE, (double)length * nanometre));
}

/* The resistance of the plane makes the return current wider, as if the plane
 * were farther away. This distance is above the exact effect. */
static double find_spread(const CpReturnTrace *trace)
{
    const double depth = sqrt(copper_resistivity
                              / (pi * trace->frequency_hz * vacuum_permeability));
    const double plane = (double)trace->plane_nm * nanometre;
    return depth * fmax(depth / plane, 1.0);
}

/* False if there is no value. Without the frequency the value is a guide. */
static bool check_trace(const CpReturnTrace *trace, CpCalcResult *result,
                        double *spread)
{
    *spread = 0.0;
    if (trace == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "trace");
        return false;
    }
    if (!check_length(result, trace->width_nm, "trace width")
        || !check_length(result, trace->thickness_nm, "trace thickness")
        || !check_length(result, trace->height_nm, "height above the plane")
        || (trace->other_height_nm != 0
            && !check_length(result, trace->other_height_nm,
                             "height to the other plane"))
        || !check_length(result, trace->plane_nm, "plane thickness")) {
        return false;
    }
    if (!isfinite(trace->frequency_hz) || trace->frequency_hz < 0.0) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "lowest frequency");
        return false;
    }
    if (!(trace->frequency_hz > 0.0)) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT, "lowest frequency");
        return true;
    }
    *spread = find_spread(trace);
    return cp_calc_require(result, SPREAD,
                           *spread / ((double)trace->height_nm * nanometre));
}

bool cp_return_plane(const CpReturnTrace *trace, CpCalcResult *result)
{
    double spread = 0.0;
    if (result == NULL) {
        return false;
    }
    cp_calc_start(result, &plane_model, CP_CALC_RATIO);
    if (trace != NULL && trace->other_height_nm == 0) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT,
                       "height to the other plane");
        return false;
    }
    if (!check_trace(trace, result, &spread)) {
        return false;
    }
    /* The current is between the two faces of the trace. */
    const double near = (double)trace->height_nm * nanometre;
    const double far = (double)trace->other_height_nm * nanometre;
    const double thick = (double)trace->thickness_nm * nanometre;
    const double all = near + thick + far;
    return cp_calc_finish(result, (far + thick / 2.0) / all, far / (all + spread),
                          (far + thick + spread) / (all + spread));
}

/* The share of a wire's return current from its own position to a distance. */
static double share_to(const Wire *wire, double distance)
{
    if (wire->planes > 0.0) {
        const double angle = pi / (2.0 * wire->planes);
        return atan(tanh(angle * distance) / tan(angle * wire->height)) / pi;
    }
    return atan(distance / wire->height) / pi;
}

static double share_within(Wire wire, double distance)
{
    return share_to(&wire, distance + wire.offset)
           + share_to(&wire, distance - wire.offset);
}

bool cp_return_within(const CpReturnTrace *trace, int32_t distance_nm,
                      CpCalcResult *result)
{
    double spread = 0.0;
    if (result == NULL) {
        return false;
    }
    cp_calc_start(result, &within_model, CP_CALC_RATIO);
    if (!check_trace(trace, result, &spread)) {
        return false;
    }
    if (distance_nm <= 0) {
        cp_calc_refuse(result, distance_nm == 0 ? CP_CALC_REASON_MISSING_INPUT
                                                : CP_CALC_REASON_INVALID_INPUT,
                       "distance from the trace");
        return false;
    }
    const double distance = (double)distance_nm * nanometre;
    if (!cp_calc_require(result, DISTANCE, distance)) {
        return false;
    }
    const double half = (double)trace->width_nm * nanometre / 2.0;
    const double top = (double)(trace->height_nm + trace->thickness_nm) * nanometre;
    const double far = (double)trace->other_height_nm * nanometre;
    const double planes = far > 0.0 ? top + far : 0.0;
    const double farther = far > 0.0 ? planes + spread : 0.0;
    /* The share is highest for current in the centre of the lower face. It is
     * lowest for current at the edges: of the upper face, or of the lower face if
     * the distance is less than half of the width. */
    const Wire best = {(double)trace->height_nm * nanometre, farther, 0.0};
    const Wire above = {top + spread, farther, half};
    const Wire below = {best.height, planes, half};
    double value = 0.0;
    for (int i = 0; i < (int)OFFSETS; ++i) {
        const Wire wire = {best.height, planes,
                           half * ((double)i + 0.5) / (double)OFFSETS};
        value += share_within(wire, distance) / (double)OFFSETS;
    }
    /* At a large distance, rounding can put the value above the highest share. */
    return cp_calc_finish(result, value,
                          fmin(share_within(above, distance),
                               share_within(below, distance)),
                          fmax(value, share_within(best, distance)));
}
