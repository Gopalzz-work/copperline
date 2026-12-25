#include "calc_copper.h"

#include <math.h>

/* The limits of all models in this file, in this order. */
enum {
    LIMIT_TEMPERATURE = 0,
    LIMIT_RESISTIVITY = 1,
    LIMIT_THICKNESS = 2,
    LIMIT_EXTRA = 3 /* The width of a trace, or the window of a density. */
};

static const CpCalcLimit trace_limits[] = {
    {"copper temperature", CP_CALC_DEGC, -55.0, 200.0},
    {"copper resistivity at 20 degC", CP_CALC_OHM_METRE, 1.6e-8, 2.5e-8},
    {"copper thickness", CP_CALC_METRE, 5e-6, 1e-3},
    {"trace width", CP_CALC_METRE, 2.5e-5, 1.0},
    {"trace length", CP_CALC_METRE, 1e-5, 10.0}
};
static const CpCalcLimit density_limits[] = {
    {"copper temperature", CP_CALC_DEGC, -55.0, 200.0},
    {"copper resistivity at 20 degC", CP_CALC_OHM_METRE, 1.6e-8, 2.5e-8},
    {"copper thickness", CP_CALC_METRE, 5e-6, 1e-3},
    {"density window divided by copper thickness", CP_CALC_RATIO, 1.0, 1e5}
};
static const CpCalcLimit plating_limit = {
    "hole plating thickness", CP_CALC_METRE, 5e-6, 2e-4
};
static const CpCalcLimit distance_limit = {
    "distance between copper layers", CP_CALC_METRE, 1e-6, 1e-2
};
static const CpCalcLimit drill_limit = {
    "plating divided by drill radius", CP_CALC_RATIO, 0.0, 1.0
};
static const CpCalcLimit edge_limit = {"edge tolerance", CP_CALC_METRE, 0.0, 1e-3};
static const CpCalcLimit current_limit = {
    "highest current of a terminal", CP_CALC_AMPERE, 1e-9, 1e5
};

static const char source_text[] =
    "Ohm's law in thin sheets. Limits of the power by the principles of Dirichlet and Thomson. "
    "The resistivity is linear in the temperature: 0.00393 for each K from 20 degC.";

static const CpCalcModel trace_model = {
    "copper.trace.v1", "resistivity * length / (width * thickness)",
    "Ohm's law. The resistivity is linear in the temperature: 0.00393 for each K from 20 degC.",
    "The range is from the tolerances of the input. Corners, pads and the shape of the etched "
    "edges are not included.",
    CP_CALC_ERROR_BOUND, trace_limits, sizeof trace_limits / sizeof trace_limits[0]
};
static const CpCalcModel drop_model = {
    "copper.sheet_drop.v1", "Direct current in the drawn copper of all layers and holes",
    source_text,
    "The exact solution for each input in the given tolerances is in the range. Connectors, "
    "solder, parts and the current through the thickness of a layer are not included.",
    CP_CALC_ERROR_BOUND, trace_limits, 3U
};
static const CpCalcModel warm_drop_model = {
    "copper.warm_sheet_drop.v1",
    "Direct current in the drawn copper of all layers and holes, at an estimated temperature",
    source_text,
    "An estimate: the range is that of copper.sheet_drop.v1, for copper between the ambient and "
    "the calculated highest temperature of the board.",
    CP_CALC_ERROR_ESTIMATE, trace_limits, 3U
};
static const CpCalcModel density_model = {
    "copper.sheet_density.v1",
    "Highest mean current density in a square window: integral of J^2 / integral of J",
    source_text,
    "An estimate: the difference between two solutions, the tolerances, and 7 % for the place "
    "and the rotation of the window and for the size of the squares. The upper value has 5 % more "
    "if the lower one is less than half of it. At a sharp inner corner the "
    "density depends on the size of the window. The density of a neck is higher than the mean if "
    "the neck is shorter than 1.25 windows or if the window also has other copper of the net. A "
    "small neck can stay hidden in large squares: use a smaller target if a net has long tracks.",
    CP_CALC_ERROR_ESTIMATE, density_limits, sizeof density_limits / sizeof density_limits[0]
};
static const CpCalcModel hole_model = {
    "copper.hole_density.v1", "Current in the plating of the hole with the highest density",
    source_text,
    "An estimate: the difference between two solutions, the tolerances, and 0.1 % for the "
    "rounding. The current is taken as equal around the hole.",
    CP_CALC_ERROR_ESTIMATE, trace_limits, 3U
};

