#include "measure_oscillator.h"
#include <math.h>
#include "geom_math.h"

/* The copper of an oscillator and its ground plane.
 *
 * "Beneath the oscillator" is beneath its copper or between the pads of one of its parts. So
 * the shapes for a check are all shapes of this copper, and for each part the area around all
 * its pads. They are in CpMeasure.counted[0]. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    HULL_MAX = 256,
    ROUND_SIDES = 32
};

/* ---- The shapes of the oscillator ---------------------------------------------------- */

static bool name_shapes(CpMeasureCounted *copper, uint32_t first, CpBoardRef ref)
{
    for (uint32_t i = first; i < copper->list.shape_count; ++i) {
        if (cp_geom_box(&copper->shapes[i], &copper->boxes[i]) != CP_GEOM_OK) {
            return false;
        }
        copper->refs[i] = ref;
    }
    return true;
}

void cp_osc_start_shapes(CpMeasure *m)
{
    CpMeasureCounted *copper = &m->counted[0];
    const CpGeomShapes list = {
        .shapes = copper->shapes, .shape_capacity = (uint32_t)CP_MEASURE_COUNTED,
        .points = copper->points, .point_capacity = (uint32_t)CP_MEASURE_COUNTED_POINTS};
    copper->list = list;
}

/* Read all copper of the subjects. Return the number of objects with copper. */
static size_t read_copper(CpMeasure *m)
{
    CpMeasureCounted *copper = &m->counted[0];
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    size_t count = 0U;
    while (cp_measure_copper_next(m, &step, &ref)) {
        const uint32_t first = copper->list.shape_count;
        if (!cp_measure_all_shapes(m, ref, &copper->list) || !name_shapes(copper, first, ref)) {
            cp_measure_skipped(m, 1U);
        }
        count += copper->list.shape_count > first ? 1U : 0U;
    }
    return count;
}

CpBoardBox cp_osc_box(const CpMeasure *m)
{
    const CpMeasureCounted *copper = &m->counted[0];
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < copper->list.shape_count; ++i) {
        const CpBoardBox next = copper->boxes[i];
        box.min.x = next.min.x < box.min.x ? next.min.x : box.min.x;
        box.min.y = next.min.y < box.min.y ? next.min.y : box.min.y;
        box.max.x = next.max.x > box.max.x ? next.max.x : box.max.x;
        box.max.y = next.max.y > box.max.y ? next.max.y : box.max.y;
    }
    return box;
}

/* ---- The area between the pads of a part --------------------------------------------- */

/* The points of a shape on its outer side. A round corner has ROUND_SIDES points. */
static uint32_t outer_count(const CpGeomShape *shape)
{
    return shape->count * (shape->radius > 0 ? (uint32_t)ROUND_SIDES : 1U);
}

static CpBoardPoint outer_point(const CpGeomShape *shape, uint32_t i)
{
    const double turn = 6.283185307179586 / (double)ROUND_SIDES;
    if (shape->radius <= 0) {
        return shape->points[i];
    }
    const double angle = turn * (double)(i % (uint32_t)ROUND_SIDES);
    const CpBoardPoint by = {
        (int32_t)cp_geom_round((double)shape->radius * cos(angle)),
        (int32_t)cp_geom_round((double)shape->radius * sin(angle))};
    return cp_measure_moved(shape->points[i / (uint32_t)ROUND_SIDES], by);
}

static bool is_before(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(one.x < two.x || (one.x == two.x && one.y < two.y));
}

static CpBoardPoint first_point(const CpGeomShapes *list)
{
    CpBoardPoint first = outer_point(&list->shapes[0], 0U);
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        for (uint32_t k = 0U; k < outer_count(&list->shapes[i]); ++k) {
            const CpBoardPoint next = outer_point(&list->shapes[i], k);
            first = is_before(next, first) ? next : first;
        }
    }
    return first;
}

