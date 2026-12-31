#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* Planes without the clearance holes and thermal reliefs of single vias and pads.
 *
 * KiCad keeps the same distance on all sides of a via or pad. So a hole in the plane belongs
 * to one via or pad if nothing else is in it, and if its edge has about the same distance to
 * this object everywhere. Holes that overlap, and a slot with a via in it, are different. */

enum {
    /* Two curves with their errors can be this far apart where they touch. */
    TOUCH = 2500,
    /* The gap of a thermal relief is not larger than this. The gap is not in the index. */
    RELIEF_MAX = 1500000,
    EVEN = 50000,
    LOOK_MORE = 500000,
    /* The largest distance between two points of a hole. A larger hole is an opening too, although it
     * belongs to one via or pad: the return current must go around it. This is the hole of a pin of a
     * terminal block with a pitch of 5.08 mm: a round pad of 3 mm with a clearance of 0.5 mm. The kind
     * of the pad and its angle have no effect. */
    HOLE_MAX = 4000000,
    /* More objects than this are never one via or one pair. */
    OBJECTS_MAX = 3,
    /* The most objects of the plane net at one part of a relief: its pad, and vias beside the pad. */
    OWN_MAX = 8
};

/* The edge has at least this part of its largest distance everywhere. */
static const double even_part = 0.6;

/* A part of a thermal relief is not farther from its pad than this many times the gap. This is more than the corner of a
 * square gap. */
static const double relief_part = 1.5;

/* The values of CpMeasureHoles.known. */
enum {
    NOT_KNOWN = 0,
    KNOWN = 1,
    HATCHED = 2 /* An object at the hole has a hatched shape, so its copper is not known. */
};

static const CpGeomGap no_gap = {0, {0, 0}, {0, 0}};

/* ---- The holes of a mesh ------------------------------------------------------------- */

static void add_corner(CpBoardBox *box, CpBoardPoint at)
{
    box->min.x = at.x < box->min.x ? at.x : box->min.x;
    box->min.y = at.y < box->min.y ? at.y : box->min.y;
    box->max.x = at.x > box->max.x ? at.x : box->max.x;
    box->max.y = at.y > box->max.y ? at.y : box->max.y;
}

static void read_triangle(CpMeasureHoles *holes, int32_t index)
{
    const CpGeomTriangle *triangle = &holes->mesh->triangles[index];
    const int32_t hole = -(triangle->part + 1);
    if (triangle->part >= 0) {
        return;
    }
    holes->next[index] = holes->first[hole];
    holes->first[hole] = index;
    for (int32_t i = 0; i < 3; ++i) {
        add_corner(&holes->boxes[hole], holes->mesh->vertices[triangle->vertex[i]].at);
    }
}

/* The piece with this filled copper is a part of the plane. */
static void mark_fill(CpMeasure *m, const CpMeasureCover *cover, const CpBoardPolygon *polygon)
{
    int32_t part = 0;
    for (uint32_t i = 0U; part <= 0 && i < polygon->point_count; ++i) {
        const CpBoardPoint at = m->index->points[polygon->first_point + i];
        part = cp_geom_part_at(cover->mesh, at, &part) == CP_GEOM_OK ? part : 0;
    }
    if (part > 0) {
        m->holes.around[part - 1] = 1;
    }
}

static void mark_zone(CpMeasure *m, const CpMeasureCover *cover, const CpBoardZone *zone)
{
    const CpBoardPolygon *fills = &m->index->polygons[zone->first_polygon + zone->outline_count];
    for (uint32_t i = 0U; !zone->teardrop && i < zone->fill_count; ++i) {
        if (fills[i].layer == cover->layer) {
            mark_fill(m, cover, &fills[i]);
        }
    }
}

static void mark_fills(CpMeasure *m, const CpMeasureCover *cover)
{
    const CpBoardNet *record = &m->index->nets[cover->net];
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    for (uint32_t i = 0U; i < cover->mesh->piece_count; ++i) {
        m->holes.around[i] = 0;
        m->holes.left[i] = INT32_MAX;
    }
    for (uint32_t i = 0U; i < record->zone_count; ++i) {
        mark_zone(m, cover, &m->index->zones[m->index->net_items[first + i].index]);
    }
}

