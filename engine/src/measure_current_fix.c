#include "measure_current.h"
#include <math.h>
#include "geom_mesh.h"
#include "geom_net.h"

/* Edits for the rules of the current: wider tracks, and more vias at a layer change.
 *
 * Each step looks for the worst place and adds edits there. The next step measures the copper
 * with these edits again. So the last measurement gives the value that the rule has after the
 * fix. A fix must meet the limit: a part of it helps nobody. */

enum {
    MORE = 1000000, /* The space around new copper that can matter. */
    GRID = 200000,  /* The step between places for a new via. */
    GRID_STEPS = 15 /* To each side of an existing via. */
};

/* ---- Wider tracks -------------------------------------------------------------------------- */

bool cp_measure_fix_width(CpMeasure *m, CpBoardRef track, int32_t width)
{
    const CpBoardSegment *record = &m->index->tracks[track.index];
    CpMeasureNew copper = {NULL, {{0U, 0U}}, record->net, (unsigned)CP_BOARD_KEEPOUT_TRACKS};
    CpMeasureEdit *edit = &m->fix.edits[m->fix.count];
    if (record->locked || m->fix.count >= (uint32_t)CP_MEASURE_EDITS) {
        return false;
    }
    cp_measure_zero(edit, sizeof *edit);
    edit->kind = CP_MEASURE_EDIT_WIDTH;
    edit->width = width;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_board_text_copy(m->index, record->source.uuid, edit->uuid, sizeof edit->uuid)
        || edit->uuid[0] == '\0'
        || !cp_measure_room_read(m, cp_measure_larger_box(record->box, (int64_t)width + MORE),
                                 CP_BOARD_NONE)
        || !cp_measure_shapes(m, track, record->layer, &m->shapes)
        || m->shapes.shape_count != 1U) {
        return false;
    }
    m->shapes.shapes[0].radius = width / 2;
    copper.shape = &m->shapes.shapes[0];
    copper.layers.bits[0] = 1ULL << record->layer;
    if (!cp_measure_room_copper(m, &copper)) {
        return false;
    }
    m->fix.count++;
    return true;
}

static bool fix_width(CpMeasure *m, int64_t least)
{
    for (uint32_t i = 0U; i <= (uint32_t)CP_MEASURE_EDITS; ++i) {
        CpMeasureWidth width;
        cp_measure_find_width(m, &width);
        if (!width.found) {
            return false;
        }
        const CpMeasureRange range = cp_measure_spread_smallest(&width.all);
        if (range.low - range.error >= least) {
            m->fix.predicted = width.narrow.width;
            return true;
        }
        /* Only the width of a track can change. A track that is wide enough already has its
         * neck at another object. */
        if (!width.narrow.track || width.narrow.object.kind != CP_BOARD_KIND_TRACK
            || width.narrow.width >= least
            || !cp_measure_fix_width(m, width.narrow.object, (int32_t)least)) {
            return false;
        }
    }
    return false;
}

/* Make the narrowest track wider until all of the current in it is below the limit. If the
 * current has other ways, this would give each of them the full width, so there is no fix. */
static bool fix_density(CpMeasure *m, double most)
{
    enum { STEP = 10000 }; /* A width with two decimals in millimetres. */
    for (uint32_t i = 0U; i <= (uint32_t)CP_MEASURE_EDITS; ++i) {
        CpMeasureDensity worst;
        if (!cp_measure_find_density(m, &worst) || worst.unsure) {
            return false;
        }
        if (worst.high <= most) {
            m->fix.predicted = (int64_t)llround(worst.value);
            return true;
        }
        const CpMeasureNarrowest *narrow = &worst.narrow[0];
        const double copper = (double)m->stack.copper[worst.necks[0].layer];
        /* The upper limit is the density in the cross-section without its margin. */
        const double section = (double)narrow->width * copper - worst.margin;
        const double wide = (section * worst.high / most + worst.margin) / copper;
        const double steps = ceil(wide / (double)STEP);
        if (!narrow->track || narrow->object.kind != CP_BOARD_KIND_TRACK
            || !(steps * (double)STEP < (double)CP_GEOM_MAX_RADIUS_NM)
            || (int64_t)steps * (int64_t)STEP <= narrow->width
            || !cp_measure_fix_width(m, narrow->object, (int32_t)steps * (int32_t)STEP)) {
            return false;
        }
    }
    return false;
}

