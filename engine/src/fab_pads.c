#include "fab.h"
#include <math.h>
#include <stdlib.h>

enum {
    /* A macro has rounded points. */
    PAD_STEP_NM = 2000,
    /* KiCad writes a custom pad and a pad with cut corners as one polygon. Its
     * round parts are straight lines. */
    POLYGON_STEP_NM = 6000,
    /* The measured points of one line of the edge. */
    EDGE_PARTS = 4,
    /* The measured points of the corners of a pad. */
    CORNER_POINTS = 12
};

#define PI 3.14159265358979323846

/* One pad of the board and one flash of a Gerber file. */
typedef struct {
    CpFabWork *work;
    const CpBoardCopper *copper;
    double angle;
    uint32_t object;
} Pair;

static const CpFabLocal corner_signs[4] = {{-1.0, -1.0}, {1.0, -1.0}, {-1.0, 1.0}, {1.0, 1.0}};
static const uint32_t corner_cuts[4] = {CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
                                        CP_BOARD_CHAMFER_BOTTOM_LEFT,
                                        CP_BOARD_CHAMFER_BOTTOM_RIGHT};

int32_t cp_fab_nm(double value)
{
    double most = (double)CP_GERBER_MAX_NM;
    return (int32_t)lround(fmin(fmax(value, -most), most));
}

/* The gap between the copper of the flash and a point of the board. It is
 * negative inside the copper. */
static double gap_at(const Pair *pair, CpBoardPoint point)
{
    CpGerberPoint at = cp_fab_to_gerber(pair->work->origin, point);
    CpGerberProbe probe = {at, at, 0};
    return cp_gerber_probe_gap(&pair->work->grid, &probe, pair->object);
}

/* A point of the pad before its rotation, relative to its middle. */
static double local_gap(const Pair *pair, CpFabLocal local)
{
    CpBoardPoint point = {cp_fab_nm(local.x), cp_fab_nm(local.y)};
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

/* A pad with a cut ratio is a polygon, also when no corner is cut. */
static double pad_step(const CpBoardCopper *copper)
{
    bool polygon = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM || copper->chamfer != 0U
                          || copper->chamfer_ratio > 0.0);
    return polygon ? (double)POLYGON_STEP_NM : (double)PAD_STEP_NM;
}

static double round_radius(const CpBoardCopper *copper)
{
    double least = fmin((double)copper->size.x, (double)copper->size.y);
    if (copper->outline == CP_BOARD_OUTLINE_CIRCLE || copper->outline == CP_BOARD_OUTLINE_OVAL) {
        return least / 2.0;
    }
    return copper->outline == CP_BOARD_OUTLINE_ROUNDRECT ? least * copper->round_ratio : 0.0;
}

/* One round spot of a pad before the rotation, relative to its middle. */
typedef struct {
    double x;
    double y;
    double radius;
} Spot;

typedef struct {
    double left;
    double right;
    double top;
    double bottom;
} Reach;

/* Make the box larger by a spot of the turned pad. */
static void reach_spot(Reach *reach, const Spot *spot, double turn)
{
    double x = spot->x * cos(turn) + spot->y * sin(turn);
    double y = spot->y * cos(turn) - spot->x * sin(turn);
    reach->left = fmin(reach->left, x - spot->radius);
    reach->right = fmax(reach->right, x + spot->radius);
    reach->top = fmin(reach->top, y - spot->radius);
    reach->bottom = fmax(reach->bottom, y + spot->radius);
}

/* The box of a pad with cut corners. A cut corner has two points, and each other
 * corner is round or has one point. */
static CpBoardBox cut_box(const CpBoardCopper *copper, double angle)
{
    double turn = angle * PI / 180.0;
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    double radius = round_radius(copper);
    double chamfer = copper->chamfer_ratio * 2.0 * fmin(width, height);
    Reach reach = {0.0, 0.0, 0.0, 0.0};
    for (size_t i = 0U; i < 4U; ++i) {
        bool cut = (bool)((copper->chamfer & corner_cuts[i]) != 0U);
        double x = corner_signs[i].x;
        double y = corner_signs[i].y;
        const Spot round = {x * (width - radius), y * (height - radius), radius};
        const Spot first = {x * (width - chamfer), y * height, 0.0};
        const Spot second = {x * width, y * (height - chamfer), 0.0};
        reach_spot(&reach, cut ? &first : &round, turn);
        reach_spot(&reach, cut ? &second : &round, turn);
    }
    double x = (double)copper->center.x;
    double y = (double)copper->center.y;
    CpBoardBox box = {{cp_fab_nm(x + reach.left), cp_fab_nm(y + reach.top)},
                      {cp_fab_nm(x + reach.right), cp_fab_nm(y + reach.bottom)}};
    return box;
}

/* The box of the pad on the board. The box in the index is larger for a turned
 * pad with round or cut corners. */
