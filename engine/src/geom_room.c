#include "geom_net.h"

/* The copper at a point: a large circle in the copper that covers the point.
 *
 * The circle starts at the point and grows away from the edge that is nearest. Then
 * it moves in the direction where the copper gets wider, while it covers the point.
 *
 * The center can go through a narrow place, and a circle that is wider than this
 * place still covers the point. So a way starts at the center, not at the point, and
 * the way back through the narrow place has a limit. This limit is not smaller than
 * 0.86 times the circle with its center at the point: both circles are between the
 * two edges, and no point of the line between their centers is far from both. */

/* Longer than each step in the range of the coordinates, in nanometres. */
static const double no_step = 1e30;

enum {
    VIEWS_MAX = 64,
    CLIMB_STEPS = 64,
    HALF_STEPS = 40,
    GROW_STEPS = 64
};

typedef struct {
    double x;
    double y;
} Vector;

static Vector vector_of(CpBoardPoint point)
{
    const Vector vector = {(double)point.x, (double)point.y};
    return vector;
}

static CpBoardPoint point_of(Vector vector)
{
    const CpBoardPoint point = {
        (int32_t)cp_geom_round(vector.x), (int32_t)cp_geom_round(vector.y)};
    return point;
}

static Vector between(Vector from, Vector to)
{
    const Vector vector = {to.x - from.x, to.y - from.y};
    return vector;
}

static Vector moved(Vector from, Vector direction, double part)
{
    const Vector vector = {from.x + direction.x * part, from.y + direction.y * part};
    return vector;
}

static double length_of(Vector vector)
{
    return sqrt(vector.x * vector.x + vector.y * vector.y);
}

static double cross(Vector first, Vector second)
{
    return first.x * second.y - first.y * second.x;
}

static double dot(Vector first, Vector second)
{
    return first.x * second.x + first.y * second.y;
}

static bool is_same(CpBoardPoint first, CpBoardPoint second)
{
    return (bool)(first.x == second.x && first.y == second.y);
}

/* ---- The nearest edge -------------------------------------------------------- */

/* A triangle that the eye sees through its side entry. right and left limit the
 * view. */
typedef struct {
    CpGeomEdge entry;
    CpBoardPoint right;
    CpBoardPoint left;
} View;

/* The directions from the edges near a circle to its center, with the length 1.
 * All of them are between right and left, which are not more than half a turn
 * apart. When that is not possible, around is true. While all directions are equal,
 * an opposite one can be the right or the left end, so it waits in facing. */
typedef struct {
    Vector right;
    Vector left;
    Vector facing;
    uint32_t count;
    bool has_facing;
    bool around;
} Touches;

typedef struct {
    const CpGeomMesh *mesh;
    CpBoardPoint eye;
    View views[VIEWS_MAX];
    uint32_t count;
    /* The nearest point of an edge until now. */
    CpBoardPoint nearest;
    CpGeomSide edge;
    double distance;
    /* Look only for edges in another direction than this point. */
    const CpBoardPoint *other;
    /* List all edges that are not farther than distance. */
    Touches *touches;
    /* An edge that is not farther than this ends the look. */
    double stop;
    /* There were more views than places. */
    bool full;
} Look;

/* The point is not in the direction of the other one: the angle is more than 60
 * degrees. */
static bool is_apart(const Look *look, CpBoardPoint point)
{
    if (look->other == NULL) {
        return true;
    }
    const Vector eye = vector_of(look->eye);
    const Vector first = between(eye, vector_of(*look->other));
    const Vector second = between(eye, vector_of(point));
    return (bool)(dot(first, second) < 0.5 * length_of(first) * length_of(second));
}

