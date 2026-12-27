#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The planes of the board, and the vias that reach them. */

enum {
    PLANE_PARTS = 4 /* A plane layer has copper on one of four parts of the board. */
};

/* Two areas are equally large with this part. The corners of a fill are whole nanometres. */
static const double EQUAL = 0.99999;

/* ---- Filled copper of a layer --------------------------------------------------- */

static double polygon_area(const CpBoardIndex *index, const CpBoardPolygon *polygon)
{
    const CpBoardPoint *points = &index->points[polygon->first_point];
    double sum = 0.0;
    for (uint32_t i = 0U; i < polygon->point_count; ++i) {
        const CpBoardPoint from = points[i];
        const CpBoardPoint to = points[i + 1U < polygon->point_count ? i + 1U : 0U];
        const double x = (double)from.x - (double)points[0].x;
        const double y = (double)from.y - (double)points[0].y;
        sum += x * ((double)to.y - (double)points[0].y) - y * ((double)to.x - (double)points[0].x);
    }
    return 0.5 * fabs(sum);
}

/* The holes are in the outline of a filled polygon. */
static void add_fills(CpMeasure *m, const CpBoardZone *zone)
{
    const uint32_t first = zone->first_polygon + zone->outline_count;
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        const CpBoardPolygon *polygon = &m->index->polygons[first + i];
        if (polygon->layer < (CpBoardLayer)m->index->copper_count) {
            m->filled[polygon->layer] += polygon_area(m->index, polygon);
        }
    }
    /* KiCad fills all layers of a zone together, and a layer can stay empty. */
    if (zone->fill_count > 0U || zone->outline_count == 0U || zone->teardrop) {
        return;
    }
    const double area = polygon_area(m->index, &m->index->polygons[zone->first_polygon]);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        m->unfilled[i] += cp_board_layer_has(zone->layers, (CpBoardLayer)i) ? area : 0.0;
    }
}

void cp_measure_read_fills(CpMeasure *m)
{
    cp_measure_zero(m->filled, sizeof m->filled);
    cp_measure_zero(m->unfilled, sizeof m->unfilled);
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        const CpBoardZone *zone = &m->index->zones[i];
        if (!zone->rule_area) {
            add_fills(m, zone);
        }
    }
}

/* The area is sufficient for a plane layer. */
static bool is_plane(const CpMeasure *m, double area)
{
    return (bool)(m->outline.area > 0 && area * (double)PLANE_PARTS >= (double)m->outline.area);
}

uint32_t cp_measure_plane_bits(const CpMeasure *m)
{
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        layers |= is_plane(m, m->filled[i]) ? 1U << i : 0U;
    }
    return layers;
}

/* No rule gets these bits without the check below, because they are only correct if nothing is missing. */
static uint32_t plane_layers(CpMeasure *m)
{
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ZONES | (unsigned)CP_MEASURE_READ_EDGE);
    m->answer->fills = true;
    return cp_measure_plane_bits(m);
}

/* The largest area that counterbores can cut out of this layer. */
static double cut_area(const CpMeasure *m, CpBoardLayer layer)
{
    double area = (m->stranges.full & (unsigned)CP_MEASURE_STRANGE_CUT) != 0U ? (double)INFINITY : 0.0;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *hole = &m->stranges.list[i];
        const bool cut = (bool)(hole->kind == (unsigned)CP_MEASURE_STRANGE_CUT && hole->net == CP_BOARD_NONE
                                && hole->part == CP_BOARD_NONE && cp_board_layer_has(hole->layers, layer));
        area += cut ? ((double)hole->box.max.x - (double)hole->box.min.x)
                * ((double)hole->box.max.y - (double)hole->box.min.y) : 0.0;
    }
    return area;
}

/* Why it is not known if a layer is a plane layer. */
typedef enum {
    DOUBT_NONE = 0,
    DOUBT_EDGE,    /* The board has no edge, or the edge is open, so the size of the board is not known. */
    DOUBT_OUTSIDE, /* The lines are only those of a cutout, or the parts are not on the board yet. */
    DOUBT_FILL,
    DOUBT_CUT
} Doubt;

