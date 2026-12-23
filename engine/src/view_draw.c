#include "view_draw.h"

enum {
    /* The thinnest line that stays visible: one pixel. */
    MIN_RADIUS = CP_CANVAS_UNIT / 2,
    CORNERS = 4,
    BLOCK_POINTS = 2 * CORNERS,
    CURVE_STEPS = 32
};

/* The points of a closed line. arcs has the first point of each arc, counted
 * from the first point of the line. */
typedef struct {
    const CpBoardPoint *points;
    const uint32_t *arcs;
    uint32_t point_count;
    uint32_t arc_count;
} Path;

/* A place and direction on the board for local points. */
typedef struct {
    CpBoardPoint center;
    double angle;
} Placement;

/* A rectangle around the origin with corners that are round or cut. */
typedef struct {
    int32_t half_width;
    int32_t half_height;
    int32_t radius;
    int32_t cut;
    uint32_t cut_corners;
} Block;

static int32_t limited(int64_t value)
{
    if (value > INT32_MAX) {
        return INT32_MAX;
    }
    return value < INT32_MIN ? INT32_MIN : (int32_t)value;
}

static CpCanvasPoint placed(const CpViewSource *source, const Placement *placement,
                            CpBoardPoint local)
{
    CpBoardPoint point = cp_board_rotate(local, placement->angle);
    point.x = limited((int64_t)point.x + placement->center.x);
    point.y = limited((int64_t)point.y + placement->center.y);
    return cp_view_point(source->frame, point);
}

static int32_t line_radius(const CpViewSource *source, int32_t width)
{
    int32_t radius = cp_view_length(source->frame, width) / 2;
    return radius < MIN_RADIUS ? MIN_RADIUS : radius;
}

/* Draw a rectangle with its corners. Each corner has two points on the sides
 * of the rectangle and, if it is round, a circle between them. */
static void draw_block(CpCanvas *canvas, const CpViewSource *source,
                       const Block *block, const Placement *placement)
{
    static const int32_t right[CORNERS] = {-1, 1, 1, -1};
    static const int32_t down[CORNERS] = {-1, -1, 1, 1};
    static const uint32_t names[CORNERS] = {
        CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
        CP_BOARD_CHAMFER_BOTTOM_RIGHT, CP_BOARD_CHAMFER_BOTTOM_LEFT
    };
    CpCanvasPoint outline[BLOCK_POINTS];
    int32_t radius = cp_view_length(source->frame, block->radius);
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        bool cut = (bool)((block->cut_corners & names[i]) != 0U);
        int32_t size = cut ? block->cut : block->radius;
        CpBoardPoint side = {right[i] * block->half_width,
                             down[i] * (block->half_height - size)};
        CpBoardPoint end = {right[i] * (block->half_width - size),
                            down[i] * block->half_height};
        CpBoardPoint inner = {end.x, side.y};
        bool side_first = (bool)(i % 2U == 0U);
        outline[2U * i] = placed(source, placement, side_first ? side : end);
        outline[(2U * i) + 1U] = placed(source, placement, side_first ? end : side);
        if (!cut && size > 0) {
            (void)cp_canvas_circle(canvas, placed(source, placement, inner), radius);
        }
    }
    for (size_t i = 0U; i < (size_t)BLOCK_POINTS; ++i) {
        (void)cp_canvas_edge(canvas, outline[i], outline[(i + 1U) % (size_t)BLOCK_POINTS]);
    }
    cp_canvas_polygon_close(canvas);
}

static int32_t short_side(CpBoardPoint size)
{
    return size.x < size.y ? size.x : size.y;
}

/* A part of the short side of a pad. ratio is from 0 to 0.5 in KiCad. */
static int32_t part_of(const CpBoardCopper *copper, double ratio)
{
    double limit = ratio > 0.5 ? 0.5 : ratio;
    return limit > 0.0 ? (int32_t)((double)short_side(copper->size) * limit) : 0;
}

static void draw_oval(CpCanvas *canvas, const CpViewSource *source,
                      CpBoardPoint size, const Placement *placement)
{
    int32_t small = short_side(size);
    CpBoardPoint from = {(size.x - small) / 2, (size.y - small) / 2};
    CpBoardPoint to = {-from.x, -from.y};
    (void)cp_canvas_line(canvas, placed(source, placement, from),
                         placed(source, placement, to),
                         cp_view_length(source->frame, small) / 2);
}

