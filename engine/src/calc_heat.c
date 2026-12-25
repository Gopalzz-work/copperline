#include "calc_heat.h"

#include <math.h>

/* The limits of the board model, in this order. */
enum {
    BOARD_COPPER = 0,
    BOARD_ALONG = 1,
    BOARD_THROUGH = 2,
    BOARD_TOP = 3,
    BOARD_BOTTOM = 4,
    BOARD_AMBIENT = 5,
    BOARD_THICKNESS = 6,
    BOARD_INSULATION = 7,
    BOARD_SHEETS = 8,
    BOARD_HOTTEST = 9
};

/* The limits of the models of still air. */
enum {
    AIR_SURFACE = 0,
    AIR_AMBIENT = 1,
    AIR_RISE = 2,
    AIR_EMISSIVITY = 3,
    AIR_RAYLEIGH = 4
};

enum {
    AIR_ROWS = 5,
    JOULE_ROUNDS = 12
};

static const CpCalcLimit slab_limits[] = {
    {"length", CP_CALC_METRE, 1e-6, 10.0},
    {"area", CP_CALC_SQUARE_METRE, 1e-12, 10.0},
    {"conductivity", CP_CALC_WATT_PER_METRE_KELVIN, 0.1, 450.0}
};
static const CpCalcLimit face_limits[] = {
    {"area", CP_CALC_SQUARE_METRE, 1e-8, 10.0},
    {"surface coefficient", CP_CALC_WATT_PER_SQUARE_METRE_KELVIN, 1.0, 500.0}
};
static const CpCalcLimit board_limits[] = {
    {"copper conductivity", CP_CALC_WATT_PER_METRE_KELVIN, 200.0, 410.0},
    {"board conductivity in its plane", CP_CALC_WATT_PER_METRE_KELVIN, 0.1, 5.0},
    {"board conductivity through it", CP_CALC_WATT_PER_METRE_KELVIN, 0.1, 5.0},
    {"surface coefficient of the top", CP_CALC_WATT_PER_SQUARE_METRE_KELVIN, 1.0, 500.0},
    {"surface coefficient of the bottom", CP_CALC_WATT_PER_SQUARE_METRE_KELVIN, 1.0, 500.0},
    {"ambient temperature", CP_CALC_DEGC, -55.0, 150.0},
    {"copper thickness", CP_CALC_METRE, 5e-6, 1e-3},
    {"insulation thickness", CP_CALC_METRE, 2e-5, 5e-3},
    {"copper layers", CP_CALC_RATIO, 2.0, 32.0},
    {"highest board temperature", CP_CALC_DEGC, -55.0, 300.0}
};
static const CpCalcLimit vertical_limits[] = {
    {"surface temperature", CP_CALC_DEGC, -20.0, 200.0},
    {"ambient temperature", CP_CALC_DEGC, -40.0, 125.0},
    {"surface temperature above ambient", CP_CALC_KELVIN, 1.0, 175.0},
    {"emissivity", CP_CALC_RATIO, 0.0, 1.0},
    {"Rayleigh number", CP_CALC_RATIO, 0.1, 1e12}
};
static const CpCalcLimit up_limits[] = {
    {"surface temperature", CP_CALC_DEGC, -20.0, 200.0},
    {"ambient temperature", CP_CALC_DEGC, -40.0, 125.0},
    {"surface temperature above ambient", CP_CALC_KELVIN, 1.0, 175.0},
    {"emissivity", CP_CALC_RATIO, 0.0, 1.0},
    {"Rayleigh number", CP_CALC_RATIO, 1e4, 1e11}
};
static const CpCalcLimit down_limits[] = {
    {"surface temperature", CP_CALC_DEGC, -20.0, 200.0},
    {"ambient temperature", CP_CALC_DEGC, -40.0, 125.0},
    {"surface temperature above ambient", CP_CALC_KELVIN, 1.0, 175.0},
    {"emissivity", CP_CALC_RATIO, 0.0, 1.0},
    {"Rayleigh number", CP_CALC_RATIO, 1e5, 1e10}
};
static const CpCalcLimit plating_limit = {
    "hole plating thickness", CP_CALC_METRE, 5e-6, 2e-4
};
static const CpCalcLimit drill_limit = {
    "plating divided by drill radius", CP_CALC_RATIO, 0.0, 1.0
};

