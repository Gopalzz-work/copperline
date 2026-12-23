#include "route_board_inner.h"

/* Read the copper, holes, areas and edges of a board for the local router. */

enum {
    ALIGNMENT = 8,
    NAME_CAP = 4096,
    /* The work for the names of all nets. */
    RULE_STEPS = 1073741824,
    /* Each new via makes a copper item and a hole. */
    ITEMS_FOR_NEW = 2,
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

uint32_t cp_route_layers(const CpBoardLayerSet *set)
{
    return (uint32_t)(set->bits[0] & UINT32_MAX);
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
    const uint32_t count = work->index->net_count;
    return work->clearances[net < count ? net : count];
}

static int32_t larger(int32_t first, int32_t second)
{
    return first > second ? first : second;
}

/* ---- Memory ------------------------------------------------------------- */

typedef struct {
    unsigned char *bytes;
    size_t size;
    size_t used;
    bool full;
} Arena;

static void *reserve(Arena *arena, uint32_t count, size_t record)
{
    const size_t left = arena->size - arena->used;
    if (count > (left - left % (size_t)ALIGNMENT) / record) {
        arena->full = true;
        return NULL;
    }
    void *start = &arena->bytes[arena->used];
    const size_t wanted = (size_t)count * record;
    arena->used += wanted + ((size_t)ALIGNMENT - wanted % (size_t)ALIGNMENT) % (size_t)ALIGNMENT;
    return start;
}

/* The number of records that the rest of the memory has. */
static uint32_t rest_of(const Arena *arena, size_t record)
{
    const size_t left = arena->size - arena->used;
    const size_t count = (left - left % (size_t)ALIGNMENT) / record;
    return count < (size_t)UINT32_MAX ? (uint32_t)count : UINT32_MAX;
}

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
    const CpDsnJob *job = &work->board->job;
    const CpBoardCounts *counts = &work->index->counts;
    Arena arena = {memory->bytes, memory->size, 0U, false};
    const uint32_t holes = counts->pads + counts->vias;
    const uint32_t copper = job->copper_count + job->wire_count + job->via_count
        + counts->polygons;
    const uint32_t openings = cp_route_mask_shapes(work->index);
    const uint32_t added = work->options.new_capacity * (uint32_t)ITEMS_FOR_NEW;
    /* The pads of the net are areas without vias while the net is routed. */
    work->item_capacity = job->keepout_count + edge_count(job) + copper + holes + added
        + job->copper_count + openings;
    work->piece_capacity = copper + work->options.new_capacity;
    work->point_capacity = (uint32_t)POINTS_FOR_HOLE * (holes + job->contour_count);
    work->items = reserve(&arena, work->item_capacity, sizeof *work->items);
    work->points = reserve(&arena, work->point_capacity, sizeof *work->points);
    work->clearances = reserve(&arena, work->index->net_count + 1U, sizeof *work->clearances);
    work->movable = reserve(&arena, work->index->net_count + 1U, 1U);
    work->pads = reserve(&arena, job->pad_count, sizeof *work->pads);
    work->pieces = reserve(&arena, work->piece_capacity, sizeof *work->pieces);
    work->ends = reserve(&arena, (uint32_t)CP_ROUTE_MAX_ENDS, sizeof *work->ends);
    work->copper = reserve(&arena, work->options.new_capacity, sizeof *work->copper);
    list->shapes = reserve(&arena, openings, sizeof *list->shapes);
    list->shape_capacity = openings;
    /* The points of the openings use the rest of the memory. */
    list->point_capacity = rest_of(&arena, sizeof *list->points);
    list->points = reserve(&arena, list->point_capacity, sizeof *list->points);
    work->memory_used = arena.used - (size_t)list->point_capacity * sizeof *list->points;
    return !arena.full || cp_route_refuse(error, "limit_exceeded",
        "The board is too large for the memory of the local router.");
}

/* ---- Rules -------------------------------------------------------------- */

static bool read_clearances(CpRouteBoard *work, const CpDsnRules *rules, CpError *error)
{
    const CpBoardIndex *index = work->index;
    char name[NAME_CAP];
    CpDsnNetRule rule;
    uint64_t steps = (uint64_t)RULE_STEPS;
    if (!cp_dsn_rules_net(rules, "", &rule, &steps, error)) {
        return false;
    }
    work->clearances[index->net_count] = rule.clearance;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        if (!cp_board_text_copy(index, index->nets[i].name, name, sizeof name)) {
            return cp_route_refuse(error, "limit_exceeded", "A net name is too long.");
        }
        if (!cp_dsn_rules_net(rules, name, &rule, &steps, error)) {
            return false;
        }
        work->clearances[i] = rule.clearance;
        work->movable[i] = 0U;
    }
    return true;
}