static void draw_trapezoid(CpCanvas *canvas, const CpViewSource *source,
                           const CpBoardCopper *copper, const Placement *placement)
{
    int32_t x = copper->size.x / 2;
    int32_t y = copper->size.y / 2;
    int32_t dx = copper->delta.x / 2;
    int32_t dy = copper->delta.y / 2;
    const CpBoardPoint corners[CORNERS] = {
        {limited(-(int64_t)x - dy), limited((int64_t)y + dx)},
        {limited((int64_t)x + dy), limited((int64_t)y - dx)},
        {limited((int64_t)x - dy), limited(-(int64_t)y + dx)},
        {limited(-(int64_t)x + dy), limited(-(int64_t)y - dx)}
    };
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        (void)cp_canvas_edge(canvas, placed(source, placement, corners[i]),
                             placed(source, placement, corners[(i + 1U) % (size_t)CORNERS]));
    }
    cp_canvas_polygon_close(canvas);
}

void cp_view_draw_copper(CpCanvas *canvas, const CpViewSource *source,
                         const CpBoardCopper *copper, double angle)
{
    const Placement placement = {copper->center, angle};
    CpBoardOutline outline = copper->outline == CP_BOARD_OUTLINE_CUSTOM
        ? copper->anchor : copper->outline;
    Block block = {copper->size.x / 2, copper->size.y / 2, 0, 0, 0U};
    if (!cp_view_touches(source->frame, copper->box) || copper->size.x < 0
        || copper->size.y < 0) {
        return;
    }
    if (outline == CP_BOARD_OUTLINE_CIRCLE) {
        (void)cp_canvas_circle(canvas, placed(source, &placement, (CpBoardPoint){0, 0}),
                               cp_view_length(source->frame, copper->size.x) / 2);
    } else if (outline == CP_BOARD_OUTLINE_OVAL) {
        draw_oval(canvas, source, copper->size, &placement);
    } else if (outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        draw_trapezoid(canvas, source, copper, &placement);
    } else {
        block.radius = outline == CP_BOARD_OUTLINE_ROUNDRECT
            ? part_of(copper, copper->round_ratio) : 0;
        block.cut = part_of(copper, copper->chamfer_ratio);
        block.cut_corners = block.cut > 0 ? copper->chamfer : 0U;
        draw_block(canvas, source, &block, &placement);
    }
    for (uint32_t i = 0U; copper->outline == CP_BOARD_OUTLINE_CUSTOM
             && i < copper->primitive_count; ++i) {
        cp_view_draw_shape(canvas, source,
                           &source->index->shapes[copper->first_primitive + i]);
    }
}

void cp_view_draw_track(CpCanvas *canvas, const CpViewSource *source,
                        const CpBoardSegment *track)
{
    int32_t radius = line_radius(source, track->width);
    const CpCanvasPoint points[3] = {
        cp_view_point(source->frame, track->start),
        cp_view_point(source->frame, track->mid),
        cp_view_point(source->frame, track->end)
    };
    if (track->arc) {
        (void)cp_canvas_arc(canvas, points, radius);
    } else {
        (void)cp_canvas_line(canvas, points[0], points[2], radius);
    }
}

/* Walk along a closed line. radius is negative for the edges of an area. */
static void draw_path(CpCanvas *canvas, const CpViewSource *source, const Path *path,
                      int32_t radius)
{
    uint32_t arc = 0U;
    for (uint32_t i = 0U; i < path->point_count; ++i) {
        CpCanvasPoint points[3];
        bool is_arc = (bool)(arc < path->arc_count && path->arcs[arc] == i
                             && i + 2U < path->point_count);
        for (uint32_t k = 0U; k < 3U; ++k) {
            points[k] = cp_view_point(source->frame,
                                      path->points[(i + k) % path->point_count]);
        }
        if (is_arc && radius < 0) {
            (void)cp_canvas_edge_arc(canvas, points);
        } else if (is_arc) {
            (void)cp_canvas_arc(canvas, points, radius);
        } else if (radius < 0) {
            (void)cp_canvas_edge(canvas, points[0], points[1]);
        } else {
            (void)cp_canvas_line(canvas, points[0], points[1], radius);
        }
        arc += is_arc ? 1U : 0U;
        i += is_arc ? 1U : 0U;
    }
}

static Path polygon_path(const CpBoardIndex *index, const CpBoardPolygon *polygon)
{
    Path path = {index->points + polygon->first_point,
                 polygon->arc_count > 0U ? index->arcs + polygon->first_arc : NULL,
                 polygon->point_count, polygon->arc_count};
    return path;
}

