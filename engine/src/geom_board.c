#include "geom_board.h"
#include "geom_math.h"

/* From the records of the board index to shapes. */

enum {
    CORNERS = 4,
    CURVE_SIDES_MAX = 2048
};

static const double pi = 3.14159265358979323846;

void cp_geom_shapes_clear(CpGeomShapes *list)
{
    list->shape_count = 0U;
    list->point_count = 0U;
    list->hatched = 0U;
    list->unfilled = 0U;
}

/* ---- Lists ----------------------------------------------------------------- */

/* A value that does not fit becomes the largest one. This is out of range for
 * the mesh, so the point is refused there. */
static int32_t fitted(int64_t value)
{
    if (value > INT32_MAX) {
        return INT32_MAX;
    }
    return value < -INT32_MAX ? -INT32_MAX : (int32_t)value;
}

static CpBoardPoint moved(CpBoardPoint point, double x, double y)
{
    CpBoardPoint result = {
        fitted(point.x + cp_geom_round(x)), fitted(point.y + cp_geom_round(y))
    };
    return result;
}

static bool all_in_range(const CpBoardPoint *points, uint32_t count)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < count; ++i) {
        good = cp_geom_in_range(points[i]);
    }
    return good;
}

static bool add_point(CpGeomShapes *list, CpBoardPoint point)
{
    if (list->point_count >= list->point_capacity) {
        return false;
    }
    list->points[list->point_count] = point;
    list->point_count++;
    return true;
}

static CpGeomStatus add_arc(CpGeomShapes *list, const CpGeomArc *arc)
{
    uint32_t count = 0U;
    CpGeomStatus status = cp_geom_arc(arc, list->points + list->point_count,
                                      list->point_capacity - list->point_count, &count);
    list->point_count += status == CP_GEOM_OK ? count : 0U;
    return status;
}

static CpGeomStatus add_shape(CpGeomShapes *list, const CpGeomShape *shape)
{
    if (list->shape_count >= list->shape_capacity) {
        return CP_GEOM_FULL;
    }
    list->shapes[list->shape_count] = *shape;
    list->shape_count++;
    return CP_GEOM_OK;
}

/* A shape with the points from first to the end of the list. The line of a
 * shape without an area goes back to its start. */
typedef struct {
    uint32_t first;
    int32_t radius;
    bool filled;
} Outline;

static CpGeomStatus close_shape(CpGeomShapes *list, Outline outline)
{
    if (list->point_count <= outline.first
        || (!outline.filled && !add_point(list, list->points[outline.first]))) {
        return list->point_count <= outline.first ? CP_GEOM_BAD_INPUT : CP_GEOM_FULL;
    }
    CpGeomShape shape = {
        list->points + outline.first, list->point_count - outline.first,
        outline.radius, outline.filled
    };
    return add_shape(list, &shape);
}

/* ---- Rectangles ------------------------------------------------------------ */

/* Four corners in order. A corner of cut gets a straight cut, and all others an
 * arc. */
typedef struct {
    CpBoardPoint corners[CORNERS];
    bool cut[CORNERS];
    double cut_size;
    double radius;
} Rectangle;

typedef struct {
    double x;
    double y;
} Vector;

static Vector direction(CpBoardPoint from, CpBoardPoint to)
{
    CpGeomSide side = {from, to};
    double length = cp_geom_span(side);
    Vector vector = {0.0, 0.0};
    if (length > 0.0) {
        vector.x = (double)((int64_t)to.x - from.x) / length;
        vector.y = (double)((int64_t)to.y - from.y) / length;
    }
    return vector;
}

/* Add the outline of the rectangle to the points. */
static CpGeomStatus add_corners(CpGeomShapes *list, const Rectangle *rectangle)
{
    static const double middle = 0.29289321881345247560; /* 1 - sqrt(1/2) */
    /* The differences of larger coordinates do not fit in the calculation. */
    CpGeomStatus status = all_in_range(rectangle->corners, (uint32_t)CORNERS)
        ? CP_GEOM_OK : CP_GEOM_OUT_OF_RANGE;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < (uint32_t)CORNERS; ++i) {
        CpBoardPoint corner = rectangle->corners[i];
        Vector back = direction(corner, rectangle->corners[(i + 3U) % (uint32_t)CORNERS]);
        Vector ahead = direction(corner, rectangle->corners[(i + 1U) % (uint32_t)CORNERS]);
        double size = rectangle->cut[i] ? rectangle->cut_size : rectangle->radius;
        const CpGeomArc arc = {
            moved(corner, back.x * size, back.y * size),
            moved(corner, (back.x + ahead.x) * size * middle, (back.y + ahead.y) * size * middle),
            moved(corner, ahead.x * size, ahead.y * size)
        };
        if (size > 0.0 && !rectangle->cut[i]) {
            status = add_arc(list, &arc);
        } else if (!add_point(list, arc.start) || !add_point(list, arc.end)) {
            status = CP_GEOM_FULL;
        }
    }
    return status;
}

/* ---- Pads and vias --------------------------------------------------------- */

