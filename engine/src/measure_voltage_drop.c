#include "measure_current.h"
#include <math.h>
#include "measure_flow.h"

/* The voltage drop in the path of a current: CP_OBL_CURRENT_VOLTAGE_DROP.
 *
 * The drop needs the resistance of the copper at its highest temperature. That temperature needs
 * the cooling of the board, and nobody gives it. The drop also needs the plating of the vias. So
 * this check calculates only a lower limit: all copper has the ambient temperature, and a hole
 * is full of copper. A real board with this copper has a higher drop. If the lower limit is
 * above the limit of the obligation, the rule fails. In all other cases it is not checked. */

enum {
    /* The solution of calc_copper.h stops at this number of squares. For a track of 30 mm, the
     * lower limit is then 1 % to 11 % too low, and the solution needs 0.15 s to 0.25 s. With four
     * times more squares, it is 0.5 % to 5 % too low, but the solution needs 5 s. */
    SQUARES = 16000,
    /* The size of the first squares is a multiple of this. The density in such a window has no
     * use here. */
    WINDOW = 100000,
    MOST_PLATING = 200000,  /* The model of calc_copper.h has no thicker plating. */
    EDGE = CP_GEOM_ROUND_ERROR_NM + CP_GEOM_GRID_ERROR_NM /* The error of a drawn arc. */
};

static const double metre = 1e-9; /* One nanometre. */
static const double scale = 1e-6; /* One millionth: see CP_OBL_SCALE. */

static CpCopperRange known(double value)
{
    const CpCopperRange range = {true, value, value};
    return range;
}

/* ---- The drawing -------------------------------------------------------------------------- */

static void add_copper(struct CpMeasureFlow *flow, const CpCopperShape *shape)
{
    if (flow->shape_count < (uint32_t)CP_COPPER_MAX_SHAPES) {
        flow->shapes[flow->shape_count] = *shape;
        flow->shape_count++;
    } else {
        flow->full = true;
    }
}

/* The area inside an outline, without its radius. */
static void add_area(struct CpMeasureFlow *flow, const CpGeomShape *shape, uint8_t layer)
{
    const CpCopperShape area = {.form = CP_COPPER_POLYGON, .layer = layer,
                                .first_point = flow->point_count, .point_count = shape->count};
    if (shape->count > (uint32_t)CP_COPPER_MAX_POINTS - flow->point_count) {
        flow->full = true;
        return;
    }
    for (uint32_t i = 0U; i < shape->count; ++i) {
        flow->points[flow->point_count + i] = shape->points[i];
    }
    flow->point_count += shape->count;
    add_copper(flow, &area);
}

/* Add a shape as an area and as lines with a width. Only an area can have no radius. */
static void add_shape(struct CpMeasureFlow *flow, const CpGeomShape *shape, uint8_t layer)
{
    const uint32_t sides = shape->filled ? shape->count : shape->count - 1U;
    if (shape->filled) {
        add_area(flow, shape, layer);
    }
    if (shape->count == 1U && shape->radius > 0) {
        const CpCopperShape disc = {.form = CP_COPPER_DISC, .layer = layer,
                                    .start = shape->points[0], .width = 2 * shape->radius};
        add_copper(flow, &disc);
    }
    for (uint32_t i = 0U; i < sides && shape->radius > 0; ++i) {
        const CpCopperShape line = {
            .form = CP_COPPER_TRACK, .layer = layer, .start = shape->points[i],
            .end = shape->points[(i + 1U) % shape->count], .width = 2 * shape->radius};
        add_copper(flow, &line);
    }
}

static void add_contact(struct CpMeasureFlow *flow, const CpCopperContact *contact)
{
    if (flow->contact_count < (uint32_t)CP_SHEET_MAX_CONTACTS) {
        flow->contacts[flow->contact_count] = *contact;
        flow->contact_count++;
    } else {
        flow->full = true;
    }
}

/* The copper of one object on one layer. The pad of an end has one voltage everywhere, because
 * of its solder and its pin. */
static bool add_object(CpMeasure *m, CpBoardRef ref, uint8_t layer, uint32_t terminal)
{
    struct CpMeasureFlow *flow = m->flow;
    const uint32_t first = flow->shape_count;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_shapes(m, ref, (CpBoardLayer)layer, &m->shapes)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        add_shape(flow, &m->shapes.shapes[i], layer);
    }
    for (uint32_t i = first; i < flow->shape_count && terminal != CP_SHEET_NO_TERMINAL; ++i) {
        const CpCopperContact contact = {.area = flow->shapes[i], .top = layer, .bottom = layer,
                                         .terminal = terminal};
        add_contact(flow, &contact);
    }
    return true;
}