/* ---- More vias ------------------------------------------------------------------------------ */

/* A new via at a layer change, beside the vias that are there. */
typedef struct {
    uint32_t net;
    CpBoardLayer layers[2]; /* On the two sides of the layer change. */
    int32_t parts[2];       /* The pieces of copper on these layers. */
    CpBoardPoint near;
    int32_t size;
    int32_t drill;
    double width; /* The copper at the via is at least so wide. */
} NewVia;

/* A via of the layer change gives the size. A plated pad cannot do that, so use another via
 * of the net then. */
static bool find_size(const CpMeasure *m, const CpMeasureVias *vias, NewVia *via)
{
    const CpBoardNet *net = &m->index->nets[vias->net];
    const uint32_t shown = vias->change.count < (uint32_t)CP_MEASURE_PLACES
        ? vias->change.count : (uint32_t)CP_MEASURE_PLACES;
    CpBoardRef found = {CP_BOARD_KIND_NONE, 0U};
    for (uint32_t i = 0U; i < net->item_count && found.kind == CP_BOARD_KIND_NONE; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        found = ref.kind == CP_BOARD_KIND_VIA ? ref : found;
    }
    for (uint32_t i = 0U; i < shown; ++i) {
        const CpBoardRef ref = cp_measure_link_object(m, net, vias->change.vias[i]);
        found = ref.kind == CP_BOARD_KIND_VIA ? ref : found;
    }
    if (found.kind == CP_BOARD_KIND_NONE) {
        return false;
    }
    via->size = m->index->vias[found.index].size;
    via->drill = m->index->vias[found.index].drill;
    return true;
}

/* The complete hole is in the two pieces of copper, and these are as wide as the way there. In
 * narrower copper beside the way, a via can be a part of no layer change. */
static bool is_in_copper(CpMeasure *m, const NewVia *via, CpBoardPoint at)
{
    const CpGeomShape hole = {&at, 1U, via->drill / 2, false};
    for (uint32_t i = 0U; i < 2U; ++i) {
        const CpGeomMesh *mesh = cp_measure_mesh(m, via->net, via->layers[i]);
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        int32_t part = 0;
        if (mesh == NULL || cp_geom_part_at(mesh, at, &part) != CP_GEOM_OK
            || part != via->parts[i]
            || cp_geom_edge_distance(mesh, &hole, CP_GEOM_EDGE_ANY, &gap) != CP_GEOM_OK
            || gap.distance == 0
            || cp_geom_circle_at(mesh, cp_geom_tri_best(mesh, at), at, via->width).width
                < via->width) {
            return false;
        }
    }
    return true;
}

/* Solder flows into a via in a pad, so a new via must be beside the pads. */
static bool is_in_pad(const CpMeasure *m, const NewVia *via, CpBoardPoint at)
{
    const CpBoardNet *net = &m->index->nets[via->net];
    const CpBoardBox point = {at, at};
    const CpBoardBox box = cp_measure_larger_box(point, via->size / 2);
    for (uint32_t i = 0U; i < net->pad_count; ++i) {
        const CpBoardBox pad = m->index->pads[m->index->net_items[net->first_item + i].index].box;
        if (pad.min.x <= box.max.x && box.min.x <= pad.max.x && pad.min.y <= box.max.y
            && box.min.y <= pad.max.y) {
            return true;
        }
    }
    return false;
}

static bool is_free(CpMeasure *m, const NewVia *via, CpBoardPoint at)
{
    const CpGeomShape shape = {&at, 1U, via->size / 2, false};
    CpMeasureNew copper = {&shape, {{UINT64_MAX, UINT64_MAX}}, via->net,
                           (unsigned)CP_BOARD_KEEPOUT_VIAS};
    for (uint32_t i = 0U; i < m->fix.count; ++i) {
        const CpBoardPoint apart = cp_measure_apart(at, m->fix.edits[i].at);
        const int64_t space = (int64_t)via->size + GRID;
        if ((int64_t)apart.x * apart.x + (int64_t)apart.y * apart.y < space * space) {
            return false;
        }
    }
    return (bool)(!is_in_pad(m, via, at) && cp_measure_room_copper(m, &copper)
                  && is_in_copper(m, via, at));
}