static Doubt doubt_of(const CpMeasure *m, CpBoardLayer layer)
{
    const bool plane = is_plane(m, m->filled[layer]);
    if (m->outline.area <= 0 || !m->outline.closed) {
        return DOUBT_EDGE;
    }
    if (!m->outline.around) {
        return DOUBT_OUTSIDE;
    }
    if (!plane && is_plane(m, m->filled[layer] + m->unfilled[layer])) {
        return DOUBT_FILL;
    }
    return plane && !is_plane(m, m->filled[layer] - cut_area(m, layer)) ? DOUBT_CUT : DOUBT_NONE;
}

static void say_doubt(CpMeasure *m, CpBoardLayer layer)
{
    const Doubt doubt = doubt_of(m, layer);
    const bool first = (bool)!m->answer->value.incomplete;
    if (doubt == DOUBT_EDGE) {
        cp_measure_incomplete(m, m->outline.area <= 0
                              ? "The board has no edge, so its plane layers are not known."
                              : "The edge of the board is not closed, so its plane layers are not known.");
    } else if (doubt == DOUBT_OUTSIDE) {
        cp_measure_incomplete(m, "Most of the pads are outside of the lines on Edge.Cuts, so the plane layers are not "
                                 "known.");
    } else if (doubt == DOUBT_FILL) {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN, "A zone on ");
        if (first) {
            cp_measure_say_layer(m, layer);
            cp_measure_say(m, " has no fill. Fill the zones in KiCad first.");
        }
    } else {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_CUT, "Counterbores can cut so much copper that the plane layers are "
                                                      "not known.");
    }
}

bool cp_measure_planes_certain(const CpMeasure *m)
{
    bool certain = true;
    for (uint32_t i = 0U; certain && i < m->index->copper_count; ++i) {
        certain = (bool)(doubt_of(m, (CpBoardLayer)i) == DOUBT_NONE);
    }
    return certain;
}

bool cp_measure_plane_here(CpMeasure *m, CpBoardLayer layer, bool *plane)
{
    const Doubt doubt = doubt_of(m, layer);
    *plane = (bool)((plane_layers(m) & (1U << layer)) != 0U);
    if (doubt != DOUBT_NONE) {
        say_doubt(m, layer);
    }
    return (bool)(doubt == DOUBT_NONE);
}

bool cp_measure_planes_known(CpMeasure *m)
{
    uint32_t layers = 0U;
    return cp_measure_plane_layers(m, &layers);
}

bool cp_measure_plane_layers(CpMeasure *m, uint32_t *layers)
{
    const unsigned done = (m->shown | m->missed) & (unsigned)CP_MEASURE_STEP_LAYERS;
    bool known = (bool)((m->missed & (unsigned)CP_MEASURE_STEP_LAYERS) == 0U);
    *layers = plane_layers(m);
    for (uint32_t i = 0U; done == 0U && known && i < m->index->copper_count; ++i) {
        const Doubt doubt = doubt_of(m, (CpBoardLayer)i);
        known = (bool)(doubt == DOUBT_NONE);
        if (!known) {
            say_doubt(m, (CpBoardLayer)i);
        }
    }
    cp_measure_step(m, CP_MEASURE_STEP_LAYERS, known);
    *layers = known ? *layers : 0U;
    return known;
}

/* ---- Areas that count together --------------------------------------------------- */

static uint32_t root_of(const CpMeasurePlanes *planes, uint32_t area)
{
    while (planes->group[area] != area) {
        area = planes->group[area];
    }
    return area;
}

static void join(CpMeasurePlanes *planes, uint32_t one, uint32_t two)
{
    const uint32_t first = root_of(planes, one);
    const uint32_t second = root_of(planes, two);
    /* The smaller number stays, so the order of the vias has no effect. */
    if (first < second) {
        planes->group[second] = first;
    } else {
        planes->group[first] = second;
    }
}

/* The place in group of the filled copper at a point, or CP_BOARD_NONE. */
static uint32_t area_at(const CpMeasurePlanes *planes, const CpGeomMesh *mesh, uint32_t layer,
                        CpBoardPoint at)
{
    int32_t part = 0;
    if (cp_geom_part_at(mesh, at, &part) != CP_GEOM_OK || part <= 0) {
        return CP_BOARD_NONE;
    }
    const uint32_t area = planes->first[layer] + (uint32_t)part - 1U;
    return planes->filled[area] ? area : CP_BOARD_NONE;
}