void cp_view_draw_area(CpCanvas *canvas, const CpViewSource *source,
                       const CpBoardPolygon *polygon)
{
    Path path = polygon_path(source->index, polygon);
    draw_path(canvas, source, &path, -1);
    cp_canvas_polygon_close(canvas);
}

void cp_view_draw_outline(CpCanvas *canvas, const CpViewSource *source,
                          const CpBoardPolygon *polygon)
{
    Path path = polygon_path(source->index, polygon);
    draw_path(canvas, source, &path, MIN_RADIUS);
}

/* A cubic curve through four control points, as short lines. The weights are
 * whole numbers with the sum CURVE_STEPS to the power of 3. */
static void draw_curve(CpCanvas *canvas, const CpCanvasPoint control[4], int32_t radius)
{
    const int64_t whole = (int64_t)CURVE_STEPS * CURVE_STEPS * CURVE_STEPS;
    CpCanvasPoint last = control[0];
    for (int64_t t = 1; t <= CURVE_STEPS; ++t) {
        int64_t s = CURVE_STEPS - t;
        const int64_t weights[4] = {s * s * s, 3 * s * s * t, 3 * s * t * t, t * t * t};
        int64_t x = 0;
        int64_t y = 0;
        for (size_t i = 0U; i < 4U; ++i) {
            x += weights[i] * control[i].x;
            y += weights[i] * control[i].y;
        }
        CpCanvasPoint next = {(int32_t)(x / whole), (int32_t)(y / whole)};
        (void)cp_canvas_line(canvas, last, next, radius);
        last = next;
    }
}

/* The length of a vector, with operations that IEEE 754 defines exactly. The
 * first estimate is at most 1.5 times the result, so eight steps are enough. */
static double length_of(double x, double y)
{
    double xx = x * x;
    double yy = y * y;
    double squared = xx + yy;
    double length = (x < 0.0 ? -x : x) + (y < 0.0 ? -y : y);
    for (unsigned int step = 0U; step < 8U && length > 0.0; ++step) {
        double quotient = squared / length;
        double sum = length + quotient;
        length = sum / 2.0;
    }
    return length;
}

static void draw_circle_shape(CpCanvas *canvas, const CpViewSource *source,
                              const CpBoardPoint *points, const CpBoardShape *shape)
{
    int32_t half = line_radius(source, shape->width);
    double length = length_of((double)points[0].x - (double)points[1].x,
                              (double)points[0].y - (double)points[1].y);
    int32_t radius = cp_view_length(source->frame, (int64_t)length);
    CpCanvasPoint center = cp_view_point(source->frame, points[0]);
    if (shape->fill == CP_BOARD_FILL_SOLID) {
        half = shape->width > 0 ? half : 0;
        (void)cp_canvas_circle(canvas, center, radius + half);
    } else {
        (void)cp_canvas_ring(canvas, center, radius > half ? radius - half : 0,
                             radius + half);
    }
}

/* A point on the line from one point to another, at a distance from the
 * first. */
static CpCanvasPoint toward(CpCanvasPoint from, CpCanvasPoint to, int32_t distance_units)
{
    double x = (double)to.x - (double)from.x;
    double y = (double)to.y - (double)from.y;
    double length = length_of(x, y);
    CpCanvasPoint result = from;
    if (length > 0.0) {
        double scale = (double)distance_units / length;
        double dx = x * scale;
        double dy = y * scale;
        result.x += (int32_t)dx;
        result.y += (int32_t)dy;
    }
    return result;
}

/* The arc of a round corner: its start, middle and end. */
static void round_corner(const CpCanvasPoint around[3], int32_t radius, CpCanvasPoint arc[3])
{
    arc[0] = toward(around[1], around[0], radius);
    arc[2] = toward(around[1], around[2], radius);
    CpCanvasPoint center = {arc[0].x + (arc[2].x - around[1].x),
                            arc[0].y + (arc[2].y - around[1].y)};
    arc[1] = toward(center, around[1], radius);
}