typedef struct {
    CpBoardPoint center;
    double angle;
} Place;

static CpBoardPoint placed(const Place *place, int32_t x, int32_t y)
{
    CpBoardPoint local = {x, y};
    CpBoardPoint turned = cp_board_rotate(local, place->angle);
    CpBoardPoint result = {
        fitted((int64_t)place->center.x + turned.x), fitted((int64_t)place->center.y + turned.y)
    };
    return result;
}

static int32_t smaller(int32_t first, int32_t second)
{
    return first < second ? first : second;
}

/* KiCad does not use a larger part of the shorter side for a corner. */
static double corner_part(double ratio)
{
    return fmax(0.0, fmin(ratio, 0.5));
}

/* A rectangle with round corners as a smaller rectangle with a radius. */
static CpGeomStatus add_rounded(CpGeomShapes *list, const CpBoardCopper *copper,
                                const Place *place, double radius)
{
    const int32_t x = copper->size.x / 2;
    const int32_t y = copper->size.y / 2;
    const int32_t round = smaller((int32_t)cp_geom_round(radius), smaller(x, y));
    const CpBoardPoint inner[CORNERS] = {
        placed(place, round - x, round - y), placed(place, x - round, round - y),
        placed(place, x - round, y - round), placed(place, round - x, y - round)
    };
    const Outline outline = {list->point_count, round, true};
    for (int i = 0; i < CORNERS; ++i) {
        if (!add_point(list, inner[i])) {
            return CP_GEOM_FULL;
        }
    }
    return close_shape(list, outline);
}

/* A rectangle with four corners in the order top left, top right, bottom right,
 * bottom left, before the rotation. */
static CpGeomStatus add_pad_rectangle(CpGeomShapes *list, const CpBoardCopper *copper,
                                      const Place *place)
{
    static const uint32_t cuts[CORNERS] = {
        CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
        CP_BOARD_CHAMFER_BOTTOM_RIGHT, CP_BOARD_CHAMFER_BOTTOM_LEFT
    };
    const int32_t x = copper->size.x / 2;
    const int32_t y = copper->size.y / 2;
    const double small = (double)smaller(copper->size.x, copper->size.y);
    bool trapezoid = (bool)(copper->outline == CP_BOARD_OUTLINE_TRAPEZOID);
    const int32_t dx = trapezoid ? copper->delta.x / 2 : 0;
    const int32_t dy = trapezoid ? copper->delta.y / 2 : 0;
    const double radius = copper->outline == CP_BOARD_OUTLINE_ROUNDRECT
        ? small * corner_part(copper->round_ratio) : 0.0;
    const Outline outline = {list->point_count, 0, true};
    if (copper->chamfer == 0U && radius > 0.0) {
        return add_rounded(list, copper, place, radius);
    }
    Rectangle rectangle = {
        {placed(place, dy - x, -y - dx), placed(place, x - dy, dx - y),
         placed(place, x + dy, y - dx), placed(place, -x - dy, y + dx)},
        {false, false, false, false}, small * corner_part(copper->chamfer_ratio), radius
    };
    for (int i = 0; i < CORNERS; ++i) {
        rectangle.cut[i] = (bool)((copper->chamfer & cuts[i]) != 0U);
    }
    CpGeomStatus status = add_corners(list, &rectangle);
    return status == CP_GEOM_OK ? close_shape(list, outline) : status;
}

/* The main outline of a pad or via: the anchor for a custom pad. */
static CpGeomStatus add_outline(CpGeomShapes *list, const CpBoardCopper *copper,
                                const Place *place)
{
    CpBoardOutline kind = copper->outline == CP_BOARD_OUTLINE_CUSTOM
        ? copper->anchor : copper->outline;
    bool circle = (bool)(kind == CP_BOARD_OUTLINE_CIRCLE);
    if (!circle && kind != CP_BOARD_OUTLINE_OVAL) {
        return add_pad_rectangle(list, copper, place);
    }
    int32_t radius = circle ? copper->size.x / 2
        : smaller(copper->size.x, copper->size.y) / 2;
    int32_t x = circle ? 0 : copper->size.x / 2 - radius;
    int32_t y = circle ? 0 : copper->size.y / 2 - radius;
    CpGeomShape shape = {list->points + list->point_count, 1U, radius, false};
    if (!add_point(list, placed(place, -x, -y))) {
        return CP_GEOM_FULL;
    }
    if (x > 0 || y > 0) {
        shape.count = 2U;
        if (!add_point(list, placed(place, x, y))) {
            return CP_GEOM_FULL;
        }
    }
    return add_shape(list, &shape);
}

/* ---- Shapes ---------------------------------------------------------------- */