/* ---- Holes -------------------------------------------------------------------------------- */

static int32_t drill_of(const CpMeasure *m, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_VIA) {
        return m->index->vias[ref.index].drill;
    }
    const CpBoardPoint drill = m->index->pads[ref.index].drill;
    return drill.x > drill.y ? drill.x : drill.y;
}

/* A hole with the thickest plating that is possible. */
static void add_hole(CpMeasure *m, CpBoardRef ref)
{
    CpGeomLink link;
    if (!cp_geom_board_link(m->index, ref, &link)) {
        return;
    }
    const int32_t drill = drill_of(m, ref);
    const int32_t most = drill / 2 < (int32_t)MOST_PLATING ? drill / 2 : (int32_t)MOST_PLATING;
    uint8_t top = UINT8_MAX;
    uint8_t bottom = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (((link.layers >> i) & 1U) != 0U) {
            top = top == UINT8_MAX ? (uint8_t)i : top;
            bottom = (uint8_t)i;
        }
    }
    const CpCopperContact hole = {
        .area = {.form = CP_COPPER_DISC, .layer = top, .start = link.at, .width = drill},
        .top = top, .bottom = bottom, .terminal = CP_SHEET_NO_TERMINAL,
        .plating = known((double)most * metre)};
    add_contact(m->flow, &hole);
}

/* The terminal of a pad: 0 or 1 for the pads of the two ends. */
static uint32_t terminal_of(const CpMeasure *m, const CpMeasureTie *ways, CpBoardRef ref)
{
    const uint32_t ends[2] = {ways->one, ways->two};
    for (uint32_t i = 0U; i < 2U && ref.kind == CP_BOARD_KIND_PAD; ++i) {
        uint32_t pad = ref.index;
        if (cp_measure_end_next(m, &m->passages.ends[ends[i]], &pad) && pad == ref.index) {
            return i;
        }
    }
    return CP_SHEET_NO_TERMINAL;
}

/* All layers of an object. A hole of an end is not necessary: the pad is a terminal there. */
static bool draw_object(CpMeasure *m, CpBoardRef ref, uint32_t terminal)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (!add_object(m, ref, (uint8_t)i, terminal)) {
            return false;
        }
    }
    if (terminal == CP_SHEET_NO_TERMINAL) {
        add_hole(m, ref);
    }
    return true;
}

static bool draw_net(CpMeasure *m, uint32_t net, const CpMeasureTie *ways)
{
    const CpBoardNet *record = &m->index->nets[net];
    struct CpMeasureFlow *flow = m->flow;
    flow->shape_count = 0U;
    flow->point_count = 0U;
    flow->contact_count = 0U;
    flow->full = false;
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        if (!draw_object(m, ref, terminal_of(m, ways, ref))) {
            return false;
        }
    }
    if (flow->full) {
        cp_measure_incomplete(m, "The copper is too large for the calculation of the voltage.");
    }
    return !flow->full;
}

/* ---- The calculation ---------------------------------------------------------------------- */

/* The two inputs of the obligation, in amperes and degrees Celsius. */
typedef struct {
    double current;
    double ambient;
} Load;

/* Return the lower limit of the voltage drop in volts, or a negative number. */
static double solve_net(CpMeasure *m, const Load *load)
{
    struct CpMeasureFlow *flow = m->flow;
    const CpCopperTerminal terminals[2] = {{.reference = true},
                                           {.given = true, .current = load->current}};
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpCopperRange none = {false, 0.0, 0.0};
        flow->layers[i].thickness = known((double)m->stack.copper[i] * metre);
        flow->layers[i].distance = i + 1U >= m->index->copper_count ? none
            : known((double)(cp_measure_stack_middle(&m->stack, i + 1U)
                             - cp_measure_stack_middle(&m->stack, i)) * metre);
    }
    const CpCopperNet net = {
        .drawing = {flow->shapes, flow->shape_count, flow->points, flow->point_count},
        .sheets = flow->layers, .sheet_count = m->index->copper_count,
        .contacts = flow->contacts, .contact_count = flow->contact_count,
        .terminals = terminals, .terminal_count = 2U,
        .resistivity = known(CP_COPPER_RESISTIVITY), .temperature = known(load->ambient),
        .edge = {true, 0.0, (double)EDGE * metre}, .window_nm = (int32_t)WINDOW,
        .max_cells = (uint32_t)SQUARES};
    cp_copper_solve(&flow->sheets, &net, &flow->answer);
    return flow->answer.drop[1].state == CP_CALC_CALCULATED ? flow->answer.drop[1].low : -1.0;
}

