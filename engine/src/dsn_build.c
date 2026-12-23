#include "dsn_build.h"
#include "board_number.h"

#include <math.h>
#include <string.h>

enum {
    CURVE_PARTS = 128
};

static const double PI = 3.14159265358979323846;

/* A larger circle is a straight line on a board. */
static const double MAX_RADIUS = 1.0e14;

size_t cp_dsn_record_size(CpDsnListKind kind)
{
    static const size_t sizes[CP_DSN_LIST_COUNT] = {
        sizeof(CpBoardPoint), sizeof(CpDsnCopper), sizeof(CpDsnPad),
        sizeof(CpDsnComponent), sizeof(CpDsnWire), sizeof(CpDsnVia),
        sizeof(CpDsnKeepout), sizeof(CpDsnContour), sizeof(CpDsnPlane)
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
    }
    list->count++;
}

/* ---- Values that the index does not have -------------------------------- */

/* Is the text at this place a clearance value? */
static bool clearance_at(const char *text, uint32_t at, uint32_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char word[] = "(clearance ";
    return (bool)(end - at > sizeof word && memcmp(&text[at], word, sizeof word - 1U) == 0);
}

/* Read the number up to the closing bracket. */
static bool read_clearance(const char *text, uint32_t at, uint32_t end, int32_t *clearance) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t first = at + (uint32_t)sizeof "(clearance " - 1U;
    uint32_t last = first;
    while (last < end && text[last] != ')') {
        ++last;
    }
    return cp_board_length_nm(&text[first], (size_t)last - first, clearance);
}

bool cp_dsn_own_clearance(const CpDsnBuild *build, const CpBoardSource *source,
                          int32_t *clearance)
{
    const char *text = build->index->text;
    uint32_t depth = 0U;
    bool quoted = false;
    for (uint32_t i = source->start; i < source->end; ++i) {
        if (quoted) {
            quoted = (bool)(text[i] != '"');
            i += text[i] == '\\' ? 1U : 0U;
        } else if (text[i] == '"') {
            quoted = true;
        } else if (text[i] == ')') {
            depth -= depth > 0U ? 1U : 0U;
        } else if (depth == 1U && clearance_at(text, i, source->end)) {
            return read_clearance(text, i, source->end, clearance);
        } else {
            depth += text[i] == '(' ? 1U : 0U;
        }
    }
    return false;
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

void cp_dsn_path_arc(CpDsnBuild *build, const CpBoardPoint arc[3])
{
    Circle circle;
    build->has_arcs = true;
    cp_dsn_path_line(build, arc[0]);
    if (find_circle(arc, &circle)) {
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

/* A curve with four control points. The weights are whole numbers. */
void cp_dsn_path_curve(CpDsnBuild *build, const CpBoardPoint points[4])
{
    const int64_t total = (int64_t)CURVE_PARTS * CURVE_PARTS * CURVE_PARTS;
    cp_dsn_path_line(build, points[0]);
    for (int64_t t = 1; t <= CURVE_PARTS; ++t) {
        int64_t s = CURVE_PARTS - t;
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
        CpDsnCopper copper = {build->layers, shape};
        cp_dsn_put(build, CP_DSN_LIST_COPPER, &copper);
    } else {
        CpDsnKeepout area = {build->layers, shape, true, true, build->area_clearance};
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
