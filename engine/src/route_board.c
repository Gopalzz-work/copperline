#include "route_board_inner.h"

/* Read the copper, holes, areas and edges of a board for the local router. */

enum {
    NAME_CAP = 4096,
    /* The work for the names of all nets. */
    RULE_STEPS = 1073741824,
    /* Each new via makes a copper item and a hole. */
    ITEMS_FOR_NEW = 2,
    /* A pad of the net can have an area against vias in it, and one for its unused copper. */
    AREAS_FOR_PAD = 2,
    /* A pad or via can have a hole and a back drill. */
    DRILLS = 2,
    /* The two ends of the line of a hole. */
    POINTS_FOR_HOLE = 2
};

bool cp_route_refuse(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "input", reason, message,
                 "Correct the request or the board and try again.");
    return false;
}

uint32_t cp_route_object_number(uint32_t kind, uint32_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    return kind << (uint32_t)CP_ROUTE_OBJECT_SHIFT | (index & (uint32_t)CP_ROUTE_OBJECT_MASK);
}

static uint32_t number_of(CpBoardRef ref)
{
    return cp_route_object_number((uint32_t)ref.kind, ref.index);
}

uint32_t cp_route_layers(const CpBoardLayerSet *set)
{
    return (uint32_t)(set->bits[0] & UINT32_MAX);
}

uint32_t cp_route_all_layers(const CpRouteBoard *work)
{
    const uint32_t count = work->job.layer_count;
    return count >= (uint32_t)CP_ROUTE_MAX_LAYERS ? UINT32_MAX : (1U << count) - 1U;
}

CpGeomShape cp_route_shape(const CpDsnJob *job, const CpDsnShape *shape)
{
    /* Round up, so that no copper is lost. */
    const CpGeomShape result = {
        &job->points[shape->first_point], shape->point_count,
        shape->filled ? 0 : shape->width / 2 + shape->width % 2, shape->filled
    };
    return result;
}

int32_t cp_route_net_clearance(const CpRouteBoard *work, uint32_t net)
{
    const uint32_t count = work->source.index->net_count;
    return work->nets[net < count ? net : count].clearance;
}

int32_t cp_route_class_clearance(const CpDsnJob *job, uint32_t net)
{
    return job->classes[net < job->net_count ? job->nets[net].net_class
                                             : job->default_class].clearance;
}

static int32_t larger(int32_t first, int32_t second)
{
    return first > second ? first : second;
}

/* With a distance of 0 in the project, KiCad still reports copper or a hole that touches. */
static void set_least_distances(CpDsnJob *job)
{
    const int32_t least = (int32_t)CP_DSN_GRID_NM;
    job->edge_clearance = larger(job->edge_clearance, least);
    job->hole_clearance = larger(job->hole_clearance, least);
    job->hole_to_hole = larger(job->hole_to_hole, least);
}

/* ---- Memory ------------------------------------------------------------- */

static uint32_t edge_count(const CpDsnJob *job)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        count += job->contours[i].point_count;
    }
    return count;
}