/* A rectangle or a rectangle with round corners. */
static void draw_rect_shape(CpCanvas *canvas, const CpViewSource *source,
                            const CpBoardPoint *corners, const CpBoardShape *shape)
{
    CpCanvasPoint points[CORNERS];
    CpCanvasPoint arcs[CORNERS][3];
    int32_t radius = cp_view_length(source->frame, shape->corner_radius);
    int32_t line = line_radius(source, shape->width);
    bool solid = (bool)(shape->fill == CP_BOARD_FILL_SOLID);
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        points[i] = cp_view_point(source->frame, corners[i]);
    }
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        const CpCanvasPoint around[3] = {
            points[(i + 3U) % (size_t)CORNERS], points[i], points[(i + 1U) % (size_t)CORNERS]
        };
        round_corner(around, radius, arcs[i]);
    }
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        CpCanvasPoint next = arcs[(i + 1U) % (size_t)CORNERS][0];
        if (solid) {
            (void)cp_canvas_edge_arc(canvas, arcs[i]);
            (void)cp_canvas_edge(canvas, arcs[i][2], next);
        }
    }
    cp_canvas_polygon_close(canvas);
    for (size_t i = 0U; i < (size_t)CORNERS && (!solid || shape->width > 0); ++i) {
        CpCanvasPoint next = arcs[(i + 1U) % (size_t)CORNERS][0];
        if (radius > 0) {
            (void)cp_canvas_arc(canvas, arcs[i], line);
        }
        (void)cp_canvas_line(canvas, arcs[i][2], next, line);
    }
}

static void draw_polygon_shape(CpCanvas *canvas, const CpViewSource *source,
                               const CpBoardShape *shape)
{
    const CpBoardIndex *index = source->index;
    const Path path = {index->points + shape->first_point,
                       shape->arc_count > 0U ? index->arcs + shape->first_arc : NULL,
                       shape->point_count, shape->arc_count};
    bool solid = (bool)(shape->fill == CP_BOARD_FILL_SOLID);
    if (solid) {
        draw_path(canvas, source, &path, -1);
        cp_canvas_polygon_close(canvas);
    }
    if (!solid || shape->width > 0) {
        draw_path(canvas, source, &path, line_radius(source, shape->width));
    }
}

void cp_view_draw_shape(CpCanvas *canvas, const CpViewSource *source,
                        const CpBoardShape *shape)
{
    static const uint32_t needed[6] = {2U, 3U, 2U, 4U, 4U, 2U};
    const CpBoardPoint *points = source->index->points + shape->first_point;
    int32_t radius = line_radius(source, shape->width);
    CpCanvasPoint placed_points[4] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    if ((size_t)shape->kind >= 6U || shape->point_count < needed[(size_t)shape->kind]) {
        return;
    }
    for (uint32_t i = 0U; i < 4U && i < shape->point_count; ++i) {
        placed_points[i] = cp_view_point(source->frame, points[i]);
    }
    if (shape->kind == CP_BOARD_SHAPE_LINE) {
        (void)cp_canvas_line(canvas, placed_points[0], placed_points[1], radius);
    } else if (shape->kind == CP_BOARD_SHAPE_ARC) {
        (void)cp_canvas_arc(canvas, placed_points, radius);
    } else if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        draw_circle_shape(canvas, source, points, shape);
    } else if (shape->kind == CP_BOARD_SHAPE_RECT) {
        draw_rect_shape(canvas, source, points, shape);
    } else if (shape->kind == CP_BOARD_SHAPE_CURVE) {
        draw_curve(canvas, placed_points, radius);
    } else {
        draw_polygon_shape(canvas, source, shape);
    }
}

void cp_view_draw_pad_hole(CpCanvas *canvas, const CpViewSource *source,
                           const CpBoardPad *pad, int32_t grow)
{
    const Placement placement = {pad->position, pad->angle};
    int32_t small = short_side(pad->drill);
    if (pad->drill.x <= 0) {
        return;
    }
    if (!pad->drill_oval || small <= 0) {
        small = pad->drill.x;
    }
    CpBoardPoint from = {(pad->drill.x - small) / 2, 0};
    if (pad->drill_oval) {
        from.y = (pad->drill.y - small) / 2;
    }
    CpBoardPoint to = {-from.x, -from.y};
    (void)cp_canvas_line(canvas, placed(source, &placement, from),
                         placed(source, &placement, to),
                         (cp_view_length(source->frame, small) / 2) + grow);
}

void cp_view_draw_via_hole(CpCanvas *canvas, const CpViewSource *source,
                           const CpBoardVia *via)
{
    if (via->drill > 0) {
        (void)cp_canvas_circle(canvas, cp_view_point(source->frame, via->position),
                               cp_view_length(source->frame, via->drill) / 2);
    }
}