/* ---- Items -------------------------------------------------------------- */

void cp_route_put_item(CpRouteBoard *work, const CpRouteItem *item)
{
    if (work->item_count < work->item_capacity) {
        work->items[work->item_count] = *item;
        work->item_count++;
    }
}

static uint32_t all_layers(const CpRouteBoard *work)
{
    const uint32_t count = work->board->job.layer_count;
    return count >= (uint32_t)CP_ROUTE_MAX_LAYERS ? UINT32_MAX : (1U << count) - 1U;
}

/* The areas are the first items. */
static void add_areas(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->board->job;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_AREA;
        item.layers = cp_route_layers(&area->layers);
        item.net = CP_BOARD_NONE;
        item.object = cp_route_object_number((uint32_t)CP_ROUTE_OBJECT_AREA, i);
        item.shape = cp_route_shape(job, &area->shape);
        item.clearance = area->clearance;
        item.no_tracks = area->tracks;
        item.no_vias = area->vias;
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
    work->point_count += 2U;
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
    const CpDsnJob *job = &work->board->job;
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    CpRouteItem item = {0};
    item.kind = CP_ROUTE_EDGE;
    item.layers = all_layers(work);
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

/* The job has the pads in the order of the index, but not each pad of the index. */
static bool same_pad(const CpRouteBoard *work, uint32_t record, const CpDsnPad *pad)
{
    const CpBoardPad *one = &work->index->pads[record];
    return (bool)(one->net == pad->net && pad->position.x >= one->box.min.x
                  && pad->position.x <= one->box.max.x && pad->position.y >= one->box.min.y
                  && pad->position.y <= one->box.max.y);
}

static void find_pads(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->board->job;
    uint32_t next = 0U;
    for (uint32_t i = 0U; i < work->index->counts.pads && next < job->pad_count; ++i) {
        if (same_pad(work, i, &job->pads[next])) {
            work->pads[next] = i;
            next++;
        }
    }
    for (; next < job->pad_count; ++next) {
        work->pads[next] = CP_BOARD_NONE;
    }
}

static void add_pads(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->board->job;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        const CpDsnPad *pad = &job->pads[i];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_COPPER;
        item.net = pad->net;
        item.clearance = larger(pad->clearance, cp_route_net_clearance(work, pad->net));
        item.object = work->pads[i] == CP_BOARD_NONE
            ? cp_route_object_number((uint32_t)CP_ROUTE_OBJECT_VIA_PAD, i)
            : cp_route_object_number((uint32_t)CP_BOARD_KIND_PAD, work->pads[i]);
        for (uint32_t k = 0U; k < pad->copper_count; ++k) {
            const CpDsnCopper *copper = &job->copper[pad->first_copper + k];
            item.layers = cp_route_layers(&copper->layers);
            item.shape = cp_route_shape(job, &copper->shape);
            cp_route_put_item(work, &item);
        }
    }
}

/* The board object of a track is found when it is needed. */
static void add_wires(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->board->job;
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_COPPER;
        item.layers = 1U << wire->layer;
        item.net = wire->net;
        item.object = cp_route_object_number((uint32_t)CP_ROUTE_OBJECT_WIRE, i);
        item.shape.points = wire->ends;
        item.shape.count = 2U;
        item.shape.radius = wire->width / 2 + wire->width % 2;
        item.clearance = cp_route_net_clearance(work, wire->net);
        cp_route_put_item(work, &item);
    }
}

static bool same_place(CpBoardPoint first, CpBoardPoint second)
{
    return (bool)(first.x == second.x && first.y == second.y);
}

/* The job has the vias in the order of the index, but not each one. */
static void add_vias(CpRouteBoard *work)
{
    const CpDsnJob *job = &work->board->job;
    const CpBoardIndex *index = work->index;
    uint32_t next = 0U;
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpDsnViaType *type = &job->via_types[via->type];
        CpRouteItem item = {0};
        while (next < index->counts.vias
               && !same_place(index->vias[next].position, via->position)) {
            next++;
        }
        item.kind = CP_ROUTE_COPPER;
        item.layers = cp_route_layers(&type->layers);
        item.net = via->net;
        item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_VIA, next);
        item.shape.points = &via->position;
        item.shape.count = 1U;
        item.shape.radius = type->size / 2 + type->size % 2;
        item.clearance = cp_route_net_clearance(work, via->net);
        cp_route_put_item(work, &item);
        next++;
    }
}

/* The hole of a pad: a point, or a line for an oval hole. The job has the clearance of
 * the hole to copper of other nets, but not the hole for the distance to a new hole. */