static bool reserve_all(CpRouteBoard *work, const CpRouteMemory *memory, CpGeomShapes *list,
                        CpError *error)
{
    const CpDsnJob *job = &work->job;
    const CpBoardIndex *index = work->source.index;
    CpRouteArena arena = {memory->bytes, memory->size, 0U, false};
    const uint32_t holes = index->counts.pads + index->counts.vias;
    const uint32_t copper = job->copper_count + job->wire_count + job->via_count
        + index->counts.polygons;
    const uint32_t openings = cp_route_mask_shapes(index);
    const uint32_t arcs = cp_route_arc_count(index);
    const uint32_t added = work->options.new_capacity;
    const uint32_t most = (uint32_t)CP_ROUTE_MAX_PIECES;
    work->item_capacity = job->keepout_count + edge_count(job) + copper + (uint32_t)DRILLS * holes
        + (uint32_t)ITEMS_FOR_NEW * added + (uint32_t)AREAS_FOR_PAD * job->copper_count + openings + arcs;
    work->piece_capacity = copper + added < most ? copper + added : most;
    work->point_capacity = (uint32_t)POINTS_FOR_HOLE * (holes + job->contour_count + arcs)
        + (uint32_t)CP_ROUTE_RING_POINTS * job->pad_count;
    work->items = cp_route_reserve(&arena, work->item_capacity, sizeof *work->items);
    work->boxes = cp_route_reserve(&arena, work->item_capacity, sizeof *work->boxes);
    work->area_clearances = cp_route_reserve(&arena, job->keepout_count,
                                             sizeof *work->area_clearances);
    work->points = cp_route_reserve(&arena, work->point_capacity, sizeof *work->points);
    work->nets = cp_route_reserve(&arena, (size_t)index->net_count + 1U, sizeof *work->nets);
    work->parts = cp_route_reserve(&arena, job->pad_count, sizeof *work->parts);
    work->pieces = cp_route_reserve(&arena, work->piece_capacity, sizeof *work->pieces);
    work->ends = cp_route_reserve(&arena, CP_ROUTE_MAX_ENDS, sizeof *work->ends);
    work->copper = cp_route_reserve(&arena, added, sizeof *work->copper);
    list->shapes = cp_route_reserve(&arena, openings, sizeof *list->shapes);
    list->shape_capacity = openings;
    work->memory_used = arena.used;
    /* The points of the openings use the rest of the memory. */
    const size_t rest = arena.full ? 0U : (arena.size - arena.used) / sizeof *list->points;
    list->point_capacity = rest < (size_t)UINT32_MAX ? (uint32_t)rest : UINT32_MAX;
    list->points = cp_route_reserve(&arena, list->point_capacity, sizeof *list->points);
    return !arena.full || cp_route_refuse(error, "limit_exceeded",
        "The board is too large for the memory of the local router.");
}

/* ---- Rules -------------------------------------------------------------- */

static bool read_nets(CpRouteBoard *work, CpError *error)
{
    const CpBoardIndex *index = work->source.index;
    const CpRouteNetFacts empty = {CP_BOARD_NONE, CP_BOARD_NONE, 0, 0, 0U, false, false};
    char name[NAME_CAP] = "";
    CpDsnNetRule rule;
    uint64_t steps = (uint64_t)RULE_STEPS;
    /* The last one is for copper without a net. It has an empty name. */
    for (uint32_t i = 0U; i <= index->net_count; ++i) {
        const CpBoardText none = {0U, 0U};
        if (!cp_board_text_copy(index, i < index->net_count ? index->nets[i].name : none, name,
                                sizeof name)) {
            return cp_route_refuse(error, "limit_exceeded", "A net name is too long.");
        }
        if (!cp_dsn_rules_net(work->source.rules, name, &rule, &steps, error)) {
            return false;
        }
        work->nets[i] = empty;
        work->nets[i].clearance = larger(rule.clearance, (int32_t)CP_DSN_GRID_NM);
    }
    for (uint32_t i = 0U; i < work->job.pad_count; ++i) {
        const uint32_t net = work->job.pads[i].net;
        work->nets[net < index->net_count ? net : index->net_count].pads +=
            work->job.pads[i].via ? 0U : 1U;
    }
    return true;
}

/* ---- Items -------------------------------------------------------------- */

void cp_route_put_item(CpRouteBoard *work, const CpRouteItem *item)
{
    if (work->item_count >= work->item_capacity) {
        work->full = true;
        return;
    }
    CpBoardBox *box = &work->boxes[work->item_count];
    if (cp_geom_box(&item->shape, box) != CP_GEOM_OK) {
        const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
        *box = all;
    }
    work->items[work->item_count] = *item;
    work->item_count++;
}

/* The clearance of an area. In the job, a drawing can have more: see CpDsnBoard.pad_clearances. */
static int32_t area_clearance(const CpRouteBoard *work, uint32_t index)
{
    const CpDsnKeepout *area = &work->job.keepouts[index];
    return work->source.board->area_sources[index].kind == CP_BOARD_KIND_SHAPE
        ? cp_route_net_clearance(work, area->net) : area->clearance;
}

/* Is the area only for a hole that is an item too? Its item has the exact distances. The area of an
 * NPTH has the clearance of the class Default, but KiCad does not use that for a hole. */