/* Find the free place that is nearest to the layer change. */
static bool find_place(CpMeasure *m, const NewVia *via, CpBoardPoint *found)
{
    enum { LINE = 2 * GRID_STEPS + 1 };
    int64_t best = INT64_MAX;
    for (int32_t i = 0; i < (int32_t)LINE * (int32_t)LINE; ++i) {
        const int32_t x = i % (int32_t)LINE - (int32_t)GRID_STEPS;
        const int32_t y = i / (int32_t)LINE - (int32_t)GRID_STEPS;
        const CpBoardPoint by = {x * (int32_t)GRID, y * (int32_t)GRID};
        const CpBoardPoint at = cp_measure_moved(via->near, by);
        const int64_t far = (int64_t)x * x + (int64_t)y * y;
        if (far < best && is_free(m, via, at)) {
            best = far;
            *found = at;
        }
    }
    return (bool)(best < INT64_MAX);
}

static bool add_via(CpMeasure *m, const NewVia *via)
{
    CpBoardPoint found = {0, 0};
    if (m->fix.count >= (uint32_t)CP_MEASURE_EDITS || !find_place(m, via, &found)) {
        return false;
    }
    CpMeasureEdit *edit = &m->fix.edits[m->fix.count];
    cp_measure_zero(edit, sizeof *edit);
    edit->kind = CP_MEASURE_EDIT_VIA;
    edit->at = found;
    edit->width = via->size;
    edit->drill = via->drill;
    if (!cp_board_text_copy(m->index, m->index->nets[via->net].name, edit->net,
                            sizeof edit->net)) {
        return false;
    }
    m->fix.count++;
    return true;
}

/* Add the missing vias at this layer change. */
static bool add_vias(CpMeasure *m, const CpMeasureVias *vias, uint32_t missing)
{
    enum { REACH = GRID * GRID_STEPS + MORE };
    const CpGeomLink first = m->passages.net->links[vias->change.vias[0]];
    NewVia via = {.net = vias->net, .layers = {vias->change.from, vias->change.to},
                  .near = first.at, .width = vias->change.width};
    const CpBoardBox point = {first.at, first.at};
    /* The copper of the board is enough to find a place. */
    cp_measure_trial_end(m);
    if (!find_size(m, vias, &via)
        || !cp_measure_room_read(m, cp_measure_larger_box(point, (int64_t)REACH),
                                 CP_BOARD_NONE)) {
        return false;
    }
    for (uint32_t i = 0U; i < 2U; ++i) {
        const CpGeomMesh *mesh = cp_measure_mesh(m, via.net, via.layers[i]);
        if (mesh == NULL || cp_geom_part_at(mesh, first.at, &via.parts[i]) != CP_GEOM_OK
            || via.parts[i] <= 0) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < missing; ++i) {
        if (!add_via(m, &via)) {
            return false;
        }
    }
    return true;
}

static bool fix_vias(CpMeasure *m, int64_t least)
{
    const uint32_t wanted = (uint32_t)((least + CP_OBL_SCALE - 1) / CP_OBL_SCALE);
    for (uint32_t i = 0U; i <= (uint32_t)CP_MEASURE_EDITS; ++i) {
        CpMeasureVias vias;
        cp_measure_find_vias(m, &vias);
        if (!vias.change.found) {
            return false;
        }
        if (vias.change.count >= wanted) {
            m->fix.predicted = (int64_t)vias.change.count * CP_OBL_SCALE;
            return true;
        }
        if (vias.change.count == 0U || !add_vias(m, &vias, wanted - vias.change.count)) {
            return false;
        }
    }
    return false;
}

/* ---- The rules ------------------------------------------------------------------------------ */

static bool has_least(const CpOblLimit *limit)
{
    return (bool)(limit->has_min && limit->min > 0
                  && limit->min <= (int64_t)CP_GEOM_MAX_RADIUS_NM);
}

void cp_measure_fix_current(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    bool found = false;
    if (rule == CP_OBL_CURRENT_COPPER_WIDTH && has_least(limit)) {
        found = fix_width(m, limit->min);
    } else if (rule == CP_OBL_CURRENT_VIA_COUNT && has_least(limit)) {
        found = fix_vias(m, limit->min);
    } else if (rule == CP_OBL_CURRENT_DENSITY && limit->has_max && limit->max > 0) {
        found = fix_density(m, (double)limit->max);
    } else {
        found = false;
    }
    cp_measure_trial_end(m);
    if (!found) {
        m->fix.count = 0U;
    }
}
