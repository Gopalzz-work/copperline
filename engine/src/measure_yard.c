#include "measure_yard.h"
#include "geom_math.h"

/* CpMeasureCounted.refs[i] of an outline has the kind CP_BOARD_KIND_ZONE for a hole, and
 * CP_BOARD_KIND_FOOTPRINT for the outer line of an area. */

enum {
    INSET = 5000,        /* KiCad makes each courtyard smaller by this. It is also the largest
                          * error of the points on an arc. */
    JOIN = 20000,        /* KiCad joins the ends of two lines of a courtyard in this distance. */
    LONGEST_CORNER = 20  /* The corner of a sharp angle moves by at most 20 times INSET. */
};

void cp_yard_clear(CpMeasure *m)
{
    CpMeasureCounted *kept = &m->counted[0];
    const CpGeomShapes list = {
        .shapes = kept->shapes, .shape_capacity = (uint32_t)CP_MEASURE_COUNTED,
        .points = kept->points, .point_capacity = (uint32_t)CP_MEASURE_COUNTED_POINTS};
    kept->list = list;
    m->yard_count = 0U;
}

/* ---- Smaller outlines ---------------------------------------------------------------- */

/* Take off the points that are equal to the point before them. */
static uint32_t without_doubles(CpBoardPoint *points, uint32_t count)
{
    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        if (kept == 0U || !cp_measure_same_point(points[i], points[kept - 1U])) {
            points[kept] = points[i];
            kept++;
        }
    }
    while (kept > 1U && cp_measure_same_point(points[0], points[kept - 1U])) {
        kept--;
    }
    return kept;
}

/* The way of a corner when both of its sides move to their left by distance. */
static CpBoardPoint corner_way(CpGeomSide before, CpGeomSide after, double distance)
{
    const double in = cp_geom_span(before);
    const double out = cp_geom_span(after);
    const double ax = -((double)before.to.y - (double)before.from.y) / in;
    const double ay = ((double)before.to.x - (double)before.from.x) / in;
    const double bx = -((double)after.to.y - (double)after.from.y) / out;
    const double by = ((double)after.to.x - (double)after.from.x) / out;
    const double part = distance / fmax(1.0 + ax * bx + ay * by, 1.0 / (double)LONGEST_CORNER);
    const CpBoardPoint way = {(int32_t)cp_geom_round((ax + bx) * part),
                              (int32_t)cp_geom_round((ay + by) * part)};
    return way;
}

/* Move all sides of a closed line. A positive distance makes it smaller. Return false if
 * nothing is left. */
static bool move_sides(int32_t distance, CpBoardPoint *points, uint32_t count)
{
    const int turn = count < 3U ? 0 : cp_geom_direction(points, count);
    if (turn == 0) {
        return false;
    }
    const double left = turn > 0 ? (double)distance : -(double)distance;
    const CpBoardPoint first = points[0];
    CpBoardPoint before = points[count - 1U];
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardPoint at = points[i];
        const CpGeomSide in = {before, at};
        const CpGeomSide out = {at, i + 1U < count ? points[i + 1U] : first};
        points[i] = cp_measure_moved(at, corner_way(in, out, left));
        before = at;
    }
    return (bool)(cp_geom_direction(points, count) == turn);
}

/* A round shape gets a smaller radius, and an area smaller sides. */
static bool make_smaller(CpGeomShape *shape, CpBoardPoint *points)
{
    const int32_t radius = shape->radius < (int32_t)INSET ? shape->radius : (int32_t)INSET;
    shape->radius -= radius;
    if (!shape->filled || radius == (int32_t)INSET) {
        return true;
    }
    shape->count = without_doubles(points, shape->count);
    return move_sides((int32_t)INSET - radius, points, shape->count);
}

/* ---- The lines of a courtyard -------------------------------------------------------- */

/* The square of the distance. */
static int64_t apart(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return cp_geom_square(side);
}

static bool is_near(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(apart(one, two) <= (int64_t)JOIN * JOIN);
}

static CpBoardPoint end_of(const CpGeomShape *line, bool back)
{
    return line->points[back ? 0U : line->count - 1U];
}

/* A rectangle, a polygon or a circle is an outline of its own. */
static bool is_closed(const CpGeomShape *line)
{
    return (bool)(line->count > 2U && !line->filled
                  && cp_measure_same_point(end_of(line, true), end_of(line, false)));
}