/* A via joins the areas of all planes that it touches. Return true if two of them were not joined before. */
static bool join_link(CpMeasurePlanes *planes, const CpGeomNet *net, const CpGeomLink *link)
{
    bool changed = false;
    uint32_t last = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if ((planes->planes & link->layers & (1U << i)) == 0U) {
            continue;
        }
        const uint32_t area = area_at(planes, &net->layers[i], i, link->at);
        if (area != CP_BOARD_NONE && last != CP_BOARD_NONE) {
            changed = (bool)(changed || root_of(planes, last) != root_of(planes, area));
            join(planes, last, area);
        }
        last = area != CP_BOARD_NONE ? area : last;
    }
    return changed;
}

/* Join the areas with all vias. Return true if two areas are only joined by a via with a counterbore. */
static bool join_links(CpMeasure *m, const CpGeomNet *net)
{
    CpMeasurePlanes *planes = &m->planes;
    bool bored = false;
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        if (!cp_measure_is_machined(m->index, planes->refs[i])) {
            (void)join_link(planes, net, &net->links[i]);
        }
    }
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        bored = (bool)((cp_measure_is_machined(m->index, planes->refs[i]) && join_link(planes, net, &net->links[i]))
                       || bored);
    }
    return bored;
}

/* Mark the group of the largest area on a layer. If more areas are equally large, each of them is
 * marked, so the order in the file has no effect. */
static void mark_largest(CpMeasurePlanes *planes, const CpGeomMesh *mesh, uint32_t layer)
{
    int64_t *sizes = &planes->sizes[planes->first[layer]];
    const bool *filled = &planes->filled[planes->first[layer]];
    int64_t most = 0;
    cp_measure_zero(sizes, mesh->piece_count * sizeof sizes[0]);
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        const CpGeomSide side = {mesh->vertices[triangle->vertex[0]].at,
                                 mesh->vertices[triangle->vertex[1]].at};
        if (triangle->part > 0) {
            sizes[triangle->part - 1] +=
                cp_geom_side_of(side, mesh->vertices[triangle->vertex[2]].at);
        }
    }
    for (uint32_t i = 0U; i < mesh->piece_count; ++i) {
        most = filled[i] && sizes[i] > most ? sizes[i] : most;
    }
    for (uint32_t i = 0U; i < mesh->piece_count; ++i) {
        if (filled[i] && (double)sizes[i] >= EQUAL * (double)most) {
            planes->main[root_of(planes, planes->first[layer] + i)] |= 1U << layer;
        }
    }
}

/* The outlines of the zones of the net without a fill on this layer. */
static double open_area(const CpMeasure *m, const CpBoardNet *record, CpBoardLayer layer)
{
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    double area = 0.0;
    for (uint32_t i = 0U; i < record->zone_count; ++i) {
        const CpBoardZone *zone = &m->index->zones[m->index->net_items[first + i].index];
        const bool open = (bool)(!zone->rule_area && !zone->teardrop && zone->fill_count == 0U
                                 && zone->outline_count > 0U);
        area += open && cp_board_layer_has(zone->layers, layer)
            ? polygon_area(m->index, &m->index->polygons[zone->first_polygon]) : 0.0;
    }
    return area;
}

/* A zone without a fill, or a hatched drawing, of this net is on one of its planes. */
static bool has_open(const CpMeasure *m, uint32_t net)
{
    bool found = (bool)((m->stranges.full & (unsigned)CP_MEASURE_STRANGE_OPEN) != 0U);
    for (uint32_t i = 0U; !found && i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        found = (bool)(strange->kind == (unsigned)CP_MEASURE_STRANGE_OPEN && strange->net == net
                       && cp_board_layer_overlap(strange->layers, cp_measure_layer_set(m->planes.planes)));
    }
    return found;
}

/* A zone without a fill can be the largest area, or it can join smaller areas, also those of another layer through vias.
 * It has no effect if it is smaller than the largest area, and if all other areas of all planes count together with the
 * largest ones. If the net has no other area on this plane layer, the zone is the largest one, so its size has no
 * effect. */
