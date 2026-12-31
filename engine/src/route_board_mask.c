#include "route_board_inner.h"

/* The openings of the solder mask that are drawn on the board: graphic shapes, zones, and
 * pads without copper.
 *
 * KiCad reports an opening with copper of two nets, because solder can connect them. So
 * the new copper of a net keeps away from each opening that has no copper of this net. This
 * includes an opening without copper: a track in it would have no protection. When an opening
 * has copper of the net, a new track can go through it. Without that, no track could leave a
 * pad that is in an opening.
 *
 * The opening around a pad with copper follows from the pad. It is not here, because it is
 * usually smaller than the clearance between two nets. Texts on a mask layer are not here
 * either: the index has no outline of the letters. */

enum {
    /* The two masks. The layer Margin is the last one of all sides. */
    MASKS = 2,
    SIDES = 3
};

/* One mask layer and the copper below it, or the layer Margin. */
typedef struct {
    CpBoardLayer mask;
    uint32_t copper;
} Side;

static Side side_of(const CpBoardIndex *index, uint32_t number)
{
    static const char *const names[SIDES] = {"F.Mask", "B.Mask", "Margin"};
    const Side side = {
        cp_board_layer_find(index, names[number]),
        number == 0U || index->copper_count == 0U ? 0U : index->copper_count - 1U
    };
    return side;
}

/* Is this pad only an opening? */
static bool is_opening(const CpBoardIndex *index, const CpBoardPad *pad, CpBoardLayer mask)
{
    bool copper = false;
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        copper = (bool)(copper || cp_board_layer_has(pad->layers, (CpBoardLayer)i));
    }
    return (bool)(!copper && cp_board_layer_has(pad->layers, mask));
}

static bool is_on_mask(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer mask)
{
    switch (ref.kind) {
    case CP_BOARD_KIND_PAD:
        return is_opening(index, &index->pads[ref.index], mask);
    case CP_BOARD_KIND_ZONE:
        return cp_board_layer_has(index->zones[ref.index].layers, mask);
    case CP_BOARD_KIND_SHAPE:
        return (bool)(index->shapes[ref.index].layer == mask);
    default:
        return false;
    }
}

/* The number of shapes that an object has at most. */
static uint32_t shapes_of(const CpBoardIndex *index, CpBoardRef ref)
{
    uint32_t count = 1U;
    if (ref.kind == CP_BOARD_KIND_ZONE) {
        count = index->zones[ref.index].fill_count;
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[ref.index];
        for (uint32_t i = 0U; i < pad->copper_count; ++i) {
            count += index->copper[pad->first_copper + i].primitive_count;
        }
    } else {
        /* A drawn shape is one shape. */
    }
    return count;
}

/* Find the next object with an opening on this side. The lines on the layer Margin are an edge for
 * KiCad: copper on each layer keeps the clearance of the board edge to them. KiCad does not look at
 * texts, zones, pads and dimensions there. */
static bool next_opening(const CpBoardIndex *index, uint32_t number, CpBoardRef *ref)
{
    const CpBoardLayer mask = side_of(index, number).mask;
    const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    CpBoardSearch search = {{{0U, 0U}}, all};
    if (mask == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        return false;
    }
    search.layers.bits[mask / 64U] = (uint64_t)1U << (mask % 64U);
    while (cp_board_search_next(index, &search, ref)) {
        if (is_on_mask(index, *ref, mask)
            && (number < (uint32_t)MASKS || ref->kind == CP_BOARD_KIND_SHAPE)) {
            return true;
        }
    }
    return false;
}

uint32_t cp_route_mask_shapes(const CpBoardIndex *index)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)SIDES; ++i) {
        CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
        while (next_opening(index, i, &ref)) {
            count += shapes_of(index, ref);
        }
    }
    return count;
}

/* Add the shapes of one object as areas or edges. */
static bool add_opening(CpRouteBoard *work, CpGeomShapes *list, CpBoardRef ref, uint32_t number)
{
    const Side side = side_of(work->source.index, number);
    const bool edge = number >= (uint32_t)MASKS;
    /* The shapes of the geometry are only for copper layers. An opening has the same shape
     * as copper that is drawn in the same way, so here each layer is a copper layer. */
    CpBoardIndex view = *work->source.index;
    const uint32_t first = list->shape_count;
    CpRouteItem item = {0};
    view.copper_count = view.layer_count;
    if (cp_geom_board_shapes(&view, ref, side.mask, list) != CP_GEOM_OK) {
        return false;
    }
    /* KiCad makes lines of a curve, and the geometry makes others. Each has its error. */
    item.kind = edge ? CP_ROUTE_EDGE : CP_ROUTE_AREA;
    item.layers = edge ? cp_route_all_layers(work) : 1U << side.copper;
    item.net = CP_BOARD_NONE;
    item.object = cp_route_object_number((uint32_t)ref.kind, ref.index);
    item.clearance = (edge ? work->job.edge_clearance : work->options.mask_clearance)
        + work->source.board->curve_error + (int32_t)CP_GEOM_ROUND_ERROR_NM;
    for (uint32_t i = first; i < list->shape_count; ++i) {
        item.shape = list->shapes[i];
        cp_route_put_item(work, &item);
    }
    return true;
}

bool cp_route_add_openings(CpRouteBoard *work, CpGeomShapes *list, CpError *error)
{
    bool good = true;
    work->mask_first = work->item_count;
    for (uint32_t i = 0U; good && i < (uint32_t)SIDES; ++i) {
        CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
        while (good && next_opening(work->source.index, i, &ref)) {
            CpBoardFacts facts;
            good = (bool)(cp_board_facts(work->source.index, ref, &facts)
                          && (!cp_route_boxes_touch(&facts.box, &work->scene.region)
                              || add_opening(work, list, ref, i)));
        }
        if (i < (uint32_t)MASKS) {
            work->mask_count = work->item_count - work->mask_first;
        }
    }
    return good || cp_route_refuse(error, "limit_exceeded",
        "An opening of the solder mask is too large, or there is no memory for it.");
}

/* At the limit of the work, the opening stays closed. */
static bool has_copper(CpRouteBoard *work, const CpRouteItem *opening)
{
    CpBoardBox box = {{0, 0}, {0, 0}};
    bool found = false;
    if (cp_geom_box(&opening->shape, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; !found && i < work->piece_count && work->steps < work->step_limit; ++i) {
        const CpRoutePiece *piece = &work->pieces[i];
        CpGeomGap gap = {0};
        if ((piece->layers & opening->layers) != 0U && cp_route_boxes_touch(&piece->box, &box)) {
            work->steps += (uint64_t)CP_ROUTE_STEPS_PER_PAIR * piece->shape.count * opening->shape.count;
            found = (bool)(cp_geom_distance(&piece->shape, &opening->shape, &gap) == CP_GEOM_OK
                           && gap.distance == 0);
        }
    }
    return found;
}

void cp_route_close_openings(CpRouteBoard *work)
{
    for (uint32_t i = 0U; i < work->mask_count; ++i) {
        CpRouteItem *opening = &work->items[work->mask_first + i];
        const bool closed = (bool)!has_copper(work, opening);
        opening->no_tracks = closed;
        opening->no_vias = closed;
    }
}