static CpGeomStatus add_circle(CpGeomShapes *list, const CpBoardShape *shape,
                               const CpBoardPoint *points)
{
    CpGeomSide line = {points[0], points[1]};
    int32_t radius = fitted(cp_geom_round(cp_geom_span(line)));
    bool filled = (bool)(shape->fill != CP_BOARD_FILL_NONE);
    if (shape->fill == CP_BOARD_FILL_SOLID
        && radius <= CP_GEOM_MAX_RADIUS_NM - shape->width) {
        const CpGeomShape disc = {points, 1U, radius + shape->width / 2, false};
        return add_shape(list, &disc);
    }
    const double size = (double)radius;
    const CpGeomArc around = {
        moved(points[0], size, 0.0), moved(points[0], -size, 0.0), moved(points[0], size, 0.0)};
    const Outline outline = {
        list->point_count, shape->width / 2, (bool)(shape->fill == CP_BOARD_FILL_SOLID)};
    list->hatched += filled && !outline.filled ? 1U : 0U;
    CpGeomStatus status = add_arc(list, &around);
    return status == CP_GEOM_OK ? close_shape(list, outline) : status;
}

static double bend_of(const CpBoardPoint *points)
{
    double x = (double)points[0].x - 2.0 * (double)points[1].x + (double)points[2].x;
    double y = (double)points[0].y - 2.0 * (double)points[1].y + (double)points[2].y;
    return sqrt(x * x + y * y);
}

/* A cubic curve. The number of lines follows from the largest second derivative
 * of the curve, so no line is farther than the permitted error from it. */
static CpGeomStatus add_curve(CpGeomShapes *list, const CpBoardPoint *points)
{
    double first = bend_of(points);
    double second = bend_of(points + 1);
    double bend = first > second ? first : second;
    double wanted = ceil(sqrt(0.75 * bend / (double)CP_GEOM_ROUND_ERROR_NM));
    uint32_t sides = wanted < 1.0 ? 1U : (uint32_t)CURVE_SIDES_MAX;
    sides = wanted >= 1.0 && wanted < (double)CURVE_SIDES_MAX ? (uint32_t)wanted : sides;
    for (uint32_t i = 0U; i <= sides; ++i) {
        double t = (double)i / (double)sides;
        double s = 1.0 - t;
        const double part[CORNERS] = {s * s * s, 3.0 * s * s * t, 3.0 * s * t * t, t * t * t};
        double x = 0.0;
        double y = 0.0;
        for (int j = 0; j < CORNERS; ++j) {
            x += part[j] * (double)points[j].x;
            y += part[j] * (double)points[j].y;
        }
        CpBoardPoint at = {(int32_t)cp_geom_round(x), (int32_t)cp_geom_round(y)};
        if (!add_point(list, at)) {
            return CP_GEOM_FULL;
        }
    }
    return CP_GEOM_OK;
}

/* The points of a line with arcs in it. */
static CpGeomStatus add_run(CpGeomShapes *list, const CpBoardIndex *index,
                            const CpBoardShape *shape)
{
    const CpBoardPoint *points = &index->points[shape->first_point];
    uint32_t next = 0U;
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < shape->point_count; ++i) {
        if (next < shape->arc_count && index->arcs[shape->first_arc + next] == i
            && shape->point_count - i >= 3U) {
            const CpGeomArc arc = {points[i], points[i + 1U], points[i + 2U]};
            status = add_arc(list, &arc);
            next++;
            i += 2U;
        } else if (!add_point(list, points[i])) {
            status = CP_GEOM_FULL;
        }
    }
    return status;
}

static CpGeomStatus add_area(CpGeomShapes *list, const CpBoardIndex *index,
                             const CpBoardShape *shape)
{
    const CpBoardPoint *points = &index->points[shape->first_point];
    const Outline outline = {
        list->point_count, shape->width / 2, (bool)(shape->fill == CP_BOARD_FILL_SOLID)};
    CpGeomStatus status = CP_GEOM_OK;
    list->hatched += shape->fill == CP_BOARD_FILL_HATCH ? 1U : 0U;
    if (shape->kind == CP_BOARD_SHAPE_RECT) {
        const CpGeomSide first = {points[0], points[1]};
        const CpGeomSide second = {points[1], points[2]};
        const double shorter = fmin(cp_geom_span(first), cp_geom_span(second));
        const Rectangle rectangle = {
            {points[0], points[1], points[2], points[3]}, {false, false, false, false},
            0.0, fmax(0.0, fmin((double)shape->corner_radius, 0.5 * shorter))
        };
        status = add_corners(list, &rectangle);
    } else {
        status = add_run(list, index, shape);
    }
    if (status != CP_GEOM_OK || (!outline.filled && outline.radius == 0)) {
        return status;
    }
    return close_shape(list, outline);
}