static bool is_hole_item(const CpRouteBoard *work, uint32_t index)
{
    const CpDsnKeepout *area = &work->job.keepouts[index];
    const CpBoardRef source = work->source.board->area_sources[index];
    CpBoardLayer layer = 0U;
    if (area->drill > 0 || source.kind != CP_BOARD_KIND_PAD) {
        return (bool)(area->drill > 0);
    }
    while (layer < work->job.layer_count && !cp_dsn_layer_has(&area->layers, layer)) {
        layer++;
    }
    return (bool)(work->source.index->pads[source.index].type == CP_BOARD_PAD_NP_THRU_HOLE
                  && cp_board_copper_state(work->source.index, source, layer)
                      == CP_BOARD_COPPER_NONE);
}

/* The areas are the first items. */
static void add_areas(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->job;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_AREA;
        item.layers = cp_route_layers(&area->layers);
        item.net = CP_BOARD_NONE;
        item.object = number_of(work->source.board->area_sources[i]);
        item.shape = cp_route_shape(job, &area->shape);
        /* The hole has the distances. No copper goes into its area: the check refuses that. */
        const bool hole = is_hole_item(work, i);
        item.clearance = hole ? 0 : area_clearance(work, i);
        work->area_clearances[i] = hole ? CP_ROUTE_ONLY_AREA : item.clearance;
        item.no_tracks = area->tracks;
        item.no_vias = area->vias;
        /* An area with a clearance is copper, or a hole where the same distance is no error. */
        item.copper = (bool)(area->clearance > 0 && !hole);
        cp_route_put_item(work, &item);
    }
    work->area_count = work->item_count;
}

/* Add a line between two points to the point list. */
static const CpBoardPoint *put_line(CpRouteBoard *work, CpBoardPoint from, CpBoardPoint to) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpBoardPoint *line = &work->points[work->point_count];
    line[0] = from;
    line[1] = to;
    work->point_count += (uint32_t)POINTS_FOR_HOLE;
    return line;
}

static void grow(CpBoardBox *box, CpBoardPoint point)
{
    box->min.x = point.x < box->min.x ? point.x : box->min.x;
    box->min.y = point.y < box->min.y ? point.y : box->min.y;
    box->max.x = point.x > box->max.x ? point.x : box->max.x;
    box->max.y = point.y > box->max.y ? point.y : box->max.y;
}

/* Each side of the board edge is an item. */
static void add_edges(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->job;
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    CpRouteItem item = {0};
    item.kind = CP_ROUTE_EDGE;
    item.layers = cp_route_all_layers(work);
    item.net = CP_BOARD_NONE;
    item.clearance = job->edge_clearance;
    item.object = cp_route_object_number((uint32_t)CP_ROUTE_OBJECT_EDGE, 0U);
    item.shape.count = 2U;
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        const CpDsnContour *line = &job->contours[i];
        const CpBoardPoint *points = &job->points[line->first_point];
        for (uint32_t k = 0U; k < line->point_count; ++k) {
            grow(&box, points[k]);
            item.shape.points = k + 1U < line->point_count ? &points[k]
                : put_line(work, points[k], points[0]);
            cp_route_put_item(work, &item);
        }
    }
    work->scene.region = box;
}

static void add_pads(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->job;
    work->pad_first = work->item_count;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        const CpDsnPad *pad = &job->pads[i];
        const CpBoardRef source = work->source.board->pad_sources[i];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_COPPER;
        item.net = pad->net;
        item.object = number_of(source);
        item.clearance = cp_route_net_clearance(work, pad->net);
        if (source.kind == CP_BOARD_KIND_PAD) {
            item.clearance = larger(item.clearance,
                                    work->source.board->pad_clearances[source.index]);
        }
        for (uint32_t k = 0U; k < pad->copper_count; ++k) {
            const CpDsnCopper *copper = &job->copper[pad->first_copper + k];
            item.layers = cp_route_layers(&copper->layers);
            item.shape = cp_route_shape(job, &copper->shape);
            cp_route_put_item(work, &item);
        }
    }
}

static void add_wires(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->job;
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_COPPER;
        item.layers = 1U << wire->layer;
        item.net = wire->net;
        item.object = number_of(work->source.board->wire_sources[i]);
        item.shape.points = wire->ends;
        item.shape.count = 2U;
        item.shape.radius = wire->width / 2 + wire->width % 2;
        item.clearance = cp_route_net_clearance(work, wire->net);
        cp_route_put_item(work, &item);
    }
}