/* The line from a point to the next corner turns to this point, or is only longer to it. */
static bool is_better(CpGeomSide side, CpBoardPoint next)
{
    const CpGeomSide other = {side.from, next};
    const int64_t turn = cp_geom_side_of(side, next);
    return (bool)(cp_geom_is_point(side) || turn < 0
                  || (turn == 0 && cp_geom_square(other) > cp_geom_square(side)));
}

/* The next corner of the line around all points: no point is right of the line to it. */
static CpBoardPoint next_corner(const CpGeomShapes *list, CpBoardPoint from)
{
    CpBoardPoint best = from;
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        for (uint32_t k = 0U; k < outer_count(&list->shapes[i]); ++k) {
            const CpBoardPoint next = outer_point(&list->shapes[i], k);
            const CpGeomSide side = {from, best};
            best = is_better(side, next) ? next : best;
        }
    }
    return best;
}

/* The line around all pads of a part, as in a rubber band. The pads are in the list. */
static bool make_hull(const CpGeomShapes *list, CpBoardPoint hull[HULL_MAX], uint32_t *count)
{
    const CpBoardPoint first = first_point(list);
    CpBoardPoint at = first;
    *count = 0U;
    while (*count < (uint32_t)HULL_MAX) {
        const CpGeomSide back = {next_corner(list, at), first};
        hull[*count] = at;
        (*count)++;
        at = back.from;
        if (cp_geom_is_point(back)) {
            return true;
        }
    }
    return false;
}

/* Add the area around all pads of one part. */
static bool read_part_area(CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    CpMeasureCounted *copper = &m->counted[0];
    const uint32_t first = copper->list.shape_count;
    CpBoardPoint hull[HULL_MAX];
    uint32_t count = 0U;
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const CpBoardRef pad = {CP_BOARD_KIND_PAD, record->first_pad + i};
        if (!cp_measure_all_shapes(m, pad, &m->shapes)) {
            return false;
        }
    }
    if (m->shapes.shape_count < 2U) {
        return true;
    }
    if (!make_hull(&m->shapes, hull, &count)) {
        return false;
    }
    const CpGeomShape area = {hull, count, 0, true};
    return (bool)(count < 3U || (cp_measure_add_shape(&copper->list, &area)
                                 && name_shapes(copper, first, ref)));
}

void cp_osc_read_areas(CpMeasure *m)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part != CP_BOARD_NONE && cp_measure_is_subject_part(m, part)
            && cp_measure_first_of_part(m, (unsigned)SUBJECT, i) && !read_part_area(m, part)) {
            cp_measure_skipped(m, 1U);
            cp_measure_incomplete(m, "The area between the pads of ");
            cp_measure_say_object(m, m->objects[i].ref);
            cp_measure_say(m, " could not be found.");
        }
    }
}

/* ---- The ground plane ---------------------------------------------------------------- */

/* The layer of the side with the parts. */
static bool find_side(CpMeasure *m, CpOscPlace *place)
{
    uint32_t first = CP_BOARD_NONE;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part == CP_BOARD_NONE || !cp_measure_is_subject_part(m, part)) {
            continue;
        }
        first = first == CP_BOARD_NONE ? part : first;
        if (m->index->footprints[part].bottom != m->index->footprints[first].bottom) {
            cp_measure_incomplete(m, "The parts of the oscillator are on both sides, so its "
                                  "ground plane is not clear.");
            break;
        }
    }
    if (first == CP_BOARD_NONE) {
        cp_measure_incomplete(m, "The obligation does not name a part of the oscillator.");
        return false;
    }
    place->own = m->index->footprints[first].bottom
        ? (CpBoardLayer)(m->index->copper_count - 1U) : (CpBoardLayer)0U;
    return true;
}

/* What the zones of the ground net have on a layer: filled copper, or only an outline. */
typedef struct {
    bool filled;
    bool empty;
} Fill;