static const double temperature_factor = 0.00393; /* For each K from 20 degC. */
static const double pi = 3.14159265358979323846;
static const double m_per_nm = 1e-9;
/* For the place and the rotation of the window, and for the size of the squares.
 * docs/calc-current-heat.md has the comparison. */
static const double window_error = 0.07;
/* If the density in one network is less than half of that in the other one, the first network
 * closes a slit, and only the second one shows the density at the end of the slit. It is up to
 * 10 % too low there. */
static const double one_side = 0.5;
static const double one_side_error = 0.05;
/* The current in a hole is a small difference between two potentials. */
static const double hole_error = 1e-3;
static const double default_target = 0.02;
static const double sum_tolerance = 1e-6;
/* The squares in a layer can be too large if its density is lower than this part of
 * the highest one. */
static const double quiet_part = 0.25;
/* If the density of a layer is more than this many times the highest one in the second network,
 * the squares at the highest place are too rough. The real density can then be above the values
 * of both networks: the first one has a wider narrow place there, and the second one has less
 * current. */
static const double most_rough = 3.0;
/* The name of the missing input tells the user what can help. */
static const char narrow_text[] =
    "squares for narrow copper: use a larger window, a smaller edge tolerance or more squares";

bool cp_copper_have(CpCalcResult *result, const CpCopperRange *input, const char *name)
{
    if (input == NULL || !input->given) {
        cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT, name);
        return false;
    }
    if (!isfinite(input->low) || !isfinite(input->high) || input->low > input->high) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, name);
        return false;
    }
    return true;
}

bool cp_copper_take(CpCalcResult *result, size_t limit, const CpCopperRange *input)
{
    if (result == NULL || result->model == NULL || limit >= result->model->limit_count) {
        cp_calc_refuse(result, CP_CALC_REASON_UNFINISHED, NULL);
        return false;
    }
    if (!cp_copper_have(result, input, result->model->limits[limit].input)) {
        return false;
    }
    const bool low = cp_calc_require(result, limit, input->low);
    return (bool)(cp_calc_require(result, limit, input->high) && low);
}

/* The same for a limit that only some inputs need. */
static bool take_range(CpCalcResult *result, const CpCalcLimit *limit,
                       const CpCopperRange *input)
{
    if (!cp_copper_have(result, input, limit->input)) {
        return false;
    }
    const bool low = cp_calc_require_range(result, limit, input->low);
    return (bool)(cp_calc_require_range(result, limit, input->high) && low);
}

bool cp_copper_have_edge(CpCalcResult *result, const CpCopperRange *edge)
{
    if (!cp_copper_have(result, edge, edge_limit.input)) {
        return false;
    }
    if (edge->low < 0.0) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, edge_limit.input);
        return false;
    }
    return cp_calc_require_range(result, &edge_limit, edge->high);
}

bool cp_copper_have_target(CpCalcResult *result, double target)
{
    if (isfinite(target) && target >= 0.0) {
        return true;
    }
    cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "target for the range of the power");
    return false;
}

/* The squares of the solution start at the window, so all results need it. */
static bool have_window(CpCalcResult *result, int32_t window_nm)
{
    if (window_nm >= (int32_t)CP_SHEET_MIN_WINDOW_NM
        && window_nm < (int32_t)CP_COPPER_MAX_EXTENT_NM / 2) {
        return true;
    }
    cp_calc_refuse(result, window_nm == 0 ? CP_CALC_REASON_MISSING_INPUT
                                          : CP_CALC_REASON_INVALID_INPUT, "density window");
    return false;
}

int32_t cp_copper_edge_nm(const CpCopperRange *edge)
{
    if (edge == NULL) {
        return 0;
    }
    /* A part of a nanometre is only the rounding of the conversion. */
    return (int32_t)ceil(fmin(edge->high, edge_limit.high) / m_per_nm - 1e-3);
}

