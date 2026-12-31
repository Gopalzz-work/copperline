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

/* The copper of a pad that connects, as in the check (contact_of in ses_check.c): only the hole,
 * when KiCad can remove the other copper. Of a pad with a form that KiCad possibly sees in a
 * different way, only the position is in its copper with certainty. */
static CpGeomShape contact_of(const CpDsnJob *job, const CpDsnPad *pad, const CpDsnCopper *copper)
{
    const CpGeomShape position = {&pad->position, 1U, 0, false};
    if (copper->hole_only) {
        return cp_route_shape(job, &pad->hole);
    }
    return pad->vague ? position : cp_route_shape(job, &copper->shape);
}

/* The copper of one pad is one part. */
static bool add_pad(CpRouteBoard *work, uint32_t index)
{
    const CpDsnPad *pad = &work->job.pads[index];
    const uint32_t first = work->piece_count;
    bool good = true;
    for (uint32_t i = 0U; good && i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &work->job.copper[pad->first_copper + i];
        CpRoutePiece piece = {0};
        piece.shape = contact_of(&work->job, pad, copper);
        piece.layers = cp_route_layers(&copper->layers);
        piece.parent = first;
        piece.pad = index;
        piece.no_zone = pad->no_zone;
        good = put_piece(work, &piece);
    }
    return good;
}

/* A track, or a via with one point. */
static bool add_line(CpRouteBoard *work, CpGeomShape shape, uint32_t layers)
{
    CpRoutePiece piece = {0};
    piece.shape = shape;
    piece.layers = layers;
    piece.parent = work->piece_count;
    piece.pad = CP_BOARD_NONE;
    return put_piece(work, &piece);
}

static CpGeomShape line_of(const CpBoardPoint points[2], int32_t size)
{
    const bool dot = (bool)(points[0].x == points[1].x && points[0].y == points[1].y);
    const CpGeomShape line = {points, dot ? 1U : 2U, size / 2, false};
    return line;
}

static bool add_zone(CpRouteBoard *work, const CpBoardZone *zone)
{
    const CpBoardIndex *index = work->source.index;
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
        piece.fill = true;
        good = put_piece(work, &piece);
    }
    return good;
}

/* KiCad makes the teardrops again when the tracks change, so they connect nothing here. */
static bool add_board_copper(CpRouteBoard *work, uint32_t net)
{
    const CpDsnJob *job = &work->job;
    const CpBoardIndex *index = work->source.index;
    bool good = true;
    for (uint32_t i = 0U; good && i < job->pad_count; ++i) {
        good = job->pads[i].net != net || add_pad(work, i);
    }
    for (uint32_t i = 0U; good && i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        good = wire->net != net
            || add_line(work, line_of(wire->ends, wire->width), 1U << wire->layer);
    }
    for (uint32_t i = 0U; good && i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpDsnViaType *type = &job->via_types[via->type];
        const CpGeomShape disc = {&via->position, 1U, type->size / 2, false};
        good = via->net != net || add_line(work, disc, cp_route_layers(&type->layers));
    }
    for (uint32_t i = 0U; good && i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        good = zone->net != net || zone->rule_area || zone->teardrop || add_zone(work, zone);
    }
    return good;
}

