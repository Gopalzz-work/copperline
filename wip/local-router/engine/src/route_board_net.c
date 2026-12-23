#include "route_board_inner.h"

/* The connected parts of one net, and the scene to connect them. */

/* ---- Pieces of copper ---------------------------------------------------- */

static bool put_piece(CpRouteBoard *work, const CpRoutePiece *piece)
{
    CpRoutePiece *slot = &work->pieces[work->piece_count];
    if (work->piece_count >= work->piece_capacity) {
        return false;
    }
    *slot = *piece;
    if (cp_geom_box(&piece->shape, &slot->box) != CP_GEOM_OK) {
        return false;
    }
    work->piece_count++;
    return true;
}

/* The copper of one pad is one part. A layer where KiCad removes the unused copper is
 * connected only by the hole. */
static bool add_pad(CpRouteBoard *work, uint32_t index)
{
    const CpDsnJob *job = &work->board->job;
    const CpDsnPad *pad = &job->pads[index];
    const uint32_t first = work->piece_count;
    bool good = true;
    for (uint32_t i = 0U; good && i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper + i];
        CpRoutePiece piece = {0};
        piece.shape = cp_route_shape(job, copper->hole_only ? &pad->hole : &copper->shape);
        piece.layers = cp_route_layers(&copper->layers);
        piece.parent = first;
        piece.pad = index;
        piece.no_zone = pad->no_zone;
        good = put_piece(work, &piece);
    }
    return good;
}

static bool add_line(CpRouteBoard *work, const CpBoardPoint points[2], int32_t size, // NOLINT(bugprone-easily-swappable-parameters)
                     uint32_t layers)
{
    CpRoutePiece piece = {0};
    const bool dot = (bool)(points[0].x == points[1].x && points[0].y == points[1].y);
    piece.shape.points = points;
    piece.shape.count = dot ? 1U : 2U;
    piece.shape.radius = size / 2;
    piece.layers = layers;
    piece.parent = work->piece_count;
    piece.pad = CP_BOARD_NONE;
    return put_piece(work, &piece);
}

static bool add_via(CpRouteBoard *work, const CpBoardPoint *at, int32_t size, // NOLINT(bugprone-easily-swappable-parameters)
                    uint32_t layers)
{
    CpRoutePiece piece = {0};
    piece.shape.points = at;
    piece.shape.count = 1U;
    piece.shape.radius = size / 2;
    piece.layers = layers;
    piece.parent = work->piece_count;
    piece.pad = CP_BOARD_NONE;
    return put_piece(work, &piece);
}

static bool add_zone(CpRouteBoard *work, const CpBoardZone *zone)
{
    const CpBoardIndex *index = work->index;
    bool good = true;
    for (uint32_t i = 0U; good && i < zone->fill_count; ++i) {
        const CpBoardPolygon *fill =
            &index->polygons[zone->first_polygon + zone->outline_count + i];
        CpRoutePiece piece = {0};
        if (fill->layer >= index->copper_count || fill->point_count < 3U) {
            continue;
        }
        piece.shape.points = &index->points[fill->first_point];
        piece.shape.count = fill->point_count;
        piece.shape.filled = true;
        piece.layers = 1U << fill->layer;
        piece.parent = work->piece_count;
        piece.pad = CP_BOARD_NONE;
        piece.fill = (bool)!zone->teardrop;
        piece.teardrop = zone->teardrop;
        good = put_piece(work, &piece);
    }
    return good;
}

static bool add_board_copper(CpRouteBoard *work, uint32_t net)
{
    const CpDsnJob *job = &work->board->job;
    bool good = true;
    for (uint32_t i = 0U; good && i < job->pad_count; ++i) {
        good = job->pads[i].net != net || add_pad(work, i);
    }
    for (uint32_t i = 0U; good && i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        good = wire->net != net || add_line(work, wire->ends, wire->width, 1U << wire->layer);
    }
    for (uint32_t i = 0U; good && i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpDsnViaType *type = &job->via_types[via->type];
        good = via->net != net
            || add_via(work, &via->position, type->size, cp_route_layers(&type->layers));
    }
    for (uint32_t i = 0U; good && i < work->index->counts.zones; ++i) {
        const CpBoardZone *zone = &work->index->zones[i];
        good = zone->net != net || zone->rule_area || add_zone(work, zone);
    }
    return good;
}