/* A line of the outline. With back, it goes from its last point to its first one. */
typedef struct {
    uint32_t line;
    bool back;
} Next;

/* The line that starts or ends the nearest to this point. A used line has no points. */
static bool find_next(const CpGeomShapes *list, CpBoardPoint at, Next *next)
{
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < 2U * list->shape_count; ++i) {
        const CpGeomShape *line = &list->shapes[i / 2U];
        const bool back = (bool)(i % 2U != 0U);
        if (line->count == 0U || is_closed(line) || !is_near(at, end_of(line, (bool)!back))
            || apart(at, end_of(line, (bool)!back)) >= best) {
            continue;
        }
        best = apart(at, end_of(line, (bool)!back));
        next->line = i / 2U;
        next->back = (bool)(apart(at, end_of(line, true)) >= apart(at, end_of(line, false)));
    }
    return (bool)(best < INT64_MAX);
}

static bool add_points(CpGeomShapes *list, const CpGeomShape *line, bool back)
{
    if (line->count > list->point_capacity - list->point_count) {
        return false;
    }
    for (uint32_t i = 0U; i < line->count; ++i) {
        list->points[list->point_count] = line->points[back ? line->count - 1U - i : i];
        list->point_count++;
    }
    return true;
}

/* End a closed line that has its points from first in the list. */
static CpYardState add_loop(CpGeomShapes *list, uint32_t first)
{
    if (list->shape_count >= list->shape_capacity) {
        return CP_YARD_FULL;
    }
    CpBoardPoint *points = &list->points[first];
    const uint32_t count = without_doubles(points, list->point_count - first);
    const CpGeomShape shape = {points, count, 0, true};
    list->point_count = first + count;
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (count < 3U || cp_geom_direction(points, count) == 0
        || cp_geom_box(&shape, &box) != CP_GEOM_OK) {
        return CP_YARD_UNKNOWN;
    }
    list->shapes[list->shape_count] = shape;
    list->shape_count++;
    return CP_YARD_FOUND;
}

/* Add a line to the outline. As in KiCad, its first point is the end of the line before it, and the
 * short gap goes away. An arc has its points on a new circle. */
static bool add_line(CpGeomShapes *list, const CpGeomShape *line, bool back, bool ends)
{
    if (!line->filled) {
        const uint32_t skipped = line->count == 2U || !ends ? 1U : 0U;
        const CpGeomShape rest = {&line->points[back ? 0U : skipped], line->count - skipped, 0,
                                  false};
        return add_points(list, &rest, back);
    }
    const CpMeasureRouteTrack arc = {.start = list->points[list->point_count - 1U],
                                     .mid = line->points[1],
                                     .end = end_of(line, back), .arc = true};
    const uint32_t count = list->shape_count;
    const bool good = cp_measure_route_round(&arc, (int32_t)INSET, list);
    list->shape_count = count;
    return good;
}

static int64_t apart_from_ends(CpBoardPoint at, const CpGeomShape *line)
{
    const int64_t first = apart(at, end_of(line, true));
    const int64_t last = apart(at, end_of(line, false));
    return first < last ? first : last;
}

/* In an outline of two lines, the second line is near both ends of the first one. KiCad then starts
 * with the end of the first line that has the larger gap, or with its last point. */
static bool starts_back(CpGeomShapes *list, uint32_t line)
{
    const CpGeomShape seed = list->shapes[line];
    Next next = {line, false};
    list->shapes[line].count = 0U;
    const bool found = (bool)(!is_closed(&seed) && find_next(list, end_of(&seed, false), &next));
    list->shapes[line] = seed;
    return (bool)(found && apart_from_ends(end_of(&seed, true), &list->shapes[next.line])
                  <= apart_from_ends(end_of(&seed, false), &list->shapes[next.line]));
}