static void add_touch(Touches *touches, Vector way)
{
    static const Vector none = {0.0, 0.0};
    static const double rounding = 1e-3;
    const double size = length_of(way);
    if (!(size > 0.0)) {
        touches->around = true;
        return;
    }
    const Vector away = moved(none, way, 1.0 / size);
    touches->right = touches->count == 0U ? away : touches->right;
    touches->left = touches->count == 0U ? away : touches->left;
    touches->count++;
    const bool is_left = (bool)(cross(touches->right, away) >= -rounding);
    const bool is_right = (bool)(cross(away, touches->left) >= -rounding);
    if (is_left && is_right && dot(touches->right, away) < 0.0
        && dot(away, touches->left) < 0.0) {
        touches->facing = away;
        touches->has_facing = true;
    } else if (!is_left && is_right) {
        touches->right = away;
    } else if (is_left && !is_right) {
        touches->left = away;
    } else {
        touches->around = (bool)(touches->around || !is_left);
    }
}

/* A side of a triangle with its nearest point to the eye. */
typedef struct {
    CpGeomEdge edge;
    CpGeomSide side;
    CpBoardPoint near;
    double distance;
} Seen;

static Seen seen_from(const Look *look, CpGeomEdge edge)
{
    const CpGeomSide side = cp_geom_tri_side(look->mesh, edge);
    const CpGeomSide line = {look->eye, cp_geom_nearest(side, look->eye)};
    const Seen seen = {edge, side, line.to, cp_geom_span(line)};
    return seen;
}

/* The ends of each side are corners of the copper. */
static void see_side(Look *look, const Seen *seen)
{
    const CpGeomSide side = seen->side;
    const CpBoardPoint near = seen->near;
    const double distance = seen->distance;
    const bool solid = (bool)(look->mesh->triangles[seen->edge.triangle].turn[seen->edge.side] != 0);
    if (distance >= look->distance || (!solid && !is_same(near, side.from) && !is_same(near, side.to))
        || !is_apart(look, near)) {
        return;
    }
    if (look->touches != NULL) {
        add_touch(look->touches, between(vector_of(near), vector_of(look->eye)));
    } else {
        look->distance = distance;
        look->nearest = near;
        look->edge = side;
    }
}

/* The distance of a side from the eye, compared with that of the look. */
typedef enum {
    IS_FAR,
    IS_NEAR,
    IS_CLOSE /* The difference is small, or the nearest point is an end of the side. */
} Place;

/* This needs no square root and no division. The nearest point of a side is rounded, and all
 * margins are larger than this error. */
static Place place_of(const Look *look, CpGeomSide side)
{
    static const double margin = 2.0;
    const int64_t dx = (int64_t)side.to.x - side.from.x;
    const int64_t dy = (int64_t)side.to.y - side.from.y;
    const int64_t x = (int64_t)look->eye.x - side.from.x;
    const int64_t y = (int64_t)look->eye.y - side.from.y;
    const double area = (double)(dx * y - dy * x);
    const double square = (double)(dx * dx + dy * dy);
    const double far = look->distance + margin;
    if (area * area >= far * far * square) {
        return IS_FAR;
    }
    const double start = (double)(dx * x + dy * y);
    const double end = square - start;
    const double near = look->distance - margin;
    const double room = margin * margin * square;
    return near > 0.0 && start > 0.0 && end > 0.0 && start * start > room && end * end > room
            && area * area < near * near * square
        ? IS_NEAR : IS_CLOSE;
}

/* Look through a side, when something behind it can be nearer. */
static void see_behind(Look *look, CpGeomEdge edge, CpBoardPoint right, CpBoardPoint left)
{
    const CpGeomTriangle *triangle = &look->mesh->triangles[edge.triangle];
    const bool open = (bool)(triangle->turn[edge.side] == 0 && triangle->next[edge.side] >= 0);
    const Place place = place_of(look, cp_geom_tri_side(look->mesh, edge));
    if (place == IS_FAR) {
        return;
    }
    if (!open || place == IS_CLOSE) {
        const Seen seen = seen_from(look, edge);
        see_side(look, &seen);
        if (!open || seen.distance >= look->distance) {
            return;
        }
    }
    if (look->count >= (uint32_t)VIEWS_MAX) {
        look->full = true;
        return;
    }
    const View view = {cp_geom_tri_mate(look->mesh, edge), right, left};
    look->views[look->count] = view;
    look->count++;
}