/* The leftmost corner of a piece is on its outer edge, so the opening there is the one around the piece. */
static void find_around(CpMeasureHoles *holes, const CpGeomTriangle *triangle)
{
    for (int32_t i = 0; triangle->part > 0 && i < 3; ++i) {
        const int32_t next = triangle->next[i];
        const int32_t beside = next < 0 ? 0 : holes->mesh->triangles[next].part;
        const int32_t one = holes->mesh->vertices[triangle->vertex[i]].at.x;
        const int32_t two = holes->mesh->vertices[triangle->vertex[cp_geom_after(i)]].at.x;
        const int32_t left = one < two ? one : two;
        const uint32_t piece = (uint32_t)triangle->part - 1U;
        if (holes->around[piece] <= 0 && beside <= 0 && left < holes->left[piece]) {
            holes->around[piece] = beside;
            holes->left[piece] = left;
        }
    }
}

static bool read_holes(CpMeasure *m, const CpMeasureCover *cover)
{
    static const CpBoardBox empty = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    CpMeasureHoles *holes = &m->holes;
    if (cover->mesh->hole_count > (uint32_t)CP_MEASURE_HOLES
        || cover->mesh->piece_count > (uint32_t)CP_MEASURE_AREAS
        || cover->mesh->triangle_count > 2U * (uint32_t)CP_MEASURE_VERTICES) {
        cp_measure_give_up(m, "A plane has too many holes.");
        return false;
    }
    holes->mesh = cover->mesh;
    for (uint32_t i = 0U; i < cover->mesh->hole_count; ++i) {
        holes->boxes[i] = empty;
        holes->first[i] = -1;
        holes->known[i] = (uint8_t)NOT_KNOWN;
        holes->closed[i] = 0U;
    }
    for (uint32_t i = 0U; i < cover->mesh->triangle_count; ++i) {
        read_triangle(holes, (int32_t)i);
    }
    mark_fills(m, cover);
    for (uint32_t i = 0U; i < cover->mesh->triangle_count; ++i) {
        find_around(holes, &cover->mesh->triangles[i]);
    }
    return true;
}

bool cp_measure_cover(CpMeasure *m, uint32_t net, CpBoardLayer layer, const uint32_t *pair,
                      CpMeasureCover *cover)
{
    cover->net = net;
    cover->layer = layer;
    cover->pair[0] = pair != NULL ? pair[0] : CP_BOARD_NONE;
    cover->pair[1] = pair != NULL ? pair[1] : CP_BOARD_NONE;
    cover->every = CP_BOARD_NONE;
    const CpGeomMesh *mesh = cp_measure_mesh(m, net, layer);
    return (bool)(mesh != NULL && cp_measure_cover_of(m, mesh, cover));
}

bool cp_measure_cover_of(CpMeasure *m, const CpGeomMesh *mesh, CpMeasureCover *cover)
{
    CpMeasureHoles *holes = &m->holes;
    const CpMeasureCopper *copper = &m->coppers[m->copper_of[cover->net] - 1U];
    cover->mesh = mesh;
    if (holes->mesh == cover->mesh && holes->text == copper->text && holes->name == copper->name
        && holes->layer == cover->layer && holes->round == m->history.round
        && holes->pair[0] == cover->pair[0] && holes->pair[1] == cover->pair[1]) {
        return true;
    }
    holes->text = copper->text;
    holes->name = copper->name;
    holes->layer = cover->layer;
    holes->round = m->history.round;
    holes->pair[0] = cover->pair[0];
    holes->pair[1] = cover->pair[1];
    if (!read_holes(m, cover)) {
        holes->mesh = NULL;
        return false;
    }
    return true;
}

/* ---- The objects in a hole ----------------------------------------------------------- */

/* The look at one hole. The shapes of its objects are in CpMeasure.others. */
typedef struct {
    const CpMeasureCover *cover;
    int32_t hole;
    uint32_t objects;
    uint32_t nets[OBJECTS_MAX];
    bool strange; /* Copper that is not a pad or a via. */
    bool hatched;
    bool own;     /* An object of the net of the plane. */
    bool foreign; /* An object of another net, or one without copper on the layer. */
    bool relief;  /* All of the hole is in the gap of the thermal relief of one pad. */
} Look;

static bool is_in_hole(const Look *look, CpBoardPoint at)
{
    int32_t part = 0;
    return (bool)(cp_geom_part_at(look->cover->mesh, at, &part) == CP_GEOM_OK
                  && part == -(look->hole + 1));
}

