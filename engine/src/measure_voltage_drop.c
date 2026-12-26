#include "measure_current.h"
#include <math.h>
#include "measure_flow.h"

/* The voltage drop in the path of a current: CP_OBL_CURRENT_VOLTAGE_DROP.
 *
 * The drop needs the resistance of the copper at its highest temperature. That temperature needs
 * the cooling of the board, and nobody gives it. The drop also needs the plating of the vias. So
 * this check calculates only a lower limit: all copper has the ambient temperature, and the
 * plating of a hole is 0.2 mm thick. That is thicker than any real plating. Holes up to 0.4 mm
 * are full of copper then. The finished copper is not thicker than the stackup says: this is an
 * assumption. A real board then has a higher drop. If the lower limit is above the limit of the
 * obligation, the rule fails. In all other cases it is not checked. */

enum {
    /* The solution of calc_copper.h stops at this number of squares. For a track of 30 mm x
     * 1 mm, the lower limit is then 1 % to 11 % too low, and the solution needs 0.15 s to 0.25 s.
     * With four times more squares, it is 0.5 % to 5 % too low, but the solution needs 5 s. A
     * narrow and long track has only a few squares in its width: see the page of these rules. */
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

/* ---- The order of the drawing ---------------------------------------------------------------- */

/* The last digits of the calculation depend on the order of the shapes and of the contacts. So their places
 * give the order, and not the file. */
static bool is_less(int64_t one, int64_t two, bool *decided)
{
    const bool less = (bool)(!*decided && one < two);
    *decided = (bool)(*decided || one != two);
    return less;
}

static bool is_shape_before(const struct CpMeasureFlow *flow, const CpCopperShape *one, const CpCopperShape *two)
{
    const int64_t keys[2][8] = {
        {(int64_t)one->form, one->layer, one->start.x, one->start.y, one->end.x, one->end.y, one->width,
         one->point_count},
        {(int64_t)two->form, two->layer, two->start.x, two->start.y, two->end.x, two->end.y, two->width,
         two->point_count}};
    bool decided = false;
    bool before = false;
    for (uint32_t i = 0U; !decided && i < 8U; ++i) {
        before = is_less(keys[0][i], keys[1][i], &decided);
    }
    for (uint32_t i = 0U; !decided && i < one->point_count; ++i) {
        const CpBoardPoint points[2] = {flow->points[one->first_point + i], flow->points[two->first_point + i]};
        before = is_less(points[0].x, points[1].x, &decided);
        before = (bool)(before || is_less(points[0].y, points[1].y, &decided));
    }
    return before;
}

static bool is_contact_before(const struct CpMeasureFlow *flow, const CpCopperContact *one,
                              const CpCopperContact *two)
{
    if (is_shape_before(flow, &one->area, &two->area) || is_shape_before(flow, &two->area, &one->area)) {
        return is_shape_before(flow, &one->area, &two->area);
    }
    return (bool)(one->terminal < two->terminal);
}

/* One object of a Shellsort: it needs no memory, and objects that are equal are the same. */
typedef struct {
    uint32_t at;
    uint32_t gap;
} Sort;

/* The next object. Return false at the end. at and gap start with the half of the number. */
static bool sort_next(Sort *sort, uint32_t count)
{
    sort->at++;
    if (sort->at >= count) {
        sort->gap /= 2U;
        sort->at = sort->gap;
    }
    return (bool)(sort->gap > 0U);
}

static void order_shapes(struct CpMeasureFlow *flow)
{
    Sort sort = {flow->shape_count / 2U, flow->shape_count / 2U};
    for (bool more = (bool)(sort.gap > 0U); more; more = sort_next(&sort, flow->shape_count)) {
        const CpCopperShape moved = flow->shapes[sort.at];
        uint32_t at = sort.at;
        for (; at >= sort.gap && is_shape_before(flow, &moved, &flow->shapes[at - sort.gap]); at -= sort.gap) {
            flow->shapes[at] = flow->shapes[at - sort.gap];
        }
        flow->shapes[at] = moved;
    }
}

static void order_contacts(struct CpMeasureFlow *flow)
{
    Sort sort = {flow->contact_count / 2U, flow->contact_count / 2U};
    for (bool more = (bool)(sort.gap > 0U); more; more = sort_next(&sort, flow->contact_count)) {
        const CpCopperContact moved = flow->contacts[sort.at];
        uint32_t at = sort.at;
        for (; at >= sort.gap && is_contact_before(flow, &moved, &flow->contacts[at - sort.gap]);
             at -= sort.gap) {
            flow->contacts[at] = flow->contacts[at - sort.gap];
        }
        flow->contacts[at] = moved;
    }
}

/* ---- The net ------------------------------------------------------------------------------ */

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
    order_shapes(flow);
    order_contacts(flow);
    if (flow->full) {
        cp_measure_give_up(m, "The copper is too large for the calculation of the voltage.");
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

/* The calculation of a lower limit gives a slightly different result with the two ends in the other order.
 * So the places of the pads give the order, and not the file. */
static CpMeasureTie order_ends(const CpMeasure *m, const CpMeasureTie *tie)
{
    const CpBoardPoint one = m->index->pads[m->passages.ends[tie->one].pad.index].position;
    const CpBoardPoint two = m->index->pads[m->passages.ends[tie->two].pad.index].position;
    CpMeasureTie ordered = *tie;
    if (two.x < one.x || (two.x == one.x && two.y < one.y)) {
        ordered.one = tie->two;
        ordered.two = tie->one;
    }
    return ordered;
}

/* Add one net of the path. With more than two pads, use the two with the narrowest copper: the
 * drop between each two pads is a lower limit for the highest one. */
static bool add_net(CpMeasure *m, uint32_t net, const Load *load, CpMeasureDrops *path)
{
    CpGeomNet *geom = cp_measure_current_copper(m, net);
    if (geom == NULL || !cp_measure_current_ways(m, net, geom)) {
        return false;
    }
    const CpMeasureTie tie = order_ends(m, cp_measure_narrowest_tie(&m->passages));
    CpMeasureDrop pair = {.net = net, .chain = path->count, .certain = true,
                 .pads = {m->passages.ends[tie.one].pad, m->passages.ends[tie.two].pad}};
    cp_measure_passage_neck(m, tie.passage, &pair.neck);
    if (!draw_net(m, net, &tie)) {
        return false;
    }
    pair.drop = solve_net(m, load);
    if (pair.drop < 0.0) {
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
    path->pairs[path->count] = pair;
    path->count++;
    return true;
}

/* ---- Pairs one after the other ------------------------------------------------------------ */

/* The current goes from a net through a part to the next net. So two pairs are one after the
 * other if both have a pad of the same part. This is certain only for a chain: no part has more
 * than two of the pairs, and the chain is no ring. The drops of a chain add up. If it is not
 * certain, the largest drop of one net is still a lower limit. */

/* The number of other pairs with a pad of the same part as this end. All of them get the same
 * number of the chain. */
static uint32_t join_end(const CpMeasure *m, CpMeasureDrops *path, uint32_t pair, uint32_t end)
{
    const uint32_t part = m->index->pads[path->pairs[pair].pads[end].index].footprint;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < 2U * path->count; ++i) {
        const CpMeasureDrop *other = &path->pairs[i / 2U];
        const uint32_t chains[2] = {path->pairs[pair].chain, other->chain};
        if (i / 2U == pair || m->index->pads[other->pads[i % 2U].index].footprint != part) {
            continue;
        }
        count++;
        for (uint32_t k = 0U; k < path->count; ++k) {
            CpMeasureDrop *next = &path->pairs[k];
            next->chain = next->chain == chains[1] ? chains[0] : next->chain;
        }
    }
    return count;
}

static void find_chains(const CpMeasure *m, CpMeasureDrops *path)
{
    uint32_t open[CP_MEASURE_CURRENT_NETS] = {0U};
    bool shared[CP_MEASURE_CURRENT_NETS] = {false};
    for (uint32_t i = 0U; i < 2U * path->count; ++i) {
        const uint32_t others = join_end(m, path, i / 2U, i % 2U);
        open[i / 2U] += others == 0U ? 1U : 0U;
        shared[i / 2U] = (bool)(shared[i / 2U] || others > 1U);
    }
    for (uint32_t i = 0U; i < path->count; ++i) {
        uint32_t ends = 0U;
        for (uint32_t k = 0U; k < path->count; ++k) {
            const bool same = (bool)(path->pairs[k].chain == path->pairs[i].chain);
            ends += same ? open[k] : 0U;
            path->pairs[i].certain = (bool)(path->pairs[i].certain && !(same && shared[k]));
        }
        path->pairs[i].certain = (bool)(path->pairs[i].certain && ends == 2U);
    }
}

/* A drop that adds up. worst is its largest pair, and count is the number of its pairs. */
typedef struct {
    double drop;
    uint32_t worst;
    uint32_t count;
} Sum;

/* The drop of a pair, with all other pairs of its chain. */
static Sum add_chain(const CpMeasureDrops *path, uint32_t first)
{
    const CpMeasureDrop *start = &path->pairs[first];
    Sum sum = {start->drop, first, 1U};
    for (uint32_t i = 0U; i < path->count && start->certain; ++i) {
        const CpMeasureDrop *next = &path->pairs[i];
        if (i != first && next->chain == start->chain) {
            sum.drop += next->drop;
            sum.worst = next->drop > path->pairs[sum.worst].drop ? i : sum.worst;
            sum.count++;
        }
    }
    return sum;
}

/* The largest drop. There must be a pair. */
static Sum find_sum(const CpMeasureDrops *path)
{
    Sum best = add_chain(path, 0U);
    for (uint32_t i = 1U; i < path->count; ++i) {
        const Sum next = add_chain(path, i);
        best = next.drop > best.drop ? next : best;
    }
    return best;
}

static void say_path(CpMeasure *m, const CpMeasureDrops *path, const Sum *sum, const Load *load)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    const CpMeasureDrop *worst = &path->pairs[sum->worst];
    const CpMeasurePlace place = {cp_measure_middle(worst->neck.from, worst->neck.to),
                                  worst->neck.layer, none, none};
    cp_measure_say(m, "With ");
    cp_measure_say_value(m, (int64_t)llround(load->current / scale), " A");
    cp_measure_say(m, " and all copper at ");
    cp_measure_say_value(m, (int64_t)llround(load->ambient / scale), " degC");
    cp_measure_say(m, ", the voltage drop is at least ");
    cp_measure_say_value(m, (int64_t)floor(sum->drop / scale), " V");
    cp_measure_say(m, ". The largest part is in ");
    cp_measure_say_net(m, worst->net);
    cp_measure_say(m, " between ");
    cp_measure_say_object(m, worst->pads[0]);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, worst->pads[1]);
    cp_measure_say(m, ".");
    if (sum->count < path->count) {
        cp_measure_say(m, "The drops of all nets are not added, because the paths in these nets "
                          "are not one chain of parts.");
    }
    cp_measure_place(m, &place);
}

void cp_measure_voltage_drop(CpMeasure *m)
{
    const CpOblInput *ambient = cp_obl_input(m->set, m->item, CP_OBL_INPUT_AMBIENT);
    const Load load = {cp_measure_read_current(m) * scale,
                       ambient != NULL ? (double)ambient->value * scale : 0.0};
    CpMeasureCurrentNets list;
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
    CpMeasureDrops *path = &m->flow->path;
    path->count = 0U;
    cp_measure_current_nets(m, &list);
    for (uint32_t i = 0U; i < list.count; ++i) {
        (void)add_net(m, list.nets[i], &load, path);
    }
    if (path->count == 0U) {
        return;
    }
    find_chains(m, path);
    const Sum sum = find_sum(path);
    const int64_t value = (int64_t)floor(fmin(sum.drop / scale, 1e18));
    const CpMeasureRange range = {value, value, 0};
    cp_measure_value(m, range);
    say_path(m, path, &sum, &load);
    cp_measure_incomplete(m, "The real drop is higher, because the current heats the copper. The "
                             "check does not calculate this temperature: it needs the cooling of "
                             "the board, and neither the board file nor the obligation gives it.");
}