static CpGeomStatus add_graphic(CpGeomShapes *list, const CpBoardIndex *index,
                                const CpBoardShape *shape)
{
    const CpBoardPoint *points = &index->points[shape->first_point];
    const uint32_t first = list->point_count;
    CpGeomStatus status = CP_GEOM_OK;
    if (!all_in_range(points, shape->point_count)) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    switch (shape->kind) {
    case CP_BOARD_SHAPE_CIRCLE:
        return add_circle(list, shape, points);
    case CP_BOARD_SHAPE_RECT:
    case CP_BOARD_SHAPE_POLYGON:
        return add_area(list, index, shape);
    case CP_BOARD_SHAPE_CURVE:
        status = add_curve(list, points);
        break;
    case CP_BOARD_SHAPE_ARC: {
        const CpGeomArc arc = {points[0], points[1], points[2]};
        status = add_arc(list, &arc);
        break;
    }
    case CP_BOARD_SHAPE_LINE:
    default:
        status = add_run(list, index, shape);
        break;
    }
    if (status != CP_GEOM_OK) {
        return status;
    }
    const CpGeomShape line = {
        list->points + first, list->point_count - first, shape->width / 2, false};
    return add_shape(list, &line);
}

CpGeomStatus cp_geom_board_line(const CpBoardIndex *index, uint32_t shape,
                                CpGeomShapes *list)
{
    const Outline line = {list->point_count, 0, false};
    const uint32_t count = list->shape_count;
    CpBoardShape copy = index->shapes[shape];
    copy.width = 0;
    copy.fill = CP_BOARD_FILL_NONE;
    const CpGeomStatus status = add_graphic(list, index, &copy);
    /* An area without a width has no copper, so it is not in the list yet. */
    return status == CP_GEOM_OK && list->shape_count == count ? close_shape(list, line) : status;
}

static CpGeomStatus add_track(CpGeomShapes *list, const CpBoardSegment *track)
{
    const CpGeomArc arc = {track->start, track->mid, track->end};
    const uint32_t first = list->point_count;
    CpGeomStatus status = CP_GEOM_OK;
    if (track->arc) {
        status = add_arc(list, &arc);
    } else if (!add_point(list, track->start) || !add_point(list, track->end)) {
        status = CP_GEOM_FULL;
    }
    const CpGeomShape shape = {
        list->points + first, list->point_count - first, track->width / 2, false};
    return status == CP_GEOM_OK ? add_shape(list, &shape) : status;
}

static CpGeomStatus add_zone(CpGeomShapes *list, const CpBoardIndex *index,
                             const CpBoardZone *zone, CpBoardLayer layer)
{
    CpGeomStatus status = CP_GEOM_OK;
    uint32_t first = zone->first_polygon + zone->outline_count;
    if (zone->rule_area || !cp_board_layer_has(zone->layers, layer)) {
        return CP_GEOM_OK;
    }
    for (uint32_t i = first; status == CP_GEOM_OK && i < first + zone->fill_count; ++i) {
        const CpBoardPolygon *polygon = &index->polygons[i];
        if (polygon->layer == layer && polygon->point_count >= 3U) {
            const CpGeomShape shape = {
                &index->points[polygon->first_point], polygon->point_count, 0, true};
            status = add_shape(list, &shape);
        }
    }
    /* KiCad fills all layers of a zone together, and a layer can stay empty. */
    list->unfilled += zone->fill_count == 0U ? 1U : 0U;
    return status;
}

/* ---- Pads with copper only at a connection --------------------------------- */

static Place place_of(const CpBoardIndex *index, CpBoardRef ref, const CpBoardCopper *copper)
{
    Place place = {
        copper->center, ref.kind == CP_BOARD_KIND_PAD ? index->pads[ref.index].angle : 0.0};
    return place;
}

/* All shapes of a pad or via, without a look at the state of its copper. */
static CpGeomStatus add_copper(CpGeomShapes *list, const CpBoardIndex *index,
                               CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopper *copper = cp_board_copper_at(index, ref, layer);
    if (copper == NULL) {
        return CP_GEOM_OK;
    }
    const Place place = place_of(index, ref, copper);
    CpGeomStatus status = CP_GEOM_OK;
    if (copper->size.x > 0 && copper->size.y > 0) {
        status = add_outline(list, copper, &place);
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < copper->primitive_count
         && copper->outline == CP_BOARD_OUTLINE_CUSTOM; ++i) {
        status = add_graphic(list, index, &index->shapes[copper->first_primitive + i]);
    }
    return status;
}

static bool boxes_touch(CpBoardBox left, CpBoardBox right)
{
    return (bool)(left.min.x <= right.max.x && right.min.x <= left.max.x
        && left.min.y <= right.max.y && right.min.y <= left.max.y);
}

/* KiCad 10 keeps the ring of a pad or via that can lose its copper on a layer
 * only when one of these touches it:
 *   - a track of its net on this layer. It must touch the hole.
 *   - another pad or via of its net that has this layer. They can touch on any
 *     copper layer. Where one of them can lose its copper, only its hole counts,
 *     with the size of the back drill on the layers of the back drill.
 *     Two pads of the same part do not count, and also not two pads that can both
 *     lose copper on some layers. A pad without a plated hole counts only for its
 *     first copper layer. Its touch can be on another layer. Without copper around
 *     its hole it does not count.
 * Zones have their own list in the index, and graphic shapes do not count.
 *
 * range has the layers for which the pad or via counts. box has the copper and the
 * hole without the back drill: KiCad looks no farther. */