static bool add_new_copper(CpRouteBoard *work, uint32_t net)
{
    const uint32_t count = work->board->job.layer_count;
    const uint32_t all = count >= (uint32_t)CP_ROUTE_MAX_LAYERS ? UINT32_MAX : (1U << count) - 1U;
    bool good = true;
    for (uint32_t i = 0U; good && i < work->copper_count; ++i) {
        const CpRouteNew *copper = &work->copper[i];
        good = copper->net != net
            || add_line(work, copper->points, copper->size,
                        copper->drill > 0 ? all : 1U << copper->layer);
    }
    return good;
}

/* ---- Connected parts ----------------------------------------------------- */

static uint32_t root_of(CpRoutePiece *pieces, uint32_t index)
{
    uint32_t at = index;
    while (pieces[at].parent != at) {
        pieces[at].parent = pieces[pieces[at].parent].parent;
        at = pieces[at].parent;
    }
    return at;
}

bool cp_route_boxes_touch(const CpBoardBox *first, const CpBoardBox *second)
{
    return (bool)(first->min.x <= second->max.x && second->min.x <= first->max.x
                  && first->min.y <= second->max.y && second->min.y <= first->max.y);
}

static bool can_touch(const CpRoutePiece *first, const CpRoutePiece *second)
{
    const bool fill = (bool)(first->fill || second->fill);
    return (bool)((first->layers & second->layers) != 0U
                  && cp_route_boxes_touch(&first->box, &second->box)
                  && !(fill && (first->no_zone || second->no_zone)));
}

/* Is a corner of the first fill in the second one? */
static bool has_corner_in(const CpRoutePiece *first, const CpRoutePiece *second)
{
    bool found = false;
    for (uint32_t i = 0U; i < first->shape.count && !found; ++i) {
        const CpBoardPoint corner = first->shape.points[i];
        const CpBoardBox at = {corner, corner};
        int64_t depth = -1;
        found = (bool)(cp_route_boxes_touch(&at, &second->box)
                       && cp_geom_depth(&second->shape, corner, &depth) == CP_GEOM_OK
                       && depth >= 0);
    }
    return found;
}

/* KiCad connects two zones when a corner of one is in the other. This also is much faster
 * than the distance between two large outlines. */
static bool is_touching(const CpRoutePiece *first, const CpRoutePiece *second)
{
    CpGeomGap gap = {0};
    if (first->fill && second->fill) {
        return has_corner_in(first, second) || has_corner_in(second, first);
    }
    return (bool)(cp_geom_distance(&first->shape, &second->shape, &gap) == CP_GEOM_OK
                  && gap.distance == 0);
}

/* Join two pieces if they touch. */
static void join_pieces(CpRoutePiece *pieces, uint32_t first, uint32_t second)
{
    if (!can_touch(&pieces[first], &pieces[second])) {
        return;
    }
    const uint32_t one = root_of(pieces, first);
    const uint32_t other = root_of(pieces, second);
    if (one != other && is_touching(&pieces[first], &pieces[second])) {
        /* The smaller number is the root, so that the order of the parts is fixed. */
        pieces[one < other ? other : one].parent = one < other ? one : other;
    }
}

static void join_all(CpRouteBoard *work)
{
    for (uint32_t i = 1U; i < work->piece_count; ++i) {
        for (uint32_t k = 0U; k < i; ++k) {
            join_pieces(work->pieces, i, k);
        }
    }
}

/* ---- Groups -------------------------------------------------------------- */

/* The parts of the net that the router connects. */
typedef struct {
    uint32_t roots[CP_ROUTE_MAX_GROUPS];
    uint32_t count;
    bool full;
} Groups;

static uint32_t group_of(const Groups *groups, uint32_t root)
{
    uint32_t i = 0U;
    while (i < groups->count && groups->roots[i] != root) {
        ++i;
    }
    return i;
}