/* Follow the lines from one line until no other line is near. */
static CpYardState follow(CpMeasure *m, uint32_t line, bool ends)
{
    CpGeomShapes *list = &m->counted[0].list;
    const uint32_t point = list->point_count;
    const CpGeomShape seed = m->others.shapes[line];
    Next next = {line, starts_back(&m->others, line)};
    const CpBoardPoint start = end_of(&seed, (bool)!next.back);
    const CpGeomShape single = {&start, 1U, 0, false};
    bool more = add_points(list, &single, false);
    if (!more) {
        return CP_YARD_FULL;
    }
    for (uint32_t i = 0U; more && i < m->others.shape_count; ++i) {
        const CpGeomShape used = m->others.shapes[next.line];
        m->others.shapes[next.line].count = 0U;
        if (!add_line(list, &used, next.back, ends)) {
            return CP_YARD_FULL;
        }
        const CpBoardPoint end = end_of(&used, next.back);
        /* Two outlines can have a corner in common. */
        more = (bool)(!is_closed(&seed) && !cp_measure_same_point(end, start)
                      && find_next(&m->others, end, &next));
    }
    if (!is_near(list->points[list->point_count - 1U], start)) {
        return CP_YARD_UNKNOWN;
    }
    /* The start of the first line closes the outline. */
    list->points[list->point_count - 1U] = start;
    return add_loop(list, point);
}

static CpYardState state_of(CpGeomStatus status)
{
    const CpYardState bad = status == CP_GEOM_FULL ? CP_YARD_FULL : CP_YARD_UNKNOWN;
    return status == CP_GEOM_OK ? CP_YARD_FOUND : bad;
}

/* An arc stays as its three points until its place in the outline is known. KiCad turns each arc to
 * the same direction when it reads it. */
static CpGeomStatus add_arc_line(CpMeasure *m, const CpBoardPoint *points)
{
    const CpGeomSide chord = {points[0], points[2]};
    const bool turned = (bool)(cp_geom_side_of(chord, points[1]) > 0);
    const CpBoardPoint ends[3] = {points[turned ? 2 : 0], points[1], points[turned ? 0 : 2]};
    const CpGeomShape arc = {ends, 3U, 0, true};
    return cp_measure_add_shape(&m->others, &arc) ? CP_GEOM_OK : CP_GEOM_FULL;
}

/* KiCad makes lines of points from the arcs and circles of a courtyard. The difference to the true
 * circle is up to 2.5 um, and it decides for two courtyards that almost touch. */
static CpGeomStatus add_round(CpMeasure *m, const CpBoardShape *shape)
{
    const CpBoardPoint *points = &m->index->points[shape->first_point];
    const CpGeomShape line = {points, shape->point_count, 0, false};
    CpBoardBox box = {{0, 0}, {0, 0}};
    const CpGeomStatus status = cp_geom_box(&line, &box);
    if (status != CP_GEOM_OK) {
        return status;
    }
    if (shape->kind == CP_BOARD_SHAPE_ARC) {
        return add_arc_line(m, points);
    }
    const CpGeomSide side = {points[0], points[1]};
    const int64_t radius = cp_geom_round(cp_geom_span(side));
    if (radius > (int64_t)CP_GEOM_MAX_RADIUS_NM) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    const CpBoardPoint right = cp_measure_moved(points[0], (CpBoardPoint){(int32_t)radius, 0});
    const CpBoardPoint left = cp_measure_moved(points[0], (CpBoardPoint){-(int32_t)radius, 0});
    const CpMeasureRouteTrack circle = {.start = right, .mid = left, .end = right, .arc = true};
    return cp_measure_route_round(&circle, (int32_t)INSET, &m->others) ? CP_GEOM_OK : CP_GEOM_FULL;
}

/* The middle lines of the shapes of a part on one layer go to the end of others. */
static CpYardState read_lines(CpMeasure *m, const CpBoardFootprint *record, CpBoardLayer layer)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < record->shape_count; ++i) {
        const CpBoardShape *shape = &m->index->shapes[record->first_shape + i];
        if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT && shape->layer == layer) {
            const bool bent = (bool)(shape->kind == CP_BOARD_SHAPE_CIRCLE
                                     || shape->kind == CP_BOARD_SHAPE_ARC);
            status = bent ? add_round(m, shape)
                          : cp_geom_board_line(m->index, record->first_shape + i, &m->others);
        }
    }
    return state_of(status);
}

CpYardState cp_yard_join(CpMeasure *m, bool ends)
{
    CpYardState state = CP_YARD_FOUND;
    for (uint32_t i = 0U; state == CP_YARD_FOUND && i < m->others.shape_count; ++i) {
        if (m->others.shapes[i].count != 0U) {
            state = follow(m, i, ends);
        }
    }
    return state;
}