/* The corner opposite to the entry divides the view. */
static void see_triangle(Look *look, const View *view)
{
    const CpGeomEdge first = {view->entry.triangle, cp_geom_after(view->entry.side)};
    const CpGeomEdge second = {view->entry.triangle, cp_geom_before(view->entry.side)};
    const CpBoardPoint corner = cp_geom_tri_side(look->mesh, first).to;
    const CpGeomSide right = {look->eye, view->right};
    const CpGeomSide left = {look->eye, view->left};
    const bool from_right = (bool)(cp_geom_side_of(right, corner) > 0);
    const bool from_left = (bool)(cp_geom_side_of(left, corner) < 0);
    /* The entry goes from left to right, seen from the eye. So the first side
     * starts at its right end. */
    if (from_right) {
        see_behind(look, first, view->right, from_left ? corner : view->left);
    }
    if (from_left) {
        see_behind(look, second, from_right ? corner : view->right, view->left);
    }
}

/* Each edge that can be the nearest one is seen from the eye. */
static void look_around(Look *look, int32_t triangle)
{
    for (int32_t i = 0; i < 3; ++i) {
        const CpGeomEdge edge = {triangle, i};
        const Seen seen = seen_from(look, edge);
        see_side(look, &seen);
    }
    for (int32_t i = 0; i < 3; ++i) {
        const CpGeomEdge edge = {triangle, i};
        const CpGeomSide side = cp_geom_tri_side(look->mesh, edge);
        see_behind(look, edge, side.from, side.to);
    }
    const uint64_t limit = 8U * (uint64_t)look->mesh->triangle_count;
    for (uint64_t i = 0U; look->count > 0U && look->distance > look->stop && i <= limit; ++i) {
        look->count--;
        const View view = look->views[look->count];
        see_triangle(look, &view);
    }
    look->full = (bool)(look->distance > look->stop && (look->full || look->count > 0U));
}

/* Without the view: each side of each triangle. */
static void look_everywhere(Look *look)
{
    for (uint32_t i = 0U; i < 3U * look->mesh->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / 3U), (int32_t)(i % 3U)};
        if (look->mesh->triangles[edge.triangle].turn[edge.side] != 0) {
            const Seen seen = seen_from(look, edge);
            see_side(look, &seen);
        }
    }
}

/* ---- A circle that grows ------------------------------------------------------ */

/* A circle that touches an edge. The radius is negative outside the copper: it
 * is then the distance to the copper. */
typedef struct {
    Vector center;
    double radius;
    Vector touch;
    CpGeomSide edge;
    int32_t triangle;
} Circle;

typedef struct {
    /* A copy, so that each search for a triangle starts near the last one. */
    CpGeomMesh mesh;
    CpBoardPoint point;
    /* No circle in the copper is larger. */
    double most;
    /* A larger circle has no more value. */
    double enough;
} Climb;

/* What is known before the look from a new center: the point touch is on an edge, so no circle around the center is
 * larger. A circle with a radius up to stop has no value, and its other numbers can be wrong. */
typedef struct {
    CpBoardPoint touch;
    bool has_touch;
    double stop;
} Known;

/* Two points on an edge are rounded. */
static const double rounded = 3.0;

static const Known nothing = {{0, 0}, false, -1.0};