static Fill fill_of(const CpMeasure *m, const CpBoardNet *record, CpBoardLayer layer)
{
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    Fill fill = {false, false};
    for (uint32_t i = 0U; i < record->zone_count; ++i) {
        const CpBoardZone *zone = &m->index->zones[m->index->net_items[first + i].index];
        bool found = false;
        for (uint32_t k = 0U; k < zone->fill_count; ++k) {
            const uint32_t polygon = zone->first_polygon + zone->outline_count + k;
            found = (bool)(found || m->index->polygons[polygon].layer == layer);
        }
        fill.filled = (bool)(fill.filled || found);
        fill.empty = (bool)(fill.empty || (zone->fill_count == 0U
                                           && cp_board_layer_has(zone->layers, layer)));
    }
    return fill;
}

/* The filled copper on a layer that is the nearest one to the oscillator, seen from above. */
typedef struct {
    CpBoardLayer layer;
    double ground; /* Of the ground net. 0 is beneath the oscillator. */
    double other;  /* Of all other nets. */
} Beneath;

/* The distance from the copper of the oscillator to one filled area, if it is smaller than the last one. */
static double area_gap(const CpMeasure *m, const CpBoardPolygon *fill, double least)
{
    const CpGeomShape area = {&m->index->points[fill->first_point], fill->point_count, 0, true};
    double best = least;
    for (uint32_t i = 0U; best > 0.0 && i < m->counted[0].list.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (cp_measure_box_gap(m->counted[0].boxes[i], fill->box) < best
            && cp_geom_distance(&m->counted[0].shapes[i], &area, &gap) == CP_GEOM_OK) {
            best = fmin(best, (double)gap.distance);
        }
    }
    return best;
}

static void add_fills(const CpMeasure *m, const CpBoardZone *zone, bool ground, Beneath *beneath)
{
    double *best = ground ? &beneath->ground : &beneath->other;
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        const CpBoardPolygon *fill =
            &m->index->polygons[zone->first_polygon + zone->outline_count + i];
        if (fill->layer == beneath->layer && fill->point_count >= 3U) {
            *best = area_gap(m, fill, *best);
        }
    }
}

/* Compare all filled areas on the layer of start. */
static Beneath look_beneath(const CpMeasure *m, const Beneath *start, uint32_t ground)
{
    Beneath beneath = *start;
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        const CpBoardZone *zone = &m->index->zones[i];
        if (!zone->rule_area && !zone->teardrop) {
            add_fills(m, zone, (bool)(zone->net == ground), &beneath);
        }
    }
    return beneath;
}

/* The filled copper of the ground net on this layer is the plane of the oscillator: it is beneath it, or the
 * oscillator is above an opening of it. The ring of a via or a trace is no plane. */
static bool has_plane_there(CpMeasure *m, const CpOscPlace *place, CpBoardLayer layer)
{
    const Beneath start = {layer, HUGE_VAL, HUGE_VAL};
    const Beneath beneath = look_beneath(m, &start, place->ground);
    CpBoardBox own = {{0, 0}, {0, 0}};
    const bool there = (bool)(beneath.ground <= beneath.other);
    if (beneath.ground > 0.0 && isfinite(beneath.ground)
        && cp_measure_list_box(m->counted[0].shapes, m->counted[0].list.shape_count, &own)) {
        const CpBoardBox near = cp_measure_larger_box(own, (int64_t)ceil(beneath.ground));
        cp_measure_reads_area(m, cp_measure_layer_set(1U << layer), near);
        if (cp_measure_open_near(m, (uint32_t)layer, near)) {
            cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN,
                               "A zone near the oscillator has no fill, or a shape is hatched.");
        }
    }
    return there;
}

/* The definition of the plane does not say which of the two layers counts. */
static bool say_unclear(CpMeasure *m, const CpOscPlace *place, CpBoardLayer nearest,
                        CpBoardLayer farther)
{
    cp_measure_give_up(m, "");
    cp_measure_say_layer(m, nearest);
    cp_measure_say(m, " is the nearest plane layer with copper of ");
    cp_measure_say_net(m, place->ground);
    cp_measure_say(m, ", but beneath the oscillator it has the plane of another net. ");
    cp_measure_say_layer(m, farther);
    cp_measure_say(m, " has copper of ");
    cp_measure_say_net(m, place->ground);
    cp_measure_say(m, " there. The rule does not say which of the two is the ground plane of the "
                      "oscillator, so ask a person.");
    return false;
}