static void add_vias(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->job;
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpDsnViaType *type = &job->via_types[via->type];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_COPPER;
        item.layers = cp_route_layers(&type->layers);
        item.net = via->net;
        item.object = number_of(work->source.board->via_sources[i]);
        item.shape.points = &via->position;
        item.shape.count = 1U;
        item.shape.radius = type->size / 2 + type->size % 2;
        item.clearance = cp_route_net_clearance(work, via->net);
        cp_route_put_item(work, &item);
    }
}

/* A back drill is a larger hole on its layers. KiCad 10.0.9 does not look at it. */
static void add_back_drill(CpRouteBoard *work, const CpRouteItem *hole, const CpBoardPoint *position,
                           const CpBoardDrills *drills)
{
    CpRouteItem item = *hole;
    if (drills->size <= 0) {
        return;
    }
    item.layers = cp_route_layers(&drills->layers) & cp_route_all_layers(work);
    item.shape.points = position;
    item.shape.count = 1U;
    item.shape.radius = drills->size / 2 + drills->size % 2;
    item.slot = false;
    cp_route_put_item(work, &item);
}

/* The clearance of a hole. When KiCad can remove the copper around it, the hole has the net class too:
 * then it is all that KiCad has on this layer, and it can be wider than the copper. */
static int32_t hole_clearance(const CpRouteBoard *work, uint32_t net, bool unused)
{
    const int32_t least = work->job.hole_clearance;
    return unused ? larger(least, cp_route_net_clearance(work, net)) : least;
}

/* The hole of a pad: a point, or a line for an oval hole. The clearance of the pad is also for its
 * hole. A slot without plating is an edge of the board. */
static void add_pad_hole(CpRouteBoard *work, uint32_t record)
{
    const CpBoardPad *pad = &work->source.index->pads[record];
    const int32_t high = pad->drill_oval ? pad->drill.y : pad->drill.x;
    const int32_t narrow = pad->drill.x < high ? pad->drill.x : high;
    if (narrow <= 0) {
        return;
    }
    const CpBoardPoint half = {(pad->drill.x - narrow) / 2, (high - narrow) / 2};
    const CpBoardPoint turned = cp_board_rotate(half, pad->angle);
    const CpBoardPoint from = {pad->position.x - turned.x, pad->position.y - turned.y};
    const CpBoardPoint to = {pad->position.x + turned.x, pad->position.y + turned.y};
    CpRouteItem item = {0};
    item.kind = CP_ROUTE_HOLE;
    item.layers = cp_route_all_layers(work);
    item.net = pad->net;
    item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_PAD, record);
    item.shape.points = put_line(work, from, to);
    item.shape.count = half.x == 0 && half.y == 0 ? 1U : 2U;
    item.shape.radius = narrow / 2 + narrow % 2;
    item.slot = (bool)(item.shape.count == 2U);
    item.clearance = larger(hole_clearance(work, pad->net, pad->type == CP_BOARD_PAD_THRU_HOLE
                                                                && pad->unused != CP_BOARD_UNUSED_ALWAYS),
                            work->source.board->pad_clearances[record]);
    if (item.slot && pad->type == CP_BOARD_PAD_NP_THRU_HOLE) {
        item.clearance = larger(item.clearance, work->job.edge_clearance);
    }
    cp_route_put_item(work, &item);
    add_back_drill(work, &item, &pad->position, &pad->drills);
}

/* The job has the clearance of a hole to the copper of other nets, but not the exact distance to
 * a new hole. */
static void add_holes(CpRouteBoard *work)
{
    const CpBoardIndex *index = work->source.index;
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        add_pad_hole(work, i);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        CpRouteItem item = {0};
        if (via->drill <= 0) {
            continue;
        }
        item.kind = CP_ROUTE_HOLE;
        /* The hole of a blind, buried or micro via ends at its last layer. */
        item.layers = cp_route_layers(&via->layers) & cp_route_all_layers(work);
        item.net = via->net;
        item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_VIA, i);
        item.shape.points = &via->position;
        item.shape.count = 1U;
        item.shape.radius = via->drill / 2 + via->drill % 2;
        item.clearance = hole_clearance(work, via->net, via->unused != CP_BOARD_UNUSED_ALWAYS);
        cp_route_put_item(work, &item);
        add_back_drill(work, &item, &via->position, &via->drills);
    }
}

