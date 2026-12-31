#include "dsn_build.h"

#include <math.h>
#include "view_touch.h"

/* The outlines of pads and graphic shapes for the router. */

enum {
    CORNERS = 4,
    MAX_CORNER_PARTS = 8,
    /* The largest distance between a round corner and its straight parts. The
     * parts are outside the corner, so that no track comes too near. */
    CORNER_ERROR_NM = 5000
};

static const double HALF_PI = 1.57079632679489661923;

/* The place of a pad outline on the board. */
typedef struct {
    CpBoardPoint center;
    double angle;
} Place;

static CpBoardPoint placed(const Place *place, CpBoardPoint point)
{
    CpBoardPoint turned = cp_board_rotate(point, place->angle);
    CpBoardPoint result = {cp_dsn_whole((double)place->center.x + (double)turned.x),
                           cp_dsn_whole((double)place->center.y + (double)turned.y)};
    return result;
}

/* Add a corner of a pad. The first one starts the outline. */
static void add_corner(CpDsnBuild *build, const Place *place, CpBoardPoint point,
                       bool first)
{
    if (first) {
        cp_dsn_path_start(build, placed(place, point));
    } else {
        cp_dsn_path_line(build, placed(place, point));
    }
}

static uint32_t corner_parts(int32_t radius)
{
    uint32_t parts = 1U;
    while (parts < (uint32_t)MAX_CORNER_PARTS
           && (double)radius * (1.0 / cos(HALF_PI / (2.0 * (double)parts)) - 1.0)
                  > (double)CORNER_ERROR_NM) {
        parts++;
    }
    return parts;
}

/* Add a round corner. quarter 0 is at the right and down, and then clockwise on
 * the screen. */
static void add_round(CpDsnBuild *build, const Place *place, CpBoardPoint inner,
                      int32_t radius, uint32_t quarter) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t parts = corner_parts(radius);
    double step = HALF_PI / (double)parts;
    double reach = (double)radius / cos(step / 2.0);
    for (uint32_t i = 0U; i < parts; ++i) {
        double angle = (double)quarter * HALF_PI + ((double)i + 0.5) * step;
        CpBoardPoint point = {cp_dsn_whole((double)inner.x + reach * cos(angle)),
                              cp_dsn_whole((double)inner.y + reach * sin(angle))};
        add_corner(build, place, point, (bool)(quarter == 0U && i == 0U));
    }
}

/* A rectangle where each corner is sharp, round or cut. */
static void add_block(CpDsnBuild *build, const Place *place, const CpBoardCopper *copper,
                      bool round)
{
    static const int32_t right[CORNERS] = {1, -1, -1, 1};
    static const int32_t down[CORNERS] = {1, 1, -1, -1};
    static const uint32_t names[CORNERS] = {
        CP_BOARD_CHAMFER_BOTTOM_RIGHT, CP_BOARD_CHAMFER_BOTTOM_LEFT,
        CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT
    };
    CpBoardPoint half = {copper->size.x / 2, copper->size.y / 2};
    int32_t radius = round ? cp_view_corner(copper, copper->round_ratio) : 0;
    int32_t cut = cp_view_corner(copper, copper->chamfer_ratio);
    for (uint32_t i = 0U; i < (uint32_t)CORNERS; ++i) {
        bool is_cut = (bool)(cut > 0 && (copper->chamfer & names[i]) != 0U);
        CpBoardPoint side = {right[i] * half.x, down[i] * (half.y - cut)};
        CpBoardPoint end = {right[i] * (half.x - cut), down[i] * half.y};
        if (is_cut) {
            add_corner(build, place, i % 2U == 0U ? side : end, (bool)(i == 0U));
            add_corner(build, place, i % 2U == 0U ? end : side, false);
        } else {
            CpBoardPoint inner = {right[i] * (half.x - radius), down[i] * (half.y - radius)};
            add_round(build, place, inner, radius, i);
        }
    }
    cp_dsn_path_area(build);
}

static void add_oval(CpDsnBuild *build, const Place *place, CpBoardPoint size)
{
    int32_t small = size.x < size.y ? size.x : size.y;
    CpBoardPoint from = {(size.x - small) / 2, (size.y - small) / 2};
    CpBoardPoint to = {-from.x, -from.y};
    cp_dsn_path_start(build, placed(place, from));
    cp_dsn_path_line(build, placed(place, to));
    cp_dsn_path_lines(build, small);
}

