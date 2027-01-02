#include "measure_holes.h"
#include <math.h>
#include "geom_math.h"

/* What is in a hole of a plane: the definition of "Clearance hole" in docs/layout-measurements.md.
 *
 * KiCad keeps the same distance on all sides of a via or pad of another net. So a hole belongs to one via or pad if no other
 * copper of another net is in it, and if its edge has about the same distance to this object everywhere. Copper of the plane
 * is no object: a via, a pad or a trace of its net makes such a hole only smaller or divides it. So the look is at the hole in
 * the filled zones, without this copper. Holes that overlap have more objects, and they are a gap. */

enum {
    /* Two curves with their errors can be this far apart where they touch. */
    TOUCH = 2500,
    /* The gap of a thermal relief is not larger than this. */
    RELIEF_MAX = 1500000,
    EVEN = 50000,
    /* Copper that goes out of an object by less than this is beneath it. */
    BENEATH = 50000,
    /* The largest distance between two points of a hole. A larger hole is an opening too, although it
     * belongs to one via or pad: the return current must go around it. This is the hole of a pin of a
     * terminal block with a pitch of 5.08 mm: a round pad of 3 mm with a clearance of 0.5 mm. The kind
     * of the pad and its angle have no effect. */
    HOLE_MAX = 4000000,
    /* A point with this distance to the edge of an opening is in it, also with the error of the corners. */
    INSIDE = 4 * CP_GEOM_GRID_ERROR_NM,
    /* A pin can have more pads and vias at one place. */
    OBJECTS_MAX = 32,
    /* The most objects of the plane net at one part of a relief: its pad, and vias beside the pad. */
    OWN_MAX = 8
};

/* The edge has at least this part of its largest distance everywhere. */
static const double even_part = 0.6;

/* A part of a thermal relief is not farther from its pad than this many times the gap. This is more than the corner of a
 * square gap. */
static const double relief_part = 1.5;

static const CpGeomGap no_gap = {0, {0, 0}, {0, 0}};

/* A via or a pad of another net in the hole. Its shapes in CpMeasure.others go from first to end. */
typedef struct {
    uint32_t net;
    uint32_t first;
    uint32_t end;
    bool beneath; /* It is completely beneath another one. */
} Object;

/* The look at one hole. */
typedef struct {
    const CpMeasureCover *cover;
    const CpMeasureHoles *holes;
    const CpMeasureCover *fills; /* Not NULL: a side on other copper of the plane than its filled zones does not count for Rim.low. */
    int32_t hole;
    Object objects[OBJECTS_MAX];
    CpMeasureHole drills[OBJECTS_MAX];
    uint32_t count;
    bool strange; /* Copper of another net that is no part of such an object. */
    bool hatched;
    bool own;     /* Copper of the plane that is no zone is near. */
} Look;

/* What is in the hole. */
typedef struct {
    bool closed;     /* It is the clearance hole or the thermal relief of one via or pad. */
    bool object;     /* A via or pad of another net is in it. */
    bool large;      /* It is such a clearance hole, but larger than the limit. */
    bool hatched;
    bool own;        /* As in Look. */
    uint32_t owner;  /* The net of the via or pad. */
    CpBoardBox wide; /* That of the complete hole. */
} Answer;

static bool is_in_hole(const Look *look, CpBoardPoint at)
{
    int32_t part = 0;
    return (bool)(cp_geom_part_at(look->cover->mesh, at, &part) == CP_GEOM_OK
                  && part == -(look->hole + 1));
}

/* ---- The edge of the hole ------------------------------------------------------------------ */

/* The side of a triangle on the edge of the hole. */
static bool is_rim(const CpGeomMesh *mesh, const CpGeomTriangle *triangle, int32_t side)
{
    const int32_t next = triangle->next[side];
    return (bool)(next < 0 || mesh->triangles[next].part != triangle->part);
}

static double list_gap(const CpGeomShapes *list, const CpGeomShape *line)
{
    double best = -1.0;
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        CpGeomGap gap = no_gap;
        if (cp_geom_distance(line, &list->shapes[i], &gap) == CP_GEOM_OK
            && (best < 0.0 || (double)gap.distance < best)) {
            best = (double)gap.distance;
        }
    }
    return best;
}

