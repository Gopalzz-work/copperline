#include "measure_holes.h"
#include <math.h>
#include "geom_math.h"

/* Planes without the clearance holes and thermal reliefs of single vias and pads. measure_holes.c has the look at one hole. */

enum {
    LOOK_MORE = 500000
};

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
static void mark_fill(const CpMeasure *m, const CpMeasureCover *cover, const CpBoardPolygon *polygon)
{
    int32_t part = 0;
    for (uint32_t i = 0U; part <= 0 && i < polygon->point_count; ++i) {
        const CpBoardPoint at = m->index->points[polygon->first_point + i];
        part = cp_geom_part_at(cover->mesh, at, &part) == CP_GEOM_OK ? part : 0;
    }
    if (part > 0) {
        cover->holes->around[part - 1] = 1;
    }
}

static void mark_zone(const CpMeasure *m, const CpMeasureCover *cover, const CpBoardZone *zone)
{
    const CpBoardPolygon *fills = &m->index->polygons[zone->first_polygon + zone->outline_count];
    for (uint32_t i = 0U; !zone->teardrop && i < zone->fill_count; ++i) {
        if (fills[i].layer == cover->layer) {
            mark_fill(m, cover, &fills[i]);
        }
    }
}

static void mark_fills(const CpMeasure *m, const CpMeasureCover *cover)
{
    const CpBoardNet *record = &m->index->nets[cover->net];
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    for (uint32_t i = 0U; i < cover->mesh->piece_count; ++i) {
        cover->holes->around[i] = 0;
        cover->holes->left[i] = INT32_MAX;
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
    CpMeasureHoles *holes = cover->holes;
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
        holes->known[i] = (uint8_t)CP_MEASURE_HOLE_NOT_KNOWN;
        holes->closed[i] = 0U;
        holes->large[i] = 0U;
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

/* Read the holes of the mesh, or use those from before. */
static bool use_mesh(CpMeasure *m, const CpGeomMesh *mesh, CpMeasureCover *cover)
{
    CpMeasureHoles *holes = cover->holes;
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

static CpMeasureCover start_cover(uint32_t net, CpBoardLayer layer, const uint32_t *pair, CpMeasureHoles *holes)
{
    const CpMeasureCover cover = {
        .net = net, .layer = layer, .pair = {pair != NULL ? pair[0] : CP_BOARD_NONE, pair != NULL ? pair[1] : CP_BOARD_NONE},
        .every = CP_BOARD_NONE, .holes = holes};
    return cover;
}

bool cp_measure_cover(CpMeasure *m, uint32_t net, CpBoardLayer layer, const uint32_t *pair,
                      CpMeasureCover *cover)
{
    const CpGeomMesh *mesh = cp_measure_mesh(m, net, layer);
    *cover = start_cover(net, layer, pair, &m->holes);
    return (bool)(mesh != NULL && use_mesh(m, mesh, cover));
}

bool cp_measure_fill_cover(CpMeasure *m, uint32_t net, CpBoardLayer layer, const uint32_t *pair,
                           CpMeasureCover *cover)
{
    const CpGeomMesh *mesh = cp_measure_fill_mesh(m, net, layer);
    *cover = start_cover(net, layer, pair, &m->fill_holes);
    return (bool)(mesh != NULL && use_mesh(m, mesh, cover));
}

/* ---- Unknown copper ------------------------------------------------------------------ */

bool cp_measure_hole_hatched(const CpMeasureCover *cover, uint32_t hole)
{
    return (bool)(cover->holes->known[hole] == (uint8_t)CP_MEASURE_HOLE_HATCHED);
}

/* Each answer that uses the hole says this, not only the first one. */
void cp_measure_say_hatched(CpMeasure *m)
{
    cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN, "A pad in a clearance hole has a hatched shape.");
}

static void say_unknown(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole)
{
    if (cp_measure_hole_hatched(cover, hole)) {
        cp_measure_say_hatched(m);
    }
}

/* ---- The look at one hole -------------------------------------------------------------- */

/* The objects in this box have an effect on the answer. */
void cp_measure_reads_hole(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    cp_measure_reads_area(m, all, cover->holes->wide[hole]);
}

static void look_into(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole)
{
    CpMeasureHoles *holes = cover->holes;
    const CpMeasureLook look = cp_measure_look_into(m, cover, hole);
    holes->known[hole] = look.hatched ? (uint8_t)CP_MEASURE_HOLE_HATCHED : (uint8_t)CP_MEASURE_HOLE_KNOWN;
    holes->closed[hole] = look.closed ? 1U : 0U;
    holes->large[hole] = look.large ? 1U : 0U;
    holes->owner[hole] = look.owner;
    holes->wide[hole] = look.whole != 0U ? m->fill_holes.boxes[look.whole - 1U] : holes->boxes[hole];
}

/* ---- Questions ------------------------------------------------------------------------- */

bool cp_measure_is_closed(CpMeasure *m, const CpMeasureCover *cover, int32_t part)
{
    const int32_t hole = -(part + 1);
    if (part >= 0 || hole >= (int32_t)cover->mesh->hole_count) {
        return false;
    }
    if (cover->holes->known[hole] == (uint8_t)CP_MEASURE_HOLE_NOT_KNOWN) {
        look_into(m, cover, (uint32_t)hole);
    }
    cp_measure_reads_hole(m, cover, (uint32_t)hole);
    say_unknown(m, cover, (uint32_t)hole);
    return (bool)(cover->holes->closed[hole] != 0U);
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
static uint32_t piece_around(const CpMeasureHoles *holes, const CpGeomMesh *mesh, int32_t hole)
{
    int32_t piece = 0;
    for (int32_t index = holes->first[hole]; piece == 0 && index >= 0;
         index = holes->next[index]) {
        piece = outer_piece(mesh, &mesh->triangles[index], holes->boxes[hole].min.x);
    }
    return (uint32_t)piece;
}

int32_t cp_measure_plane_at(CpMeasure *m, const CpMeasureCover *cover, int32_t part)
{
    enum { LEVELS = 8 }; /* A piece in an opening of a piece in an opening. */
    for (int32_t i = 0; i < (int32_t)LEVELS; ++i) {
        if (part > 0 && cover->holes->around[part - 1] > 0) {
            return part;
        }
        part = part > 0 ? cover->holes->around[part - 1] : part;
        if (!cp_measure_is_closed(m, cover, part)) {
            return part;
        }
        part = (int32_t)piece_around(cover->holes, cover->mesh, -(part + 1));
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
    const uint32_t owner = cover->holes->owner[-(part + 1)];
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
        if (cover->holes->known[i] == (uint8_t)CP_MEASURE_HOLE_NOT_KNOWN
            && cp_measure_boxes_near(box, cover->holes->boxes[i], distance + (int64_t)LOOK_MORE)) {
            look_into(m, cover, i);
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
        const bool near = cp_measure_boxes_near(box, cover->holes->boxes[i], distance);
        if (near && cover->holes->closed[i] != 0U) {
            add_corner(&result, cover->holes->wide[i].min);
            add_corner(&result, cover->holes->wide[i].max);
        }
        if (near) {
            say_unknown(m, cover, i);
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
        status = cp_geom_plane_edge(cover->mesh, shape, cover->holes->closed, gap, &beside);
        if (status != CP_GEOM_OK || beside == 0
            || cover->holes->known[-(beside + 1)] != (uint8_t)CP_MEASURE_HOLE_NOT_KNOWN) {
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