static const char air_error[] =
    "An estimate: 25 % for the correlation, and the tolerances of the input. Walls, other hot "
    "parts and moving air are not included.";
static const char board_source[] =
    "Fourier's law in thin sheets. Limits of the power by the principles of Dirichlet and "
    "Thomson.";

static const CpCalcModel slab_model = {
    "heat.slab.v1", "length / (conductivity * area)", "Fourier's law",
    "The range is from the tolerances of the input. The heat that spreads out of the section is "
    "not included.",
    CP_CALC_ERROR_BOUND, slab_limits, sizeof slab_limits / sizeof slab_limits[0]
};
static const CpCalcModel face_model = {
    "heat.face.v1", "1 / (coefficient * area)", "Newton's law of cooling",
    "The range is from the tolerances of the input. The surface has one temperature.",
    CP_CALC_ERROR_BOUND, face_limits, sizeof face_limits / sizeof face_limits[0]
};
static const CpCalcModel source_model = {
    "heat.board_source.v1", "Constant heat flow in the copper, the insulation and the holes",
    board_source,
    "The exact solution for each input in the given tolerances is in the range. The model has "
    "one temperature through each layer and one coefficient on each side. It does not include "
    "the part itself, wires, or air that other parts heat.",
    CP_CALC_ERROR_BOUND, board_limits, sizeof board_limits / sizeof board_limits[0]
};
static const CpCalcModel warm_source_model = {
    "heat.board_source_with_current.v1",
    "Constant heat flow in the copper, the insulation and the holes, with the heat of a current",
    board_source,
    "An estimate: the range is that of heat.board_source.v1, but the places of the heat of the "
    "current are only calculated.",
    CP_CALC_ERROR_ESTIMATE, board_limits, sizeof board_limits / sizeof board_limits[0]
};
static const CpCalcModel peak_model = {
    "heat.board_peak.v1", "Highest temperature of the board", board_source,
    "An estimate: the difference between two solutions and the tolerances of the input. The "
    "limits of heat.board_source.v1 apply.",
    CP_CALC_ERROR_ESTIMATE, board_limits, sizeof board_limits / sizeof board_limits[0]
};
static const CpCalcModel air_models[] = {
    {"heat.air_vertical.v1", "Still air at a vertical surface, with radiation",
     "Churchill and Chu, 1975", air_error, CP_CALC_ERROR_ESTIMATE, vertical_limits,
     sizeof vertical_limits / sizeof vertical_limits[0]},
    {"heat.air_up.v1", "Still air above a warm horizontal surface, with radiation",
     "McAdams, Heat Transmission", air_error, CP_CALC_ERROR_ESTIMATE, up_limits,
     sizeof up_limits / sizeof up_limits[0]},
    {"heat.air_down.v1", "Still air below a warm horizontal surface, with radiation",
     "McAdams, Heat Transmission", air_error, CP_CALC_ERROR_ESTIMATE, down_limits,
     sizeof down_limits / sizeof down_limits[0]}
};

static const double air_correlation_error = 0.25;
static const double stefan_boltzmann = 5.670374419e-8;
static const double zero_c = 273.15;
static const double gravity = 9.80665;
static const double m_per_nm = 1e-9;
static const int32_t start_square_nm = 1000000;
static const double default_target = 0.02;
/* The two solutions agree when the temperatures are this near, in K. */
static const double joule_step = 0.5;

void cp_heat_slab(CpCalcResult *result, const CpHeatSlab *slab)
{
    cp_calc_start(result, &slab_model, CP_CALC_KELVIN_PER_WATT);
    if (result == NULL || slab == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "slab");
        return;
    }
    bool ok = cp_copper_take(result, 0U, &slab->length);
    ok = (bool)(cp_copper_take(result, 1U, &slab->area) && ok);
    ok = (bool)(cp_copper_take(result, 2U, &slab->conductivity) && ok);
    if (!ok) {
        return;
    }
    const double low = slab->length.low / (slab->conductivity.high * slab->area.high);
    const double high = slab->length.high / (slab->conductivity.low * slab->area.low);
    (void)cp_calc_finish(result, 0.5 * (low + high), low, high);
}