static CpYardState read_courtyard(CpMeasure *m, const CpBoardFootprint *part, CpBoardLayer layer)
{
    cp_geom_shapes_clear(&m->others);
    const CpYardState state = read_lines(m, part, layer);
    return state == CP_YARD_FOUND ? cp_yard_join(m, true) : state;
}

/* ---- The pads and shapes ------------------------------------------------------------- */

/* The layer is for this side: "F." and "B." are the start of the names of the two sides. All
 * other layers belong to the side of the part. */
static bool is_on_side(const CpMeasure *m, CpBoardLayer layer, CpYardSide side)
{
    const bool own = (bool)(m->index->footprints[side.part].bottom == side.bottom);
    char name[4] = "";
    (void)cp_board_text_copy(m->index, m->index->layers[layer].name, name, sizeof name);
    if (name[1] != '.' || (name[0] != 'F' && name[0] != 'B')) {
        return own;
    }
    return (bool)((name[0] == 'B') == side.bottom);
}

/* A drawing around the complete board is no part of the body. */
static bool is_frame(const CpMeasure *m, const CpBoardShape *shape)
{
    const CpBoardBox board = m->outline.box;
    return (bool)(m->outline.list.shape_count > 0U && m->outline.around && shape->box.min.x <= board.min.x
                  && shape->box.min.y <= board.min.y && shape->box.max.x >= board.max.x
                  && shape->box.max.y >= board.max.y);
}

/* The drawing can be around the complete board, but the board has no complete edge. A drawing around the board
 * is also around at least half of the pads: see cp_measure_outline_is_around. */
static bool is_perhaps_frame(const CpMeasure *m, const CpBoardShape *shape)
{
    uint32_t inside = 0U;
    if (m->outline.list.shape_count > 0U && m->outline.closed && m->outline.around) {
        return false;
    }
    for (uint32_t i = 0U; i < m->index->counts.pads; ++i) {
        inside += cp_measure_box_has(shape->box, m->index->pads[i].position) ? 1U : 0U;
    }
    return (bool)(inside >= m->index->counts.pads - inside);
}

/* A closed line counts with its area. */
static CpGeomStatus add_drawing(CpMeasure *m, uint32_t index)
{
    const CpBoardShape *shape = &m->index->shapes[index];
    CpGeomShapes *list = &m->counted[0].list;
    const uint32_t first = list->shape_count;
    const CpGeomStatus status = cp_geom_board_line(m->index, index, list);
    for (uint32_t i = first; status == CP_GEOM_OK && i < list->shape_count; ++i) {
        CpGeomShape *line = &list->shapes[i];
        line->radius = shape->width / 2;
        line->filled = (bool)(line->count > 3U && !is_frame(m, shape)
                              && cp_measure_same_point(line->points[0],
                                                       line->points[line->count - 1U]));
    }
    return status;
}

/* Copy the copper of a pad or via. Its own points can be those of the index. */
static CpGeomStatus add_copper(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer)
{
    CpGeomShapes *list = &m->counted[0].list;
    cp_geom_shapes_clear(&m->others);
    CpGeomStatus status = cp_geom_board_shapes(m->index, ref, layer, &m->others);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->others.shape_count; ++i) {
        status = cp_measure_add_shape(list, &m->others.shapes[i]) ? CP_GEOM_OK : CP_GEOM_FULL;
    }
    return status;
}

static CpGeomStatus add_pad(CpMeasure *m, CpBoardRef ref, CpBoardLayer copper)
{
    CpMeasureHole hole;
    const CpGeomStatus status = add_copper(m, ref, copper);
    if (status != CP_GEOM_OK || !cp_measure_hole(m, ref.index, &hole)) {
        return status;
    }
    return cp_measure_add_shape(&m->counted[0].list, &hole.shape) ? CP_GEOM_OK : CP_GEOM_FULL;
}