static void add_group(Groups *groups, uint32_t root)
{
    if (group_of(groups, root) < groups->count) {
        return;
    }
    if (groups->count >= (uint32_t)CP_ROUTE_MAX_GROUPS) {
        groups->full = true;
        return;
    }
    groups->roots[groups->count] = root;
    groups->count++;
}

/* Find the piece of a pad of the index. */
static uint32_t find_piece(const CpRouteBoard *work, uint32_t record)
{
    for (uint32_t i = 0U; i < work->piece_count; ++i) {
        const uint32_t pad = work->pieces[i].pad;
        if (pad != CP_BOARD_NONE && work->pads[pad] == record) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* The parts with a pad of the request, or with any pad of the net. */
static bool find_groups(CpRouteBoard *work, const CpRouteBoardNet *net, Groups *groups,
                        CpError *error)
{
    for (uint32_t i = 0U; i < net->pad_count; ++i) {
        const uint32_t piece = find_piece(work, net->pads[i]);
        if (piece == CP_BOARD_NONE) {
            return cp_route_refuse(error, "invalid_route_pad",
                "A pad of the request is not a pad of the net, or a track cannot end in it.");
        }
        add_group(groups, root_of(work->pieces, piece));
    }
    for (uint32_t i = 0U; net->pad_count == 0U && i < work->piece_count; ++i) {
        const uint32_t pad = work->pieces[i].pad;
        if (pad != CP_BOARD_NONE && work->pads[pad] != CP_BOARD_NONE) {
            add_group(groups, root_of(work->pieces, i));
        }
    }
    if (groups->count == 0U) {
        return cp_route_refuse(error, "invalid_route_net", "The net has no pad to connect.");
    }
    return !groups->full || cp_route_refuse(error, "limit_exceeded",
        "The net has too many parts that are not connected. Name the pads to connect.");
}

/* ---- Ends ---------------------------------------------------------------- */

static bool put_end(CpRouteBoard *work, const CpRouteEnd *end)
{
    if (work->scene.end_count >= (uint32_t)CP_ROUTE_MAX_ENDS) {
        return false;
    }
    work->ends[work->scene.end_count] = *end;
    work->scene.end_count++;
    return true;
}

/* The radius of the largest circle at the position of the pad in its copper on one layer, or
 * -1. */
static int64_t room_on(const CpDsnJob *job, const CpDsnPad *pad, uint32_t layer)
{
    int64_t best = -1;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper + i];
        const CpGeomShape shape = cp_route_shape(job, &copper->shape);
        int64_t depth = -1;
        if (cp_dsn_layer_has(&copper->layers, layer)
            && cp_geom_depth(&shape, pad->position, &depth) == CP_GEOM_OK && depth > best) {
            best = depth;
        }
    }
    return best;
}

/* The same for all layers. */
static int32_t room_at(const CpRouteBoard *work, const CpDsnPad *pad)
{
    const CpDsnJob *job = &work->board->job;
    int64_t smallest = (int64_t)CP_GEOM_MAX_RADIUS_NM;
    for (uint32_t layer = 0U; layer < job->layer_count; ++layer) {
        const int64_t best = room_on(job, pad, layer);
        smallest = best >= 0 && best < smallest ? best : smallest;
    }
    return (int32_t)smallest;
}

/* Is the copper of the pad on this layer far enough from all other copper? KiCad adds this
 * copper again when a new track touches the hole. */
static bool copper_fits(const CpRouteBoard *work, const CpDsnCopper *copper, uint32_t layer)
{
    const CpGeomShape shape = cp_route_shape(&work->board->job, &copper->shape);
    CpBoardBox box = {{0, 0}, {0, 0}};
    bool fits = (bool)(cp_geom_box(&shape, &box) == CP_GEOM_OK);
    for (uint32_t i = 0U; fits && i < work->board_items; ++i) {
        const CpRouteItem *item = &work->items[i];
        const int32_t needed = item->clearance > work->rule.clearance
            ? item->clearance : work->rule.clearance;
        CpGeomGap gap = {0};
        if ((item->layers & (1U << layer)) == 0U || item->net == work->rule.net
            || item->kind != CP_ROUTE_COPPER) {
            continue;
        }
        fits = (bool)(cp_geom_distance(&shape, &item->shape, &gap) == CP_GEOM_OK
                      && gap.distance >= needed);
    }
    return fits;
}