static void add_pad_hole(CpRouteBoard *work, uint32_t record)
{
    const CpBoardPad *pad = &work->index->pads[record];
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
    item.layers = all_layers(work);
    item.net = pad->net;
    item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_PAD, record);
    item.shape.points = put_line(work, from, to);
    item.shape.count = half.x == 0 && half.y == 0 ? 1U : 2U;
    item.shape.radius = narrow / 2 + narrow % 2;
    item.clearance = work->board->job.hole_clearance;
    cp_route_put_item(work, &item);
}

static void add_holes(CpRouteBoard *work)
{
    const CpBoardIndex *index = work->index;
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
        item.layers = all_layers(work);
        item.net = via->net;
        item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_VIA, i);
        item.shape.points = &via->position;
        item.shape.count = 1U;
        item.shape.radius = via->drill / 2 + via->drill % 2;
        item.clearance = work->board->job.hole_clearance;
        cp_route_put_item(work, &item);
    }
}

static void add_fill(CpRouteBoard *work, uint32_t number)
{
    const CpBoardIndex *index = work->index;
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
    const CpBoardIndex *index = work->index;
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

bool cp_route_board_open(CpRouteBoard *work, const CpBoardIndex *index,
                         const CpDsnRules *rules, const CpDsnBoard *board,
                         const CpRouteBoardOptions *options, const CpRouteMemory *memory,
                         CpError *error)
{
    const CpRouteBoard empty = {0};
    CpGeomShapes list = {0};
    *work = empty;
    work->index = index;
    work->board = board;
    work->options = *options;
    if (options->new_capacity > (uint32_t)CP_ROUTE_MAX_ITEMS || !is_distance(options->via_to_pad)
        || !is_distance(options->mask_clearance)) {
        return cp_route_refuse(error, "invalid_route_options",
                               "An option of the local router is outside its limits.");
    }
    if (!reserve_all(work, memory, &list, error) || !read_clearances(work, rules, error)) {
        return false;
    }
    find_pads(work);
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
    add_fills(work);
    if (!distances_fit(work)) {
        return cp_route_refuse(error, "limit_exceeded",
            "The board has a clearance that is too large for the local router.");
    }
    work->old_items = work->item_count;
    work->board_items = work->item_count;
    work->scene.items = work->items;
    work->scene.item_count = work->item_count;
    work->scene.layer_count = board->job.layer_count;
    return true;
}

/* ---- New copper --------------------------------------------------------- */

static void put_new(CpRouteBoard *work, const CpRouteNew *copper)
{
    CpRouteNew *slot = &work->copper[work->copper_count];
    CpRouteItem item = {0};
    *slot = *copper;
    item.kind = CP_ROUTE_COPPER;
    item.layers = copper->drill > 0 ? all_layers(work) : 1U << copper->layer;
    item.net = copper->net;
    item.object = cp_route_object_number((uint32_t)CP_ROUTE_OBJECT_NEW, work->copper_count);
    item.movable = (bool)(work->movable[copper->net] != 0U);
    item.shape.points = slot->points;
    item.shape.count = copper->drill > 0 ? 1U : 2U;
    item.shape.radius = copper->size / 2 + copper->size % 2;
    item.clearance = cp_route_net_clearance(work, copper->net);
    cp_route_put_item(work, &item);
    if (copper->drill > 0) {
        item.kind = CP_ROUTE_HOLE;
        item.shape.radius = copper->drill / 2 + copper->drill % 2;
        item.clearance = work->board->job.hole_clearance;
        cp_route_put_item(work, &item);
    }
    work->copper_count++;
}

void cp_route_board_put_back(CpRouteBoard *work, const CpRouteNew *copper, uint32_t count)
{
    work->item_count = work->old_items;
    work->copper_count = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpRouteNew one = copper[i];
        put_new(work, &one);
    }
    work->board_items = work->item_count;
    work->scene.item_count = work->item_count;
}

void cp_route_board_remove(CpRouteBoard *work, uint32_t net)
{
    uint32_t left = 0U;
    for (uint32_t i = 0U; i < work->copper_count; ++i) {
        if (work->copper[i].net != net) {
            work->copper[left] = work->copper[i];
            left++;
        }
    }
    cp_route_board_put_back(work, work->copper, left);
}

bool cp_route_board_keep(CpRouteBoard *work, const CpRouteResult *result, CpError *error)
{
    const uint32_t tracks = result->partial_track;
    const uint32_t vias = result->partial_via;
    if (tracks > work->options.new_capacity - work->copper_count
        || vias > work->options.new_capacity - work->copper_count - tracks) {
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
    work->board_items = work->item_count;
    work->scene.item_count = work->item_count;
    return true;
}
