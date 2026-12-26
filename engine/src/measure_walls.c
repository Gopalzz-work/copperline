#include "measure_return.h"
#include <math.h>
#include "geom_math.h"

/* The copper near the traces of an obligation, and the first copper along a line. */

/* Ground copper beside the trace has the potential of the plane if a via is not farther from its edge
 * than this number of heights of the trace, and two planes have the same potential if a via is not
 * farther from the trace than this number of their distances. For farther vias, the range of the
 * calculator is not proven. */
static const double VIA_HEIGHTS = 3.0;

enum {
    MASK_WORD = 64,
    SAME = 10,
    VIA_REACH = 3000000, /* A tenth of a wavelength at 5 GHz in the board. */
    INSIDE = 2000        /* This far behind an edge is copper. */
};

/* ---- The walls ---------------------------------------------------------------------------- */

/* Add the shapes of an object on one layer. */
static bool add_wall(CpMeasure *m, const CpMeasureWall *object)
{
    CpMeasureField *field = &m->field;
    CpMeasureWall wall = *object;
    wall.shape = m->field.shapes.shape_count;
    if (!cp_measure_shapes(m, wall.ref, (CpBoardLayer)wall.layer, &m->field.shapes)) {
        return false;
    }
    for (; wall.shape < m->field.shapes.shape_count; ++wall.shape) {
        if (field->wall_count >= (uint32_t)CP_MEASURE_WALLS) {
            cp_measure_incomplete(m, "There is too much copper near the traces for this check.");
            return false;
        }
        if (cp_geom_box(&m->field.shapes.shapes[wall.shape], &wall.box) == CP_GEOM_OK) {
            field->walls[field->wall_count] = wall;
            field->wall_count++;
        }
    }
    return true;
}

static bool add_object(CpMeasure *m, CpBoardRef ref, uint32_t layers)
{
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return true;
    }
    CpMeasureWall wall = {.ref = ref, .net = facts.net};
    for (wall.layer = 0U; wall.layer < m->index->copper_count; ++wall.layer) {
        const uint64_t word = facts.layers.bits[wall.layer / (uint32_t)MASK_WORD];
        if ((layers & (1U << wall.layer)) != 0U
            && ((word >> (wall.layer % (uint32_t)MASK_WORD)) & 1U) != 0U && !add_wall(m, &wall)) {
            return false;
        }
    }
    return true;
}

static bool is_own(const CpMeasureTraces *traces, uint32_t net)
{
    bool own = false;
    for (uint32_t i = 0U; !own && i < traces->count; ++i) {
        own = (bool)(traces->list[i].net == net);
    }
    return own;
}

/* The pads, tracks and vias of one net, on all layers. */
static bool add_net(CpMeasure *m, uint32_t number)
{
    const CpBoardNet *net = &m->index->nets[number];
    const uint32_t count = net->pad_count + net->track_count + net->via_count;
    bool fits = true;
    cp_measure_reads_net(m, number);
    for (uint32_t i = 0U; fits && i < count; ++i) {
        fits = add_object(m, m->index->net_items[net->first_item + i], UINT32_MAX);
    }
    return fits;
}

uint32_t cp_measure_own_end(const CpMeasure *m, uint32_t net, uint32_t layer, CpBoardPoint at)
{
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t i = 0U; found == CP_BOARD_NONE && i < m->field.own_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        int64_t depth = -1;
        if ((wall->ref.kind == CP_BOARD_KIND_PAD || wall->ref.kind == CP_BOARD_KIND_VIA)
            && wall->net == net && wall->layer == layer && cp_measure_box_has(wall->box, at)
            && cp_geom_depth(&m->field.shapes.shapes[wall->shape], at, &depth) == CP_GEOM_OK
            && depth >= 0) {
            found = i;
        }
    }
    return found;
}