/* The side of a triangle on the edge of the hole. */
static bool is_rim(const CpGeomMesh *mesh, const CpGeomTriangle *triangle, int32_t side)
{
    const int32_t next = triangle->next[side];
    return (bool)(next < 0 || mesh->triangles[next].part != triangle->part);
}

static double list_gap(const CpGeomShapes *list, uint32_t first, const CpGeomShape *line)
{
    double best = -1.0;
    for (uint32_t i = first; i < list->shape_count; ++i) {
        CpGeomGap gap = no_gap;
        if (cp_geom_distance(line, &list->shapes[i], &gap) == CP_GEOM_OK
            && (best < 0.0 || (double)gap.distance < best)) {
            best = (double)gap.distance;
        }
    }
    return best;
}

/* The distances from the shapes to the edge of the hole. Sides that touch an object of the
 * plane net do not count for low: they are the ends of the spokes. */
typedef struct {
    double low;
    double high;
    bool touched;
} Rim;

static void add_side(const CpMeasure *m, uint32_t first, CpGeomSide side, Rim *rim)
{
    const CpGeomShape line = {&side.from, 1U, 0, false};
    const CpBoardPoint ends[2] = {side.from, side.to};
    const CpGeomShape edge = {ends, 2U, 0, false};
    const double low = list_gap(&m->others, first, &edge);
    const double high = list_gap(&m->others, first, &line);
    if (low >= 0.0 && low <= (double)TOUCH) {
        rim->touched = true;
    } else if (low >= 0.0) {
        rim->low = rim->low < 0.0 ? low : fmin(rim->low, low);
    }
    rim->high = fmax(rim->high, high);
}

static void add_triangle(const CpMeasure *m, const CpGeomMesh *mesh,
                         const CpGeomTriangle *triangle, uint32_t first, Rim *rim)
{
    for (int32_t i = 0; i < 3; ++i) {
        const CpGeomSide side = {mesh->vertices[triangle->vertex[i]].at,
                                 mesh->vertices[triangle->vertex[cp_geom_after(i)]].at};
        if (is_rim(mesh, triangle, i)) {
            add_side(m, first, side, rim);
        }
    }
}

static Rim rim_of(const CpMeasure *m, const Look *look, uint32_t first)
{
    const CpGeomMesh *mesh = look->cover->mesh;
    Rim rim = {-1.0, 0.0, false};
    for (int32_t index = m->holes.first[look->hole]; index >= 0; index = m->holes.next[index]) {
        add_triangle(m, mesh, &mesh->triangles[index], first, &rim);
    }
    return rim;
}

/* All of the hole is in the gap of the relief of the pad. */
static bool is_relief_gap(const Rim *rim, int32_t gap)
{
    return (bool)(gap > 0 && rim->high <= relief_part * (double)gap);
}