void cp_heat_face(CpCalcResult *result, const CpHeatFace *face)
{
    cp_calc_start(result, &face_model, CP_CALC_KELVIN_PER_WATT);
    if (result == NULL || face == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "surface");
        return;
    }
    bool ok = cp_copper_take(result, 0U, &face->area);
    ok = (bool)(cp_copper_take(result, 1U, &face->coefficient) && ok);
    if (!ok) {
        return;
    }
    const double low = 1.0 / (face->coefficient.high * face->area.high);
    const double high = 1.0 / (face->coefficient.low * face->area.low);
    (void)cp_calc_finish(result, 0.5 * (low + high), low, high);
}

/* Air at 1 atm. */
typedef struct {
    double temperature;  /* K */
    double viscosity;    /* Kinematic, in 1e-6 m2/s. */
    double conductivity; /* 1e-3 W/(m K) */
    double diffusivity;  /* 1e-6 m2/s */
} Air;

static Air air_at(double temperature)
{
    static const Air rows[AIR_ROWS] = {
        {250.0, 11.44, 22.3, 15.9},
        {300.0, 15.89, 26.3, 22.5},
        {350.0, 20.92, 30.0, 29.9},
        {400.0, 26.41, 33.8, 38.3},
        {450.0, 32.39, 37.3, 47.2}
    };
    size_t i = 0U;
    while (i + 2U < (size_t)AIR_ROWS && temperature > rows[i + 1U].temperature) {
        ++i;
    }
    const Air *a = &rows[i];
    const Air *b = &rows[i + 1U];
    const double part = (temperature - a->temperature) / (b->temperature - a->temperature);
    const Air air = {
        temperature,
        (a->viscosity + part * (b->viscosity - a->viscosity)) * 1e-6,
        (a->conductivity + part * (b->conductivity - a->conductivity)) * 1e-3,
        (a->diffusivity + part * (b->diffusivity - a->diffusivity)) * 1e-6
    };
    return air;
}

/* The Rayleigh number compares the lift of the warm air with its friction. */
static double rayleigh(const Air *air, double size, double rise) // NOLINT(bugprone-easily-swappable-parameters)
{
    return gravity * rise * size * size * size
        / (air->temperature * air->viscosity * air->diffusivity);
}

/* The Rayleigh number where the air starts to whirl. The correlation has a step there. */
static double step_of(CpHeatSide side)
{
    if (side == CP_HEAT_SIDE_DOWN) {
        return INFINITY;
    }
    return side == CP_HEAT_SIDE_UP ? 1e7 : 1e9;
}

/* The Nusselt number: the flow divided by that of air that does not move. */
static double nusselt(CpHeatSide side, bool whirl, double ra, double prandtl) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (side == CP_HEAT_SIDE_DOWN) {
        return 0.27 * pow(ra, 0.25);
    }
    if (side == CP_HEAT_SIDE_UP) {
        return whirl ? 0.15 * cbrt(ra) : 0.54 * pow(ra, 0.25);
    }
    const double base = 1.0 + pow(0.492 / prandtl, 9.0 / 16.0);
    if (!whirl) {
        return 0.68 + 0.670 * pow(ra, 0.25) / pow(base, 4.0 / 9.0);
    }
    const double root = 0.825 + 0.387 * pow(ra, 1.0 / 6.0) / pow(base, 8.0 / 27.0);
    return root * root;
}

/* One corner of the input ranges. */
typedef struct {
    double size;
    double surface;
    double ambient;
} AirCorner;

static AirCorner corner_of(const CpHeatAir *air, uint32_t index)
{
    const AirCorner corner = {
        (index & 1U) != 0U ? air->size.high : air->size.low,
        (index & 2U) != 0U ? air->surface.high : air->surface.low,
        (index & 4U) != 0U ? air->ambient.high : air->ambient.low
    };
    return corner;
}