typedef struct {
    CpBoardRef ref;
    CpBoardLayerSet layers;
    CpBoardLayerSet range;
    CpBoardBox box;
    CpBoardUnused unused;
    bool marked; /* It can lose copper by its settings. */
    CpBoardLayer top;
    CpBoardLayer bottom;
    uint32_t part;
} Ring;

static CpBoardPoint hole_size(const CpBoardIndex *index, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardPoint size = {index->vias[ref.index].drill, index->vias[ref.index].drill};
        return size;
    }
    return index->pads[ref.index].drill;
}

static Place hole_place(const CpBoardIndex *index, CpBoardRef ref)
{
    const bool via = (bool)(ref.kind == CP_BOARD_KIND_VIA);
    const Place place = {via ? index->vias[ref.index].position : index->pads[ref.index].position,
                         via ? 0.0 : index->pads[ref.index].angle};
    return place;
}

/* Add a circle around a point to a box. */
static void box_around(CpBoardBox *box, CpBoardPoint at, int32_t size)
{
    const CpBoardBox circle = {
        {fitted((int64_t)at.x - size / 2), fitted((int64_t)at.y - size / 2)},
        {fitted((int64_t)at.x + size / 2), fitted((int64_t)at.y + size / 2)}};
    box->min.x = smaller(box->min.x, circle.min.x);
    box->min.y = smaller(box->min.y, circle.min.y);
    box->max.x = box->max.x > circle.max.x ? box->max.x : circle.max.x;
    box->max.y = box->max.y > circle.max.y ? box->max.y : circle.max.y;
}

/* The box in the index is that of the complete rectangle, but KiCad uses the corners that a
 * turned pad really has. */
static void box_corners(CpBoardBox *box, const CpBoardCopper *copper, double angle)
{
    static const uint32_t cuts[CORNERS] = {
        CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
        CP_BOARD_CHAMFER_BOTTOM_RIGHT, CP_BOARD_CHAMFER_BOTTOM_LEFT
    };
    const Place place = {copper->center, angle};
    const double small = (double)smaller(copper->size.x, copper->size.y);
    const int32_t radius = (int32_t)cp_geom_round(small * corner_part(copper->round_ratio));
    const int32_t cut = (int32_t)cp_geom_round(small * corner_part(copper->chamfer_ratio));
    for (int i = 0; i < CORNERS; ++i) {
        const int32_t x = i == 1 || i == 2 ? 1 : -1;
        const int32_t y = i < 2 ? -1 : 1;
        const int32_t right = copper->size.x / 2;
        const int32_t low = copper->size.y / 2;
        if ((copper->chamfer & cuts[i]) != 0U) {
            box_around(box, placed(&place, x * (right - cut), y * low), 0);
            box_around(box, placed(&place, x * right, y * (low - cut)), 0);
        } else {
            box_around(box, placed(&place, x * (right - radius), y * (low - radius)), 2 * radius);
        }
    }
}

/* A slot turns with its pad, so its two round ends give the box. */
static CpBoardBox ring_box(const CpBoardIndex *index, uint32_t first, uint32_t count,
                           const Ring *ring)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    const CpBoardPoint hole = hole_size(index, ring->ref);
    const int32_t radius = smaller(hole.x, hole.y) / 2;
    const Place place = hole_place(index, ring->ref);
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardCopper *copper = &index->copper[first + i];
        if (copper->outline == CP_BOARD_OUTLINE_ROUNDRECT) {
            box_corners(&box, copper, place.angle);
        } else {
            box_around(&box, copper->box.min, 0);
            box_around(&box, copper->box.max, 0);
        }
    }
    if (hole.x > 0) {
        box_around(&box, placed(&place, radius - hole.x / 2, radius - hole.y / 2), 2 * radius);
        box_around(&box, placed(&place, hole.x / 2 - radius, hole.y / 2 - radius), 2 * radius);
    }
    return box;
}

/* Only the first copper layer. */
static CpBoardLayerSet first_layer(const CpBoardIndex *index, CpBoardLayerSet layers)
{
    CpBoardLayerSet first = {{0U, 0U}};
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            first.bits[i / 64U] = (uint64_t)1U << (i % 64U);
            break;
        }
    }
    return first;
}

/* KiCad connects nothing with an unplated pad without copper around its hole. It finds only
 * a circle and an oval in the middle of the hole, and for a circle only the x direction. */
static bool has_copper_around(const CpBoardIndex *index, const CpBoardPad *pad)
{
    bool around = true;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &index->copper[pad->first_copper + i];
        const bool circle = (bool)(copper->outline == CP_BOARD_OUTLINE_CIRCLE);
        const bool small = (bool)(copper->size.x <= pad->drill.x
            && copper->center.x == pad->position.x && copper->center.y == pad->position.y);
        around = around && !(small && (circle || (copper->outline == CP_BOARD_OUTLINE_OVAL
                                                  && copper->size.y <= pad->drill.y)));
    }
    return around;
}