/* The distances from the shapes in CpMeasure.others to the edge of the hole. Sides that touch a shape do not count for
 * low: they are the ends of the spokes of a pad of the plane. */
typedef struct {
    double low;
    double high;
    bool touched;
} Rim;

/* The other side of this line is in the complete hole too. So a trace, a via or a pad of the plane is there. The triangles turn
 * to the left. */
static bool is_on_own(const Look *look, CpGeomSide side)
{
    const double length = cp_geom_span(side);
    const double x = (double)side.to.x - (double)side.from.x;
    const double y = (double)side.to.y - (double)side.from.y;
    int32_t part = 0;
    if (look->fills == NULL || length < 1.0) {
        return false;
    }
    const CpBoardPoint by = {(int32_t)cp_geom_round(0.5 * x + (double)TOUCH * y / length),
                             (int32_t)cp_geom_round(0.5 * y - (double)TOUCH * x / length)};
    return (bool)(cp_geom_part_at(look->fills->mesh, cp_measure_moved(side.from, by), &part) == CP_GEOM_OK && part < 0);
}

static void add_side(const CpMeasure *m, const Look *look, CpGeomSide side, Rim *rim)
{
    const CpGeomShape line = {&side.from, 1U, 0, false};
    const CpBoardPoint ends[2] = {side.from, side.to};
    const CpGeomShape edge = {ends, 2U, 0, false};
    const double low = list_gap(&m->others, &edge);
    const double high = list_gap(&m->others, &line);
    if (low >= 0.0 && low <= (double)TOUCH) {
        rim->touched = true;
    } else if (low >= 0.0 && !is_on_own(look, side)) {
        rim->low = rim->low < 0.0 ? low : fmin(rim->low, low);
    }
    rim->high = fmax(rim->high, high);
}

static void add_triangle(const CpMeasure *m, const Look *look, const CpGeomTriangle *triangle, Rim *rim)
{
    const CpGeomMesh *mesh = look->cover->mesh;
    for (int32_t i = 0; i < 3; ++i) {
        const CpGeomSide side = {mesh->vertices[triangle->vertex[i]].at,
                                 mesh->vertices[triangle->vertex[cp_geom_after(i)]].at};
        if (is_rim(mesh, triangle, i)) {
            add_side(m, look, side, rim);
        }
    }
}

static Rim rim_of(const CpMeasure *m, const Look *look)
{
    const CpGeomMesh *mesh = look->cover->mesh;
    Rim rim = {-1.0, 0.0, false};
    for (int32_t index = look->holes->first[look->hole]; index >= 0; index = look->holes->next[index]) {
        add_triangle(m, look, &mesh->triangles[index], &rim);
    }
    return rim;
}

static bool is_even(Rim rim)
{
    return (bool)(rim.low >= 0.0 && rim.low + (double)EVEN >= even_part * rim.high);
}

/* The point is farther than the limit from a corner of the hole. */
static bool is_far(const Look *look, CpBoardPoint at)
{
    const CpGeomMesh *mesh = look->cover->mesh;
    bool far = false;
    for (int32_t index = look->holes->first[look->hole]; !far && index >= 0; index = look->holes->next[index]) {
        for (int32_t i = 0; !far && i < 3; ++i) {
            const CpGeomSide side = {at, mesh->vertices[mesh->triangles[index].vertex[i]].at};
            far = (bool)(cp_geom_span(side) > (double)HOLE_MAX + (double)CP_GEOM_ROUND_ERROR_NM);
        }
    }
    return far;
}

/* No two points of the hole are farther from each other than the limit. */
static bool is_small(const Look *look)
{
    const CpGeomMesh *mesh = look->cover->mesh;
    const CpGeomSide box = {look->holes->boxes[look->hole].min, look->holes->boxes[look->hole].max};
    const double most = (double)HOLE_MAX + (double)CP_GEOM_ROUND_ERROR_NM;
    if (cp_geom_span(box) <= most) {
        return true;
    }
    if ((double)box.to.x - (double)box.from.x > most || (double)box.to.y - (double)box.from.y > most) {
        return false;
    }
    bool small = true;
    for (int32_t index = look->holes->first[look->hole]; small && index >= 0; index = look->holes->next[index]) {
        for (int32_t i = 0; small && i < 3; ++i) {
            small = (bool)!is_far(look, mesh->vertices[mesh->triangles[index].vertex[i]].at);
        }
    }
    return small;
}

