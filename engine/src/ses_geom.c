#include "ses_geom.h"
#include <stddef.h>

typedef struct {
    CpBoardPoint a;
    CpBoardPoint b;
} Edge;

/* The square of a distance that is smaller than one nanometre. */
static const double TOUCHING = 0.25;

/* Each point that a job can have is so near that the differences fit. The points of
 * a board that is refused later can be farther away. */
static bool fits(int64_t difference)
{
    const int64_t limit = 2 * (int64_t)CP_DSN_MAX_NM;
    return (bool)(difference <= limit && difference >= -limit);
}

static bool all_fit(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c)
{
    return (bool)(fits((int64_t)b.x - a.x) && fits((int64_t)b.y - a.y)
                  && fits((int64_t)c.x - a.x) && fits((int64_t)c.y - a.y));
}

/* The cross product of (b - a) and (c - a) for points that can be far away. It is
 * rounded. */
static double far_cross(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c)
{
    const double first = ((double)b.x - (double)a.x) * ((double)c.y - (double)a.y);
    const double second = ((double)b.y - (double)a.y) * ((double)c.x - (double)a.x);
    return first - second;
}

/* The same as an exact number, or 1 or -1 for points that are too far away for a
 * product. */
static int64_t cross(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c)
{
    if (!all_fit(a, b, c)) {
        return far_cross(a, b, c) < 0.0 ? -1 : 1;
    }
    int64_t left = ((int64_t)b.x - a.x) * ((int64_t)c.y - a.y);
    int64_t right = ((int64_t)b.y - a.y) * ((int64_t)c.x - a.x);
    return left - right;
}

static bool between(int32_t low, int32_t high, int32_t value) // NOLINT(bugprone-easily-swappable-parameters)
{
    return low <= high ? (bool)(value >= low && value <= high)
                       : (bool)(value >= high && value <= low);
}

/* The point c is on the line through the edge. Is it on the edge? */
static bool on_edge(const Edge *edge, CpBoardPoint c)
{
    return (bool)(between(edge->a.x, edge->b.x, c.x)
                  && between(edge->a.y, edge->b.y, c.y));
}

static bool edges_cross(const Edge *left, const Edge *right)
{
    int64_t c1 = cross(left->a, left->b, right->a);
    int64_t c2 = cross(left->a, left->b, right->b);
    int64_t c3 = cross(right->a, right->b, left->a);
    int64_t c4 = cross(right->a, right->b, left->b);
    if ((bool)((c1 > 0 && c2 < 0) || (c1 < 0 && c2 > 0))
        && (bool)((c3 > 0 && c4 < 0) || (c3 < 0 && c4 > 0))) {
        return true;
    }
    return (bool)((c1 == 0 && on_edge(left, right->a))
                  || (c2 == 0 && on_edge(left, right->b))
                  || (c3 == 0 && on_edge(right, left->a))
                  || (c4 == 0 && on_edge(right, left->b)));
}

/* The square of the distance from a point to an edge. */
static double point_edge(CpBoardPoint c, const Edge *edge)
{
    double dx = (double)edge->b.x - (double)edge->a.x;
    double dy = (double)edge->b.y - (double)edge->a.y;
    double px = (double)c.x - (double)edge->a.x;
    double py = (double)c.y - (double)edge->a.y;
    double length = dx * dx + dy * dy;
    double along = px * dx + py * dy;
    if (length <= 0.0 || along <= 0.0) {
        return px * px + py * py;
    }
    if (along >= length) {
        double qx = (double)c.x - (double)edge->b.x;
        double qy = (double)c.y - (double)edge->b.y;
        return qx * qx + qy * qy;
    }
    double area = all_fit(edge->a, edge->b, c)
        ? (double)cross(edge->a, edge->b, c) : far_cross(edge->a, edge->b, c);
    return area * area / length;
}

static double smaller(double left, double right)
{
    return left < right ? left : right;
}

static double edge_edge(const Edge *left, const Edge *right)
{
    if (edges_cross(left, right)) {
        return 0.0;
    }
    double first = smaller(point_edge(left->a, right), point_edge(left->b, right));
    double second = smaller(point_edge(right->a, left), point_edge(right->b, left));
    return smaller(first, second);
}

/* The number of edges. A disc has one edge from its centre to its centre. */
static uint32_t edge_count(const CpSesShape *shape)
{
    if (shape->count <= 1U) {
        return shape->count;
    }
    return shape->closed ? shape->count : shape->count - 1U;
}

static Edge edge_at(const CpSesShape *shape, uint32_t index)
{
    Edge edge = {shape->points[index], shape->points[(index + 1U) % shape->count]};
    return edge;
}

bool cp_ses_inside(const CpBoardPoint *points, uint32_t count, CpBoardPoint point)
{
    bool inside = false;
    for (uint32_t i = 0U; i < count; ++i) {
        Edge edge = {points[i], points[(i + 1U) % count]};
        int64_t side = cross(edge.a, edge.b, point);
        if (side == 0 && on_edge(&edge, point)) {
            return true;
        }
        bool crosses = (bool)((edge.a.y > point.y) != (edge.b.y > point.y));
        bool upward = (bool)(edge.b.y > edge.a.y);
        if (crosses && upward == (bool)(side > 0)) {
            inside = (bool)!inside;
        }
    }
    return inside;
}

static bool contains(const CpSesShape *outer, const CpSesShape *inner)
{
    return (bool)(outer->closed && outer->solid
                  && cp_ses_inside(outer->points, outer->count, inner->points[0]));
}