static Circle circle_at(Climb *climb, Vector center, const Known *known)
{
    static const double most = (double)CP_GEOM_MAX_NM;
    double over = fmax(fabs(center.x), fabs(center.y)) - most;
    Circle circle = {
        .center = center, .radius = -over, .touch = center, .triangle = CP_GEOM_NONE};
    if (over > 0.0) {
        return circle;
    }
    Look look = {.mesh = &climb->mesh, .eye = point_of(center), .distance = 4.0 * most, .stop = known->stop};
    const CpGeomSide line = {look.eye, known->touch};
    const double least = cp_geom_span(line);
    climb->mesh.last = cp_geom_tri_find_from(&climb->mesh, climb->mesh.last, look.eye);
    /* The point on the edge is rounded, so the edge can be a little farther away. */
    if (known->has_touch && least <= known->stop - rounded) {
        circle.radius = least;
        return circle;
    }
    /* So the look finds this edge or a nearer one. */
    look.distance = known->has_touch ? least + rounded : look.distance;
    look_around(&look, climb->mesh.last);
    if (look.full) {
        look_everywhere(&look);
    }
    const bool inside = (bool)(climb->mesh.triangles[climb->mesh.last].part > 0);
    circle.center = vector_of(look.eye);
    circle.radius = inside ? look.distance : -look.distance;
    circle.touch = vector_of(look.nearest);
    circle.edge = look.edge;
    circle.triangle = climb->mesh.last;
    return circle;
}

/* A curved edge has the error CP_GEOM_ROUND_ERROR_NM. So a point on this edge can
 * be outside each circle that is larger than the error. Permit this distance. */
static bool covers(const Climb *climb, const Circle *circle)
{
    const double far = length_of(between(vector_of(climb->point), circle->center));
    return (bool)(far - circle->radius <= (double)CP_GEOM_ROUND_ERROR_NM);
}

/* The direction from the edge to the center, with the length 1. */
static Vector away_from(const Circle *circle)
{
    const Vector none = {0.0, 0.0};
    const CpBoardPoint touch = point_of(circle->touch);
    const bool is_corner = is_same(touch, circle->edge.from) || is_same(touch, circle->edge.to);
    const Vector line = between(vector_of(circle->edge.from), vector_of(circle->edge.to));
    const Vector left = {-line.y, line.x};
    Vector way = between(circle->touch, circle->center);
    if (!is_corner || !(length_of(way) > 0.0)) {
        /* This is more exact, because the point on the edge is rounded. */
        way = moved(none, left, dot(way, left) < 0.0 ? -1.0 : 1.0);
    }
    const double size = length_of(way);
    return size > 0.0 ? moved(none, way, 1.0 / size) : none;
}

static bool is_enough(const Climb *climb, const Circle *circle)
{
    return (bool)(circle->radius >= climb->enough - 1.0);
}

/* The step after which the circle just touches the point that next touches. start is
 * the circle before the step, and its center moves away from the edge. Without such a
 * step, the result is longer than each step. */
static double step_to(const Circle *start, Vector away, const Circle *next)
{
    const Vector way = between(next->touch, start->center);
    const double size = length_of(way);
    const double turn = start->radius - dot(way, away);
    return turn > 0.0 ? 0.5 * (size - start->radius) * (size + start->radius) / turn : no_step;
}

/* Move the center away from the edge that the circle touches, until it touches
 * another edge also. First the steps get longer. A step that is too long then gets
 * shorter: the edge that is in the circle must be outside it. */
static void leave_edge(Climb *climb, Vector away, Circle *circle)
{
    const Circle start = *circle;
    const Known known = {point_of(start.touch), start.triangle >= 0, -1.0};
    const double most = climb->enough - start.radius;
    double step = fmin(most, 4.0 * fmax(start.radius, (double)CP_GEOM_ROUND_ERROR_NM));
    bool longer = true;
    for (int i = 0; i < GROW_STEPS && step > 1.0; ++i) {
        const Circle next = circle_at(climb, moved(start.center, away, step), &known);
        /* The coordinates of the center are rounded. */
        const bool good = (bool)(next.radius >= start.radius + step - 2.0);
        if (good && next.radius > circle->radius) {
            *circle = next;
        }
        if (good && (!longer || step >= most)) {
            return;
        }
        longer = (bool)(longer && good);
        step = longer ? fmin(most, 4.0 * step)
                      : fmin(step - 1.0, step_to(&start, away, &next));
    }
}