static bool is_unsure(const CpMeasure *m, const CpBoardNet *record, uint32_t layer, bool joins)
{
    const CpMeasurePlanes *planes = &m->planes;
    const bool plane = is_plane(m, m->filled[layer]);
    const double open = plane ? open_area(m, record, (CpBoardLayer)layer) : 0.0;
    double most = 0.0;
    bool other = false;
    for (uint32_t i = planes->first[layer]; i < planes->first[layer + 1U]; ++i) {
        const bool main = (bool)((planes->main[root_of(planes, i)] & (1U << layer)) != 0U);
        most = planes->filled[i] ? fmax(most, (double)planes->sizes[i] / 2.0) : most;
        other = (bool)(other || (planes->filled[i] && !main));
    }
    return (bool)((joins && other) || (open > 0.0 && open >= EQUAL * most));
}

/* The area counts together with a largest area on this layer. */
static bool is_main(const CpMeasurePlanes *planes, uint32_t area, uint32_t layer)
{
    return (bool)(area != CP_BOARD_NONE
                  && (planes->main[root_of(planes, area)] & (1U << layer)) != 0U);
}

static uint32_t reach_of(const CpMeasurePlanes *planes, const CpGeomNet *net,
                         const CpGeomLink *link)
{
    uint32_t reach = 0U;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if ((planes->planes & link->layers & (1U << i)) == 0U) {
            continue;
        }
        const uint32_t area = area_at(planes, &net->layers[i], i, link->at);
        reach |= is_main(planes, area, i) ? 1U << i : 0U;
    }
    return reach;
}

/* The number of each piece of copper on the plane layers of the board. */
static bool number_areas(CpMeasurePlanes *planes, const CpGeomNet *net, uint32_t layers)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        const uint32_t pieces = (layers & (1U << i)) != 0U ? net->layers[i].piece_count : 0U;
        planes->first[i] = count;
        if (pieces > (uint32_t)CP_MEASURE_AREAS - count) {
            return false;
        }
        count += pieces;
    }
    planes->first[net->layer_count] = count;
    for (uint32_t i = 0U; i < count; ++i) {
        planes->group[i] = i;
        planes->filled[i] = false;
        planes->main[i] = 0U;
    }
    return true;
}

/* The piece with this filled copper is an area of a plane. */
static void mark_polygon(CpMeasure *m, const CpGeomNet *net, const CpBoardPolygon *polygon)
{
    int32_t part = 0;
    for (uint32_t i = 0U; part <= 0 && i < polygon->point_count; ++i) {
        const CpBoardPoint at = m->index->points[polygon->first_point + i];
        part = cp_geom_part_at(&net->layers[polygon->layer], at, &part) == CP_GEOM_OK ? part : 0;
    }
    if (part > 0) {
        m->planes.filled[m->planes.first[polygon->layer] + (uint32_t)part - 1U] = true;
        m->planes.planes |= 1U << polygon->layer;
    }
}

static void mark_zone(CpMeasure *m, const CpGeomNet *net, const CpBoardZone *zone, uint32_t layers)
{
    const CpBoardPolygon *fills = &m->index->polygons[zone->first_polygon + zone->outline_count];
    for (uint32_t i = 0U; !zone->teardrop && i < zone->fill_count; ++i) {
        const CpBoardLayer layer = fills[i].layer;
        if (layer < (CpBoardLayer)net->layer_count && (layers & (1U << layer)) != 0U) {
            mark_polygon(m, net, &fills[i]);
        }
    }
}

/* Find the filled copper of the zones of a net on the plane layers of the board. The layers with
 * it are the planes of the net. */
static void mark_filled(CpMeasure *m, const CpGeomNet *net, const CpBoardNet *record,
                        uint32_t layers)
{
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    m->planes.planes = 0U;
    for (uint32_t i = 0U; i < record->zone_count; ++i) {
        mark_zone(m, net, &m->index->zones[m->index->net_items[first + i].index], layers);
    }
}

/* The answer needs the copper on each plane layer of the board. */
static const CpGeomNet *read_net(CpMeasure *m, uint32_t net, uint32_t layers)
{
    const bool alone = m->alone;
    for (uint32_t i = 0U; net < m->index->net_count && i < m->index->copper_count; ++i) {
        if ((layers & (1U << i)) != 0U) {
            cp_measure_reads_layer(m, net, (CpBoardLayer)i);
        }
    }
    m->alone = true;
    const CpGeomNet *geom = cp_measure_plane_net(m, net, cp_measure_layer_set(layers));
    m->alone = alone;
    return geom;
}