CpBoardBox cp_fab_pad_box(const CpBoardCopper *copper, double angle)
{
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM || copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        return copper->box;
    }
    if (copper->chamfer != 0U) {
        return cut_box(copper, angle);
    }
    int64_t most = CP_GERBER_MAX_NM;
    if (llabs(copper->center.x) > most || llabs(copper->center.y) > most) {
        return copper->box;
    }
    double turn = angle * PI / 180.0;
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

static void trapezoid_corners(const CpBoardCopper *copper, CpFabLocal corners[4])
{
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    double x = (double)copper->delta.x / 2.0;
    double y = (double)copper->delta.y / 2.0;
    const CpFabLocal points[4] = {{-width - y, height + x}, {width + y, height - x},
                                  {width - y, -height + x}, {-width + y, -height - x}};
    for (size_t i = 0U; i < 4U; ++i) {
        corners[i] = points[i];
    }
}

/* The gap between the edge of a pad and a point, relative to the middle of the
 * pad before its rotation. It is negative inside the pad. The sides are lines,
 * so the largest of the distances to them is the gap. */
static double trapezoid_gap(const CpBoardCopper *copper, CpFabLocal at)
{
    CpFabLocal corners[4];
    trapezoid_corners(copper, corners);
    double gap = -(double)CP_GERBER_MAX_NM;
    for (size_t i = 0U; i < 4U; ++i) {
        const CpFabLocal *a = &corners[i];
        const CpFabLocal *b = &corners[(i + 1U) % 4U];
        double length = hypot(b->x - a->x, b->y - a->y);
        double side = (b->x - a->x) * (at.y - a->y) - (b->y - a->y) * (at.x - a->x);
        gap = length > 0.0 ? fmax(gap, side / length) : gap;
    }
    return gap;
}

double cp_fab_pad_gap(const CpBoardCopper *copper, CpFabLocal at)
{
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    double radius = round_radius(copper);
    uint32_t left = at.y < 0.0 ? CP_BOARD_CHAMFER_TOP_LEFT : CP_BOARD_CHAMFER_BOTTOM_LEFT;
    uint32_t right = at.y < 0.0 ? CP_BOARD_CHAMFER_TOP_RIGHT : CP_BOARD_CHAMFER_BOTTOM_RIGHT;
    bool cut = (bool)((copper->chamfer & (at.x < 0.0 ? left : right)) != 0U);
    double x = fabs(at.x) - width;
    double y = fabs(at.y) - height;
    if (copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        return trapezoid_gap(copper, at);
    }
    if (cut) {
        double chamfer = copper->chamfer_ratio * 2.0 * fmin(width, height);
        return fmax(fmax(x, y), (x + y + chamfer) / sqrt(2.0));
    }
    if (x > -radius && y > -radius) {
        return hypot(x + radius, y + radius) - radius;
    }
    return fmax(x, y);
}

/* A point of the file, relative to the middle of the pad before its rotation. */
static CpFabLocal to_local(const Pair *pair, CpFabLocal at)
{
    double turn = pair->angle * PI / 180.0;
    double x = at.x + (double)pair->work->origin.x - (double)pair->copper->center.x;
    double y = (double)pair->work->origin.y - at.y - (double)pair->copper->center.y;
    CpFabLocal local = {x * cos(turn) - y * sin(turn), x * sin(turn) + y * cos(turn)};
    return local;
}

/* The gap at the middle of the pad: the largest one of its four quarters. */
static double middle_gap(const CpBoardCopper *copper)
{
    static const CpFabLocal quarters[4] = {{-0.001, -0.001}, {0.001, -0.001}, {-0.001, 0.001},
                                           {0.001, 0.001}};
    double gap = cp_fab_pad_gap(copper, quarters[0]);
    for (size_t i = 1U; i < 4U; ++i) {
        gap = fmax(gap, cp_fab_pad_gap(copper, quarters[i]));
    }
    return gap;
}

/* The points where the edge of a pad changes its direction, and the middle of
 * each round corner. */
typedef struct {
    size_t count;
    CpFabLocal points[CORNER_POINTS];
} Corners;

static void add_corner(Corners *corners, const CpFabLocal *signs, CpFabLocal at)
{
    CpFabLocal point = {signs->x * at.x, signs->y * at.y};
    corners->points[corners->count] = point;
    corners->count++;
}

static void pad_corners(const CpBoardCopper *copper, Corners *corners)
{
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    double radius = round_radius(copper);
    double chamfer = copper->chamfer_ratio * 2.0 * fmin(width, height);
    corners->count = 0U;
    if (copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        trapezoid_corners(copper, corners->points);
        corners->count = 4U;
        return;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        bool cut = (bool)((copper->chamfer & corner_cuts[i]) != 0U);
        double back = cut ? chamfer : radius;
        double middle = cut ? chamfer / 2.0 : radius * (1.0 - sqrt(0.5));
        const CpFabLocal points[3] = {{width - back, height}, {width, height - back},
                                      {width - middle, height - middle}};
        for (size_t k = 0U; k < 3U; ++k) {
            add_corner(corners, &corner_signs[i], points[k]);
        }
    }
}