/* Move the center in one direction to a larger circle. */
static bool move_center(Climb *climb, Vector way, Circle *circle)
{
    const Known known = {point_of(circle->touch), circle->triangle >= 0, circle->radius + 0.5};
    const double size = length_of(way);
    double step = fmin(climb->most, 8.0 * fmax(circle->radius, (double)CP_GEOM_ROUND_ERROR_NM));
    for (int i = 0; i < HALF_STEPS && step > 1.0; ++i) {
        const Circle next = circle_at(climb, moved(circle->center, way, step / size), &known);
        if (next.radius > circle->radius + 0.5 && covers(climb, &next)) {
            *circle = next;
            return true;
        }
        step *= 0.5;
    }
    return false;
}

/* Move the center in the direction where all near edges permit more. The sides
 * for a curve have the error CP_GEOM_ROUND_ERROR_NM, so all of them are near. */
static bool go_on(Climb *climb, Circle *circle)
{
    static const double rounding = 2e-3;
    Touches touches = {.count = 0U};
    Look look = {
        .mesh = &climb->mesh, .eye = point_of(circle->center), .touches = &touches,
        .distance = circle->radius + (double)CP_GEOM_ROUND_ERROR_NM + 2.0
    };
    look_around(&look, circle->triangle);
    if (touches.has_facing) {
        touches.has_facing = false;
        add_touch(&touches, touches.facing);
    }
    if (look.full || touches.around || touches.count == 0U) {
        return false;
    }
    const Vector middle = moved(touches.right, touches.left, 1.0);
    if (!touches.has_facing && length_of(middle) > rounding) {
        return move_center(climb, middle, circle);
    }
    /* Between two opposite edges, the copper can get wider to each side. */
    const Vector ahead = {-touches.right.y, touches.right.x};
    const Vector behind = {touches.right.y, -touches.right.x};
    return move_center(climb, ahead, circle) || move_center(climb, behind, circle);
}

/* Move the center to wider copper, until no direction is better. */
static void move_wide(Climb *climb, Circle *circle)
{
    leave_edge(climb, away_from(circle), circle);
    for (int i = 0; i < CLIMB_STEPS && !is_enough(climb, circle); ++i) {
        if (!go_on(climb, circle)) {
            return;
        }
        leave_edge(climb, away_from(circle), circle);
    }
}

/* No circle in the copper has a larger radius. */
static double most_of(const CpGeomMesh *mesh)
{
    const double x = (double)mesh->box.max.x - (double)mesh->box.min.x;
    const double y = (double)mesh->box.max.y - (double)mesh->box.min.y;
    return 0.5 * fmin(x, y);
}

CpGeomCircle cp_geom_circle_at(const CpGeomMesh *mesh, int32_t triangle, CpBoardPoint point,
                               double enough)
{
    const double most = most_of(mesh);
    Climb climb = {*mesh, point, most, fmin(0.5 * enough, most)};
    climb.mesh.last = triangle;
    Circle circle = circle_at(&climb, vector_of(point), &nothing);
    move_wide(&climb, &circle);
    const double radius = is_enough(&climb, &circle) ? climb.enough : circle.radius;
    const CpGeomCircle result = {
        2.0 * fmax(radius, 0.0), point_of(circle.center),
        circle.radius > 0.0 ? circle.triangle : triangle, CP_GEOM_NONE};
    return result;
}

/* The second point is on an edge in another direction. The circle can be a little
 * smaller than the copper permits. */
CpGeomSide cp_geom_circle_touch(const CpGeomMesh *mesh, const CpGeomCircle *circle)
{
    static const double part = 1.0 / 32.0;
    const double distance =
        0.5 * circle->width * (1.0 + part) + 2.0 * (double)CP_GEOM_ROUND_ERROR_NM;
    Look first = {
        .mesh = mesh, .eye = circle->center, .distance = distance, .nearest = circle->center};
    look_around(&first, circle->triangle);
    if (first.full) {
        look_everywhere(&first);
    }
    Look second = {
        .mesh = mesh, .eye = circle->center, .distance = distance, .nearest = first.nearest,
        .other = &first.nearest};
    look_around(&second, circle->triangle);
    if (second.full) {
        look_everywhere(&second);
    }
    const CpGeomSide touch = {first.nearest, second.nearest};
    return touch;
}