static void add_fill(CpRouteBoard *work, uint32_t number)
{
    const CpBoardIndex *index = work->source.index;
    const CpBoardZone *zone = &index->zones[number];
    CpRouteItem item = {0};
    item.kind = CP_ROUTE_COPPER;
    item.net = zone->net;
    item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_ZONE, number);
    item.clearance = larger(zone->clearance, cp_route_net_clearance(work, zone->net));
    item.shape.filled = true;
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        const CpBoardPolygon *fill =
            &index->polygons[zone->first_polygon + zone->outline_count + i];
        item.layers = fill->layer < index->copper_count ? 1U << fill->layer : 0U;
        item.shape.points = &index->points[fill->first_point];
        item.shape.count = fill->point_count;
        if (item.layers != 0U && fill->point_count >= 3U) {
            cp_route_put_item(work, &item);
        }
    }
}

/* The filled copper of the zones. */
static void add_fills(CpRouteBoard *work)
{
    const CpBoardIndex *index = work->source.index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        if (!zone->rule_area && (!work->options.through_zones || zone->teardrop)) {
            add_fill(work, i);
        }
    }
}

/* ---- Open --------------------------------------------------------------- */

static bool is_distance(int32_t value)
{
    return (bool)(value >= 0 && value <= (int32_t)CP_ROUTE_MAX_SIZE_NM);
}

/* The router accepts no larger distance. */
static bool distances_fit(const CpRouteBoard *work)
{
    bool fit = true;
    for (uint32_t i = 0U; fit && i < work->item_count; ++i) {
        fit = (bool)(work->items[i].clearance <= (int32_t)CP_ROUTE_MAX_SIZE_NM);
    }
    return fit;
}

/* The check looks at the board without its unlocked tracks and vias. So the job must have none. */
static bool keeps_all(const CpDsnJob *job)
{
    bool kept = true;
    for (uint32_t i = 0U; kept && i < job->wire_count; ++i) {
        kept = job->wires[i].locked;
    }
    for (uint32_t i = 0U; kept && i < job->via_count; ++i) {
        kept = job->vias[i].locked;
    }
    return kept;
}

static bool can_open(const CpRouteBoard *work, CpError *error)
{
    const CpRouteBoardOptions *options = &work->options;
    if (options->new_capacity > (uint32_t)CP_ROUTE_MAX_ITEMS || !is_distance(options->via_to_pad)
        || !is_distance(options->mask_clearance)) {
        return cp_route_refuse(error, "invalid_route_options",
                               "An option of the local router is outside its limits.");
    }
    if (!keeps_all(&work->job)) {
        return cp_route_refuse(error, "invalid_route_options",
            "The job for the local router does not keep all tracks and vias.");
    }
    /* Each of these records is at least one item. The comparison of so many needs some seconds. */
    const uint64_t items = (uint64_t)work->job.keepout_count + edge_count(&work->job)
        + work->job.copper_count + work->job.wire_count + work->job.via_count;
    return items <= (uint64_t)CP_ROUTE_MAX_ITEMS || cp_route_refuse(error, "limit_exceeded",
        "The board has too many objects or curves for the local router.");
}

bool cp_route_board_open(CpRouteBoard *work, const CpRouteBoardSource *source,
                         const CpRouteBoardOptions *options, const CpRouteMemory *memory,
                         const CpRouteMemory *scratch, CpError *error)
{
    const CpRouteBoard empty = {0};
    CpGeomShapes list = {0};
    *work = empty;
    work->source = *source;
    work->options = *options;
    work->job = source->board->job;
    /* All new copper must be on the board. */
    work->job.drop_outside = false;
    set_least_distances(&work->job);
    work->step_limit = (uint64_t)CP_ROUTE_WORK;
    if (!can_open(work, error) || !cp_route_board_trial(work, scratch, error)
        || !reserve_all(work, memory, &list, error) || !read_nets(work, error)) {
        return false;
    }
    add_areas(work);
    add_edges(work);
    if (!cp_route_add_openings(work, &list, error)) {
        return false;
    }
    work->memory_used += (size_t)list.point_count * sizeof *list.points;
    add_pads(work);
    add_wires(work);
    add_vias(work);
    add_holes(work);
    cp_route_add_arcs(work);
    add_fills(work);
    if (work->full || !distances_fit(work)) {
        return cp_route_refuse(error, "limit_exceeded",
            "The board has a clearance that is too large for the local router.");
    }
    if (!cp_route_mark_contacts(work, scratch, error)) {
        return false;
    }
    work->old_items = work->item_count;
    work->board_items = work->item_count;
    work->board_points = work->point_count;
    work->scene.items = work->items;
    work->scene.item_count = work->item_count;
    work->scene.layer_count = work->job.layer_count;
    return true;
}