/* The copper of a pad or via on the layer, or else its drilled hole. */
static bool add_shapes(CpMeasure *m, Look *look, CpBoardRef ref, CpMeasureHole *hole)
{
    const uint32_t first = m->others.shape_count;
    const uint32_t hatched = m->others.hatched;
    const CpGeomStatus status = cp_geom_board_shapes(m->index, ref, look->cover->layer,
                                                     &m->others);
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

/* A via or a pad belongs to the hole if it is in it, or if it is a part of the plane and
 * touches the hole. */
static void look_at_drill(CpMeasure *m, Look *look, CpBoardRef ref, uint32_t net)
{
    const CpGeomShapes mark = m->others;
    CpMeasureHole hole;
    bool belongs = add_shapes(m, look, ref, &hole);
    const bool own = (bool)(net == look->cover->net
                            && cp_board_copper_state(m->index, ref, look->cover->layer)
                                   != CP_BOARD_COPPER_NONE);
    if (belongs && own) {
        const Rim rim = rim_of(m, look, mark.shape_count);
        const int32_t gap = rim.touched && ref.kind == CP_BOARD_KIND_PAD
            ? cp_measure_relief_gap(m, ref, look->cover->layer) : 0;
        belongs = rim.touched;
        look->relief = (bool)(look->relief || is_relief_gap(&rim, gap));
    } else if (belongs) {
        belongs = is_in_hole(look, m->others.shapes[mark.shape_count].points[0]);
    }
    if (!belongs) {
        m->others = mark;
        return;
    }
    if (look->objects < (uint32_t)OBJECTS_MAX) {
        look->nets[look->objects] = net;
    }
    look->objects++;
    look->own = (bool)(look->own || own);
    look->foreign = (bool)(look->foreign || !own);
}

/* A fill of another zone, for example an island in the hole. */
static bool has_fill(const CpMeasure *m, const Look *look, uint32_t zone)
{
    const CpBoardZone *record = &m->index->zones[zone];
    const uint32_t first = record->first_polygon + record->outline_count;
    const CpBoardBox box = m->holes.boxes[look->hole];
    for (uint32_t i = 0U; !record->rule_area && i < record->fill_count; ++i) {
        const CpBoardPolygon *polygon = &m->index->polygons[first + i];
        if (polygon->layer != look->cover->layer || polygon->point_count == 0U) {
            continue;
        }
        const CpBoardPoint at = m->index->points[polygon->first_point];
        /* To find the hole of a point takes time, so look at the box first. */
        if (at.x >= box.min.x && at.x <= box.max.x && at.y >= box.min.y && at.y <= box.max.y
            && is_in_hole(look, at)) {
            return true;
        }
    }
    return false;
}

static void look_at(CpMeasure *m, Look *look, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return;
    }
    const bool drilled = (bool)(ref.kind == CP_BOARD_KIND_PAD
                                && m->index->pads[ref.index].drill.x > 0);
    if (!drilled && !cp_board_layer_has(facts.layers, look->cover->layer)) {
        return;
    }
    if (ref.kind == CP_BOARD_KIND_PAD || ref.kind == CP_BOARD_KIND_VIA) {
        look_at_drill(m, look, ref, facts.net);
    } else if (ref.kind == CP_BOARD_KIND_TRACK && facts.net != look->cover->net) {
        const CpBoardSegment *track = &m->index->tracks[ref.index];
        look->strange = (bool)(look->strange || is_in_hole(look, track->start)
                               || is_in_hole(look, track->end));
    } else if (ref.kind == CP_BOARD_KIND_ZONE) {
        look->strange = (bool)(look->strange || has_fill(m, look, ref.index));
    }
}

/* One object, or one of each net of the pair. */
static bool is_single(const Look *look)
{
    const uint32_t *pair = look->cover->pair;
    if (look->strange) {
        return false;
    }
    return (bool)(look->objects == 1U
                  || (look->objects == 2U && pair[0] != CP_BOARD_NONE
                      && ((look->nets[0] == pair[0] && look->nets[1] == pair[1])
                          || (look->nets[0] == pair[1] && look->nets[1] == pair[0]))));
}

static bool is_even(const Look *look, Rim rim)
{
    return (bool)(rim.low >= 0.0 && rim.low + (double)EVEN >= even_part * rim.high
                  && (!look->own || rim.high <= (double)RELIEF_MAX));
}

bool cp_measure_hole_hatched(const CpMeasure *m, uint32_t hole)
{
    return (bool)(m->holes.known[hole] == (uint8_t)HATCHED);
}

/* Each answer that uses the hole says this, not only the first one. */
void cp_measure_say_hatched(CpMeasure *m)
{
    cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN, "A pad in a clearance hole has a hatched shape.");
}

static void say_unknown(CpMeasure *m, int32_t hole)
{
    if (cp_measure_hole_hatched(m, (uint32_t)hole)) {
        cp_measure_say_hatched(m);
    }
}

/* The point is farther than the limit from a corner of the hole. */
static bool is_far(const CpMeasure *m, const CpGeomMesh *mesh, int32_t hole, CpBoardPoint at)
{
    bool far = false;
    for (int32_t index = m->holes.first[hole]; !far && index >= 0; index = m->holes.next[index]) {
        for (int32_t i = 0; !far && i < 3; ++i) {
            const CpGeomSide side = {at, mesh->vertices[mesh->triangles[index].vertex[i]].at};
            far = (bool)(cp_geom_span(side) > (double)HOLE_MAX + (double)CP_GEOM_ROUND_ERROR_NM);
        }
    }
    return far;
}