/* ---- The path ----------------------------------------------------------------------------- */

typedef struct {
    double drop;  /* The sum of all nets, in volts. */
    double most;  /* The largest one of a net. */
    uint32_t net; /* The net with the largest one. */
    CpBoardRef pads[2];
    CpMeasureNeck neck;
} Path;

/* Add one net of the path. With more than two pads, use the two with the narrowest copper: the
 * drop between each two pads is a lower limit for the highest one. */
static bool add_net(CpMeasure *m, uint32_t net, const Load *load, Path *path)
{
    CpGeomNet *geom = cp_measure_current_copper(m, net);
    if (geom == NULL || !cp_measure_current_ways(m, net, geom)) {
        return false;
    }
    const CpMeasureTie tie = *cp_measure_narrowest_tie(&m->passages);
    CpMeasureNeck neck;
    cp_measure_passage_neck(m, tie.passage, &neck);
    if (!draw_net(m, net, &tie)) {
        return false;
    }
    const double drop = solve_net(m, load);
    if (drop < 0.0) {
        const CpCalcResult *result = &m->flow->answer.drop[1];
        cp_measure_incomplete(m, "The calculation of the voltage in ");
        cp_measure_say_net(m, net);
        cp_measure_say(m, " has no result: ");
        cp_measure_say(m, cp_calc_reason_text(result->reason));
        cp_measure_say(m, result->subject != NULL ? ", " : "");
        cp_measure_say(m, result->subject != NULL ? result->subject : "");
        cp_measure_say(m, ".");
        return false;
    }
    if (drop > path->most || path->net == CP_BOARD_NONE) {
        path->most = drop;
        path->net = net;
        path->pads[0] = m->passages.ends[tie.one].pad;
        path->pads[1] = m->passages.ends[tie.two].pad;
        path->neck = neck;
    }
    path->drop += drop;
    return true;
}

static void say_path(CpMeasure *m, const Path *path, const Load *load)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    const CpMeasurePlace place = {cp_measure_middle(path->neck.from, path->neck.to),
                                  path->neck.layer, none, none};
    cp_measure_say(m, "With ");
    cp_measure_say_value(m, (int64_t)llround(load->current / scale), " A");
    cp_measure_say(m, " and all copper at ");
    cp_measure_say_value(m, (int64_t)llround(load->ambient / scale), " degC");
    cp_measure_say(m, ", the voltage drop is at least ");
    cp_measure_say_value(m, (int64_t)floor(path->drop / scale), " V");
    cp_measure_say(m, ". The largest part is in ");
    cp_measure_say_net(m, path->net);
    cp_measure_say(m, " between ");
    cp_measure_say_object(m, path->pads[0]);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, path->pads[1]);
    cp_measure_say(m, ".");
    cp_measure_place(m, &place);
}

void cp_measure_voltage_drop(CpMeasure *m)
{
    const CpOblInput *ambient = cp_obl_input(m->set, m->item, CP_OBL_INPUT_AMBIENT);
    const Load load = {cp_measure_read_current(m) * scale,
                       ambient != NULL ? (double)ambient->value * scale : 0.0};
    CpMeasureCurrentNets list;
    Path path = {.drop = 0.0, .most = 0.0, .net = CP_BOARD_NONE};
    if (ambient == NULL || !(load.current > 0.0)) {
        cp_measure_incomplete(m, ambient == NULL
                              ? "The obligation gives no ambient temperature." : "");
        return;
    }
    if (!cp_measure_has_thickness(m)) {
        return;
    }
    if (m->flow == NULL) {
        cp_measure_incomplete(m, "This program gives no memory for the calculation of a voltage.");
        return;
    }
    cp_measure_current_nets(m, &list);
    for (uint32_t i = 0U; i < list.count; ++i) {
        (void)add_net(m, list.nets[i], &load, &path);
    }
    if (path.net == CP_BOARD_NONE) {
        return;
    }
    const int64_t value = (int64_t)floor(fmin(path.drop / scale, 1e18));
    const CpMeasureRange range = {value, value, 0};
    cp_measure_value(m, range);
    say_path(m, &path, &load);
    cp_measure_incomplete(m, "The real drop is higher, because the current heats the copper. The "
                             "check does not calculate this temperature: it needs the cooling of "
                             "the board, and neither the board file nor the obligation gives it.");
}