static void add_trapezoid(CpDsnBuild *build, const Place *place,
                          const CpBoardCopper *copper)
{
    CpBoardPoint corners[CORNERS];
    cp_view_trapezoid(copper, corners);
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        add_corner(build, place, corners[i], (bool)(i == 0U));
    }
    cp_dsn_path_area(build);
}

void cp_dsn_outline(CpDsnBuild *build, const CpBoardCopper *copper, double angle)
{
    const Place place = {copper->center, angle};
    bool custom = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM);
    CpBoardOutline outline = custom ? copper->anchor : copper->outline;
    if (copper->size.x <= 0 || copper->size.y <= 0) {
        return;
    }
    if (outline == CP_BOARD_OUTLINE_CIRCLE) {
        cp_dsn_path_start(build, copper->center);
        cp_dsn_path_lines(build, copper->size.x);
    } else if (outline == CP_BOARD_OUTLINE_OVAL) {
        add_oval(build, &place, copper->size);
    } else if (outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        add_trapezoid(build, &place, copper);
    } else {
        add_block(build, &place, copper, (bool)(outline == CP_BOARD_OUTLINE_ROUNDRECT));
    }
    /* KiCad draws the round corners of this form with lines inside it. With a large error of KiCad,
     * they are too far from the outline here. */
    build->has_curve = (bool)(build->has_curve
        || (copper->chamfer != 0U && build->curve_error > (int32_t)CP_DSN_OUTLINE_ERROR_NM / 2));
    for (uint32_t i = 0U; custom && i < copper->primitive_count; ++i) {
        cp_dsn_graphic(build, &build->index->shapes[copper->first_primitive + i]);
    }
}

/* ---- Graphic shapes ---------------------------------------------------- */

static void add_circle(CpDsnBuild *build, const CpBoardShape *shape,
                       const CpBoardPoint *points)
{
    double x = (double)points[1].x - (double)points[0].x;
    double y = (double)points[1].y - (double)points[0].y;
    double radius = sqrt(x * x + y * y);
    CpBoardPoint center = points[0];
    if (shape->fill == CP_BOARD_FILL_SOLID) {
        cp_dsn_path_start(build, center);
        cp_dsn_path_lines(build, cp_dsn_whole(2.0 * radius + (double)shape->width));
        return;
    }
    const CpBoardPoint arcs[5] = {
        {cp_dsn_whole((double)center.x + radius), center.y},
        {center.x, cp_dsn_whole((double)center.y + radius)},
        {cp_dsn_whole((double)center.x - radius), center.y},
        {center.x, cp_dsn_whole((double)center.y - radius)},
        {cp_dsn_whole((double)center.x + radius), center.y}
    };
    cp_dsn_path_start(build, arcs[0]);
    cp_dsn_path_arc(build, &arcs[0]);
    cp_dsn_path_arc(build, &arcs[2]);
}

/* The point on the line from a corner to the next one, at this distance. */
static CpBoardPoint toward(CpBoardPoint from, CpBoardPoint to, int32_t distance)
{
    double x = (double)to.x - (double)from.x;
    double y = (double)to.y - (double)from.y;
    double length = sqrt(x * x + y * y);
    double part = length > 0.0 ? (double)distance / length : 0.0;
    CpBoardPoint result = {cp_dsn_whole((double)from.x + x * part), cp_dsn_whole((double)from.y + y * part)};
    return result;
}

static void add_rectangle(CpDsnBuild *build, const CpBoardShape *shape,
                          const CpBoardPoint *points)
{
    CpBoardPoint start = {0, 0};
    if (shape->corner_radius > 0) {
        /* KiCad fills a polygon with the lines of the corners. */
        build->path_error = build->curve_error + (int32_t)CP_DSN_ARC_ERROR_NM;
    }
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        CpBoardPoint before = points[(i + 3U) % (size_t)CORNERS];
        CpBoardPoint after = points[(i + 1U) % (size_t)CORNERS];
        CpBoardPoint from = toward(points[i], before, shape->corner_radius);
        CpBoardPoint to = toward(points[i], after, shape->corner_radius);
        CpBoardPoint inner = {
            cp_dsn_whole((double)from.x + (double)to.x - (double)points[i].x),
            cp_dsn_whole((double)from.y + (double)to.y - (double)points[i].y)
        };
        const CpBoardPoint arc[3] = {from, toward(inner, points[i], shape->corner_radius), to};
        if (i == 0U) {
            start = from;
            cp_dsn_path_start(build, from);
        }
        if (shape->corner_radius > 0) {
            cp_dsn_path_arc(build, arc);
        } else {
            cp_dsn_path_line(build, points[i]);
        }
    }
    cp_dsn_path_line(build, start);
}