static bool edge_closer(const Edge *edge, const CpSesShape *shape, double square)
{
    uint32_t edges = edge_count(shape);
    for (uint32_t i = 0U; i < edges; ++i) {
        Edge other = edge_at(shape, i);
        if (edge_edge(edge, &other) < square) {
            return true;
        }
    }
    return false;
}

/* The box around the points of a shape. */
static CpBoardBox box_of(const CpSesShape *shape)
{
    CpBoardBox box = {shape->points[0], shape->points[0]};
    for (uint32_t i = 1U; i < shape->count; ++i) {
        const CpBoardPoint point = shape->points[i];
        box.min.x = point.x < box.min.x ? point.x : box.min.x;
        box.min.y = point.y < box.min.y ? point.y : box.min.y;
        box.max.x = point.x > box.max.x ? point.x : box.max.x;
        box.max.y = point.y > box.max.y ? point.y : box.max.y;
    }
    return box;
}

/* Is the space between the boxes of the points larger than reach? This is much faster
 * than a look at the edges, and most shapes are far away. */
static bool boxes_apart(const CpSesShape *left, const CpSesShape *right, double reach)
{
    const CpBoardBox a = box_of(left);
    const CpBoardBox b = box_of(right);
    const double limit = reach > 0.0 ? reach + 1.0 : 1.0;
    return (bool)((double)a.min.x - (double)b.max.x > limit
                  || (double)b.min.x - (double)a.max.x > limit
                  || (double)a.min.y - (double)b.max.y > limit
                  || (double)b.min.y - (double)a.max.y > limit);
}

bool cp_ses_apart(const CpSesShape *left, const CpSesShape *right, double gap)
{
    return (bool)(left->count == 0U || right->count == 0U
                  || boxes_apart(left, right, left->radius + right->radius + gap));
}

bool cp_ses_closer(const CpSesShape *left, const CpSesShape *right, double gap)
{
    double reach = left->radius + right->radius + gap;
    if (cp_ses_apart(left, right, gap)) {
        return false;
    }
    if (contains(left, right) || contains(right, left)) {
        return true;
    }
    if (reach < 0.0) {
        return false;
    }
    /* Without a width, two edges that cross have no space between them. */
    double square = reach > 0.0 ? reach * reach : TOUCHING;
    uint32_t edges = edge_count(left);
    for (uint32_t i = 0U; i < edges; ++i) {
        Edge edge = edge_at(left, i);
        if (edge_closer(&edge, right, square)) {
            return true;
        }
    }
    return false;
}

bool cp_ses_on_board(const CpDsnJob *job, const CpSesShape *shape)
{
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        const CpDsnContour *contour = &job->contours[i];
        const CpBoardPoint *points = &job->points[contour->first_point];
        CpSesShape edge = {points, contour->point_count, 0.0, true, false};
        if (cp_ses_inside(points, contour->point_count, shape->points[0])
            == contour->hole
            || cp_ses_closer(&edge, shape, -(double)CP_DSN_TOLERANCE_NM)) {
            return false;
        }
    }
    return true;
}

bool cp_ses_contains(const CpSesShape *other, const CpSesShape *shape)
{
    if (other->solid) {
        const CpDsnContour line = {0U, other->count, false};
        CpDsnJob board = {0};
        board.points = other->points;
        board.contours = &line;
        board.contour_count = 1U;
        return cp_ses_on_board(&board, shape);
    }
    /* A disc or a line has no inner corner, so look only at the points. */
    CpSesShape core = *other;
    core.radius -= shape->radius;
    bool inside = (bool)(core.radius >= 0.0);
    for (uint32_t i = 0U; inside && i < shape->count; ++i) {
        const CpSesShape point = {&shape->points[i], 1U, 0.0, false, false};
        inside = cp_ses_closer(&core, &point, 0.0);
    }
    return inside;
}

static CpSesShape shape_of(const CpDsnJob *job, const CpDsnShape *shape)
{
    CpSesShape result = {&job->points[shape->first_point], shape->point_count,
                         (double)shape->width / 2.0, shape->filled, shape->filled};
    return result;
}

/* Is the disc farther from the box of the points than the radius? Most areas are discs that are far away, so this test must
 * be fast. */
static bool disc_apart(const CpDsnJob *job, const CpDsnShape *disc, const CpBoardBox *box,
                       double radius)
{
    if (disc->point_count != 1U) {
        return false;
    }
    const CpBoardPoint at = job->points[disc->first_point];
    const int64_t reach = (int64_t)disc->width / 2 + (int64_t)radius + 2;
    return (bool)((int64_t)at.x + reach < box->min.x || (int64_t)at.x - reach > box->max.x
                  || (int64_t)at.y + reach < box->min.y || (int64_t)at.y - reach > box->max.y);
}

bool cp_ses_in_area(const CpDsnJob *job, const CpSesShape *shape,
                    const CpBoardLayerSet *layers, CpSesAreaUse use)
{
    const CpBoardBox box = box_of(shape);
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        CpSesShape other = shape_of(job, &area->shape);
        bool wanted = use == CP_SES_FOR_VIAS ? area->vias : area->tracks;
        if (wanted && (use != CP_SES_FOR_RULES || area->clearance == 0)
            && cp_dsn_layers_overlap(&area->layers, layers)
            && !disc_apart(job, &area->shape, &box, shape->radius)
            && cp_ses_closer(&other, shape, -(double)CP_DSN_TOLERANCE_NM)) {
            return true;
        }
    }
    return false;
}
