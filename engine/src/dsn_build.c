#include "dsn_build.h"

#include <math.h>

enum {
    /* The numbers of straight parts of a curve. */
    CURVE_PARTS = 128,
    CURVE_PARTS_MAX = 1024
};

static const double PI = 3.14159265358979323846;

/* A larger circle is a straight line on a board. */
static const double MAX_RADIUS = 1.0e14;

size_t cp_dsn_record_size(CpDsnListKind kind)
{
    static const size_t sizes[CP_DSN_LIST_COUNT] = {
        sizeof(CpBoardPoint), sizeof(CpDsnCopper), sizeof(CpDsnPad),
        sizeof(CpDsnComponent), sizeof(CpDsnWire), sizeof(CpDsnVia),
        sizeof(CpDsnKeepout), sizeof(CpDsnContour), sizeof(CpDsnPlane),
        sizeof(CpBoardBox)
    };
    return sizes[kind];
}

void cp_dsn_put(CpDsnBuild *build, CpDsnListKind kind, const void *record)
{
    CpDsnList *list = &build->lists[kind];
    size_t size = cp_dsn_record_size(kind);
    const unsigned char *from = record;
    unsigned char *to = list->bytes;
    if (to != NULL && list->count < list->capacity) {
        to = &to[(size_t)list->count * size];
        for (size_t i = 0U; i < size; ++i) {
            to[i] = from[i];
        }
        if (build->sources[kind] != NULL) {
            build->sources[kind][list->count] = build->source;
        }
    }
    list->count++;
}

/* ---- Lines with arcs --------------------------------------------------- */

void cp_dsn_path_start(CpDsnBuild *build, CpBoardPoint point)
{
    build->path.first = build->lists[CP_DSN_LIST_POINTS].count;
    build->path.count = 1U;
    build->path.start = point;
    build->path.last = point;
    cp_dsn_put(build, CP_DSN_LIST_POINTS, &point);
}

void cp_dsn_path_line(CpDsnBuild *build, CpBoardPoint point)
{
    if (point.x != build->path.last.x || point.y != build->path.last.y) {
        build->path.count++;
        build->path.last = point;
        cp_dsn_put(build, CP_DSN_LIST_POINTS, &point);
    }
}

typedef struct {
    double x;
    double y;
    double radius;
    double start;
    double sweep;
} Circle;

/* Find the circle through three points. Return false for a straight line. */
static bool find_circle(const CpBoardPoint arc[3], Circle *circle)
{
    double bx = (double)arc[1].x - (double)arc[0].x;
    double by = (double)arc[1].y - (double)arc[0].y;
    double cx = (double)arc[2].x - (double)arc[0].x;
    double cy = (double)arc[2].y - (double)arc[0].y;
    double twice = 2.0 * (bx * cy - by * cx);
    double b_square = bx * bx + by * by;
    double c_square = cx * cx + cy * cy;
    double x = 0.0;
    double y = 0.0;
    if (arc[0].x == arc[2].x && arc[0].y == arc[2].y) {
        /* For KiCad, equal ends are a complete circle. The middle point is on its other side. */
        const Circle complete = {(double)arc[0].x + bx / 2.0, (double)arc[0].y + by / 2.0,
                                 sqrt(b_square) / 2.0, atan2(-by, -bx), 2.0 * PI};
        *circle = complete;
        return (bool)(b_square > 0.0);
    }
    if (fabs(twice) < 1.0) {
        return false;
    }
    x = (cy * b_square - by * c_square) / twice;
    y = (bx * c_square - cx * b_square) / twice;
    circle->radius = sqrt(x * x + y * y);
    if (circle->radius > MAX_RADIUS) {
        return false;
    }
    circle->x = (double)arc[0].x + x;
    circle->y = (double)arc[0].y + y;
    circle->start = atan2(-y, -x);
    circle->sweep = atan2(cy - y, cx - x) - circle->start;
    /* The sign of the area gives the direction over the middle point. */
    if (twice > 0.0 && circle->sweep < 0.0) {
        circle->sweep += 2.0 * PI;
    } else if (twice < 0.0 && circle->sweep > 0.0) {
        circle->sweep -= 2.0 * PI;
    }
    return true;
}