/* The object is this near to a track of the traces. */
static bool is_near(const CpMeasure *m, CpBoardBox box, int64_t margin)
{
    const CpBoardBox larger = cp_measure_larger_box(box, margin);
    bool near = false;
    for (uint32_t i = 0U; !near && i < m->field.own_count; ++i) {
        near = (bool)(m->field.walls[i].ref.kind == CP_BOARD_KIND_TRACK
                      && cp_measure_boxes_touch(larger, m->field.walls[i].box));
    }
    return near;
}

/* The box around all tracks of the traces. Return false without a track. */
static bool own_box(const CpMeasure *m, CpBoardBox *box)
{
    bool found = false;
    for (uint32_t i = 0U; i < m->field.own_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        if (wall->ref.kind != CP_BOARD_KIND_TRACK) {
            continue;
        }
        if (!found) {
            *box = wall->box;
        }
        box->min.x = wall->box.min.x < box->min.x ? wall->box.min.x : box->min.x;
        box->min.y = wall->box.min.y < box->min.y ? wall->box.min.y : box->min.y;
        box->max.x = wall->box.max.x > box->max.x ? wall->box.max.x : box->max.x;
        box->max.y = wall->box.max.y > box->max.y ? wall->box.max.y : box->max.y;
        found = true;
    }
    return found;
}

bool cp_measure_walls_own(CpMeasure *m, const CpMeasureTraces *traces)
{
    m->field.wall_count = 0U;
    m->field.own_count = 0U;
    cp_geom_shapes_clear(&m->field.shapes);
    for (uint32_t i = 0U; i < traces->count; ++i) {
        if (!add_net(m, traces->list[i].net)) {
            return false;
        }
    }
    m->field.own_count = m->field.wall_count;
    return true;
}

/* A zone without a fill near the trace can have copper there. */
static void check_fill(CpMeasure *m, CpBoardRef ref)
{
    const CpBoardZone *zone = &m->index->zones[ref.index];
    if (!zone->rule_area && zone->fill_count == 0U) {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN, "A zone near the trace has no fill.");
    }
}

bool cp_measure_walls_near(CpMeasure *m, uint32_t layers, const CpMeasureTraces *traces,
                           int64_t margin)
{
    CpBoardSearch search = {.layers = {{0U, 0U}}};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (!own_box(m, &search.area)) {
        return true;
    }
    search.area = cp_measure_larger_box(search.area, margin);
    search.layers.bits[0] = layers;
    cp_measure_reads_area(m, search.layers, search.area);
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts) || is_own(traces, facts.net)
            || !is_near(m, facts.box, margin)) {
            continue; /* cp_measure_skip_areas looks at the zones of the trace itself. */
        }
        if (ref.kind == CP_BOARD_KIND_ZONE) {
            check_fill(m, ref); /* The fills are in cp_measure_rays. */
        } else if (!add_object(m, ref, layers)) {
            return false;
        }
    }
    return true;
}

/* ---- The first copper on a line ----------------------------------------------------------- */

/* The part of a line that is between two parallel lines: 0 <= at + t * step <= length. */
typedef struct {
    double from;
    double to;
} Part;

static Part between(double at, double step, double length)
{
    const Part all = {-HUGE_VAL, HUGE_VAL};
    const Part none = {HUGE_VAL, -HUGE_VAL};
    if (fabs(step) < 1e-9) {
        return at >= 0.0 && at <= length ? all : none;
    }
    const double one = -at / step;
    const double two = (length - at) / step;
    const Part part = {fmin(one, two), fmax(one, two)};
    return part;
}

/* The first point of a part that is not behind the start. */
static double first_of(double from, double to)
{
    return from <= to && to >= 0.0 ? fmax(from, 0.0) : HUGE_VAL;
}