/* ---- The vias and pads of other nets --------------------------------------------------------- */

/* The copper of a pad or via on the layer, or else its drilled hole. */
static bool add_shapes(CpMeasure *m, Look *look, CpBoardRef ref, CpMeasureHole *hole)
{
    const uint32_t first = m->others.shape_count;
    const uint32_t hatched = m->others.hatched;
    const CpGeomStatus status = cp_geom_board_shapes(m->index, ref, look->cover->layer, &m->others);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    look->hatched = (bool)(look->hatched || m->others.hatched > hatched);
    if (m->others.shape_count > first) {
        return true;
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &m->index->vias[ref.index];
        const CpGeomShape shape = {hole->points, 1U, via->drill / 2, false};
        hole->points[0] = via->position;
        hole->shape = shape;
    } else if (!cp_measure_hole(m, ref.index, hole)) {
        return false;
    }
    return cp_measure_add_shape(&m->others, &hole->shape);
}

static void add_object(CpMeasure *m, Look *look, CpBoardRef ref, uint32_t net)
{
    const CpGeomShapes mark = m->others;
    if (look->count >= (uint32_t)OBJECTS_MAX) {
        look->strange = true;
        return;
    }
    if (!add_shapes(m, look, ref, &look->drills[look->count])
        || !is_in_hole(look, m->others.shapes[mark.shape_count].points[0])) {
        m->others = mark;
        return;
    }
    const Object object = {net, mark.shape_count, m->others.shape_count, false};
    look->objects[look->count] = object;
    look->count++;
}

/* The point is in the object, with this distance to its edge. */
static bool is_beneath(const CpMeasure *m, const Object *object, CpBoardPoint at, int64_t radius)
{
    bool found = false;
    for (uint32_t i = object->first; !found && i < object->end; ++i) {
        int64_t depth = 0;
        found = (bool)(cp_geom_depth(&m->others.shapes[i], at, &depth) == CP_GEOM_OK
                       && depth + (int64_t)BENEATH >= radius);
    }
    return found;
}

/* All points of the shape are beneath the object. */
static bool is_shape_beneath(const CpMeasure *m, const Object *object, const CpGeomShape *shape)
{
    bool beneath = true;
    for (uint32_t i = 0U; beneath && i < shape->count; ++i) {
        beneath = is_beneath(m, object, shape->points[i], shape->radius);
    }
    return beneath;
}

/* This object is completely beneath another one of its net, which is beneath no other one. */
static bool is_covered(const CpMeasure *m, const Look *look, uint32_t object)
{
    const Object *one = &look->objects[object];
    bool covered = false;
    for (uint32_t k = 0U; !covered && k < look->count; ++k) {
        const Object *two = &look->objects[k];
        covered = (bool)(k != object && !two->beneath && two->net == one->net);
        for (uint32_t i = one->first; covered && i < one->end; ++i) {
            covered = is_shape_beneath(m, two, &m->others.shapes[i]);
        }
    }
    return covered;
}

/* A via in a pad, and a second pad of the pin at the same place, do not change the copper of the pad. */
static void mark_covered(const CpMeasure *m, Look *look)
{
    for (uint32_t i = 0U; i < look->count; ++i) {
        look->objects[i].beneath = is_covered(m, look, i);
    }
}

/* ---- Other copper of other nets ---------------------------------------------------------------- */

/* The point is in the hole and not beneath an object. */
static bool is_island(const CpMeasure *m, const Look *look, CpBoardPoint at, int64_t radius)
{
    const CpBoardBox *box = &look->holes->boxes[look->hole];
    /* To find the hole of a point takes time, so look at the box first. */
    if (!cp_measure_box_has(*box, at) || !is_in_hole(look, at)) {
        return false;
    }
    for (uint32_t i = 0U; i < look->count; ++i) {
        if (is_beneath(m, &look->objects[i], at, radius)) {
            return false;
        }
    }
    return true;
}

static bool has_corner(const CpMeasure *m, const Look *look, const CpBoardPolygon *polygon)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < polygon->point_count; ++i) {
        found = is_island(m, look, m->index->points[polygon->first_point + i], 0);
    }
    return found;
}