static double convection(CpHeatSide side, const AirCorner *corner, bool whirl, double *ra)
{
    const Air film = air_at(0.5 * (corner->surface + corner->ambient) + zero_c);
    *ra = rayleigh(&film, corner->size, corner->surface - corner->ambient);
    return nusselt(side, whirl, *ra, film.viscosity / film.diffusivity) * film.conductivity
        / corner->size;
}

static double radiation(double emissivity, double surface, double ambient) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double hot = surface + zero_c;
    const double cold = ambient + zero_c;
    return emissivity * stefan_boltzmann * (hot + cold) * (hot * hot + cold * cold);
}

void cp_heat_still_air(CpCalcResult *result, const CpHeatAir *air)
{
    double low = INFINITY;
    double high = 0.0;
    double least = INFINITY; /* The Rayleigh numbers of the corners. */
    double most = 0.0;
    if (result == NULL || air == NULL || air->side < CP_HEAT_SIDE_VERTICAL
        || air->side > CP_HEAT_SIDE_DOWN) {
        cp_calc_start(result, &air_models[0], CP_CALC_WATT_PER_SQUARE_METRE_KELVIN);
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "surface");
        return;
    }
    cp_calc_start(result, &air_models[air->side], CP_CALC_WATT_PER_SQUARE_METRE_KELVIN);
    bool ok = cp_copper_take(result, (size_t)AIR_SURFACE, &air->surface);
    ok = (bool)(cp_copper_take(result, (size_t)AIR_AMBIENT, &air->ambient) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)AIR_EMISSIVITY, &air->emissivity) && ok);
    ok = (bool)(cp_copper_have(result, &air->size, "surface size") && ok);
    ok = (bool)(ok && cp_calc_require(result, (size_t)AIR_RISE,
                                      air->surface.low - air->ambient.high));
    ok = (bool)(ok && cp_calc_require(result, (size_t)AIR_RISE,
                                      air->surface.high - air->ambient.low));
    for (uint32_t i = 0U; i < 8U && ok; ++i) {
        const AirCorner corner = corner_of(air, i);
        double ra = 0.0;
        (void)convection(air->side, &corner, false, &ra);
        ok = cp_calc_require(result, (size_t)AIR_RAYLEIGH, ra);
        least = fmin(least, ra);
        most = fmax(most, ra);
    }
    /* If the step of the correlation is between the corners, each corner has the values of
     * both parts. Without a step, the highest and the lowest value are at the corners. So the
     * range then contains both sides of the step. */
    for (uint32_t i = 0U; i < 16U && ok; ++i) {
        const AirCorner corner = corner_of(air, i % 8U);
        const bool whirl = (bool)(i >= 8U);
        double ra = 0.0;
        if (whirl ? most <= step_of(air->side) : least > step_of(air->side)) {
            continue;
        }
        const double moved = convection(air->side, &corner, whirl, &ra);
        low = fmin(low, moved * (1.0 - air_correlation_error)
                        + radiation(air->emissivity.low, corner.surface, corner.ambient));
        high = fmax(high, moved * (1.0 + air_correlation_error)
                          + radiation(air->emissivity.high, corner.surface, corner.ambient));
    }
    if (ok) {
        (void)cp_calc_finish(result, 0.5 * (low + high), low, high);
    }
}

static bool examine_holes(CpCalcResult *result, const CpHeatBoard *board)
{
    if (board->contact_count > (uint32_t)CP_SHEET_MAX_CONTACTS
        || (board->contact_count > 0U && board->contacts == NULL)) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "contacts");
        return false;
    }
    for (uint32_t i = 0U; i < board->contact_count; ++i) {
        const CpCopperContact *contact = &board->contacts[i];
        const double radius = 0.5 * (double)contact->area.width * m_per_nm;
        if (contact->terminal != CP_SHEET_NO_TERMINAL) {
            continue;
        }
        if (contact->area.form != CP_COPPER_DISC) {
            cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "hole");
            return false;
        }
        if (!cp_copper_have(result, &contact->plating, plating_limit.input)
            || !cp_calc_require_range(result, &plating_limit, contact->plating.low)
            || !cp_calc_require_range(result, &plating_limit, contact->plating.high)
            || !cp_calc_require_range(result, &drill_limit, contact->plating.high / radius)) {
            return false;
        }
    }
    return true;
}

