#include "fab.h"
#include <math.h>
#include <stdlib.h>

enum {
    /* A macro has rounded points. */
    PAD_STEP_NM = 2000,
    /* KiCad writes a custom pad and a pad with cut corners as one polygon. Its
     * round parts are straight lines. */
    POLYGON_STEP_NM = 6000,
    /* The parts of one round corner between its measured points. */
    CORNER_PARTS = 4
};

#define PI 3.14159265358979323846

/* One pad of the board and one flash of a Gerber file. */
typedef struct {
    const CpFabWork *work;
    const CpBoardCopper *copper;
    double angle;
    uint32_t object;
} Pair;

typedef struct {
    double x;
    double y;
} Local;

/* The gap between the copper of the flash and a point of the board. It is
 * negative inside the copper. */
static double gap_at(const Pair *pair, CpBoardPoint point)
{
    CpGerberPoint at = cp_fab_to_gerber(pair->work->origin, point);
    CpGerberProbe probe = {at, at, 0};
    return cp_gerber_probe_gap(&pair->work->store, &probe, pair->object);
}

/* A point of the pad before its rotation, relative to its middle. */
static double local_gap(const Pair *pair, Local local)
{
    CpBoardPoint point = {(int32_t)lround(local.x), (int32_t)lround(local.y)};
    CpBoardPoint turned = cp_board_rotate(point, pair->angle);
    int64_t x = (int64_t)turned.x + pair->copper->center.x;
    int64_t y = (int64_t)turned.y + pair->copper->center.y;
    int64_t most = CP_GERBER_MAX_NM;
    if (x > most || x < -most || y > most || y < -most) {
        return (double)CP_GERBER_MAX_NM;
    }
    turned.x = (int32_t)x;
    turned.y = (int32_t)y;
    return gap_at(pair, turned);
}

static bool on_edge(const Pair *pair, Local local)
{
    double step = pair->copper->chamfer == 0U ? (double)PAD_STEP_NM : (double)POLYGON_STEP_NM;
    return (bool)(fabs(local_gap(pair, local)) <= step);
}

static double round_radius(const CpBoardCopper *copper)
{
    double least = fmin((double)copper->size.x, (double)copper->size.y);
    if (copper->outline == CP_BOARD_OUTLINE_CIRCLE || copper->outline == CP_BOARD_OUTLINE_OVAL) {
        return least / 2.0;
    }
    return copper->outline == CP_BOARD_OUTLINE_ROUNDRECT ? least * copper->round_ratio : 0.0;
}

/* The box of the pad on the board. The box in the index is larger for a turned
 * pad with round corners. */
static CpBoardBox pad_box(const Pair *pair)
{
    const CpBoardCopper *copper = pair->copper;
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM || copper->outline == CP_BOARD_OUTLINE_TRAPEZOID
        || copper->chamfer != 0U) {
        return copper->box;
    }
    int64_t most = CP_GERBER_MAX_NM;
    if (llabs(copper->center.x) > most || llabs(copper->center.y) > most) {
        return copper->box;
    }
    double turn = pair->angle * PI / 180.0;
    double across = fabs(cos(turn));
    double along = fabs(sin(turn));
    double radius = round_radius(copper);
    double width = (double)copper->size.x / 2.0 - radius;
    double height = (double)copper->size.y / 2.0 - radius;
    int64_t x = llround(width * across + height * along + radius);
    int64_t y = llround(width * along + height * across + radius);
    x = x < most ? x : most;
    y = y < most ? y : most;
    CpBoardBox box = {{copper->center.x - (int32_t)x, copper->center.y - (int32_t)y},
                      {copper->center.x + (int32_t)x, copper->center.y + (int32_t)y}};
    return box;
}

/* The boxes of the pad and of the flash are equal. For cut corners, the box of
 * the flash can be smaller. */
static bool same_box(const Pair *pair)
{
    const CpGerberStore *store = &pair->work->store;
    const CpGerberObject *flash = &store->objects[pair->object];
    const CpBoardBox box = pad_box(pair);
    CpBoardPoint origin = pair->work->origin;
    int64_t left = INT64_MAX;
    int64_t right = INT64_MIN;
    int64_t bottom = INT64_MAX;
    int64_t top = INT64_MIN;
    for (uint32_t s = 0U; s < flash->shapes; ++s) {
        const CpGerberShape *shape = &store->shapes[flash->shape + s];
        int64_t radius = shape->radius;
        left = shape->box.left - radius < left ? shape->box.left - radius : left;
        right = shape->box.right + radius > right ? shape->box.right + radius : right;
        bottom = shape->box.bottom - radius < bottom ? shape->box.bottom - radius : bottom;
        top = shape->box.top + radius > top ? shape->box.top + radius : top;
    }
    if (left > right) {
        return false;
    }
    const int64_t larger[4] = {box.min.x - (left + origin.x), right + origin.x - box.max.x,
                               box.min.y - (origin.y - top), origin.y - bottom - box.max.y};
    bool same = true;
    for (size_t i = 0U; i < 4U; ++i) {
        bool smaller = (bool)(pair->copper->chamfer == 0U && larger[i] < -(int64_t)PAD_STEP_NM);
        same = (bool)(same && !smaller && larger[i] <= (int64_t)PAD_STEP_NM);
    }
    return same;
}