/* The layers without copper around the hole on which a track can touch it. */
static uint32_t hole_layers(const CpRouteBoard *work, const CpDsnCopper *copper)
{
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < work->board->job.layer_count; ++i) {
        if (cp_dsn_layer_has(&copper->layers, i) && copper_fits(work, copper, i)) {
            layers |= 1U << i;
        }
    }
    return layers;
}

/* The layers on which a track can end at the position of the pad. */
static uint32_t open_layers(const CpRouteBoard *work, const CpDsnPad *pad)
{
    const CpDsnJob *job = &work->board->job;
    uint32_t layers = 0U;
    int64_t depth = -1;
    bool in_hole = false;
    if (pad->hole.point_count > 0U) {
        const CpGeomShape hole = cp_route_shape(job, &pad->hole);
        in_hole = (bool)(cp_geom_depth(&hole, pad->position, &depth) == CP_GEOM_OK && depth > 0);
    }
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper + i];
        if (!copper->hole_only) {
            layers |= cp_route_layers(&copper->layers);
        } else if (in_hole) {
            layers |= hole_layers(work, copper);
        } else {
            /* The track would not touch the hole. */
        }
    }
    return layers;
}

static bool put_pad(CpRouteBoard *work, uint32_t index, uint32_t group) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnPad *pad = &work->board->job.pads[index];
    CpRouteEnd end = {0};
    end.shape.points = &pad->position;
    end.shape.count = 1U;
    end.shape.radius = room_at(work, pad);
    end.layers = open_layers(work, pad);
    end.group = group;
    return end.layers == 0U || put_end(work, &end);
}

typedef enum {
    PASS_PADS = 0,
    PASS_FILLS = 1,
    PASS_LINES = 2,
    PASS_COUNT = 3
} Pass;

static Pass pass_of(const CpRoutePiece *piece)
{
    if (piece->pad != CP_BOARD_NONE) {
        return PASS_PADS;
    }
    return piece->shape.filled ? PASS_FILLS : PASS_LINES;
}

/* Pads first, then areas, then tracks and vias. When there are too many, the last ones are
 * left out: the router then does not start from them, but the net is still correct. */
static void put_ends(CpRouteBoard *work, const Groups *groups)
{
    work->scene.end_count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)PASS_COUNT * work->piece_count; ++i) {
        const uint32_t place = i % work->piece_count;
        const CpRoutePiece *piece = &work->pieces[place];
        const uint32_t group = group_of(groups, root_of(work->pieces, place));
        const bool first = (bool)(place == 0U || work->pieces[place - 1U].pad != piece->pad);
        if (group >= groups->count || (uint32_t)pass_of(piece) != i / work->piece_count) {
            continue;
        }
        if (piece->pad == CP_BOARD_NONE && !piece->teardrop) {
            const CpRouteEnd end = {piece->shape, piece->layers, group};
            (void)put_end(work, &end);
        } else if (first && !piece->teardrop) {
            (void)put_pad(work, piece->pad, group);
        } else {
            /* The pad is an end already. */
        }
    }
}

/* A part without an end cannot be connected. The router does not see it, so this must not
 * look like a complete net. */
static bool each_group_has_end(const CpRouteBoard *work, const Groups *groups, CpError *error)
{
    bool found = true;
    for (uint32_t i = 0U; found && i < groups->count; ++i) {
        found = false;
        for (uint32_t k = 0U; !found && k < work->scene.end_count; ++k) {
            found = (bool)(work->scene.ends[k].group == i);
        }
    }
    return found || cp_route_refuse(error, "invalid_route_pad",
        "A part of the net has no place where a new track can end.");
}

/* ---- Rule ---------------------------------------------------------------- */

/* The via of the request, or of the net class. */
static void choose_via(const CpRouteBoard *work, const CpRouteBoardNet *net, uint32_t type,
                       CpRouteRule *rule)
{
    if (net->no_vias) {
        return;
    }
    if (net->via_size > 0) {
        rule->via_size = net->via_size;
        rule->via_drill = net->via_drill;
    } else if (type != CP_BOARD_NONE) {
        rule->via_size = work->board->job.via_types[type].size;
        rule->via_drill = work->board->drills[type];
    } else {
        /* No via. */
    }
}