/* The pads and shapes of a part without a courtyard. */
static CpYardState read_body(CpMeasure *m, CpYardSide side)
{
    const CpBoardFootprint *part = &m->index->footprints[side.part];
    const CpBoardLayer copper = side.bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U;
    CpGeomStatus status = CP_GEOM_OK;
    bool has_shape = false;
    bool unsure = false;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < part->shape_count; ++i) {
        const CpBoardShape *shape = &m->index->shapes[part->first_shape + i];
        if (shape->parent.kind != CP_BOARD_KIND_FOOTPRINT
            || shape->layer == (CpBoardLayer)CP_BOARD_NO_LAYER) {
            continue;
        }
        has_shape = true;
        if (is_on_side(m, shape->layer, side)) {
            unsure = (bool)(unsure || is_perhaps_frame(m, shape));
            status = add_drawing(m, part->first_shape + i);
        }
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < part->pad_count; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, part->first_pad + i};
        status = add_pad(m, ref, copper);
    }
    if (status != CP_GEOM_OK) {
        return state_of(status);
    }
    if (has_shape) {
        return unsure ? CP_YARD_UNKNOWN : CP_YARD_FOUND;
    }
    return part->pad_count > 0U ? CP_YARD_PADS : CP_YARD_UNKNOWN;
}

/* ---- One side of a part -------------------------------------------------------------- */

/* The closed line i is in an odd number of the other ones, so it is around a hole. */
static bool is_hole(const CpMeasure *m, uint32_t first, uint32_t i)
{
    const CpGeomShapes *list = &m->counted[0].list;
    bool hole = false;
    for (uint32_t k = first; k < list->shape_count; ++k) {
        int64_t depth = -1;
        const bool good = (bool)(k != i && list->shapes[i].filled && list->shapes[k].filled
            && cp_geom_depth(&list->shapes[k], list->shapes[i].points[0], &depth) == CP_GEOM_OK);
        hole = good && depth > 0 ? (bool)!hole : hole;
    }
    return hole;
}

CpBoardBox cp_yard_both_boxes(CpBoardBox one, CpBoardBox two)
{
    const CpBoardBox both = {{one.min.x < two.min.x ? one.min.x : two.min.x,
                              one.min.y < two.min.y ? one.min.y : two.min.y},
                             {one.max.x > two.max.x ? one.max.x : two.max.x,
                              one.max.y > two.max.y ? one.max.y : two.max.y}};
    return both;
}

/* Make the outlines from the first one of the yard smaller, and their holes larger. An
 * outline of which nothing is left goes away. */
static void finish_shapes(CpMeasure *m, CpMeasureYard *yard, bool holes)
{
    CpMeasureCounted *kept = &m->counted[0];
    uint32_t count = yard->first;
    for (uint32_t i = yard->first; i < kept->list.shape_count; ++i) {
        const bool hole = (bool)(holes && is_hole(m, yard->first, i));
        kept->refs[i].kind = hole ? CP_BOARD_KIND_ZONE : CP_BOARD_KIND_FOOTPRINT;
        kept->refs[i].index = yard->part;
    }
    for (uint32_t i = yard->first; i < kept->list.shape_count; ++i) {
        CpGeomShape shape = kept->shapes[i];
        CpBoardPoint *points = &kept->points[shape.points - kept->points];
        const bool hole = (bool)(kept->refs[i].kind == CP_BOARD_KIND_ZONE);
        const bool left = hole ? move_sides(-(int32_t)INSET, points, shape.count)
                               : make_smaller(&shape, points);
        if (!left || cp_geom_box(&shape, &kept->boxes[count]) != CP_GEOM_OK) {
            continue;
        }
        kept->shapes[count] = shape;
        kept->refs[count] = kept->refs[i];
        yard->box = count == yard->first ? kept->boxes[count]
                                         : cp_yard_both_boxes(yard->box, kept->boxes[count]);
        count++;
    }
    kept->list.shape_count = count;
    yard->count = count - yard->first;
}

static CpYardState add_yard(CpMeasure *m, CpMeasureYard *yard, bool holes)
{
    finish_shapes(m, yard, holes);
    if (yard->count == 0U) {
        return CP_YARD_EMPTY;
    }
    if (m->yard_count >= (uint32_t)CP_MEASURE_YARDS) {
        return CP_YARD_FULL;
    }
    m->yards[m->yard_count] = *yard;
    m->yard_count++;
    return CP_YARD_FOUND;
}

bool cp_yard_is_drawn(const CpMeasure *m, uint32_t part)
{
    const CpBoardLayer front = cp_board_layer_find(m->index, "F.CrtYd");
    const CpBoardLayer back = cp_board_layer_find(m->index, "B.CrtYd");
    const CpBoardFootprint *record = &m->index->footprints[part];
    bool drawn = false;
    for (uint32_t i = 0U; !drawn && i < record->shape_count; ++i) {
        const CpBoardLayer layer = m->index->shapes[record->first_shape + i].layer;
        drawn = (bool)(layer != (CpBoardLayer)CP_BOARD_NO_LAYER && (layer == front || layer == back));
    }
    return drawn;
}