static bool take_heat(CpCalcResult *result, const CpCopperRange *heat, const char *name)
{
    if (!cp_copper_have(result, heat, name)) {
        return false;
    }
    if (heat->low < 0.0) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, name);
        return false;
    }
    return true;
}

static bool add_losses(CpCalcResult *result, const CpHeatBoard *board, double *sum)
{
    *sum = 0.0;
    for (uint32_t i = 0U; i < board->loss_count; ++i) {
        *sum += board->losses[i].flow;
        if (!(board->losses[i].flow >= 0.0) || !isfinite(*sum)) {
            cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "heat of the current");
            return false;
        }
    }
    return true;
}

/* There must be heat, and none of it negative. */
static bool examine_sources(CpCalcResult *result, const CpHeatBoard *board)
{
    double most = 0.0;
    if (board->source_count > (uint32_t)CP_SHEET_MAX_TERMINALS
        || (board->source_count > 0U && board->sources == NULL)
        || (board->loss_count > 0U && board->losses == NULL)) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "heat sources");
        return false;
    }
    for (uint32_t i = 0U; i < board->source_count; ++i) {
        if (!take_heat(result, &board->sources[i], "heat of a source")) {
            return false;
        }
        most = fmax(most, board->sources[i].high);
    }
    if (board->loss_count > 0U) {
        double sum = 0.0;
        if (!take_heat(result, &board->loss_scale, "heat of the current")
            || !add_losses(result, board, &sum)) {
            return false;
        }
        most = fmax(most, sum * board->loss_scale.high);
    }
    if (!(most > 0.0)) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "heat sources");
        return false;
    }
    return true;
}

static bool has_outline(const CpHeatBoard *board)
{
    for (uint32_t i = 0U; board->drawing.shapes != NULL && i < board->drawing.shape_count; ++i) {
        if (board->drawing.shapes[i].layer == (uint8_t)CP_COPPER_BOARD_LAYER) {
            return true;
        }
    }
    return false;
}

static bool examine_board(CpCalcResult *result, const CpHeatBoard *board)
{
    if (!has_outline(board) || board->sheets == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "board outline");
        return false;
    }
    bool ok = cp_calc_require(result, (size_t)BOARD_SHEETS, (double)board->sheet_count);
    ok = (bool)(cp_copper_take(result, (size_t)BOARD_COPPER, &board->copper) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)BOARD_ALONG, &board->along) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)BOARD_THROUGH, &board->through) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)BOARD_TOP, &board->top) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)BOARD_BOTTOM, &board->bottom) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)BOARD_AMBIENT, &board->ambient) && ok);
    ok = (bool)(cp_copper_have_edge(result, &board->edge) && ok);
    ok = (bool)(cp_copper_have_target(result, board->target) && ok);
    for (uint32_t i = 0U; i < board->sheet_count && ok; ++i) {
        ok = cp_copper_take(result, (size_t)BOARD_THICKNESS, &board->sheets[i].thickness);
        if (i + 1U < board->sheet_count) {
            ok = (bool)(cp_copper_take(result, (size_t)BOARD_INSULATION,
                                       &board->sheets[i].insulation) && ok);
        }
    }
    ok = (bool)(ok && examine_holes(result, board));
    return (bool)(examine_sources(result, board) && ok);
}