/* No two points of the hole are farther from each other than the limit. */
static bool is_small(const CpMeasure *m, const CpGeomMesh *mesh, int32_t hole)
{
    const CpGeomSide box = {m->holes.boxes[hole].min, m->holes.boxes[hole].max};
    const double most = (double)HOLE_MAX + (double)CP_GEOM_ROUND_ERROR_NM;
    if (cp_geom_span(box) <= most) {
        return true;
    }
    if ((double)box.to.x - (double)box.from.x > most || (double)box.to.y - (double)box.from.y > most) {
        return false;
    }
    bool small = true;
    for (int32_t index = m->holes.first[hole]; small && index >= 0; index = m->holes.next[index]) {
        for (int32_t i = 0; small && i < 3; ++i) {
            small = (bool)!is_far(m, mesh, hole,
                                  mesh->vertices[mesh->triangles[index].vertex[i]].at);
        }
    }
    return small;
}

/* The gap of the relief of a pad of the plane, or 0 for another object. */
static int32_t gap_of(const CpMeasure *m, const Look *look, CpBoardRef ref)
{
    const CpBoardLayer layer = look->cover->layer;
    return ref.kind == CP_BOARD_KIND_PAD && m->index->pads[ref.index].net == look->cover->net
            && cp_board_copper_state(m->index, ref, layer) != CP_BOARD_COPPER_NONE
        ? cp_measure_relief_gap(m, ref, layer) : 0;
}

/* Traces from a pad divide the gap of its relief, so a part of the gap does not always touch the pad. Such a part touches a
 * trace, and it is near this one pad everywhere. An opening where the reliefs of two pads overlap is a gap in the plane.
 * Each answer about the mesh depends on all copper of its net on the layer, so this look adds nothing to its reads. */
static bool is_part_of_relief(CpMeasure *m, Look *look)
{
    const double most = relief_part * (double)RELIEF_MAX;
    const CpBoardSearch search = {cp_measure_layer_set(1U << look->cover->layer),
                                  cp_measure_larger_box(m->holes.boxes[look->hole], (int64_t)most)};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    uint32_t pads = 0U;
    bool traced = false;
    bool part = false;
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpMeasureHole drill;
        const int32_t gap = gap_of(m, look, ref);
        const bool trace = (bool)(ref.kind == CP_BOARD_KIND_TRACK && m->index->tracks[ref.index].net == look->cover->net);
        cp_geom_shapes_clear(&m->others);
        if ((gap > 0 || trace) && add_shapes(m, look, ref, &drill)) {
            const Rim rim = rim_of(m, look, 0U);
            traced = (bool)(traced || (trace && rim.touched));
            pads += gap > 0 && (rim.touched || rim.low < (double)gap) ? 1U : 0U;
            part = (bool)(part || is_relief_gap(&rim, gap));
        }
    }
    return (bool)(part && traced && pads == 1U);
}

static void look_into(CpMeasure *m, const CpMeasureCover *cover, int32_t hole)
{
    CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    const CpBoardSearch search = {all, m->holes.boxes[hole]};
    Look look = {.cover = cover, .hole = hole};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    cp_measure_reads_area(m, all, search.area);
    cp_geom_shapes_clear(&m->others);
    while (!look.strange && look.objects < (uint32_t)(look.foreign ? OBJECTS_MAX : OWN_MAX)
           && cp_board_search_next(m->index, &search, &ref)) {
        look_at(m, &look, ref);
    }
    /* The relief of a pad of the plane itself is no gap, also around a large pad, and also with a via beside the pad. */
    const bool own = (bool)(!look.foreign && !look.strange && look.objects < (uint32_t)OWN_MAX);
    bool closed = (own && look.relief) || (is_single(&look) && (look.own || is_small(m, cover->mesh, hole))
                                           && is_even(&look, rim_of(m, &look, 0U)));
    if (!closed && own && is_small(m, cover->mesh, hole)) {
        closed = is_part_of_relief(m, &look);
        look.own = (bool)(look.own || closed);
    }
    m->holes.known[hole] = look.hatched ? (uint8_t)HATCHED : (uint8_t)KNOWN;
    m->holes.closed[hole] = closed ? 1U : 0U;
    m->holes.owner[hole] = look.own ? cover->net : look.nets[0];
}

/* ---- Questions ------------------------------------------------------------------------- */

bool cp_measure_is_closed(CpMeasure *m, const CpMeasureCover *cover, int32_t part)
{
    const int32_t hole = -(part + 1);
    if (part >= 0 || hole >= (int32_t)cover->mesh->hole_count) {
        return false;
    }
    if (m->holes.known[hole] == (uint8_t)NOT_KNOWN) {
        look_into(m, cover, hole);
    } else {
        const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
        cp_measure_reads_area(m, all, m->holes.boxes[hole]);
    }
    say_unknown(m, hole);
    return (bool)(m->holes.closed[hole] != 0U);
}

