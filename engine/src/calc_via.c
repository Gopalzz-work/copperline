#include "calc_via.h"

#include <math.h>
#include <stddef.h>

static const double nanometre = 1e-9;
/* The permeability of a vacuum divided by 2 pi. */
static const double magnetic = 2e-7;
/* 2 pi multiplied by the permittivity of a vacuum. */
static const double electric = 5.563250281e-11;

/* Without a known return via: the nearest and the farthest distance that the
 * error range includes, in diameters of the via. */
static const double return_near = 1.5;
static const double return_far = 20.0;

enum { SIZE = 0, SHAPE = 1, SPACING = 2, PERMITTIVITY = 2, CLEARANCE = 3 };

static const CpCalcLimit alone_limits[] = {
    {"dimension of the via", CP_CALC_METRE, 1e-5, 1e-2},
    {"via length divided by its diameter", CP_CALC_RATIO, 1.0, 20.0}
};

static const CpCalcModel alone_model = {
    "copperline.via-inductance.v1",
    "Inductance of one round via with a return path at a distance that is not "
    "known: (mu0 / 2 pi) h (ln(4 h / d) + 1).",
    "Johnson and Graham (1993), 7.3.",
    "The range is for a return via between 1.5 and 20 diameters away. State the "
    "nearest return via to make the range smaller.",
    CP_CALC_ERROR_ESTIMATE,
    alone_limits,
    sizeof alone_limits / sizeof alone_limits[0]
};

static const CpCalcLimit loop_limits[] = {
    {"dimension of the via", CP_CALC_METRE, 1e-5, 1e-2},
    {"via length divided by its diameter", CP_CALC_RATIO, 0.1, 20.0},
    {"via distance divided by the sum of the radii", CP_CALC_RATIO, 1.2, 100.0}
};

static const CpCalcModel loop_model = {
    "copperline.via-loop-inductance.v1",
    "Inductance of a via and one return via between two planes: two parallel "
    "round conductors with the current on their surface.",
    "The exact field of two cylinders. Johnson (2003), newsletter 6.08, for the "
    "comparison with measurements.",
    "Includes 10 % below for the ends, 15 % above for small planes, and a current "
    "that is in the full via. Six published measurements are in the range. More "
    "return vias decrease the inductance.",
    CP_CALC_ERROR_ESTIMATE,
    loop_limits,
    sizeof loop_limits / sizeof loop_limits[0]
};

static const CpCalcLimit hole_limits[] = {
    {"dimension of the via", CP_CALC_METRE, 1e-4, 1e-2},
    {"via length divided by the pad diameter", CP_CALC_RATIO, 1.0, 5.0},
    {"relative permittivity", CP_CALC_RATIO, 2.0, 20.0},
    {"clearance hole divided by the pad diameter", CP_CALC_RATIO, 1.4, 2.5}
};

static const CpCalcModel hole_model = {
    "copperline.via-capacitance.v1",
    "Capacitance of a via to the planes: 2 pi eps0 eps h D1 / (D2 - D1), with the "
    "pad D1 in the clearance hole D2.",
    "Johnson and Graham (1993), 7.2.",
    "The equation does not use the number of planes. The range is for a via with "
    "one plane up to a plane at each 0.16 mm with a pad on each layer, from a "
    "field calculation of these limits.",
    CP_CALC_ERROR_ESTIMATE,
    hole_limits,
    sizeof hole_limits / sizeof hole_limits[0]
};

/* Refuse a length that is not stated, not usable or outside the range. */
static bool check_length(CpCalcResult *result, int32_t length, const char *name)
{
    if (length <= 0) {
        cp_calc_refuse(result, length == 0 ? CP_CALC_REASON_MISSING_INPUT
                                           : CP_CALC_REASON_INVALID_INPUT, name);
        return false;
    }
    CpCalcLimit range = result->model->limits[SIZE];
    range.input = name;
    return (bool)(cp_calc_require(result, SIZE, (double)length * nanometre)
                  && cp_calc_require_range(result, &range,
                                           (double)length * nanometre));
}