static bool above_minimums(const CpRouteBoard *work, const CpRouteRule *rule, CpError *error)
{
    const CpDsnMinimums *least = &work->options.minimums;
    if (rule->min_width < least->track_width || rule->width < rule->min_width) {
        return cp_route_refuse(error, "invalid_route_width",
            "The width is below the minimum of the board, or below min_width.");
    }
    if (rule->via_size > 0
        && (rule->via_size < least->via_size || rule->via_drill < least->hole_size
            || (rule->via_size - rule->via_drill) / 2 < least->via_ring)) {
        return cp_route_refuse(error, "invalid_route_via",
            "The via is below the minimums of the board.");
    }
    return true;
}

static bool make_rule(CpRouteBoard *work, const CpRouteBoardNet *net, CpError *error)
{
    const CpDsnJob *job = &work->board->job;
    if (net->net >= work->index->net_count || work->board->uses[net->net] != CP_DSN_NET_ROUTED) {
        return cp_route_refuse(error, "invalid_route_net",
            "The net does not exist, or it has copper that a router cannot connect.");
    }
    const CpDsnClass *values = &job->classes[job->nets[net->net].net_class];
    CpRouteRule rule = {0};
    rule.net = net->net;
    rule.width = net->width > 0 ? net->width : values->width;
    rule.min_width = net->min_width > 0 ? net->min_width : rule.width;
    rule.clearance = cp_route_net_clearance(work, net->net);
    rule.hole_clearance = job->hole_clearance;
    rule.hole_to_hole = job->hole_to_hole;
    rule.layers = net->layers != 0U ? net->layers : cp_route_layers(&job->routed_layers);
    choose_via(work, net, values->via, &rule);
    work->rule = rule;
    return above_minimums(work, &rule, error);
}

/* New copper needs the clearance of its net class to an area of the job. */
static void set_areas(CpRouteBoard *work)
{
    for (uint32_t i = 0U; i < work->area_count; ++i) {
        const int32_t own = work->board->job.keepouts[i].clearance;
        work->items[i].clearance = own > work->rule.clearance ? own : work->rule.clearance;
    }
}

/* No via in a pad without a hole of the net. */
static void close_pads(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->board->job;
    for (uint32_t i = 0U; i < work->piece_count; ++i) {
        const CpRoutePiece *piece = &work->pieces[i];
        const uint32_t record = piece->pad == CP_BOARD_NONE ? CP_BOARD_NONE
                                                            : work->pads[piece->pad];
        CpRouteItem item = {0};
        if (record == CP_BOARD_NONE || work->index->pads[record].drill.x > 0) {
            continue;
        }
        item.kind = CP_ROUTE_AREA;
        item.layers = piece->layers;
        item.net = job->pads[piece->pad].net;
        item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_PAD, record);
        item.shape = piece->shape;
        item.clearance = work->options.via_to_pad;
        item.no_vias = true;
        cp_route_put_item(work, &item);
    }
}

bool cp_route_board_net(CpRouteBoard *work, const CpRouteBoardNet *net, CpError *error)
{
    Groups groups = {0};
    work->item_count = work->board_items;
    work->scene.item_count = work->item_count;
    work->piece_count = 0U;
    if (!make_rule(work, net, error)) {
        return false;
    }
    if (!add_board_copper(work, net->net) || !add_new_copper(work, net->net)) {
        return cp_route_refuse(error, "unsupported_board_copper",
            "Copper of the net is too large, or it is too far from the origin.");
    }
    join_all(work);
    if (!find_groups(work, net, &groups, error)) {
        return false;
    }
    set_areas(work);
    cp_route_close_openings(work);
    put_ends(work, &groups);
    if (!net->via_in_pad) {
        close_pads(work);
    }
    work->scene.ends = work->ends;
    work->scene.item_count = work->item_count;
    return each_group_has_end(work, &groups, error);
}