CpYardState cp_yard_read(CpMeasure *m, CpYardSide side)
{
    const CpBoardFootprint *part = &m->index->footprints[side.part];
    const CpBoardLayer layer = cp_board_layer_find(m->index, side.bottom ? "B.CrtYd" : "F.CrtYd");
    CpGeomShapes *list = &m->counted[0].list;
    const CpGeomShapes mark = *list;
    CpMeasureYard yard = {.part = side.part, .first = list->shape_count, .bottom = side.bottom};
    const bool has_yard = cp_yard_is_drawn(m, side.part);
    const CpYardState state = has_yard ? read_courtyard(m, part, layer) : read_body(m, side);
    if (state != CP_YARD_FOUND && state != CP_YARD_PADS) {
        *list = mark;
        return state;
    }
    const CpYardState added = add_yard(m, &yard, has_yard);
    return added == CP_YARD_FOUND ? state : added;
}

/* ---- Zones --------------------------------------------------------------------------- */

/* Add the points of an arc of a polygon. */
static CpGeomStatus add_arc(CpGeomShapes *list, const CpBoardPoint *points)
{
    const CpGeomArc arc = {points[0], points[1], points[2]};
    uint32_t count = 0U;
    const CpGeomStatus status = cp_geom_arc(&arc, &list->points[list->point_count],
                                            list->point_capacity - list->point_count, &count);
    list->point_count += status == CP_GEOM_OK ? count : 0U;
    return status;
}

/* The points of a polygon with the points of its arcs. */
static CpGeomStatus add_polygon(CpMeasure *m, const CpBoardPolygon *polygon)
{
    CpGeomShapes *list = &m->counted[0].list;
    const CpBoardPoint *points = &m->index->points[polygon->first_point];
    CpGeomStatus status = CP_GEOM_OK;
    uint32_t arc = 0U;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < polygon->point_count; ++i) {
        const CpGeomShape single = {&points[i], 1U, 0, false};
        if (arc < polygon->arc_count && i + 2U < polygon->point_count
            && m->index->arcs[polygon->first_arc + arc] == i) {
            status = add_arc(list, &points[i]);
            arc++;
            i += 2U;
        } else {
            status = add_points(list, &single, false) ? CP_GEOM_OK : CP_GEOM_FULL;
        }
    }
    return status;
}

CpYardState cp_yard_zone(CpMeasure *m, uint32_t zone)
{
    const CpBoardZone *record = &m->index->zones[zone];
    CpGeomShapes *list = &m->counted[0].list;
    CpMeasureYard yard = {.part = CP_BOARD_NONE, .first = list->shape_count};
    for (uint32_t i = 0U; i < record->outline_count; ++i) {
        const uint32_t first = list->point_count;
        const CpGeomStatus status = add_polygon(m, &m->index->polygons[record->first_polygon + i]);
        const CpYardState state = status == CP_GEOM_OK ? add_loop(list, first) : state_of(status);
        if (state != CP_YARD_FOUND) {
            return state;
        }
    }
    return add_yard(m, &yard, true);
}

/* ---- Overlap ------------------------------------------------------------------------- */

static bool box_inside(CpBoardBox inner, CpBoardBox outer)
{
    return (bool)(inner.min.x >= outer.min.x && inner.min.y >= outer.min.y
                  && inner.max.x <= outer.max.x && inner.max.y <= outer.max.y);
}

/* Two outlines of different parts, by their numbers. */
typedef struct {
    uint32_t one;
    uint32_t two;
} Pair;