static double metres(int32_t length)
{
    return (double)length * nanometre;
}

static bool find_alone(const CpViaPath *path, CpCalcResult *result)
{
    cp_calc_start(result, &alone_model, CP_CALC_HENRY);
    if (!check_length(result, path->length_nm, "via length")
        || !check_length(result, path->diameter_nm, "via diameter")) {
        return false;
    }
    const double length = metres(path->length_nm);
    const double diameter = metres(path->diameter_nm);
    (void)cp_calc_require(result, SHAPE, length / diameter);
    return cp_calc_finish(result,
                          magnetic * length * (log(4.0 * length / diameter) + 1.0),
                          magnetic * length * 2.0 * acosh(return_near),
                          magnetic * length * 2.0 * acosh(return_far));
}

static bool find_loop(const CpViaPath *path, CpCalcResult *result)
{
    cp_calc_start(result, &loop_model, CP_CALC_HENRY);
    if (!check_length(result, path->length_nm, "via length")
        || !check_length(result, path->diameter_nm, "via diameter")
        || !check_length(result, path->return_diameter_nm, "return via diameter")
        || !check_length(result, path->return_distance_nm, "return via distance")) {
        return false;
    }
    const double length = metres(path->length_nm);
    const double signal = metres(path->diameter_nm) / 2.0;
    const double back = metres(path->return_diameter_nm) / 2.0;
    const double distance = metres(path->return_distance_nm);
    (void)cp_calc_require(result, SHAPE, length / (2.0 * signal));
    if (!cp_calc_require(result, SPACING, distance / (signal + back))) {
        return false;
    }
    const double ratio = (distance * distance - signal * signal - back * back)
                         / (2.0 * signal * back);
    const double surface = magnetic * length * acosh(ratio);
    const double full = magnetic * length
                        * log(distance * distance / (signal * back));
    return cp_calc_finish(result, surface, 0.9 * surface, 1.15 * full);
}

bool cp_via_inductance(const CpViaPath *path, CpCalcResult *result)
{
    if (result == NULL) {
        return false;
    }
    if (path == NULL) {
        cp_calc_start(result, &alone_model, CP_CALC_HENRY);
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "via");
        return false;
    }
    return path->return_distance_nm == 0 ? find_alone(path, result)
                                         : find_loop(path, result);
}

bool cp_via_capacitance(const CpViaHole *hole, CpCalcResult *result)
{
    if (result == NULL) {
        return false;
    }
    cp_calc_start(result, &hole_model, CP_CALC_FARAD);
    if (hole == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "via");
        return false;
    }
    if (!check_length(result, hole->length_nm, "via length")
        || !check_length(result, hole->pad_nm, "pad diameter")
        || !check_length(result, hole->clearance_nm, "clearance hole diameter")) {
        return false;
    }
    if (!(hole->permittivity > 0.0) && !(hole->permittivity < 0.0)
        && !isnan(hole->permittivity)) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT, "permittivity");
        return false;
    }
    const double length = metres(hole->length_nm);
    const double pad = metres(hole->pad_nm);
    const double clearance = metres(hole->clearance_nm);
    if (!cp_calc_require(result, PERMITTIVITY, hole->permittivity)
        || !cp_calc_require(result, SHAPE, length / pad)
        || !cp_calc_require(result, CLEARANCE, clearance / pad)) {
        return false;
    }
    /* A cylinder in a hole through solid metal has more capacitance than a real
     * via inside the board. The field outside the board adds less than 40 %. */
    const double scale = electric * hole->permittivity * length;
    const double value = scale * pad / (clearance - pad);
    return cp_calc_finish(result, value, 0.1 * value,
                          1.4 * scale / log(clearance / pad));
}