/* The track between two points, without its round ends. */
static double ray_strip(const CpMeasureRay *ray, CpGeomSide side, double radius)
{
    const double length = cp_measure_span(side.from, side.to);
    if (!(length > 0.0)) {
        return HUGE_VAL;
    }
    const double x = ((double)side.to.x - (double)side.from.x) / length;
    const double y = ((double)side.to.y - (double)side.from.y) / length;
    const double left = (double)ray->from.x - (double)side.from.x;
    const double down = (double)ray->from.y - (double)side.from.y;
    const Part along = between(left * x + down * y, ray->x * x + ray->y * y, length);
    const Part across = between(left * y - down * x + radius, ray->x * y - ray->y * x,
                                2.0 * radius);
    return first_of(fmax(along.from, across.from), fmin(along.to, across.to));
}

static double ray_circle(const CpMeasureRay *ray, CpBoardPoint middle, double radius)
{
    const double x = (double)middle.x - (double)ray->from.x;
    const double y = (double)middle.y - (double)ray->from.y;
    const double along = x * ray->x + y * ray->y;
    const double across = x * ray->y - y * ray->x;
    const double square = radius * radius - across * across;
    const double half = square >= 0.0 ? sqrt(square) : -HUGE_VAL;
    return square >= 0.0 ? first_of(along - half, along + half) : HUGE_VAL;
}

/* The start of the ray is in the copper, so the ray possibly meets no edge of it. */
static bool starts_inside(const CpMeasureRay *ray, const CpGeomShape *shape)
{
    int64_t depth = -1;
    return (bool)(shape->filled && cp_geom_depth(shape, ray->from, &depth) == CP_GEOM_OK
                  && depth >= 0);
}

static double ray_shape(const CpMeasureRay *ray, const CpGeomShape *shape)
{
    const double radius = fmax((double)shape->radius, 1.0);
    double hit = starts_inside(ray, shape) ? 0.0 : HUGE_VAL;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const uint32_t next = i + 1U < shape->count ? i + 1U : 0U;
        const CpGeomSide side = {shape->points[i], shape->points[next]};
        hit = fmin(hit, ray_circle(ray, side.from, radius));
        if (next != 0U || shape->filled) {
            hit = fmin(hit, ray_strip(ray, side, radius));
        }
    }
    return hit;
}

static CpBoardPoint on_ray(const CpMeasureRay *ray, double distance)
{
    const CpBoardPoint point = {
        (int32_t)cp_geom_round((double)ray->from.x + ray->x * distance),
        (int32_t)cp_geom_round((double)ray->from.y + ray->y * distance)};
    return point;
}

/* The copper of this net on a layer is no part of the trace or pair of the ray. The nets of an
 * obligation can be one pair, but also traces that each have their own impedance. On another
 * layer, copper of the trace itself has the same effect as all other copper. */
static bool is_other(const CpMeasure *m, const CpMeasureTraces *traces, const CpMeasureRay *ray,
                     CpMeasureSpot copper)
{
    const CpMeasureSection *section = &m->field.sections[ray->section];
    return (bool)(copper.layer != section->layer
                  || (copper.net != traces->list[section->trace].net
                      && copper.net != section->second));
}

static void hit_walls(CpMeasure *m, const CpMeasureTraces *traces, CpMeasureRay *ray,
                      uint32_t layer)
{
    const CpBoardPoint to = on_ray(ray, ray->reach);
    const CpBoardBox box = {
        {ray->from.x < to.x ? ray->from.x : to.x, ray->from.y < to.y ? ray->from.y : to.y},
        {ray->from.x > to.x ? ray->from.x : to.x, ray->from.y > to.y ? ray->from.y : to.y}};
    for (uint32_t i = 0U; i < m->field.wall_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        const CpMeasureSpot copper = {wall->net, layer, 0U};
        if (wall->layer == layer && cp_measure_boxes_touch(box, wall->box)
            && is_other(m, traces, ray, copper)) {
            const double hit = ray_shape(ray, &m->field.shapes.shapes[wall->shape]);
            ray->hit = hit <= ray->reach ? fmin(ray->hit, hit) : ray->hit;
        }
    }
}

/* ---- Filled copper ------------------------------------------------------------------------ */

/* The copper of one net on a layer, and its copper on the plane that is the reference, or NULL.
 * links has its vias. */