double cp_copper_plating_area(double drill, double plating) // NOLINT(bugprone-easily-swappable-parameters)
{
    return pi * (drill - plating) * plating;
}

static double resistivity_at(double at_20, double temperature) // NOLINT(bugprone-easily-swappable-parameters)
{
    return at_20 * (1.0 + temperature_factor * (temperature - 20.0));
}

void cp_copper_trace(CpCalcResult *result, const CpCopperTrace *trace)
{
    cp_calc_start(result, &trace_model, CP_CALC_OHM);
    if (result == NULL || trace == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "trace");
        return;
    }
    bool ok = cp_copper_take(result, (size_t)LIMIT_TEMPERATURE, &trace->temperature);
    ok = (bool)(cp_copper_take(result, (size_t)LIMIT_RESISTIVITY, &trace->resistivity) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)LIMIT_THICKNESS, &trace->thickness) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)LIMIT_EXTRA, &trace->width) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)LIMIT_EXTRA + 1U, &trace->length) && ok);
    if (!ok) {
        return;
    }
    const double low = resistivity_at(trace->resistivity.low, trace->temperature.low)
        * trace->length.low / (trace->width.high * trace->thickness.high);
    const double high = resistivity_at(trace->resistivity.high, trace->temperature.high)
        * trace->length.high / (trace->width.low * trace->thickness.low);
    (void)cp_calc_finish(result, 0.5 * (low + high), low, high);
}

static bool examine_hole(CpCalcResult *result, const CpCopperNet *net,
                         const CpCopperContact *contact)
{
    const double radius = 0.5 * (double)contact->area.width * m_per_nm;
    if (contact->area.form != CP_COPPER_DISC || contact->bottom >= net->sheet_count) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "hole");
        return false;
    }
    if (!take_range(result, &plating_limit, &contact->plating)
        || !cp_calc_require_range(result, &drill_limit, contact->plating.high / radius)) {
        return false;
    }
    for (uint32_t layer = contact->top; layer < contact->bottom; ++layer) {
        if (!take_range(result, &distance_limit, &net->sheets[layer].distance)) {
            return false;
        }
    }
    return true;
}

/* The current of the reference is minus the sum of the others. If it is given too, the
 * sum of all must be 0: with a difference, a part of the net is missing. */
static bool examine_sum(CpCalcResult *result, const CpCopperNet *net)
{
    double sum = 0.0;
    double all = 0.0;
    bool given = false;
    for (uint32_t i = 0U; i < net->terminal_count; ++i) {
        if (net->terminals[i].given || !net->terminals[i].reference) {
            sum += net->terminals[i].current;
            all += fabs(net->terminals[i].current);
        }
        given = (bool)(given || (net->terminals[i].reference && net->terminals[i].given));
    }
    if (given && !(fabs(sum) <= sum_tolerance * all)) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "sum of the currents");
        return false;
    }
    return true;
}

/* Find what the net does not have. */
static bool examine_terminals(CpCalcResult *result, const CpCopperNet *net)
{
    uint32_t references = 0U;
    double most = 0.0;
    if (net->terminals == NULL || net->terminal_count < 2U
        || net->terminal_count > (uint32_t)CP_SHEET_MAX_TERMINALS) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "terminals");
        return false;
    }
    for (uint32_t i = 0U; i < net->terminal_count; ++i) {
        const CpCopperTerminal *terminal = &net->terminals[i];
        if (terminal->reference) {
            references++;
            continue;
        }
        if (!terminal->given) {
            cp_calc_refuse(result, CP_CALC_REASON_MISSING_INPUT, "current of a terminal");
            return false;
        }
        if (!isfinite(terminal->current)) {
            cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "current of a terminal");
            return false;
        }
        most = fmax(most, fabs(terminal->current));
    }
    if (references != 1U) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "reference terminal");
        return false;
    }
    if (!(most > 0.0)) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "current of a terminal");
        return false;
    }
    return (bool)(examine_sum(result, net)
                  && cp_calc_require_range(result, &current_limit, most));
}