/* The copper beside a triangle of the hole at the left end of its box, or 0. */
static int32_t outer_piece(const CpGeomMesh *mesh, const CpGeomTriangle *triangle, int32_t left)
{
    for (int32_t i = 0; i < 3; ++i) {
        const int32_t next = triangle->next[i];
        const int32_t part = next < 0 ? 0 : mesh->triangles[next].part;
        if (part > 0
            && (mesh->vertices[triangle->vertex[i]].at.x == left
                || mesh->vertices[triangle->vertex[cp_geom_after(i)]].at.x == left)) {
            return part;
        }
    }
    return 0;
}

/* The piece of copper around a closed hole. A ring of the via itself is not at the end of the
 * box. */
static uint32_t piece_around(const CpMeasure *m, const CpGeomMesh *mesh, int32_t hole)
{
    int32_t piece = 0;
    for (int32_t index = m->holes.first[hole]; piece == 0 && index >= 0;
         index = m->holes.next[index]) {
        piece = outer_piece(mesh, &mesh->triangles[index], m->holes.boxes[hole].min.x);
    }
    return (uint32_t)piece;
}

int32_t cp_measure_plane_at(CpMeasure *m, const CpMeasureCover *cover, int32_t part)
{
    enum { LEVELS = 8 }; /* A piece in an opening of a piece in an opening. */
    for (int32_t i = 0; i < (int32_t)LEVELS; ++i) {
        if (part > 0 && m->holes.around[part - 1] > 0) {
            return part;
        }
        part = part > 0 ? m->holes.around[part - 1] : part;
        if (!cp_measure_is_closed(m, cover, part)) {
            return part;
        }
        part = (int32_t)piece_around(m, cover->mesh, -(part + 1));
    }
    return 0;
}

uint32_t cp_measure_cover_piece(CpMeasure *m, const CpMeasureCover *cover, CpBoardPoint at)
{
    int32_t part = 0;
    if (cp_geom_part_at(cover->mesh, at, &part) != CP_GEOM_OK) {
        return 0U;
    }
    part = cp_measure_plane_at(m, cover, part);
    return part > 0 ? (uint32_t)part : 0U;
}

bool cp_measure_is_covered(CpMeasure *m, const CpMeasureCover *cover, CpBoardPoint at)
{
    return (bool)(cp_measure_cover_piece(m, cover, at) != 0U);
}

/* The opening is no closed hole, or the caller wants the closed ones too. The hole of a via or a pad of the
 * trace itself is where the trace goes to another layer. */
static bool is_wanted(CpMeasure *m, const CpMeasureCover *cover, int32_t part)
{
    if (cp_measure_plane_at(m, cover, part) <= 0) {
        return true;
    }
    const uint32_t owner = m->holes.owner[-(part + 1)];
    return (bool)(cover->every != CP_BOARD_NONE && owner != cover->every
                  && owner != cover->pair[0] && owner != cover->pair[1]);
}

/* Join the openings of a straight line to those before them. kept is their number, and open is true if the
 * line is open up to here. */
typedef struct {
    CpGeomCover *openings;
    uint32_t kept;
    bool open;
} Kept;

static void keep_opening(Kept *kept, const CpGeomOpening *next)
{
    CpGeomOpening *list = kept->openings->openings;
    if (kept->open && kept->kept > 0U) {
        CpGeomOpening *last = &list[kept->kept - 1U];
        const CpGeomSide side = {last->from, next->to};
        last->to = next->to;
        last->length = cp_geom_round(cp_geom_span(side));
    } else if (kept->kept < kept->openings->capacity) {
        list[kept->kept] = *next;
        kept->kept++;
    }
    kept->open = true;
}

/* The copper between two openings. If it is no part of the plane, the plane is open there too. */
static void look_between(CpMeasure *m, const CpMeasureCover *cover, CpGeomSide side, Kept *kept)
{
    const double length = cp_geom_span(side);
    int32_t part = 0;
    if (length <= 0.0) {
        return;
    }
    const CpGeomOpening next = {side.from, side.to, cp_geom_round(length), 0};
    if (cp_geom_part_at(cover->mesh, cp_geom_at(side, 0.5), &part) == CP_GEOM_OK
        && cp_measure_plane_at(m, cover, part) <= 0) {
        keep_opening(kept, &next);
    } else {
        kept->open = false;
    }
}