typedef struct {
    const CpGeomMesh *mesh;
    const CpGeomMesh *plane_mesh;
    const CpGeomLink *links;
    uint32_t link_count;
    uint32_t layer;
    uint32_t plane;
    double reach; /* The largest distance of a via that gives the copper the ground potential. */
} Fill;

/* The piece of copper at a point, or 0. */
static int32_t piece_at(const CpGeomMesh *mesh, CpBoardPoint at)
{
    int32_t part = 0;
    return cp_geom_part_at(mesh, at, &part) == CP_GEOM_OK && part > 0 ? part : 0;
}

/* The piece of the plane beneath the trace, or beneath this point if a hole is there. */
static int32_t plane_at(const CpMeasure *m, const CpMeasureRay *ray, const Fill *fill,
                        CpBoardPoint at)
{
    const int32_t piece = piece_at(fill->plane_mesh, m->field.sections[ray->section].at);
    return piece != 0 ? piece : piece_at(fill->plane_mesh, at);
}

/* A via to this piece of the plane is in the same copper near this point. In an opening of the
 * plane, a via is a piece of its own. */
static bool has_via(const Fill *fill, CpBoardPoint at, int32_t plane)
{
    const uint32_t layers = (1U << fill->layer) | (1U << fill->plane);
    const int32_t piece = piece_at(fill->mesh, at);
    bool found = false;
    for (uint32_t i = 0U; plane != 0 && piece != 0 && !found && i < fill->link_count; ++i) {
        const CpGeomLink *link = &fill->links[i];
        found = (bool)((link->layers & layers) == layers
                       && cp_measure_span(link->at, at) <= fill->reach
                       && piece_at(fill->mesh, link->at) == piece
                       && piece_at(fill->plane_mesh, link->at) == plane);
    }
    return found;
}

static bool hit_fill(CpMeasure *m, CpMeasureRay *ray, const Fill *fill)
{
    const CpBoardPoint line[2] = {ray->from, on_ray(ray, ray->reach)};
    CpGeomCover cover = {.openings = m->opens.found, .capacity = (uint32_t)CP_MEASURE_OPENS};
    const CpGeomStatus status = cp_geom_cover(fill->mesh, line, 2U, &cover);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    const bool open = (bool)(cover.count > 0U
                             && cp_measure_span(cover.openings[0].from, line[0]) <= (double)SAME);
    const double hit = open ? (double)cover.openings[0].length : 0.0;
    if (hit >= ray->reach - (double)SAME) {
        return true;
    }
    const CpBoardPoint copper = on_ray(ray, hit + (double)INSIDE);
    ray->hit = fmin(ray->hit, hit);
    if (hit < ray->ground && fill->plane_mesh != NULL
        && has_via(fill, copper, plane_at(m, ray, fill, copper))) {
        ray->ground = hit;
    }
    return true;
}

/* The net has filled copper on the layer of the reference. */
static bool has_plane(CpMeasure *m, uint32_t net, const Fill *fill)
{
    CpMeasureNetList nets;
    bool found = false;
    if (fill->plane == CP_BOARD_NONE
        || !cp_measure_plane_nets(m, (CpBoardLayer)fill->plane, &nets)) {
        return false;
    }
    for (uint32_t i = 0U; !found && i < nets.count; ++i) {
        found = (bool)(nets.nets[i] == net);
    }
    return found;
}