/* Check all inputs for one result. */
static bool examine_net(CpCalcResult *result, const CpCopperNet *net)
{
    if (net == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "net");
        return false;
    }
    if (net->sheets == NULL || net->sheet_count == 0U
        || net->sheet_count > (uint32_t)CP_COPPER_MAX_LAYERS || net->drawing.shapes == NULL
        || net->drawing.shape_count == 0U) {
        cp_calc_refuse(result, CP_CALC_REASON_NOTHING_EXAMINED, "copper");
        return false;
    }
    if (!cp_copper_have_target(result, net->target) || !have_window(result, net->window_nm)) {
        return false;
    }
    if (net->contacts == NULL || net->contact_count > (uint32_t)CP_SHEET_MAX_CONTACTS) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "contacts");
        return false;
    }
    if (net->heats && (net->losses == NULL
                       || net->loss_capacity < (uint32_t)CP_COPPER_MIN_LOSSES)) {
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "room for the losses");
        return false;
    }
    bool ok = examine_terminals(result, net);
    ok = (bool)(cp_copper_take(result, (size_t)LIMIT_TEMPERATURE, &net->temperature) && ok);
    ok = (bool)(cp_copper_take(result, (size_t)LIMIT_RESISTIVITY, &net->resistivity) && ok);
    ok = (bool)(cp_copper_have_edge(result, &net->edge) && ok);
    for (uint32_t i = 0U; i < net->sheet_count; ++i) {
        ok = (bool)(cp_copper_take(result, (size_t)LIMIT_THICKNESS, &net->sheets[i].thickness)
                    && ok);
    }
    for (uint32_t i = 0U; i < net->contact_count && ok; ++i) {
        if (net->contacts[i].terminal == CP_SHEET_NO_TERMINAL) {
            ok = examine_hole(result, net, &net->contacts[i]);
        }
    }
    return ok;
}

void cp_copper_start(const CpCopperNet *net, CpCopperAnswer *answer)
{
    if (answer == NULL) {
        return;
    }
    const CpCalcModel *drop = net != NULL && net->heats ? &warm_drop_model : &drop_model;
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        cp_calc_start(&answer->drop[i], drop, CP_CALC_VOLT);
    }
    cp_calc_start(&answer->power, drop, CP_CALC_WATT);
    cp_calc_start(&answer->density, &density_model, CP_CALC_AMPERE_PER_SQUARE_METRE);
    cp_calc_start(&answer->hole_density, &hole_model, CP_CALC_AMPERE_PER_SQUARE_METRE);
    cp_calc_start(&answer->hole_current, &hole_model, CP_CALC_AMPERE);
    answer->hole = CP_SHEET_NO_TERMINAL;
    answer->open_terminal = CP_SHEET_NO_TERMINAL;
    answer->density_at.x = 0;
    answer->density_at.y = 0;
    answer->density_layer = 0U;
    answer->density_guide.given = false;
    answer->density_guide.low = 0.0;
    answer->density_guide.high = 0.0;
    answer->sheet.status = CP_SHEET_INVALID;
    answer->sheet.loss_count = 0U;
}

/* The density is constant through the thickness only in a larger window. */
static void examine_window(CpCalcResult *density, const CpCopperNet *net)
{
    if (!examine_net(density, net) || net == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < net->sheet_count; ++i) {
        (void)cp_calc_require(density, (size_t)LIMIT_EXTRA,
                              (double)net->window_nm * m_per_nm / net->sheets[i].thickness.high);
    }
}