/* The insulation above and below a layer belongs to it by half. */
static void make_layers(const CpHeatBoard *board, CpSheetLayer *layers)
{
    double above[CP_SHEET_KINDS] = {0.0, 0.0};
    for (uint32_t i = 0U; i < board->sheet_count; ++i) {
        const CpHeatSheet *sheet = &board->sheets[i];
        const bool last = (bool)(i + 1U == board->sheet_count);
        const double below[CP_SHEET_KINDS] = {
            last ? 0.0 : 0.5 * sheet->insulation.high, last ? 0.0 : 0.5 * sheet->insulation.low
        };
        const CpSheetLayer layer = {
            {board->copper.high * sheet->thickness.high, board->copper.low * sheet->thickness.low},
            {board->along.high * (above[0] + below[0]), board->along.low * (above[1] + below[1])},
            {0.0, 0.0},
            {i == 0U ? board->top.high : 0.0, i == 0U ? board->top.low : 0.0},
            {0.0, 0.0}
        };
        layers[i] = layer;
        if (last) {
            layers[i].surface[CP_SHEET_BEST] = board->bottom.high;
            layers[i].surface[CP_SHEET_WORST] = board->bottom.low;
        } else {
            layers[i].down[CP_SHEET_BEST] = board->through.high / sheet->insulation.low;
            layers[i].down[CP_SHEET_WORST] = board->through.low / sheet->insulation.high;
            layers[i].gap[CP_SHEET_BEST] = sheet->insulation.low;
            layers[i].gap[CP_SHEET_WORST] = sheet->insulation.high
                + 0.5 * (sheet->thickness.high + board->sheets[i + 1U].thickness.high);
        }
        above[0] = below[0];
        above[1] = below[1];
    }
}

static void make_contacts(const CpHeatBoard *board, CpSheetContact *contacts)
{
    for (uint32_t i = 0U; i < board->contact_count; ++i) {
        const CpCopperContact *from = &board->contacts[i];
        const double drill = (double)from->area.width * m_per_nm;
        const bool hole = (bool)(from->terminal == CP_SHEET_NO_TERMINAL);
        contacts[i].area = from->area;
        contacts[i].top = from->top;
        contacts[i].bottom = from->bottom;
        contacts[i].terminal = from->terminal;
        contacts[i].barrel[CP_SHEET_BEST] = hole
            ? board->copper.high * cp_copper_plating_area(drill, from->plating.high) : 0.0;
        contacts[i].barrel[CP_SHEET_WORST] = hole
            ? board->copper.low * cp_copper_plating_area(drill, from->plating.low) : 0.0;
    }
}

/* The real heat is between low and high times the heat of the solution. */
typedef struct {
    double low;
    double high;
} Scale;

static void widen(Scale *scale, const CpCopperRange *range, double used) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (used > 0.0) {
        scale->low = fmin(scale->low, range->low / used);
        scale->high = fmax(scale->high, range->high / used);
    }
}

static Scale make_sources(const CpHeatBoard *board, CpSheetTerminal *terminals)
{
    Scale scale = {1.0, 1.0};
    for (uint32_t i = 0U; i < board->source_count; ++i) {
        const double heat = 0.5 * (board->sources[i].low + board->sources[i].high);
        terminals[i].ground = false;
        terminals[i].flow = heat;
        widen(&scale, &board->sources[i], heat);
    }
    if (board->loss_count > 0U) {
        widen(&scale, &board->loss_scale, 1.0);
    }
    return scale;
}

static bool accept(CpCalcResult *result, const CpSheetResult *sheet)
{
    if (sheet->status == CP_SHEET_SOLVED) {
        return true;
    }
    if (sheet->status == CP_SHEET_BESIDE) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "hole or copper beside the board");
        return false;
    }
    if (sheet->status == CP_SHEET_INVALID || sheet->status == CP_SHEET_OPEN) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT,
                       sheet->status == CP_SHEET_OPEN ? "place of a heat source"
                                                      : "board drawing");
        return false;
    }
    cp_calc_refuse(result, CP_CALC_REASON_NOT_CONVERGED, "sheet solution");
    return false;
}

/* The highest temperature that the solution permits. */
static double find_highest(const CpHeatBoard *board, const Scale *scale,
                           const CpSheetResult *sheet)
{
    double rise = fmax(sheet->potential.high, 0.0);
    for (uint32_t i = 0U; i < board->source_count; ++i) {
        rise = fmax(rise, sheet->high[i]);
    }
    return board->ambient.high + rise * scale->high;
}