bool cp_measure_openings(CpMeasure *m, const CpMeasureCover *cover, const CpGeomSide *line,
                         CpGeomCover *openings)
{
    const CpBoardPoint ends[2] = {line->from, line->to};
    const CpGeomStatus status = cp_geom_cover(cover->mesh, ends, 2U, openings);
    Kept kept = {openings, 0U, false};
    CpGeomSide between = {line->from, line->from};
    cp_measure_step(m, CP_MEASURE_STEP_PLANE, (bool)(status == CP_GEOM_OK));
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status == CP_GEOM_CUT ? CP_GEOM_FULL : status);
        return false;
    }
    for (uint32_t i = 0U; i < openings->count; ++i) {
        const CpGeomOpening next = openings->openings[i]; /* The place in the list can change now. */
        between.to = next.from;
        look_between(m, cover, between, &kept);
        if (is_wanted(m, cover, next.part)) {
            keep_opening(&kept, &next);
        } else {
            kept.open = false;
        }
        between.from = next.to;
    }
    between.to = line->to;
    look_between(m, cover, between, &kept);
    openings->count = kept.kept;
    openings->open_length = 0;
    for (uint32_t i = 0U; i < kept.kept; ++i) {
        openings->open_length += openings->openings[i].length;
    }
    return true;
}

/* Look into all holes that are not farther than the nearest edge. */
static void look_near(CpMeasure *m, const CpMeasureCover *cover, CpBoardBox box, int64_t distance)
{
    for (uint32_t i = 0U; i < cover->mesh->hole_count; ++i) {
        if (m->holes.known[i] == (uint8_t)NOT_KNOWN
            && cp_measure_boxes_near(box, m->holes.boxes[i], distance + (int64_t)LOOK_MORE)) {
            look_into(m, cover, (int32_t)i);
        }
    }
}

/* The place that has an effect on the distance. An object that comes into one of the closed
 * holes can open it. */
static CpBoardBox near_box(CpMeasure *m, const CpMeasureCover *cover, CpBoardBox box,
                           int64_t distance)
{
    CpBoardBox result = cp_measure_larger_box(box, distance);
    for (uint32_t i = 0U; i < cover->mesh->hole_count; ++i) {
        const bool near = cp_measure_boxes_near(box, m->holes.boxes[i], distance);
        if (near && m->holes.closed[i] != 0U) {
            add_corner(&result, m->holes.boxes[i].min);
            add_corner(&result, m->holes.boxes[i].max);
        }
        if (near) {
            say_unknown(m, (int32_t)i);
        }
    }
    return result;
}

bool cp_measure_plane_edge(CpMeasure *m, const CpMeasureCover *cover, const CpGeomShape *shape,
                           CpGeomGap *gap, bool *found)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    CpBoardBox box = {{0, 0}, {0, 0}};
    CpGeomStatus status = cp_geom_box(shape, &box);
    *found = false;
    /* Copper in an opening is no plane, so the shape is already beside the edge. */
    if (status == CP_GEOM_OK && cover->mesh->status == CP_GEOM_OK && cover->mesh->piece_count > 0U
        && !cp_measure_is_covered(m, cover, shape->points[0])) {
        const CpGeomGap none = {0, shape->points[0], shape->points[0]};
        *gap = none;
        *found = true;
        cp_measure_step(m, CP_MEASURE_STEP_PLANE, true);
        cp_measure_reads_area(m, all, near_box(m, cover, box, 0));
        return true;
    }
    /* Each round looks into the hole with the nearest edge, or it is the last one. */
    for (uint32_t i = 0U; status == CP_GEOM_OK && i <= cover->mesh->hole_count; ++i) {
        int32_t beside = 0;
        status = cp_geom_plane_edge(cover->mesh, shape, m->holes.closed, gap, &beside);
        if (status != CP_GEOM_OK || beside == 0
            || m->holes.known[-(beside + 1)] != (uint8_t)NOT_KNOWN) {
            break;
        }
        look_near(m, cover, box, gap->distance);
    }
    if (status == CP_GEOM_NOT_CONNECTED) {
        return true;
    }
    cp_measure_step(m, CP_MEASURE_STEP_PLANE, (bool)(status == CP_GEOM_OK));
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    cp_measure_reads_area(m, all, near_box(m, cover, box, gap->distance));
    *found = true;
    return true;
}