/* A fill of another zone. A zone with a lower priority has a disc beneath the ring of each of its vias. */
static bool has_fill(const CpMeasure *m, const Look *look, uint32_t zone)
{
    const CpBoardZone *record = &m->index->zones[zone];
    const uint32_t first = record->first_polygon + record->outline_count;
    bool found = false;
    for (uint32_t i = 0U; !found && !record->rule_area && i < record->fill_count; ++i) {
        const CpBoardPolygon *polygon = &m->index->polygons[first + i];
        found = (bool)(polygon->layer == look->cover->layer && has_corner(m, look, polygon));
    }
    return found;
}

/* A track or a drawing. */
static bool has_line(CpMeasure *m, Look *look, CpBoardRef ref)
{
    const CpGeomShapes mark = m->others;
    bool found = false;
    if (cp_geom_board_shapes(m->index, ref, look->cover->layer, &m->others) != CP_GEOM_OK) {
        m->others = mark;
        return true;
    }
    for (uint32_t i = mark.shape_count; !found && i < m->others.shape_count; ++i) {
        const CpGeomShape *shape = &m->others.shapes[i];
        for (uint32_t k = 0U; !found && k < shape->count; ++k) {
            found = is_island(m, look, shape->points[k], shape->radius);
        }
    }
    m->others = mark;
    return found;
}

static bool is_drill(CpBoardRef ref)
{
    return (bool)(ref.kind == CP_BOARD_KIND_PAD || ref.kind == CP_BOARD_KIND_VIA);
}

/* The object has copper on the layer, or a drilled hole. */
static bool is_on_layer(const CpMeasure *m, const Look *look, CpBoardRef ref, const CpBoardFacts *facts)
{
    return (bool)(cp_board_layer_has(facts->layers, look->cover->layer)
                  || (ref.kind == CP_BOARD_KIND_PAD && m->index->pads[ref.index].drill.x > 0));
}

/* An object of the net of the plane with copper on the layer. */
static bool is_own(const CpMeasure *m, const Look *look, CpBoardRef ref, uint32_t net)
{
    return (bool)(net == look->cover->net
                  && (!is_drill(ref) || cp_board_copper_state(m->index, ref, look->cover->layer) != CP_BOARD_COPPER_NONE));
}

static void look_at_drills(CpMeasure *m, Look *look, const CpBoardSearch *search)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    while (!look->strange && cp_board_search_next(m->index, search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts) || !is_on_layer(m, look, ref, &facts)) {
            continue;
        }
        if (is_own(m, look, ref, facts.net)) {
            /* A teardrop is a part of a trace, and it is not in the mesh of the filled zones. */
            look->own = (bool)(look->own || ref.kind != CP_BOARD_KIND_ZONE || m->index->zones[ref.index].teardrop);
        } else if (is_drill(ref)) {
            add_object(m, look, ref, facts.net);
        } else {
            continue; /* See look_at_islands. */
        }
    }
}

static void look_at_islands(CpMeasure *m, Look *look, const CpBoardSearch *search)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    while (!look->strange && cp_board_search_next(m->index, search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts) || !is_on_layer(m, look, ref, &facts)
            || is_own(m, look, ref, facts.net)) {
            continue;
        }
        if (ref.kind == CP_BOARD_KIND_ZONE) {
            look->strange = has_fill(m, look, ref.index);
        } else if (ref.kind == CP_BOARD_KIND_TRACK || ref.kind == CP_BOARD_KIND_SHAPE) {
            look->strange = has_line(m, look, ref);
        } else {
            continue; /* See look_at_drills. */
        }
    }
}

/* One object, or one of each net of the pair. net is that of the first one. */
static bool is_single(const Look *look, uint32_t *net)
{
    const uint32_t *pair = look->cover->pair;
    uint32_t nets[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < look->count; ++i) {
        if (!look->objects[i].beneath) {
            nets[count < 2U ? count : 1U] = look->objects[i].net;
            count++;
        }
    }
    *net = nets[0];
    return (bool)(!look->strange
                  && (count == 1U
                      || (count == 2U && pair[0] != CP_BOARD_NONE
                          && ((nets[0] == pair[0] && nets[1] == pair[1])
                              || (nets[0] == pair[1] && nets[1] == pair[0])))));
}