/* Finish a temperature. No result is valid if a part of the board is too hot. */
static void finish_rise(CpCalcResult *result, const CpHeatBoard *board, const Scale *scale,
                        const double rise[2], double highest)
{
    const double low = board->ambient.low + rise[0] * scale->low;
    const double high = fmin(board->ambient.high + rise[1] * scale->high, highest);
    if (cp_calc_require(result, (size_t)BOARD_HOTTEST, highest)) {
        (void)cp_calc_finish(result, 0.5 * (low + high), low, high);
    }
}

static void finish_heat(const CpHeatBoard *board, const Scale *scale, CpHeatAnswer *answer)
{
    const CpSheetResult *sheet = &answer->sheet;
    const double highest = find_highest(board, scale, sheet);
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        CpCalcResult *source = &answer->source[i];
        if (i >= board->source_count) {
            cp_calc_refuse(source, CP_CALC_REASON_NOTHING_EXAMINED, "heat source");
        } else if (accept(source, sheet)) {
            const double rise[2] = {sheet->low[i], sheet->high[i]};
            finish_rise(source, board, scale, rise, highest);
        }
    }
    if (!accept(&answer->peak, sheet)) {
        return;
    }
    if (!sheet->potential.found) {
        cp_calc_refuse(&answer->peak, CP_CALC_REASON_NOTHING_EXAMINED, "board");
        return;
    }
    const double rise[2] = {sheet->potential.low, INFINITY};
    answer->peak_at = sheet->potential.at;
    answer->peak_layer = sheet->potential.layer;
    finish_rise(&answer->peak, board, scale, rise, highest);
}

static void start_heat(const CpHeatBoard *board, CpHeatAnswer *answer)
{
    const CpCalcModel *source = board != NULL && board->loss_count > 0U ? &warm_source_model
                                                                       : &source_model;
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        cp_calc_start(&answer->source[i], source, CP_CALC_DEGC);
    }
    cp_calc_start(&answer->peak, &peak_model, CP_CALC_DEGC);
    answer->peak_at.x = 0;
    answer->peak_at.y = 0;
    answer->peak_layer = 0U;
    answer->sheet.status = CP_SHEET_INVALID;
}

void cp_heat_solve(CpSheetWork *work, const CpHeatBoard *board, CpHeatAnswer *answer)
{
    CpSheetLayer layers[CP_COPPER_MAX_LAYERS];
    CpSheetTerminal terminals[CP_SHEET_MAX_TERMINALS];
    CpSheetProblem problem = {0};
    if (answer == NULL) {
        return;
    }
    start_heat(board, answer);
    if (work == NULL || board == NULL) {
        cp_calc_refuse(&answer->peak, CP_CALC_REASON_NOTHING_EXAMINED, "board");
        for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
            cp_calc_refuse(&answer->source[i], CP_CALC_REASON_NOTHING_EXAMINED, "board");
        }
        return;
    }
    bool ok = examine_board(&answer->peak, board);
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        ok = (bool)(examine_board(&answer->source[i], board) && ok);
    }
    if (!ok) {
        return;
    }
    make_layers(board, layers);
    make_contacts(board, work->contacts);
    const Scale scale = make_sources(board, terminals);
    problem.drawing = board->drawing;
    problem.layers = layers;
    problem.layer_count = board->sheet_count;
    problem.contacts = work->contacts;
    problem.contact_count = board->contact_count;
    problem.terminals = terminals;
    problem.terminal_count = board->source_count;
    problem.patches = board->losses;
    problem.patch_count = board->loss_count;
    problem.board = true;
    problem.edge_nm = cp_copper_edge_nm(&board->edge);
    problem.window_nm = start_square_nm;
    problem.target = board->target > 0.0 ? board->target : default_target;
    problem.max_cells = board->max_cells > 0U ? board->max_cells : (uint32_t)CP_TREE_MAX_CELLS;
    cp_sheet_solve(work, &problem, &answer->sheet);
    finish_heat(board, &scale, answer);
}