/* Make the path of a shape. Return false when the shape is complete already. */
static bool add_path(CpDsnBuild *build, const CpBoardShape *shape)
{
    const CpBoardIndex *index = build->index;
    const CpBoardPoint *points = &index->points[shape->first_point];
    switch (shape->kind) {
    case CP_BOARD_SHAPE_LINE:
        cp_dsn_path_start(build, points[0]);
        cp_dsn_path_line(build, points[1]);
        return true;
    case CP_BOARD_SHAPE_ARC:
        cp_dsn_path_start(build, points[0]);
        cp_dsn_path_arc(build, points);
        return true;
    case CP_BOARD_SHAPE_CIRCLE:
        add_circle(build, shape, points);
        return (bool)(shape->fill != CP_BOARD_FILL_SOLID);
    case CP_BOARD_SHAPE_RECT:
        add_rectangle(build, shape, points);
        return true;
    case CP_BOARD_SHAPE_CURVE:
        cp_dsn_path_start(build, points[0]);
        cp_dsn_path_curve(build, points);
        return true;
    case CP_BOARD_SHAPE_POLYGON:
    default:
        cp_dsn_path_closed(build, points, shape->point_count,
                           shape->arc_count > 0U ? &index->arcs[shape->first_arc] : NULL,
                           shape->arc_count);
        return true;
    }
}

/* KiCad gives no rectangle a corner radius of more than half of its short side. The
 * outline of such a rectangle in a changed file is not known. */
static bool has_bad_corners(const CpDsnBuild *build, const CpBoardShape *shape)
{
    const CpBoardPoint *points = &build->index->points[shape->first_point];
    if (shape->kind != CP_BOARD_SHAPE_RECT || shape->corner_radius <= 0
        || shape->point_count < (uint32_t)CORNERS) {
        return false;
    }
    double twice = 2.0 * (double)shape->corner_radius;
    double first = hypot((double)points[1].x - (double)points[0].x,
                         (double)points[1].y - (double)points[0].y);
    double second = hypot((double)points[2].x - (double)points[1].x,
                          (double)points[2].y - (double)points[1].y);
    /* The corners are rounded to whole nanometres. */
    return (bool)(twice > (first < second ? first : second) + 4.0);
}

bool cp_dsn_graphic_path(CpDsnBuild *build, const CpBoardShape *shape)
{
    static const uint32_t needed[] = {2U, 3U, 2U, 4U, 4U, 2U};
    return (bool)((size_t)shape->kind < sizeof needed / sizeof needed[0]
                  && shape->point_count >= needed[shape->kind]
                  && !has_bad_corners(build, shape) && add_path(build, shape));
}

static bool has_arc(const CpBoardShape *shape)
{
    if (shape->kind == CP_BOARD_SHAPE_RECT) {
        return (bool)(shape->corner_radius > 0);
    }
    return (bool)(shape->kind != CP_BOARD_SHAPE_LINE
                  && (shape->kind != CP_BOARD_SHAPE_POLYGON || shape->arc_count > 0U));
}

void cp_dsn_graphic(CpDsnBuild *build, const CpBoardShape *drawn)
{
    CpBoardShape shape = *drawn;
    if (has_bad_corners(build, drawn)) {
        /* Sharp corners contain every round corner. */
        shape.corner_radius = 0;
    }
    bool area = (bool)(shape.fill == CP_BOARD_FILL_SOLID
                       && (shape.kind == CP_BOARD_SHAPE_RECT
                           || shape.kind == CP_BOARD_SHAPE_POLYGON));
    build->has_curve = (bool)(build->has_curve || has_arc(&shape));
    build->path_error = 0;
    if (!cp_dsn_graphic_path(build, &shape)) {
        return;
    }
    if (area) {
        cp_dsn_path_area(build);
    }
    if (!area || shape.width > 0 || build->path_error > 0) {
        cp_dsn_path_lines(build, cp_dsn_whole((double)shape.width + 2.0 * (double)build->path_error));
    }
}