/* One corner. sign.x and sign.y are -1 or 1 and say which one it is. */
static bool same_corner(const Pair *pair, Local sign, uint32_t name)
{
    const CpBoardCopper *copper = pair->copper;
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    double radius = round_radius(copper);
    bool cut = (bool)((copper->chamfer & name) != 0U);
    double chamfer = copper->chamfer_ratio * 2.0 * fmin(width, height);
    bool same = true;
    for (int i = 0; i <= (int)CORNER_PARTS && same; ++i) {
        double part = (double)i / (double)CORNER_PARTS;
        double turn = part * PI / 2.0;
        Local at = {width - radius + radius * cos(turn), height - radius + radius * sin(turn)};
        if (cut) {
            at.x = width - part * chamfer;
            at.y = height - (1.0 - part) * chamfer;
        }
        at.x *= sign.x;
        at.y *= sign.y;
        same = on_edge(pair, at);
    }
    return same;
}

/* A rectangle, also with round or cut corners, an oval or a circle. A point on
 * the edge of the pad must be on the edge of the flash. The edges are closed
 * lines, so equal edges are equal pads. */
static bool same_rectangle(const Pair *pair)
{
    static const Local signs[4] = {{-1.0, -1.0}, {1.0, -1.0}, {-1.0, 1.0}, {1.0, 1.0}};
    static const uint32_t names[4] = {CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
                                      CP_BOARD_CHAMFER_BOTTOM_LEFT, CP_BOARD_CHAMFER_BOTTOM_RIGHT};
    double width = (double)pair->copper->size.x / 2.0;
    double height = (double)pair->copper->size.y / 2.0;
    const Local middles[4] = {{width, 0.0}, {-width, 0.0}, {0.0, height}, {0.0, -height}};
    bool same = true;
    for (size_t i = 0U; i < 4U && same; ++i) {
        same = (bool)(on_edge(pair, middles[i]) && same_corner(pair, signs[i], names[i]));
    }
    return same;
}

static bool same_trapezoid(const Pair *pair)
{
    const CpBoardCopper *copper = pair->copper;
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    double x = (double)copper->delta.x / 2.0;
    double y = (double)copper->delta.y / 2.0;
    const Local corners[4] = {{-width - y, height + x}, {width + y, height - x},
                              {width - y, -height + x}, {-width + y, -height - x}};
    bool same = true;
    for (size_t i = 0U; i < 4U && same; ++i) {
        const Local *next = &corners[(i + 1U) % 4U];
        Local middle = {(corners[i].x + next->x) / 2.0, (corners[i].y + next->y) / 2.0};
        same = (bool)(on_edge(pair, corners[i]) && on_edge(pair, middle));
    }
    return same;
}

/* A custom pad: the box is the same, and each corner of the anchor and of the
 * primitives has copper. */
static bool same_custom(const Pair *pair)
{
    const CpBoardCopper *copper = pair->copper;
    const CpBoardIndex *board = &pair->work->board;
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    const Local middles[4] = {{width, 0.0}, {-width, 0.0}, {0.0, height}, {0.0, -height}};
    bool same = true;
    for (size_t i = 0U; i < 4U && same; ++i) {
        same = (bool)(local_gap(pair, middles[i]) <= (double)POLYGON_STEP_NM);
    }
    for (uint32_t i = 0U; i < copper->primitive_count && same; ++i) {
        const CpBoardShape *shape = &board->shapes[copper->first_primitive + i];
        /* The first point of a circle is its middle, and the inner points of a
         * curve are not on the curve. */
        uint32_t first = shape->kind == CP_BOARD_SHAPE_CIRCLE ? 1U : 0U;
        uint32_t step = shape->kind == CP_BOARD_SHAPE_CURVE ? 3U : 1U;
        for (uint32_t k = first; k < shape->point_count && same; k += step) {
            same = (bool)(gap_at(pair, board->points[shape->first_point + k])
                          <= (double)POLYGON_STEP_NM);
        }
    }
    return same;
}

bool cp_fab_same_pad(const CpFabWork *work, const CpBoardCopper *copper, double angle,
                     uint32_t object)
{
    Pair pair = {work, copper, angle, object};
    if (work->store.objects[object].kind != CP_GERBER_FLASH || !same_box(&pair)) {
        return false;
    }
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM) {
        return same_custom(&pair);
    }
    return copper->outline == CP_BOARD_OUTLINE_TRAPEZOID ? same_trapezoid(&pair)
        : same_rectangle(&pair);
}