static bool hit_net(CpMeasure *m, const CpMeasureTraces *traces, uint32_t net, Fill *fill)
{
    fill->mesh = cp_measure_mesh(m, net, (CpBoardLayer)fill->layer);
    if (fill->mesh == NULL) {
        return false;
    }
    if (has_plane(m, net, fill)) {
        /* Without some of the vias, the result has a larger error. */
        (void)cp_geom_board_links(m->index, net, m->field.links,
                                  (uint32_t)CP_MEASURE_FIELD_LINKS, &fill->link_count);
        fill->link_count = fill->link_count < (uint32_t)CP_MEASURE_FIELD_LINKS
            ? fill->link_count : (uint32_t)CP_MEASURE_FIELD_LINKS;
        fill->links = m->field.links;
        fill->plane_mesh = cp_measure_mesh(m, net, (CpBoardLayer)fill->plane);
    }
    const CpMeasureSpot copper = {net, fill->layer, 0U};
    for (uint32_t i = 0U; i < m->field.ray_count; ++i) {
        if (is_other(m, traces, &m->field.rays[i], copper)
            && !hit_fill(m, &m->field.rays[i], fill)) {
            return false;
        }
    }
    return true;
}

/* A via of the net that is on both planes beneath and above this point, not farther than reach. */
static bool joins_planes(const Fill *fill, CpBoardPoint at)
{
    const uint32_t layers = (1U << fill->layer) | (1U << fill->plane);
    const int32_t pieces[2] = {piece_at(fill->mesh, at), piece_at(fill->plane_mesh, at)};
    bool found = false;
    for (uint32_t i = 0U; pieces[0] != 0 && pieces[1] != 0 && !found && i < fill->link_count; ++i) {
        const CpGeomLink *link = &fill->links[i];
        found = (bool)((link->layers & layers) == layers
                       && cp_measure_span(link->at, at) <= fill->reach
                       && piece_at(fill->mesh, link->at) == pieces[0]
                       && piece_at(fill->plane_mesh, link->at) == pieces[1]);
    }
    return found;
}

bool cp_measure_planes_joined(CpMeasure *m, const uint32_t planes[2], double *joined)
{
    CpMeasureNetList nets;
    if (!cp_measure_plane_nets(m, (CpBoardLayer)planes[0], &nets)) {
        return false;
    }
    for (uint32_t i = 0U; i < nets.count; ++i) {
        const uint32_t net = nets.nets[i];
        Fill fill = {.layer = planes[0], .plane = planes[1], .links = m->field.links};
        fill.reach = VIA_HEIGHTS * (double)cp_measure_stack_between(&m->stack, planes[0], planes[1]);
        if (!has_plane(m, net, &fill)) {
            continue;
        }
        /* A via that is not in the list only makes the answer incomplete. */
        (void)cp_geom_board_links(m->index, net, m->field.links, (uint32_t)CP_MEASURE_FIELD_LINKS,
                                  &fill.link_count);
        fill.link_count = fill.link_count < (uint32_t)CP_MEASURE_FIELD_LINKS
            ? fill.link_count : (uint32_t)CP_MEASURE_FIELD_LINKS;
        fill.mesh = cp_measure_mesh(m, net, (CpBoardLayer)planes[0]);
        fill.plane_mesh = cp_measure_mesh(m, net, (CpBoardLayer)planes[1]);
        for (uint32_t k = 0U;
             fill.mesh != NULL && fill.plane_mesh != NULL && k < m->field.count; ++k) {
            joined[k] = !(joined[k] > 0.0) && joins_planes(&fill, m->field.sections[k].at)
                ? 1.0 : joined[k];
        }
    }
    return true;
}

bool cp_measure_rays(CpMeasure *m, const CpMeasureTraces *traces, const CpMeasureLevel *level)
{
    CpMeasureNetList nets;
    if (!cp_measure_plane_nets(m, (CpBoardLayer)level->layer, &nets)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->field.ray_count; ++i) {
        hit_walls(m, traces, &m->field.rays[i], level->layer);
    }
    const double height = level->plane == CP_BOARD_NONE
        ? 0.0 : (double)cp_measure_stack_between(&m->stack, level->layer, level->plane);
    for (uint32_t i = 0U; i < nets.count; ++i) {
        Fill fill = {.layer = level->layer, .plane = level->plane,
                     .reach = fmin((double)VIA_REACH, VIA_HEIGHTS * height)};
        if (!hit_net(m, traces, nets.nets[i], &fill)) {
            return false;
        }
    }
    return true;
}