/* Each part of the edge of the flash is on the edge of the pad, and the middle is
 * inside, so the flash has no copper outside of the pad, no notch and no hole. A
 * round shape can touch the edge at some places only. Then it has no copper at
 * the corners of the pad. */
static bool same_edge(const Pair *pair)
{
    const CpGerberStore *store = &pair->work->store;
    const CpGerberObject *flash = &store->objects[pair->object];
    const CpGerberShape *shape = &store->shapes[flash->shape];
    const CpGerberPoint *points = &store->points[shape->first];
    double step = pad_step(pair->copper);
    const CpFabLocal middle = {0.0, 0.0};
    Corners corners;
    bool same = (bool)(flash->shapes == 1U && shape->count > 0U
        && fabs(local_gap(pair, middle) - middle_gap(pair->copper)) <= step);
    pad_corners(pair->copper, &corners);
    for (size_t i = 0U; same && i < corners.count; ++i) {
        same = (bool)(local_gap(pair, corners.points[i]) <= step);
    }
    for (uint32_t i = 0U; same && i < shape->count; ++i) {
        const CpGerberPoint *a = &points[i];
        const CpGerberPoint *b = &points[(i + 1U) % shape->count];
        for (int k = 0; k < (int)EDGE_PARTS && same; ++k) {
            double part = (double)k / (double)EDGE_PARTS;
            CpFabLocal at = {(double)a->x + part * ((double)b->x - (double)a->x),
                             (double)a->y + part * ((double)b->y - (double)a->y)};
            double gap = cp_fab_pad_gap(pair->copper, to_local(pair, at));
            same = (bool)(fabs(gap + (double)shape->radius) <= step);
        }
    }
    return same;
}

/* The boxes of the pad and of the flash are equal. */
static bool same_box(const Pair *pair)
{
    const CpGerberStore *store = &pair->work->store;
    const CpGerberObject *flash = &store->objects[pair->object];
    const CpBoardBox box = cp_fab_pad_box(pair->copper, pair->angle);
    const CpBoardBox least = pair->copper->outline == CP_BOARD_OUTLINE_CUSTOM
        ? cp_fab_custom_box(&pair->work->board, pair->copper, pair->angle) : box;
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
    const int64_t smaller[4] = {left + origin.x - least.min.x, least.max.x - (right + origin.x),
                                origin.y - top - least.min.y, least.max.y - (origin.y - bottom)};
    bool same = true;
    int64_t step = (int64_t)pad_step(pair->copper);
    for (size_t i = 0U; i < 4U; ++i) {
        same = (bool)(same && smaller[i] <= step && larger[i] <= step);
    }
    return same;
}

/* A custom pad: the box is the same, each corner of the anchor and of the
 * primitives has copper, and the edge of the flash is on the edge of them. */
static bool same_custom(const Pair *pair)
{
    const CpBoardCopper *copper = pair->copper;
    const CpBoardIndex *board = &pair->work->board;
    double width = (double)copper->size.x / 2.0;
    double height = (double)copper->size.y / 2.0;
    const CpFabLocal middles[4] = {{width, 0.0}, {-width, 0.0}, {0.0, height}, {0.0, -height}};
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
        /* The corners of a rectangle with round corners have no copper. */
        uint32_t end = shape->corner_radius > 0 ? 0U : shape->point_count;
        for (uint32_t k = first; k < end && same; k += step) {
            same = (bool)(gap_at(pair, board->points[shape->first_point + k])
                          <= (double)POLYGON_STEP_NM);
        }
    }
    return (bool)(same && cp_fab_same_custom_edge(pair->work, copper, pair->angle, pair->object));
}

bool cp_fab_same_pad(CpFabWork *work, const CpBoardCopper *copper, double angle,
                     uint32_t object)
{
    Pair pair = {work, copper, angle, object};
    const CpGerberObject *flash = &work->store.objects[object];
    bool custom = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM);
    uint64_t steps = custom ? cp_fab_custom_steps(&work->board, copper)
        : ((uint64_t)EDGE_PARTS + (uint64_t)CORNER_POINTS) * (uint64_t)(flash->shapes > 0U ? work->store.shapes[flash->shape].count : 0U);
    if (!cp_gerber_step(&work->grid, steps + (uint64_t)flash->shapes)) {
        return false;
    }
    if (flash->kind != CP_GERBER_FLASH || !same_box(&pair)) {
        return false;
    }
    if (custom) {
        return same_custom(&pair);
    }
    return same_edge(&pair);
}