/* Convert the net to sheets with a best and a worst value. */
static void make_problem(const CpCopperNet *net, CpSheetLayer *layers, CpSheetContact *contacts,
                         CpSheetTerminal *terminals, CpSheetProblem *problem)
{
    const double best = 1.0 / resistivity_at(net->resistivity.low, net->temperature.low);
    const double worst = 1.0 / resistivity_at(net->resistivity.high, net->temperature.high);
    for (uint32_t i = 0U; i < net->sheet_count; ++i) {
        const CpSheetLayer layer = {
            {best * net->sheets[i].thickness.high, worst * net->sheets[i].thickness.low},
            {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0},
            {net->sheets[i].distance.low, net->sheets[i].distance.high}
        };
        layers[i] = layer;
        if (!net->sheets[i].distance.given) {
            layers[i].gap[CP_SHEET_BEST] = 0.0;
            layers[i].gap[CP_SHEET_WORST] = 0.0;
        }
    }
    for (uint32_t i = 0U; i < net->contact_count; ++i) {
        const CpCopperContact *from = &net->contacts[i];
        const double drill = (double)from->area.width * m_per_nm;
        const bool hole = (bool)(from->terminal == CP_SHEET_NO_TERMINAL);
        contacts[i].area = from->area;
        contacts[i].top = from->top;
        contacts[i].bottom = from->bottom;
        contacts[i].terminal = from->terminal;
        contacts[i].barrel[CP_SHEET_BEST] =
            hole ? best * cp_copper_plating_area(drill, from->plating.high) : 0.0;
        contacts[i].barrel[CP_SHEET_WORST] =
            hole ? worst * cp_copper_plating_area(drill, from->plating.low) : 0.0;
    }
    /* A current out of the copper gives a positive potential: the drop. */
    for (uint32_t i = 0U; i < net->terminal_count; ++i) {
        terminals[i].ground = net->terminals[i].reference;
        terminals[i].flow = net->terminals[i].reference ? 0.0 : net->terminals[i].current;
    }
    problem->drawing = net->drawing;
    problem->layers = layers;
    problem->layer_count = net->sheet_count;
    problem->contacts = contacts;
    problem->contact_count = net->contact_count;
    problem->terminals = terminals;
    problem->terminal_count = net->terminal_count;
    problem->losses = net->losses;
    problem->loss_capacity = net->loss_capacity;
    problem->edge_nm = cp_copper_edge_nm(&net->edge);
    problem->window_nm = net->window_nm;
    problem->target = net->target > 0.0 ? net->target : default_target;
    problem->max_cells = net->max_cells > 0U ? net->max_cells : (uint32_t)CP_TREE_MAX_CELLS;
}

/* Give a result the reason that the sheets have no solution. */
static bool accept(CpCalcResult *result, const CpSheetResult *sheet)
{
    switch (sheet->status) {
    case CP_SHEET_SOLVED:
        return true;
    case CP_SHEET_OPEN:
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "copper path to a terminal");
        return false;
    case CP_SHEET_UNBOUNDED:
        cp_calc_refuse(result, CP_CALC_REASON_NOT_CONVERGED, "copper path to a terminal");
        return false;
    case CP_SHEET_TOO_LARGE:
    case CP_SHEET_NOT_CONVERGED:
        cp_calc_refuse(result, CP_CALC_REASON_NOT_CONVERGED, "sheet solution");
        return false;
    case CP_SHEET_BESIDE:
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "hole without copper");
        return false;
    case CP_SHEET_TOO_MANY_EDGES:
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT,
                       "copper edges: at most 1048576 in all layers and pads");
        return false;
    case CP_SHEET_INVALID:
    default:
        cp_calc_refuse(result, CP_CALC_REASON_INVALID_INPUT, "copper drawing");
        return false;
    }
}

/* Find the layer with the highest density. */
static void finish_density(const CpCopperNet *net, CpCopperAnswer *answer)
{
    double low = 0.0;
    double high = 0.0;
    bool unresolved = false;
    bool found = false;
    bool settled = true;
    for (uint32_t i = 0U; i < net->sheet_count; ++i) {
        const CpSheetPeak *peak = &answer->sheet.density[i];
        const CpCopperRange *thickness = &net->sheets[i].thickness;
        unresolved = (bool)(unresolved || peak->unresolved);
        if (!peak->found) {
            continue;
        }
        low = fmax(low, peak->low / thickness->high);
        if (!found || peak->high / thickness->low > high) {
            high = peak->high / thickness->low;
            answer->density_at = peak->at;
            answer->density_layer = i;
            found = true;
        }
    }
    for (uint32_t i = 0U; i < net->sheet_count; ++i) {
        const CpSheetPeak *peak = &answer->sheet.density[i];
        settled = (bool)(settled && (!peak->found
            || (peak->settled && peak->high <= most_rough * peak->worst)
            || peak->high / net->sheets[i].thickness.low < quiet_part * high));
    }
    if (!found) {
        cp_calc_refuse(&answer->density, CP_CALC_REASON_NOTHING_EXAMINED, "copper");
        return;
    }
    high *= low < one_side * high ? 1.0 + one_side_error : 1.0;
    low *= 1.0 - window_error;
    high *= 1.0 + window_error;
    if (unresolved || !settled) {
        const CpCopperRange guide = {true, low, high};
        answer->density_guide = guide;
        cp_calc_refuse(&answer->density, CP_CALC_REASON_NOT_CONVERGED,
                       unresolved ? narrow_text : "squares for the density window");
        return;
    }
    (void)cp_calc_finish(&answer->density, 0.5 * (low + high), low, high);
}