/* ---- The own pads of the plane --------------------------------------------------------------------- */

/* The gap of the relief of a pad of the plane, or 0 for another object. */
static int32_t gap_of(const CpMeasure *m, const Look *look, CpBoardRef ref)
{
    return ref.kind == CP_BOARD_KIND_PAD ? cp_measure_relief_gap(m, ref, look->cover->layer) : 0;
}

/* The hole goes around the object on all sides. */
static bool is_around(const Look *look, CpBoardBox object)
{
    const CpBoardBox hole = cp_measure_larger_box(look->holes->boxes[look->hole], (int64_t)TOUCH);
    return (bool)(cp_measure_box_has(hole, object.min) && cp_measure_box_has(hole, object.max));
}

/* The opening is a part of the thermal relief of a pad of the plane, or the hole around one pad or via of the plane without
 * a connection. Where the reliefs of two pads overlap, no pad is near all of the edge. */
static bool is_relief(CpMeasure *m, Look *look, const CpBoardSearch *search)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    uint32_t touched = 0U;
    bool relief = false;
    bool single = false;
    while (!relief && touched < (uint32_t)OWN_MAX && cp_board_search_next(m->index, search, &ref)) {
        CpMeasureHole drill;
        CpBoardFacts facts;
        cp_geom_shapes_clear(&m->others);
        if (!is_drill(ref) || !cp_board_facts(m->index, ref, &facts) || !is_own(m, look, ref, facts.net)
            || !add_shapes(m, look, ref, &drill)) {
            continue;
        }
        const Rim rim = rim_of(m, look);
        const int32_t gap = gap_of(m, look, ref);
        const bool inside = (bool)(rim.touched || is_in_hole(look, m->others.shapes[0].points[0]));
        touched += inside ? 1U : 0U;
        relief = (bool)(inside && gap > 0 && rim.high <= relief_part * (double)gap);
        /* Without a relief in the board file, an opening beside the object is no relief, such as a hole of a hatched zone. */
        single = (bool)(inside && is_even(rim) && rim.high <= (double)RELIEF_MAX && (gap > 0 || is_around(look, facts.box)));
    }
    return (bool)(relief || (touched == 1U && single));
}

/* ---- The answer ------------------------------------------------------------------------------------- */

/* Look only at this opening. fills can be NULL: see Look. */
static Answer look_at_opening(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole, const CpMeasureCover *fills)
{
    Look look = {.cover = cover, .holes = cover->holes, .fills = fills, .hole = (int32_t)hole};
    Answer answer = {.owner = cover->net, .wide = cover->holes->boxes[hole]};
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    const CpBoardSearch search = {all, answer.wide};
    cp_geom_shapes_clear(&m->others);
    look_at_drills(m, &look, &search);
    mark_covered(m, &look);
    look_at_islands(m, &look, &search);
    answer.object = (bool)(look.count > 0U);
    if (answer.object) {
        const bool single = is_single(&look, &answer.owner);
        const Rim rim = single ? rim_of(m, &look) : (Rim){-1.0, 0.0, false};
        const bool even = (bool)(single && !rim.touched && is_even(rim));
        const bool small = (bool)(even && is_small(&look));
        answer.closed = small;
        answer.large = (bool)(even && !small && rim.high <= (double)RELIEF_MAX);
    } else {
        answer.closed = (bool)(!look.strange && is_relief(m, &look, &search));
    }
    answer.hatched = look.hatched;
    answer.own = look.own;
    return answer;
}

static void keep_answer(CpMeasureHoles *holes, uint32_t hole, const Answer *answer)
{
    holes->known[hole] = answer->hatched ? (uint8_t)CP_MEASURE_HOLE_HATCHED : (uint8_t)CP_MEASURE_HOLE_KNOWN;
    holes->closed[hole] = answer->closed ? 1U : 0U;
    holes->large[hole] = answer->large ? 1U : 0U;
    holes->owner[hole] = answer->owner;
    holes->wide[hole] = answer->wide;
}