static bool add_new_copper(CpRouteBoard *work, uint32_t net)
{
    const uint32_t all = cp_route_all_layers(work);
    bool good = true;
    for (uint32_t i = 0U; good && i < work->copper_count; ++i) {
        const CpRouteNew *copper = &work->copper[i];
        good = copper->net != net
            || add_line(work, line_of(copper->points, copper->size),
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

static bool has_work(const CpRouteBoard *work)
{
    return (bool)(work->steps < work->step_limit);
}

/* Is a corner of the first fill in the second one? Each corner is compared with each side. */
static bool has_corner_in(CpRouteBoard *work, const CpRoutePiece *first, const CpRoutePiece *second)
{
    bool found = false;
    work->steps += first->shape.count;
    for (uint32_t i = 0U; i < first->shape.count && !found && has_work(work); ++i) {
        const CpBoardPoint corner = first->shape.points[i];
        const CpBoardBox at = {corner, corner};
        int64_t depth = -1;
        if (cp_route_boxes_touch(&at, &second->box)) {
            work->steps += (uint64_t)CP_ROUTE_STEPS_PER_PAIR * second->shape.count;
            found = (bool)(cp_geom_depth(&second->shape, corner, &depth) == CP_GEOM_OK && depth >= 0);
        }
    }
    return found;
}

/* KiCad connects two zones when a corner of one is in the other. This also is much faster
 * than the distance between two large outlines. */
static bool is_touching(CpRouteBoard *work, const CpRoutePiece *first, const CpRoutePiece *second)
{
    CpGeomGap gap = {0};
    if (first->fill && second->fill) {
        return has_corner_in(work, first, second) || has_corner_in(work, second, first);
    }
    work->steps += (uint64_t)CP_ROUTE_STEPS_PER_PAIR * first->shape.count * second->shape.count;
    return (bool)(cp_geom_distance(&first->shape, &second->shape, &gap) == CP_GEOM_OK
                  && gap.distance == 0);
}

/* Join two pieces if they touch. */
static void join_pieces(CpRouteBoard *work, uint32_t first, uint32_t second)
{
    CpRoutePiece *pieces = work->pieces;
    if (!can_touch(&pieces[first], &pieces[second])) {
        return;
    }
    const uint32_t one = root_of(pieces, first);
    const uint32_t other = root_of(pieces, second);
    if (one != other && is_touching(work, &pieces[first], &pieces[second])) {
        /* The smaller number is the root, so that the order of the parts is fixed. */
        pieces[one < other ? other : one].parent = one < other ? one : other;
    }
}

/* At the limit of the work, some pieces are not compared. The net then has too many parts, and the
 * search has no work left. So the result is CP_ROUTE_WORK_LIMIT. */
static void join_all(CpRouteBoard *work)
{
    for (uint32_t i = 1U; i < work->piece_count && has_work(work); ++i) {
        for (uint32_t k = 0U; k < i && has_work(work); ++k) {
            work->steps++;
            join_pieces(work, i, k);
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

/* Is the piece a pad of a footprint, and not a via? */
static bool is_pad(const CpRouteBoard *work, const CpRoutePiece *piece)
{
    return (bool)(piece->pad != CP_BOARD_NONE && !work->job.pads[piece->pad].via);
}

/* Find the piece of a pad of the index. */
static uint32_t find_piece(const CpRouteBoard *work, uint32_t record)
{
    for (uint32_t i = 0U; i < work->piece_count; ++i) {
        const CpRoutePiece *piece = &work->pieces[i];
        if (is_pad(work, piece) && work->source.board->pad_sources[piece->pad].index == record) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* A request with one pad, or with the same pad two times, has no connection to make. */
static bool pads_are_good(const CpRouteBoardNet *net)
{
    bool good = (bool)(net->pad_count != 1U && net->pad_count <= (uint32_t)CP_ROUTE_MAX_GROUPS);
    for (uint32_t i = 0U; good && i < net->pad_count; ++i) {
        for (uint32_t k = 0U; good && k < i; ++k) {
            good = (bool)(net->pads[i] != net->pads[k]);
        }
    }
    return good;
}

/* The parts with a pad of the request, or all parts of the net. As for KiCad, a separate track or via
 * is a part that needs a connection, but the copper of a zone is not. */
static bool find_groups(CpRouteBoard *work, const CpRouteBoardNet *net, Groups *groups,
                        CpError *error)
{
    static const char message[] =
        "The request has one pad, a pad two times, too many pads, or a pad of another net.";
    if (!pads_are_good(net)) {
        return cp_route_refuse(error, "invalid_route_pad", message);
    }
    for (uint32_t i = 0U; i < net->pad_count; ++i) {
        const uint32_t piece = find_piece(work, net->pads[i]);
        if (piece == CP_BOARD_NONE) {
            return cp_route_refuse(error, "invalid_route_pad", message);
        }
        add_group(groups, root_of(work->pieces, piece));
    }
    for (uint32_t i = 0U; net->pad_count == 0U && i < work->piece_count; ++i) {
        if (!work->pieces[i].fill) {
            add_group(groups, root_of(work->pieces, i));
        }
    }
    return !groups->full || !has_work(work) || cp_route_refuse(error, "limit_exceeded",
        "The net has too many parts that are not connected. Name the pads to connect.");
}

/* ---- Ends ---------------------------------------------------------------- */

static void put_end(CpRouteBoard *work, const CpRouteEnd *end)
{
    if (end->layers == 0U) {
        return;
    }
    if (work->scene.end_count >= (uint32_t)CP_ROUTE_MAX_ENDS) {
        work->ends_left_out = true;
        return;
    }
    work->ends[work->scene.end_count] = *end;
    work->scene.end_count++;
}

/* The radius of the largest circle around the position in this shape, or a negative value. */
static int64_t room_in(const CpGeomShape *shape, CpBoardPoint position)
{
    int64_t depth = -1;
    return cp_geom_depth(shape, position, &depth) == CP_GEOM_OK ? depth : -1;
}

/* The same for the copper of the pad on one layer. */
static int64_t room_on(const CpDsnJob *job, const CpDsnPad *pad, uint32_t layer)
{
    int64_t best = -1;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper + i];
        if (!copper->hole_only && cp_dsn_layer_has(&copper->layers, layer)) {
            const CpGeomShape shape = cp_route_shape(job, &copper->shape);
            const int64_t room = room_in(&shape, pad->position);
            best = room > best ? room : best;
        }
    }
    return best;
}

/* A track can end at the position of the pad: on each layer with its copper, and at its hole on
 * the other layers. There, the copper comes back when a track touches the hole, so that is an end
 * of its own. */
static void put_pad(CpRouteBoard *work, uint32_t index, uint32_t group) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &work->job;
    const CpDsnPad *pad = &job->pads[index];
    const CpGeomShape place = {&pad->position, 1U, CP_GEOM_MAX_RADIUS_NM, false};
    CpRouteEnd copper = {place, 0U, group};
    CpRouteEnd hole = {place, 0U, group};
    for (uint32_t layer = 0U; layer < job->layer_count; ++layer) {
        const int64_t room = room_on(job, pad, layer);
        if (room >= 0) {
            copper.layers |= 1U << layer;
            copper.shape.radius = room < copper.shape.radius ? (int32_t)room : copper.shape.radius;
        }
    }
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *part = &job->copper[pad->first_copper + i];
        hole.layers |= part->hole_only ? cp_route_layers(&part->layers) : 0U;
    }
    if (hole.layers != 0U) {
        const CpGeomShape core = cp_route_shape(job, &pad->hole);
        const int64_t room = room_in(&core, pad->position);
        hole.shape.radius = room > 0 ? (int32_t)room : 0;
        /* Beside the hole, a track would not touch it. */
        hole.layers = room > 0 ? hole.layers : 0U;
    }
    copper.shape.radius = pad->vague ? 0 : copper.shape.radius;
    put_end(work, &copper);
    put_end(work, &hole);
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
    return piece->fill ? PASS_FILLS : PASS_LINES;
}

/* Pads first, then areas, then tracks and vias. When there are too many, the last ones are
 * left out: the router then does not start from them. */
static void put_ends(CpRouteBoard *work, const Groups *groups)
{
    work->scene.end_count = 0U;
    work->ends_left_out = false;
    for (uint32_t i = 0U; i < (uint32_t)PASS_COUNT * work->piece_count; ++i) {
        const uint32_t place = i % work->piece_count;
        const CpRoutePiece *piece = &work->pieces[place];
        const uint32_t group = group_of(groups, root_of(work->pieces, place));
        const bool first = (bool)(place == 0U || work->pieces[place - 1U].pad != piece->pad);
        if (group >= groups->count || (uint32_t)pass_of(piece) != i / work->piece_count) {
            continue;
        }
        if (piece->pad == CP_BOARD_NONE) {
            const CpRouteEnd end = {piece->shape, piece->layers, group};
            put_end(work, &end);
        } else if (first) {
            put_pad(work, piece->pad, group);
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

static bool widths_are_good(const CpRouteBoard *work, const CpRouteRule *rule, CpError *error)
{
    const int32_t least = work->source.rules->minimums.track_width;
    return (bool)(rule->min_width >= least && rule->width >= rule->min_width)
        || cp_route_refuse(error, "invalid_route_width",
            "The width is below the minimum of the board, or below min_width.");
}

/* A track on another layer is not permitted by the job, and the check would not use it. */
static bool layers_are_good(const CpRouteBoard *work, const CpRouteRule *rule, CpError *error)
{
    const uint32_t permitted = cp_route_layers(&work->job.routed_layers);
    return (bool)((rule->layers & ~permitted) == 0U)
        || cp_route_refuse(error, "invalid_route_layers",
            "The request has a layer that is not for new tracks.");
}

static bool make_rule(CpRouteBoard *work, const CpRouteBoardNet *net, CpError *error)
{
    const CpDsnJob *job = &work->job;
    if (net->net >= work->source.index->net_count
        || work->source.board->uses[net->net] != CP_DSN_NET_ROUTED
        || work->nets[net->net].pads == 0U) {
        return cp_route_refuse(error, "invalid_route_net",
            "The net does not exist, it has no pad, or it has copper that a router cannot connect.");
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
    if (!net->no_vias && values->via < job->via_type_count) {
        rule.via_size = job->via_types[values->via].size;
        rule.via_drill = job->via_types[values->via].drill;
    }
    work->rule = rule;
    return widths_are_good(work, &rule, error) && layers_are_good(work, &rule, error);
}

/* New copper needs the clearance of its net class to an area of the job. For the area of a hole, the
 * item of the hole has it. */
static void set_areas(CpRouteBoard *work)
{
    /* A rule area can have arcs, and a net class can have the clearance 0. */
    const int32_t arcs = (int32_t)CP_DSN_POLYGON_ARC_ERROR_NM;
    const int32_t usual = work->rule.clearance > arcs ? work->rule.clearance : arcs;
    for (uint32_t i = 0U; i < work->area_count; ++i) {
        const int32_t least = work->area_clearances[i];
        const int32_t own = least == CP_ROUTE_ONLY_AREA ? 0 : usual;
        work->items[i].clearance = least > own ? least : own;
    }
}

/* No via in a pad without a hole of the net. */
static void close_pad(CpRouteBoard *work, uint32_t index)
{
    const CpDsnPad *pad = &work->job.pads[index];
    CpRouteItem item = {0};
    item.kind = CP_ROUTE_AREA;
    item.net = pad->net;
    item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_PAD,
                                         work->source.board->pad_sources[index].index);
    item.clearance = work->options.via_to_pad;
    item.no_vias = true;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &work->job.copper[pad->first_copper + i];
        item.layers = cp_route_layers(&copper->layers);
        item.shape = cp_route_shape(&work->job, &copper->shape);
        cp_route_put_item(work, &item);
    }
}

static void close_pads(CpRouteBoard *work)
{
    for (uint32_t i = 0U; i < work->job.pad_count; ++i) {
        const CpDsnPad *pad = &work->job.pads[i];
        const uint32_t record = work->source.board->pad_sources[i].index;
        if (pad->net == work->rule.net && !pad->via
            && work->source.index->pads[record].drill.x <= 0) {
            close_pad(work, i);
        }
    }
}

bool cp_route_board_net(CpRouteBoard *work, const CpRouteBoardNet *net, CpError *error)
{
    Groups groups = {0};
    work->item_count = work->board_items;
    work->scene.item_count = work->item_count;
    work->piece_count = 0U;
    work->steps = 0U;
    work->point_count = work->board_points;
    if (!make_rule(work, net, error)) {
        return false;
    }
    if (!add_board_copper(work, net->net) || !add_new_copper(work, net->net)) {
        return cp_route_refuse(error, "limit_exceeded",
            "The net has too much copper for the local router, or it is too far from the origin.");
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
    if (groups.count > 1U) {
        cp_route_close_rings(work);
    }
    work->scene.ends = work->ends;
    work->scene.item_count = work->item_count;
    if (work->full) {
        return cp_route_refuse(error, "limit_exceeded",
            "The board has more objects than the memory of the local router.");
    }
    return each_group_has_end(work, &groups, error);
}