/* ---- New copper --------------------------------------------------------- */

static void put_new(CpRouteBoard *work, const CpRouteNew *copper)
{
    CpRouteNew *slot = &work->copper[work->copper_count];
    CpRouteItem item = {0};
    *slot = *copper;
    item.kind = CP_ROUTE_COPPER;
    item.layers = copper->drill > 0 ? cp_route_all_layers(work) : 1U << copper->layer;
    item.net = copper->net;
    item.object = cp_route_object_number((uint32_t)CP_ROUTE_OBJECT_NEW, work->copper_count);
    item.shape.points = slot->points;
    item.shape.count = copper->drill > 0 ? 1U : 2U;
    item.shape.radius = copper->size / 2 + copper->size % 2;
    item.clearance = cp_route_net_clearance(work, copper->net);
    cp_route_put_item(work, &item);
    if (copper->drill > 0) {
        item.kind = CP_ROUTE_HOLE;
        item.shape.radius = copper->drill / 2 + copper->drill % 2;
        item.clearance = work->job.hole_clearance;
        cp_route_put_item(work, &item);
    }
    work->copper_count++;
}

/* All new copper is there. */
static void close_items(CpRouteBoard *work)
{
    work->board_items = work->item_count;
    work->scene.item_count = work->item_count;
    work->checked = false;
}

void cp_route_board_remove(CpRouteBoard *work, uint32_t net)
{
    const uint32_t count = work->copper_count;
    work->item_count = work->old_items;
    work->copper_count = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpRouteNew one = work->copper[i];
        if (one.net != net) {
            put_new(work, &one);
        }
    }
    if (net < work->source.index->net_count) {
        work->nets[net].minimum = 0;
    }
    close_items(work);
}

bool cp_route_board_put(CpRouteBoard *work, const CpRouteNew *copper, int32_t minimum, CpError *error)
{
    if (copper->net >= work->source.index->net_count
        || work->copper_count >= work->options.new_capacity) {
        return cp_route_refuse(error, "limit_exceeded",
                               "There is no space for the new tracks and vias.");
    }
    CpRouteNetFacts *facts = &work->nets[copper->net];
    work->item_count = work->board_items;
    put_new(work, copper);
    facts->minimum = facts->minimum == 0 || minimum < facts->minimum ? minimum : facts->minimum;
    close_items(work);
    return true;
}

bool cp_route_board_keep(CpRouteBoard *work, const CpRouteResult *result, CpError *error)
{
    const uint32_t tracks = result->partial_track;
    const uint32_t vias = result->partial_via;
    const uint32_t room = work->options.new_capacity - work->copper_count;
    if (tracks > room || vias > room - tracks) {
        return cp_route_refuse(error, "limit_exceeded",
                               "There is no space for the new tracks and vias.");
    }
    /* Remove the areas of the last net. */
    work->item_count = work->board_items;
    for (uint32_t i = 0U; i < tracks; ++i) {
        const CpRouteTrack *track = &result->tracks[i];
        const CpRouteNew copper = {
            {track->from, track->to}, work->rule.net, track->width, 0, track->layer};
        put_new(work, &copper);
    }
    for (uint32_t i = 0U; i < vias; ++i) {
        const CpBoardPoint at = result->vias[i].at;
        const CpRouteNew copper = {
            {at, at}, work->rule.net, work->rule.via_size, work->rule.via_drill, 0U};
        put_new(work, &copper);
    }
    close_items(work);
    return true;
}