/* All rules that use a plane of a net come here. Without the plane layers, there is no result. */
static const CpGeomNet *read_planes(CpMeasure *m, uint32_t net)
{
    CpMeasurePlanes *planes = &m->planes;
    uint32_t layers = 0U;
    const CpGeomNet *geom = cp_measure_plane_layers(m, &layers) ? read_net(m, net, layers) : NULL;
    if (geom == NULL) {
        cp_measure_reads_net(m, net);
        return NULL;
    }
    const CpMeasureCopper *copper = &m->coppers[m->copper_of[net] - 1U];
    /* An edit of another net can give the same objects other numbers. */
    for (uint32_t i = 0U; i < geom->link_count; ++i) {
        planes->refs[i] = cp_measure_link_ref(m, net, i);
    }
    if (planes->text == copper->text && planes->name == copper->name
        && planes->layers == layers && planes->strange == m->stranges.hash && planes->text != 0U) {
        return geom;
    }
    planes->text = 0U;
    if (!number_areas(planes, geom, layers)) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return NULL;
    }
    mark_filled(m, geom, &m->index->nets[net], layers);
    planes->divided = join_links(m, geom);
    planes->unsure = 0U;
    for (uint32_t i = 0U; i < geom->layer_count; ++i) {
        if ((planes->planes & (1U << i)) != 0U) {
            mark_largest(planes, &geom->layers[i], i);
        }
    }
    const bool joins = has_open(m, net);
    for (uint32_t i = 0U; i < geom->layer_count; ++i) {
        planes->unsure |= is_unsure(m, &m->index->nets[net], i, joins) ? 1U << i : 0U;
    }
    planes->divided = (bool)(planes->divided || cp_measure_plane_divided(m, geom, net));
    for (uint32_t i = 0U; i < geom->link_count; ++i) {
        planes->reach[i] = reach_of(planes, geom, &geom->links[i]);
    }
    planes->text = copper->text;
    planes->name = copper->name;
    planes->layers = layers;
    planes->strange = m->stranges.hash;
    return geom;
}

bool cp_measure_ground_vias(CpMeasure *m, uint32_t net, CpMeasureGround *ground)
{
    cp_measure_reads_net(m, net);
    if (!cp_measure_ground_planes(m, net, ground)) {
        return false;
    }
    ground->net = cp_measure_net(m, net);
    return (bool)(ground->net != NULL);
}

bool cp_measure_ground_planes(CpMeasure *m, uint32_t net, CpMeasureGround *ground)
{
    ground->net = read_planes(m, net);
    ground->reach = m->planes.reach;
    ground->refs = m->planes.refs;
    ground->planes = m->planes.planes;
    if (ground->net != NULL && m->planes.unsure != 0U) {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN, "A zone of the ground net has no fill, so its largest area "
                                                       "is not known.");
    }
    if (ground->net != NULL && m->planes.divided) {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_CUT, "A counterbore can divide the largest area of the ground net.");
    }
    return (bool)(ground->net != NULL);
}

bool cp_measure_on_main_area(CpMeasure *m, uint32_t net, CpBoardPoint at, CpBoardLayer layer)
{
    const CpGeomNet *geom = read_planes(m, net);
    if (geom == NULL || (m->planes.planes & (1U << layer)) == 0U) {
        return false;
    }
    const uint32_t area = area_at(&m->planes, &geom->layers[layer], layer, at);
    return is_main(&m->planes, area, (uint32_t)layer);
}

uint32_t cp_measure_area_count(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    uint32_t count = 0U;
    if (read_planes(m, net) == NULL || (m->planes.planes & (1U << layer)) == 0U) {
        return 0U;
    }
    /* Count the first area of each group on this layer. A group has at most as many
     * areas as the layer. */
    const uint32_t first = m->planes.first[layer];
    const uint32_t end = m->planes.first[layer + 1U];
    for (uint32_t i = first; i < end; ++i) {
        bool seen = (bool)!m->planes.filled[i];
        for (uint32_t k = first; !seen && k < i; ++k) {
            seen = (bool)(m->planes.filled[k]
                          && root_of(&m->planes, k) == root_of(&m->planes, i));
        }
        count += seen ? 0U : 1U;
    }
    return count;
}

uint32_t cp_measure_area_group(const CpMeasure *m, CpBoardLayer layer, uint32_t piece)
{
    const uint32_t area = m->planes.first[layer] + piece - 1U;
    return m->planes.filled[area] ? root_of(&m->planes, area) : CP_BOARD_NONE;
}