static bool ring_of(const CpBoardIndex *index, CpBoardRef ref, Ring *ring)
{
    ring->ref = ref;
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        ring->layers = via->layers;
        ring->range = via->layers;
        ring->unused = via->unused;
        ring->marked = (bool)(via->unused != CP_BOARD_UNUSED_ALWAYS);
        ring->top = via->top;
        ring->bottom = via->bottom;
        ring->part = CP_BOARD_NONE;
        ring->box = ring_box(index, via->first_copper, via->copper_count, ring);
        return true;
    }
    const CpBoardPad *pad = ref.kind == CP_BOARD_KIND_PAD ? &index->pads[ref.index] : NULL;
    if (pad == NULL
        || (pad->type == CP_BOARD_PAD_NP_THRU_HOLE && !has_copper_around(index, pad))) {
        return false;
    }
    const bool plated = (bool)(pad->type == CP_BOARD_PAD_THRU_HOLE);
    const bool hole = (bool)(plated || pad->type == CP_BOARD_PAD_NP_THRU_HOLE);
    ring->layers = pad->layers;
    ring->range = plated ? pad->layers : first_layer(index, pad->layers);
    /* The copper around an unplated hole stays, but the pad is still one that can
     * lose copper when KiCad compares it with another pad. */
    ring->unused = plated ? pad->unused : CP_BOARD_UNUSED_ALWAYS;
    ring->marked = (bool)(hole && pad->unused != CP_BOARD_UNUSED_ALWAYS);
    ring->top = 0U;
    ring->bottom = (CpBoardLayer)(index->copper_count - 1U);
    ring->part = pad->footprint;
    ring->box = ring_box(index, pad->first_copper, pad->copper_count, ring);
    return true;
}

static bool can_lose(const Ring *ring, CpBoardLayer layer)
{
    bool end = (bool)(layer == ring->top || layer == ring->bottom);
    return (bool)(ring->unused == CP_BOARD_UNUSED_REMOVE_ALL
        || (ring->unused != CP_BOARD_UNUSED_ALWAYS && !end));
}

/* KiCad never looks at the place of these two pads. */
static bool never_touch(const Ring *one, const Ring *two)
{
    return (bool)(one->ref.kind == CP_BOARD_KIND_PAD && two->ref.kind == CP_BOARD_KIND_PAD
        && (one->part == two->part || (one->marked && two->marked)));
}

static CpBoardDrills drills_of(const CpBoardIndex *index, CpBoardRef ref)
{
    return ref.kind == CP_BOARD_KIND_VIA ? index->vias[ref.index].drills
                                         : index->pads[ref.index].drills;
}

static CpGeomStatus add_hole(CpGeomShapes *list, const CpBoardIndex *index, CpBoardRef ref,
                             CpBoardPoint size)
{
    const Place place = hole_place(index, ref);
    CpBoardCopper hole = {.outline = CP_BOARD_OUTLINE_OVAL};
    hole.center = place.center;
    hole.size = size;
    return add_outline(list, &hole, &place);
}

/* The copper of a ring, or its hole where it can lose the copper. On the layers of a back
 * drill, it is always a hole, with the size of this drill. Only for a tertiary drill, KiCad uses
 * the size of the normal hole. */
static CpGeomStatus add_ring(CpGeomShapes *list, const CpBoardIndex *index,
                             const Ring *ring, CpBoardLayer layer)
{
    const CpBoardDrills drills = drills_of(index, ring->ref);
    const bool drilled = (bool)(drills.size > 0 && cp_board_layer_has(drills.layers, layer));
    const CpBoardPoint size = {drills.size, drills.size};
    if (drilled || can_lose(ring, layer)) {
        return add_hole(list, index, ring->ref,
                        drilled && !drills.tertiary ? size : hole_size(index, ring->ref));
    }
    return add_copper(list, index, ring->ref, layer);
}

/* The shapes overlap. Two round shapes with a gap of 0 have no common copper. */
static bool overlap(CpGeomShape one, CpGeomShape two)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (one.radius > 0) {
        one.radius--;
    } else if (two.radius > 0) {
        two.radius--;
    }
    return (bool)(cp_geom_distance(&one, &two, &gap) == CP_GEOM_OK && gap.distance == 0);
}

/* One of the last shapes of the list touches this shape. */
static bool last_touch(const CpGeomShapes *list, uint32_t first, const CpGeomShape *shape)
{
    for (uint32_t i = first; i < list->shape_count; ++i) {
        if (overlap(list->shapes[i], *shape)) {
            return true;
        }
    }
    return false;
}

/* The last shapes of the list from first touch the shapes from middle. */
static bool lists_touch(const CpGeomShapes *list, uint32_t first, uint32_t middle)
{
    for (uint32_t i = first; i < middle; ++i) {
        if (last_touch(list, middle, &list->shapes[i])) {
            return true;
        }
    }
    return false;
}

/* The list has these counts again after a test. */
typedef struct {
    uint32_t shapes;
    uint32_t points;
    uint32_t hatched;
} Mark;

static Mark mark_of(const CpGeomShapes *list)
{
    Mark mark = {list->shape_count, list->point_count, list->hatched};
    return mark;
}