/* The number of straight parts for an arc. */
static uint32_t arc_parts(const Circle *circle)
{
    double step = 2.0 * sqrt(2.0 * (double)CP_DSN_ARC_ERROR_NM
                             / (circle->radius + (double)CP_DSN_ARC_ERROR_NM));
    double parts = ceil(fabs(circle->sweep) / step);
    if (parts > (double)CP_DSN_ARC_PARTS) {
        return CP_DSN_ARC_PARTS;
    }
    return parts > 1.0 ? (uint32_t)parts : 1U;
}

bool cp_dsn_refuse(const CpDsnBuild *build, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(build->error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Correct the board, or route this board without the external router.");
    return false;
}

bool cp_dsn_spend(CpDsnBuild *build, uint64_t steps)
{
    bool enough = (bool)(steps < build->steps);
    build->steps = enough ? build->steps - steps : 0U;
    return enough;
}

bool cp_dsn_too_complex(const CpDsnBuild *build)
{
    return cp_dsn_refuse(build, "limit_exceeded",
                         "The board or its net classes are too complex for the router job.");
}

int32_t cp_dsn_net_clearance(const CpDsnBuild *build, uint32_t net)
{
    const int32_t clearance =
        build->rules[net < build->index->net_count ? net : build->index->net_count].clearance;
    return clearance > (int32_t)CP_DSN_GRID_NM ? clearance : (int32_t)CP_DSN_GRID_NM;
}

CpBoardLayerSet cp_dsn_all_layers(const CpDsnBuild *build)
{
    CpBoardLayerSet all = {{((uint64_t)1U << build->index->copper_count) - 1U, 0U}};
    return all;
}

CpBoardLayerSet cp_dsn_copper_layers(const CpDsnBuild *build, CpBoardLayerSet layers)
{
    CpBoardLayerSet result = cp_dsn_all_layers(build);
    result.bits[0] &= layers.bits[0];
    return result;
}

const CpBoardPoint *cp_dsn_points(const CpDsnBuild *build)
{
    return build->lists[CP_DSN_LIST_POINTS].bytes;
}

int32_t cp_dsn_whole(double value)
{
    if (value >= (double)INT32_MAX) {
        return INT32_MAX;
    }
    return value <= (double)INT32_MIN ? INT32_MIN : (int32_t)floor(value + 0.5);
}

static void note_error(CpDsnBuild *build, int32_t error)
{
    build->path_error = error > build->path_error ? error : build->path_error;
}

void cp_dsn_path_arc(CpDsnBuild *build, const CpBoardPoint arc[3])
{
    Circle circle;
    note_error(build, (int32_t)CP_DSN_ARC_ERROR_NM);
    cp_dsn_path_line(build, arc[0]);
    /* A job with so many points is refused, so make no more of them. */
    bool full = (bool)(build->lists[CP_DSN_LIST_POINTS].count > (uint32_t)CP_DSN_DRAFT_POINTS);
    if (!full && find_circle(arc, &circle)) {
        uint32_t parts = arc_parts(&circle);
        for (uint32_t i = 1U; i < parts; ++i) {
            double angle = circle.start + circle.sweep * ((double)i / (double)parts);
            CpBoardPoint point = {cp_dsn_whole(circle.x + circle.radius * cos(angle)),
                                  cp_dsn_whole(circle.y + circle.radius * sin(angle))};
            cp_dsn_path_line(build, point);
        }
    } else {
        cp_dsn_path_line(build, arc[1]);
    }
    cp_dsn_path_line(build, arc[2]);
}

/* The size of the second difference of three control points. */
static double bend_of(const CpBoardPoint points[3])
{
    return hypot((double)points[0].x - 2.0 * (double)points[1].x + (double)points[2].x,
                 (double)points[0].y - 2.0 * (double)points[1].y + (double)points[2].y);
}

/* The number of straight parts for a curve. The second derivative is at most 6 times the bend, and a
 * line is at most an eighth of it, divided by the square of the number, from the curve. */
static int64_t curve_parts(const CpBoardPoint points[4])
{
    const double first = bend_of(&points[0]);
    const double second = bend_of(&points[1]);
    const double bend = first > second ? first : second;
    const double wanted = ceil(sqrt(0.75 * bend / (double)CP_DSN_ARC_ERROR_NM));
    if (wanted >= (double)CURVE_PARTS_MAX) {
        return (int64_t)CURVE_PARTS_MAX;
    }
    return wanted > (double)CURVE_PARTS ? (int64_t)wanted : (int64_t)CURVE_PARTS;
}

/* A curve with four control points. The weights are whole numbers. KiCad uses other points for its
 * lines, so its copper can be on each side of these. */
void cp_dsn_path_curve(CpDsnBuild *build, const CpBoardPoint points[4])
{
    const int64_t parts = curve_parts(points);
    const int64_t total = parts * parts * parts;
    note_error(build, build->curve_error + (int32_t)CP_DSN_ARC_ERROR_NM);
    cp_dsn_path_line(build, points[0]);
    for (int64_t t = 1; t <= parts; ++t) {
        int64_t s = parts - t;
        const int64_t weights[4] = {s * s * s, 3 * s * s * t, 3 * s * t * t, t * t * t};
        int64_t x = 0;
        int64_t y = 0;
        for (size_t i = 0U; i < 4U; ++i) {
            x += weights[i] * points[i].x;
            y += weights[i] * points[i].y;
        }
        CpBoardPoint next = {(int32_t)(x / total), (int32_t)(y / total)};
        cp_dsn_path_line(build, next);
    }
}

void cp_dsn_path_end(CpDsnBuild *build)
{
    CpDsnPath *path = &build->path;
    CpDsnList *list = &build->lists[CP_DSN_LIST_POINTS];
    if (path->count > 1U) {
        path->last = path->start;
        list->count--;
        cp_dsn_put(build, CP_DSN_LIST_POINTS, &path->start);
    }
}

void cp_dsn_path_closed(CpDsnBuild *build, const CpBoardPoint *points, uint32_t count,
                        const uint32_t *arcs, uint32_t arc_count)
{
    uint32_t arc = 0U;
    cp_dsn_path_start(build, points[0]);
    if (arc_count > 0U) {
        note_error(build, (int32_t)CP_DSN_POLYGON_ARC_ERROR_NM);
    }
    for (uint32_t i = 0U; i < count; ++i) {
        if (arc < arc_count && arcs[arc] == i && i + 2U < count) {
            cp_dsn_path_arc(build, &points[i]);
            arc++;
            i++;
        } else {
            cp_dsn_path_line(build, points[i]);
        }
    }
    cp_dsn_path_line(build, points[0]);
}

uint32_t cp_dsn_path_corners(const CpDsnBuild *build)
{
    const CpDsnPath *path = &build->path;
    bool closed = (bool)(path->count > 1U && path->start.x == path->last.x
                         && path->start.y == path->last.y);
    return path->count - (closed ? 1U : 0U);
}

/* ---- Shapes ------------------------------------------------------------ */

void cp_dsn_shape(CpDsnBuild *build, uint32_t first, uint32_t count, int32_t width) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool filled = (bool)(width == 0);
    int32_t used = width < (int32_t)CP_DSN_MIN_WIDTH_NM ? (int32_t)CP_DSN_MIN_WIDTH_NM : width;
    CpDsnShape shape = {first, count, filled ? 0 : used, filled};
    if (build->target == CP_DSN_TARGET_PAD) {
        CpDsnCopper copper = {build->layers, shape, build->hole_only};
        cp_dsn_put(build, CP_DSN_LIST_COPPER, &copper);
    } else {
        CpDsnKeepout area = {build->layers, shape, true, true, build->area_clearance, 0,
                             false, build->area_net, build->area_span};
        cp_dsn_put(build, CP_DSN_LIST_KEEPOUTS, &area);
    }
}

void cp_dsn_path_area(CpDsnBuild *build)
{
    uint32_t corners = cp_dsn_path_corners(build);
    if (corners >= 3U) {
        cp_dsn_shape(build, build->path.first, corners, 0);
    }
}

void cp_dsn_path_lines(CpDsnBuild *build, int32_t width)
{
    const CpDsnPath path = build->path;
    int32_t used = width > (int32_t)CP_DSN_MIN_WIDTH_NM ? width : (int32_t)CP_DSN_MIN_WIDTH_NM;
    for (uint32_t i = 0U; i + 1U < path.count; ++i) {
        cp_dsn_shape(build, path.first + i, 2U, used);
    }
    if (path.count == 1U) {
        cp_dsn_shape(build, path.first, 1U, used);
    }
}