/* Take the reason of the cause for a result that must not stay. */
static void withdraw(CpCalcResult *result, const CpCalcResult *cause)
{
    if (result->state != CP_CALC_NOT_CHECKED) {
        cp_calc_start(result, result->model, result->unit);
        (void)cp_calc_use(result, cause);
    }
}

/* The current and the heat need each other: without one, the other has no
 * result. */
static void withdraw_all(CpHeatJoule *answer, const CpCalcResult *cause)
{
    static const CpSheetGuide no_guide = {0.0, {0, 0}, 0U, false};
    const CpCalcResult reason = *cause;
    answer->copper.density_guide = no_guide;
    answer->copper.hole_guide = no_guide;
    answer->copper.hole = CP_SHEET_NO_TERMINAL;
    withdraw(&answer->heat.peak, &reason);
    withdraw(&answer->copper.power, &reason);
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        withdraw(&answer->heat.source[i], &reason);
        withdraw(&answer->copper.drop[i], &reason);
    }
}

/* Give the heat of the current to the board. */
static void use_losses(CpHeatBoard *heated, const CpCopperNet *net,
                       const CpCopperAnswer *copper)
{
    const CpCalcResult *power = &copper->power;
    heated->losses = net->losses;
    heated->loss_count = copper->sheet.loss_count;
    heated->loss_scale.given = true;
    heated->loss_scale.low = power->low / power->value;
    heated->loss_scale.high = power->high / power->value;
}

/* Solve the current and then the heat. False if one of them has no result. */
static bool solve_both(CpSheetWork *work, const CpCopperNet *net, CpHeatBoard *heated,
                       CpHeatJoule *answer)
{
    cp_copper_solve(work, net, &answer->copper);
    if (answer->copper.power.state != CP_CALC_CALCULATED) {
        start_heat(heated, &answer->heat);
        withdraw_all(answer, &answer->copper.power);
        return false;
    }
    use_losses(heated, net, &answer->copper);
    cp_heat_solve(work, heated, &answer->heat);
    if (answer->heat.peak.state != CP_CALC_CALCULATED) {
        withdraw_all(answer, &answer->heat.peak);
        return false;
    }
    return true;
}

void cp_heat_joule(CpSheetWork *work, const CpCopperNet *net, const CpHeatBoard *board,
                   CpHeatJoule *answer)
{
    if (answer == NULL) {
        return;
    }
    answer->rounds = 0U;
    if (net == NULL || board == NULL) {
        cp_copper_solve(work, NULL, &answer->copper);
        cp_heat_solve(work, NULL, &answer->heat);
        return;
    }
    CpCopperNet warm = *net;
    CpHeatBoard heated = *board;
    warm.temperature = board->ambient;
    warm.heats = true;
    heated.loss_count = 1U; /* There is heat of a current, also before it is known. */
    cp_copper_start(&warm, &answer->copper);
    start_heat(&heated, &answer->heat);
    if (board->loss_count > 0U || net->sheet_count != board->sheet_count) {
        cp_calc_refuse(&answer->heat.peak, CP_CALC_REASON_INVALID_INPUT,
                       board->loss_count > 0U ? "losses of the board" : "layers of the net");
        withdraw_all(answer, &answer->heat.peak);
        return;
    }
    /* The copper would give its own name to this temperature. */
    if (!cp_copper_take(&answer->heat.peak, (size_t)BOARD_AMBIENT, &board->ambient)) {
        withdraw_all(answer, &answer->heat.peak);
        return;
    }
    for (uint32_t i = 0U; i < (uint32_t)JOULE_ROUNDS; ++i) {
        answer->rounds = i + 1U;
        if (!solve_both(work, &warm, &heated, answer)) {
            return;
        }
        /* The copper of the first solution must not be cooler than the second. */
        const double spare = warm.temperature.high - answer->heat.peak.high;
        if (spare >= 0.0 && spare <= 3.0 * joule_step) {
            return;
        }
        warm.temperature.high = answer->heat.peak.high + joule_step;
    }
    cp_calc_refuse(&answer->heat.peak, CP_CALC_REASON_NOT_CONVERGED, "copper temperature");
    withdraw_all(answer, &answer->heat.peak);
}