static void back_to(CpGeomShapes *list, Mark mark)
{
    list->shape_count = mark.shapes;
    list->point_count = mark.points;
    list->hatched = mark.hatched;
}

static CpGeomStatus track_touches(CpGeomShapes *list, const CpBoardIndex *index,
                                  const Ring *ring, const CpBoardSegment *track, bool *found)
{
    const Mark mark = mark_of(list);
    CpGeomStatus status = add_hole(list, index, ring->ref, hole_size(index, ring->ref));
    const uint32_t middle = list->shape_count;
    status = status == CP_GEOM_OK ? add_track(list, track) : status;
    *found = (bool)(status == CP_GEOM_OK && lists_touch(list, mark.shapes, middle));
    back_to(list, mark);
    return status;
}

static CpGeomStatus rings_touch(CpGeomShapes *list, const CpBoardIndex *index,
                                const Ring *ring, const Ring *other, bool *found)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && !*found && i < index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        const Mark mark = mark_of(list);
        if (!cp_board_layer_has(ring->layers, layer) || !cp_board_layer_has(other->layers, layer)) {
            continue;
        }
        status = add_ring(list, index, ring, layer);
        const uint32_t middle = list->shape_count;
        status = status == CP_GEOM_OK ? add_ring(list, index, other, layer) : status;
        *found = (bool)(status == CP_GEOM_OK && lists_touch(list, mark.shapes, middle));
        back_to(list, mark);
    }
    return status;
}

static uint32_t net_of(const CpBoardIndex *index, CpBoardRef ref)
{
    return ref.kind == CP_BOARD_KIND_VIA ? index->vias[ref.index].net : index->pads[ref.index].net;
}

/* Does this item of the net keep the copper of the ring on the layer? */
static CpGeomStatus item_touches(CpGeomShapes *list, const CpBoardIndex *index,
                                 const Ring *ring, CpBoardRef item, CpBoardLayer layer,
                                 bool *found)
{
    Ring other;
    if (item.kind == CP_BOARD_KIND_TRACK) {
        const CpBoardSegment *track = &index->tracks[item.index];
        return track->layer == layer && boxes_touch(ring->box, track->box)
            ? track_touches(list, index, ring, track, found) : CP_GEOM_OK;
    }
    if ((item.kind == ring->ref.kind && item.index == ring->ref.index)
        || !ring_of(index, item, &other) || !boxes_touch(ring->box, other.box)
        || !cp_board_layer_has(other.range, layer) || never_touch(ring, &other)) {
        return CP_GEOM_OK;
    }
    return rings_touch(list, index, ring, &other, found);
}

static CpGeomStatus find_touch(CpGeomShapes *list, const CpBoardIndex *index,
                               CpBoardRef ref, CpBoardLayer layer, bool *found)
{
    Ring ring;
    const uint32_t net = net_of(index, ref);
    CpGeomStatus status = CP_GEOM_OK;
    uint32_t count = net < index->net_count ? index->nets[net].item_count : 0U;
    if (!ring_of(index, ref, &ring)) {
        return CP_GEOM_BAD_INPUT;
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && !*found && i < count; ++i) {
        const CpBoardRef item = index->net_items[index->nets[net].first_item + i];
        status = item_touches(list, index, &ring, item, layer, found);
    }
    return status;
}

static CpGeomStatus add_pad(CpGeomShapes *list, const CpBoardIndex *index,
                            CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopperState state = cp_board_copper_state(index, ref, layer);
    bool keep = (bool)(state == CP_BOARD_COPPER_PRESENT);
    CpGeomStatus status = CP_GEOM_OK;
    if (state == CP_BOARD_COPPER_IF_CONNECTED) {
        status = find_touch(list, index, ref, layer, &keep);
    }
    return status == CP_GEOM_OK && keep ? add_copper(list, index, ref, layer) : status;
}

/* ---- Interface ------------------------------------------------------------- */

CpGeomStatus cp_geom_board_shapes(const CpBoardIndex *index, CpBoardRef ref,
                                  CpBoardLayer layer, CpGeomShapes *list)
{
    CpBoardFacts facts;
    if (layer >= index->copper_count || !cp_board_facts(index, ref, &facts)) {
        return CP_GEOM_BAD_INPUT;
    }
    if (!cp_board_layer_has(facts.layers, layer)) {
        return CP_GEOM_OK;
    }
    switch (ref.kind) {
    case CP_BOARD_KIND_PAD:
    case CP_BOARD_KIND_VIA:
        return add_pad(list, index, ref, layer);
    case CP_BOARD_KIND_TRACK:
        return add_track(list, &index->tracks[ref.index]);
    case CP_BOARD_KIND_ZONE:
        return add_zone(list, index, &index->zones[ref.index], layer);
    case CP_BOARD_KIND_SHAPE:
        return add_graphic(list, index, &index->shapes[ref.index]);
    case CP_BOARD_KIND_NONE:
    case CP_BOARD_KIND_FOOTPRINT:
    case CP_BOARD_KIND_LABEL:
    case CP_BOARD_KIND_OTHER:
    default:
        return CP_GEOM_BAD_INPUT;
    }
}