static bool say_empty(CpMeasure *m, const CpOscPlace *place, CpBoardLayer layer)
{
    m->unknown |= (unsigned)CP_MEASURE_STRANGE_OPEN;
    cp_measure_incomplete(m, "A zone of ");
    cp_measure_say_net(m, place->ground);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, layer);
    cp_measure_say(m, " has no filled copper, so the ground plane is not known. "
                   "Fill the zones first.");
    return false;
}

/* The nearest ground plane on another layer. If the plane of another net is beneath the oscillator there,
 * and a farther layer has the ground plane, the definition does not give one plane. */
static bool find_plane(CpMeasure *m, CpOscPlace *place)
{
    const CpBoardNet *record = &m->index->nets[place->ground];
    const uint32_t planes = cp_measure_plane_layers(m);
    const uint32_t count = m->index->copper_count;
    for (uint32_t i = 1U; i < count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)(place->own == 0U ? i : count - 1U - i);
        const Fill fill = fill_of(m, record, layer);
        if (fill.empty) {
            return say_empty(m, place, layer);
        }
        if (fill.filled && !cp_measure_plane_known(m, layer)) {
            return false;
        }
        if (!fill.filled || (planes & (1U << layer)) == 0U) {
            continue; /* The ground net has no plane there: see "a plane layer". */
        }
        const bool there = has_plane_there(m, place, layer);
        if (there && place->plane != (CpBoardLayer)CP_BOARD_NO_LAYER) {
            return say_unclear(m, place, place->plane, layer);
        }
        place->plane = place->plane == (CpBoardLayer)CP_BOARD_NO_LAYER ? layer : place->plane;
        if (there) {
            break;
        }
    }
    return true;
}

static uint32_t layers_between(CpBoardLayer own, CpBoardLayer plane)
{
    const uint32_t low = own < plane ? own : plane;
    const uint32_t high = own < plane ? plane : own;
    return (UINT32_MAX << low) & (UINT32_MAX >> ((uint32_t)CP_GEOM_MAX_LAYERS - 1U - high));
}

bool cp_osc_find_place(CpMeasure *m, CpOscPlace *place)
{
    const CpOscPlace empty = {0U, (CpBoardLayer)CP_BOARD_NO_LAYER, cp_measure_ground(m),
                              cp_measure_all_layers(m)};
    *place = empty;
    cp_osc_check_nets(m);
    cp_osc_start_shapes(m);
    const size_t objects = read_copper(m);
    cp_measure_examined(m, objects);
    if (objects == 0U) {
        cp_measure_incomplete(m, "The oscillator has no copper.");
        return false;
    }
    if (place->ground == CP_BOARD_NONE) {
        cp_measure_incomplete(m, "The obligation does not name the ground net.");
        return false;
    }
    if (!find_side(m, place)) {
        return false;
    }
    cp_measure_reads_net(m, place->ground);
    if (!find_plane(m, place)) {
        return false;
    }
    if (place->plane != (CpBoardLayer)CP_BOARD_NO_LAYER) {
        place->layers = layers_between(place->own, place->plane);
    }
    return true;
}

bool cp_osc_cover(CpMeasure *m, const CpOscPlace *place, CpMeasureCover *cover)
{
    return cp_measure_cover(m, place->ground, place->plane, NULL, cover);
}

void cp_osc_say_plane(CpMeasure *m, const CpOscPlace *place)
{
    cp_measure_say(m, "the plane of ");
    cp_measure_say_net(m, place->ground);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, place->plane);
    cp_measure_say(m, ".");
}

void cp_osc_say_no_plane(CpMeasure *m, const CpOscPlace *place)
{
    cp_measure_say(m, "No other layer has a plane of ");
    cp_measure_say_net(m, place->ground);
    cp_measure_say(m, ".");
}