/* The outline two does not touch the closed line of the hole one. */
static bool is_clear(const CpMeasure *m, Pair pair)
{
    const CpGeomShape *shape = &m->counted[0].shapes[pair.two];
    CpGeomShape line = m->counted[0].shapes[pair.one];
    const CpBoardPoint ends[2] = {line.points[line.count - 1U], line.points[0]};
    const CpGeomShape last = {ends, 2U, 0, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    CpGeomGap closing = {0, {0, 0}, {0, 0}};
    line.filled = false;
    return (bool)(cp_geom_distance(&line, shape, &gap) == CP_GEOM_OK && gap.distance > 0
                  && cp_geom_distance(&last, shape, &closing) == CP_GEOM_OK
                  && closing.distance > 0);
}

/* The outline two is completely in a hole of the outline one. */
static bool in_hole(const CpMeasure *m, const CpMeasureYard *yard, Pair pair)
{
    const CpMeasureCounted *kept = &m->counted[0];
    const CpBoardPoint at = kept->shapes[pair.two].points[0];
    for (uint32_t i = yard->first; i < yard->first + yard->count; ++i) {
        const Pair next = {i, pair.two};
        int64_t depth = -1;
        if (kept->refs[i].kind == CP_BOARD_KIND_ZONE
            && box_inside(kept->boxes[i], kept->boxes[pair.one])
            && box_inside(kept->boxes[pair.two], kept->boxes[i])
            && cp_geom_depth(&kept->shapes[i], at, &depth) == CP_GEOM_OK && depth > 0
            && is_clear(m, next)) {
            return true;
        }
    }
    return false;
}

/* All outlines passed cp_geom_box, so cp_geom_distance cannot refuse them. */
static bool is_touching(const CpMeasure *m, Pair pair, CpBoardPoint *at)
{
    const CpMeasureCounted *kept = &m->counted[0];
    CpGeomGap gap = {1, {0, 0}, {0, 0}};
    if (kept->refs[pair.one].kind == CP_BOARD_KIND_ZONE
        || kept->refs[pair.two].kind == CP_BOARD_KIND_ZONE
        || !cp_measure_boxes_touch(kept->boxes[pair.one], kept->boxes[pair.two])
        || cp_geom_distance(&kept->shapes[pair.one], &kept->shapes[pair.two], &gap) != CP_GEOM_OK
        || gap.distance != 0) {
        return false;
    }
    *at = gap.from;
    return true;
}

bool cp_yard_overlap(const CpMeasure *m, const CpMeasureYard *one, const CpMeasureYard *two,
                     CpBoardPoint *at)
{
    const uint32_t pairs = cp_measure_boxes_touch(one->box, two->box)
        ? one->count * two->count : 0U;
    for (uint32_t i = 0U; i < pairs; ++i) {
        const Pair pair = {one->first + i / two->count, two->first + i % two->count};
        const Pair other = {pair.two, pair.one};
        if (is_touching(m, pair, at) && !in_hole(m, one, pair) && !in_hole(m, two, other)) {
            return true;
        }
    }
    return false;
}

/* ---- Other outlines ------------------------------------------------------------------ */

bool cp_yard_copper(CpMeasure *m, CpBoardRef ref, bool bottom, CpMeasureYard *yard)
{
    CpGeomShapes *list = &m->counted[0].list;
    const CpMeasureYard empty = {.part = CP_BOARD_NONE, .first = list->shape_count};
    const CpBoardLayer layer = bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U;
    *yard = empty;
    const CpGeomStatus status = add_copper(m, ref, layer);
    if (status != CP_GEOM_OK) {
        list->shape_count = yard->first;
        cp_measure_geom_failed(m, status);
        return false;
    }
    finish_shapes(m, yard, false);
    return (bool)(yard->count > 0U);
}

/* The points of the outline are the last ones of the list. */
void cp_yard_drop(CpMeasure *m, const CpMeasureYard *yard)
{
    CpMeasureCounted *kept = &m->counted[0];
    if (yard->first < kept->list.shape_count) {
        const CpBoardPoint *first = kept->shapes[yard->first].points;
        kept->list.point_count = (uint32_t)(first - kept->points);
        kept->list.shape_count = yard->first;
    }
}

void cp_yard_move(CpMeasure *m, CpMeasureYard *yard, CpBoardPoint by)
{
    CpMeasureCounted *kept = &m->counted[0];
    for (uint32_t i = yard->first; i < yard->first + yard->count; ++i) {
        CpBoardPoint *points = &kept->points[kept->shapes[i].points - kept->points];
        for (uint32_t k = 0U; k < kept->shapes[i].count; ++k) {
            points[k] = cp_measure_moved(points[k], by);
        }
        kept->boxes[i].min = cp_measure_moved(kept->boxes[i].min, by);
        kept->boxes[i].max = cp_measure_moved(kept->boxes[i].max, by);
    }
    yard->box.min = cp_measure_moved(yard->box.min, by);
    yard->box.max = cp_measure_moved(yard->box.max, by);
}