/* The center of the largest circle in a triangle, and its radius. */
static double circle_in(const CpGeomMesh *mesh, int32_t index, CpBoardPoint *center)
{
    double x = 0.0;
    double y = 0.0;
    double around = 0.0;
    const int32_t *corner = mesh->triangles[index].vertex;
    const CpBoardPoint origin = mesh->vertices[corner[0]].at;
    for (int32_t i = 0; i < 3; ++i) {
        const CpBoardPoint at = cp_measure_apart(origin, mesh->vertices[corner[i]].at);
        const CpGeomSide side = {mesh->vertices[corner[cp_geom_after(i)]].at, mesh->vertices[corner[cp_geom_before(i)]].at};
        const double length = cp_geom_span(side);
        x += length * (double)at.x;
        y += length * (double)at.y;
        around += length;
    }
    const CpBoardPoint one = cp_measure_apart(origin, mesh->vertices[corner[1]].at);
    const CpBoardPoint two = cp_measure_apart(origin, mesh->vertices[corner[2]].at);
    const double twice = fabs((double)one.x * (double)two.y - (double)one.y * (double)two.x);
    const CpBoardPoint by = {(int32_t)cp_geom_round(x / around), (int32_t)cp_geom_round(y / around)};
    *center = cp_measure_moved(origin, by);
    return twice / around;
}

/* A point that is surely in the opening, also in the mesh of the filled zones: its distance to all copper is larger than the error
 * of both meshes. The triangles are in another order if the objects in the file are, so each of them counts. Return false for an
 * opening without such a point: it is only the error of two edges that touch. */
static bool find_inside(const CpMeasureCover *cover, uint32_t hole, CpBoardPoint *inside)
{
    double most = 0.0;
    for (int32_t index = cover->holes->first[hole]; index >= 0; index = cover->holes->next[index]) {
        CpBoardPoint center = {0, 0};
        const double radius = circle_in(cover->mesh, index, &center);
        if (radius > most) {
            most = radius;
            *inside = center;
        }
    }
    return (bool)(most >= (double)INSIDE);
}

/* Copper of the plane makes the hole smaller or divides it. Use the answer for the complete hole in the filled zones. An opening
 * that is no hole there is outside of the zone, so the answer stays. A point in the filled copper cannot be in an opening: then
 * nothing is known. */
static void look_at_fills(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole, CpBoardPoint inside, Answer *answer)
{
    CpMeasureCover fills;
    int32_t part = 0;
    if (!cp_measure_fill_cover(m, cover->net, cover->layer, cover->pair, &fills)) {
        return; /* The rule has no value then. */
    }
    answer->hatched = (bool)(cp_geom_part_at(fills.mesh, inside, &part) != CP_GEOM_OK || part > 0 || answer->hatched);
    if (part >= 0) {
        return;
    }
    const uint32_t whole = (uint32_t)-part - 1U;
    if (fills.holes->known[whole] == (uint8_t)CP_MEASURE_HOLE_NOT_KNOWN) {
        const Answer complete = look_at_opening(m, &fills, whole, NULL);
        keep_answer(fills.holes, whole, &complete);
    }
    cp_measure_reads_hole(m, &fills, whole);
    answer->closed = (bool)(fills.holes->closed[whole] != 0U);
    answer->large = (bool)(fills.holes->large[whole] != 0U);
    answer->owner = fills.holes->owner[whole];
    answer->hatched = (bool)(answer->hatched || cp_measure_hole_hatched(&fills, whole));
    answer->wide = fills.holes->boxes[whole];
    if (!answer->closed && !answer->large) {
        /* Copper of the plane can separate holes that overlap. Then each of them is a hole for itself, as with filled copper between
         * them. */
        const Answer alone = look_at_opening(m, cover, hole, &fills);
        answer->closed = (bool)(alone.object && alone.closed);
        answer->owner = answer->closed ? alone.owner : answer->owner;
    }
}

void cp_measure_look_into(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole)
{
    CpBoardPoint inside = {0, 0};
    Answer answer = look_at_opening(m, cover, hole, NULL);
    if (!find_inside(cover, hole, &inside)) {
        answer.closed = true;
        answer.large = false;
    } else if (answer.own && cover->holes == &m->holes) {
        look_at_fills(m, cover, hole, inside, &answer);
    } else {
        /* The answer is for the complete hole. */
    }
    keep_answer(cover->holes, hole, &answer);
}