static void finish_hole(const CpCopperNet *net, CpCopperAnswer *answer)
{
    const CpSheetPeak *peak = &answer->sheet.barrel;
    if (!peak->found) {
        cp_calc_refuse(&answer->hole_density, CP_CALC_REASON_NOTHING_EXAMINED, "hole");
        cp_calc_refuse(&answer->hole_current, CP_CALC_REASON_NOTHING_EXAMINED, "hole");
        return;
    }
    answer->hole = answer->sheet.barrel_contact;
    const CpCopperContact *contact = &net->contacts[answer->hole];
    const double drill = (double)contact->area.width * m_per_nm;
    const double least = peak->low * (1.0 - hole_error);
    const double most = peak->high * (1.0 + hole_error);
    const double low = least / cp_copper_plating_area(drill, contact->plating.high);
    const double high = most / cp_copper_plating_area(drill, contact->plating.low);
    (void)cp_calc_finish(&answer->hole_density, 0.5 * (low + high), low, high);
    (void)cp_calc_finish(&answer->hole_current, 0.5 * (least + most), least, most);
}

static bool examine_all(const CpCopperNet *net, CpCopperAnswer *answer)
{
    bool ok = examine_net(&answer->power, net);
    examine_window(&answer->density, net);
    (void)examine_net(&answer->hole_density, net);
    (void)examine_net(&answer->hole_current, net);
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        ok = (bool)(examine_net(&answer->drop[i], net) && ok);
    }
    return ok;
}

void cp_copper_solve(CpSheetWork *work, const CpCopperNet *net, CpCopperAnswer *answer)
{
    CpSheetLayer layers[CP_COPPER_MAX_LAYERS];
    CpSheetTerminal terminals[CP_SHEET_MAX_TERMINALS];
    CpSheetProblem problem = {0};
    if (answer == NULL) {
        return;
    }
    cp_copper_start(net, answer);
    if (!examine_all(work == NULL ? NULL : net, answer) || net == NULL) {
        return;
    }
    make_problem(net, layers, work->contacts, terminals, &problem);
    cp_sheet_solve(work, &problem, &answer->sheet);
    const CpSheetResult *sheet = &answer->sheet;
    if (sheet->status == CP_SHEET_OPEN || sheet->status == CP_SHEET_UNBOUNDED) {
        answer->open_terminal = sheet->terminal;
    }
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_TERMINALS; ++i) {
        CpCalcResult *drop = &answer->drop[i];
        if (i >= net->terminal_count) {
            cp_calc_refuse(drop, CP_CALC_REASON_NOTHING_EXAMINED, "terminal");
        } else if (accept(drop, sheet)) {
            (void)cp_calc_finish(drop, 0.5 * (sheet->low[i] + sheet->high[i]), sheet->low[i],
                                 sheet->high[i]);
        }
    }
    if (accept(&answer->power, sheet)) {
        const double low = sheet->power[CP_SHEET_BEST];
        const double high = sheet->power[CP_SHEET_WORST];
        (void)cp_calc_finish(&answer->power, 0.5 * (low + high), low, high);
    }
    if (accept(&answer->density, sheet)) {
        finish_density(net, answer);
    }
    const bool hole = accept(&answer->hole_density, sheet);
    if (accept(&answer->hole_current, sheet) && hole) {
        finish_hole(net, answer);
    }
}