CpGeomStatus cp_geom_board_mesh(const CpBoardIndex *index, uint32_t net,
                                CpBoardLayer layer, CpGeomShapes *list,
                                CpGeomMemory *memory, CpGeomMesh *mesh)
{
    CpGeomStatus status = cp_geom_mesh_begin(mesh, memory);
    cp_geom_shapes_clear(list);
    if (status == CP_GEOM_OK && (net >= index->net_count || layer >= index->copper_count)) {
        status = CP_GEOM_BAD_INPUT;
    }
    uint32_t count = status == CP_GEOM_OK ? index->nets[net].item_count : 0U;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < count; ++i) {
        list->shape_count = 0U;
        list->point_count = 0U;
        CpBoardRef ref = index->net_items[index->nets[net].first_item + i];
        status = cp_geom_board_shapes(index, ref, layer, list);
        for (uint32_t j = 0U; status == CP_GEOM_OK && j < list->shape_count; ++j) {
            status = cp_geom_mesh_add(mesh, &list->shapes[j]);
        }
    }
    if (status != CP_GEOM_OK) {
        mesh->status = status; /* The mesh then gives its memory back. */
    }
    status = cp_geom_mesh_finish(mesh);
    mesh->hatched = list->hatched;
    mesh->unfilled = list->unfilled;
    return status;
}

/* A back drill removes the plating of the hole on its layers. */
static uint32_t link_layers(const CpBoardIndex *index, CpBoardLayerSet layers,
                            CpBoardDrills drills)
{
    uint32_t count = index->copper_count < (uint32_t)CP_GEOM_MAX_LAYERS
        ? index->copper_count : (uint32_t)CP_GEOM_MAX_LAYERS;
    const uint64_t bits = drills.size > 0 ? layers.bits[0] & ~drills.layers.bits[0]
                                          : layers.bits[0];
    return (uint32_t)(bits & (((uint64_t)1U << count) - 1U));
}

/* The circumference of a round or oval hole. */
static int32_t hole_width(CpBoardPoint drill)
{
    double small = (double)smaller(drill.x, drill.y);
    double large = (double)(drill.x > drill.y ? drill.x : drill.y);
    double width = pi * small + 2.0 * (large - small);
    return width < (double)INT32_MAX ? (int32_t)cp_geom_round(width) : INT32_MAX;
}

bool cp_geom_board_link(const CpBoardIndex *index, CpBoardRef ref, CpGeomLink *link)
{
    const CpGeomLink none = {{0, 0}, 0U, 0};
    *link = none;
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        const CpBoardPoint drill = {via->drill, via->drill};
        link->at = via->position;
        link->layers = link_layers(index, via->layers, via->drills);
        link->width = hole_width(drill);
    } else if (ref.kind == CP_BOARD_KIND_PAD
               && index->pads[ref.index].type == CP_BOARD_PAD_THRU_HOLE) {
        const CpBoardPad *pad = &index->pads[ref.index];
        link->at = pad->position;
        link->layers = link_layers(index, pad->layers, pad->drills);
        link->width = hole_width(pad->drill);
    }
    return (bool)(link->layers != 0U && link->width > 0);
}

CpGeomStatus cp_geom_board_links(const CpBoardIndex *index, uint32_t net,
                                 CpGeomLink *links, uint32_t capacity, uint32_t *count)
{
    *count = 0U;
    if (net >= index->net_count) {
        return CP_GEOM_BAD_INPUT;
    }
    for (uint32_t i = 0U; i < index->nets[net].item_count; ++i) {
        CpGeomLink link;
        if (!cp_geom_board_link(index, index->net_items[index->nets[net].first_item + i],
                                &link)) {
            continue;
        }
        if (*count < capacity) {
            links[*count] = link;
        }
        (*count)++;
    }
    return *count > capacity ? CP_GEOM_CUT : CP_GEOM_OK;
}

CpGeomStatus cp_geom_board_ports(const CpBoardIndex *index, CpBoardRef ref,
                                 CpGeomShapes *list, CpGeomPort *ports,
                                 uint32_t capacity, uint32_t *count)
{
    CpGeomStatus status = CP_GEOM_OK;
    *count = 0U;
    if (ref.kind != CP_BOARD_KIND_PAD && ref.kind != CP_BOARD_KIND_VIA) {
        return CP_GEOM_BAD_INPUT;
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < index->copper_count; ++i) {
        const CpBoardCopper *copper = cp_board_copper_at(index, ref, (CpBoardLayer)i);
        cp_geom_shapes_clear(list);
        status = copper == NULL ? CP_GEOM_OK
                                : cp_geom_board_shapes(index, ref, (CpBoardLayer)i, list);
        if (status != CP_GEOM_OK || list->shape_count == 0U) {
            continue;
        }
        if (*count >= capacity) {
            return CP_GEOM_FULL;
        }
        const CpGeomPort port = {copper->center, i, 0};
        ports[*count] = port;
        (*count)++;
    }
    return status;
}
