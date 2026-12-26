#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"

/* Random boards with all kinds of shapes, and an independent calculation.
 *
 * SIG goes from a pad at the left to a pad at the right, with tracks, arcs and vias. Other nets have
 * tracks, arcs, turned pads, polygons, circles, zones, through vias, blind vias and a net tie. The board
 * has a round cutout. The ground plane on In1.Cu has openings and pins with a thermal relief. Some boards
 * also have copper that the reader does not know: a counterbore, a zone without a fill, a hatched
 * drawing or a text on copper.
 *
 * This file keeps its own list of the shapes in millimetres. It goes along the middle line of SIG in
 * small steps and calculates each distance with simple formulas, and it counts the copper on a fine
 * grid. So it uses no code of the engine. For each limit, a pass must agree with the worst value that is
 * possible, and a failure with the best one. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 12, /* A sanitizer needs much time. */
#elif !defined(NDEBUG)
    BOARDS = 30, /* A build without optimisation. */
#else
    BOARDS = 150,
#endif
    SHAPES = 160,
    CORNERS = 4,
    LAYERS = 4,
    WAY = 12,
    GRID_X = 2000, /* Of 0.05 mm. */
    GRID_Y = 1600,
    SIGNAL = 0, /* The number of the net SIG. The other nets have a name N1 to N9. */
    GROUND = 10
};

static const double STEP = 0.02;
static const double CELL = 0.05;
static const double PI = 3.14159265358979323846;

typedef struct {
    double x;
    double y;
} Point;

typedef enum {
    LINE,   /* From points[0] to points[1], with a radius. */
    ARC,    /* Around points[0], from the angle first for the angle turn. */
    CORNERED /* A filled area with four corners. */
} Kind;

typedef struct {
    Kind kind;
    Point points[CORNERS];
    double radius; /* A half of the width. */
    double around; /* The radius of the middle line of an arc. */
    double first;
    double turn;
    unsigned layers;
    int net;
} Shape;

static Shape shapes[SHAPES];
static size_t shape_count;
static uint32_t seed = 1U;

/* A random number from low to high. */
static double any(double low, double high)
{
    seed = seed * 1664525U + 1013904223U;
    return low + (high - low) * (double)(seed >> 8U) / 16777216.0;
}

static bool chance(double part)
{
    return (bool)(any(0.0, 1.0) < part);
}

static Point point(double x, double y)
{
    /* The board file has six digits. */
    const Point result = {round(x * 1e6) / 1e6, round(y * 1e6) / 1e6};
    return result;
}

static CpBoardPoint board_point(Point from)
{
    const CpBoardPoint result = {(int32_t)lround(from.x * MM), (int32_t)lround(from.y * MM)};
    return result;
}

static double apart(Point one, Point two)
{
    return hypot(one.x - two.x, one.y - two.y);
}

/* ---- Distances --------------------------------------------------------------------------------- */

static double to_line(Point at, Point from, Point to)
{
    const double x = to.x - from.x;
    const double y = to.y - from.y;
    const double square = x * x + y * y;
    const double part = square > 0.0
        ? fmax(0.0, fmin(1.0, ((at.x - from.x) * x + (at.y - from.y) * y) / square)) : 0.0;
    const Point nearest = {from.x + part * x, from.y + part * y};
    return apart(at, nearest);
}

static Point on_arc(const Shape *arc, double part)
{
    const double angle = arc->first + arc->turn * part;
    const Point result = {arc->points[0].x + arc->around * cos(angle),
                          arc->points[0].y + arc->around * sin(angle)};
    return result;
}

static double to_arc(Point at, const Shape *arc)
{
    const double angle = atan2(at.y - arc->points[0].y, at.x - arc->points[0].x);
    double part = remainder(angle - arc->first, 2.0 * PI) / arc->turn;
    part = part < 0.0 ? part + 2.0 * PI / fabs(arc->turn) : part;
    if (part <= 1.0) {
        return fabs(apart(at, arc->points[0]) - arc->around);
    }
    return fmin(apart(at, on_arc(arc, 0.0)), apart(at, on_arc(arc, 1.0)));
}

/* The distance to the copper, or 0 in it. */
static double to_shape(Point at, const Shape *shape)
{
    if (shape->kind == LINE) {
        return fmax(0.0, to_line(at, shape->points[0], shape->points[1]) - shape->radius);
    }
    if (shape->kind == ARC) {
        return fmax(0.0, to_arc(at, shape) - shape->radius);
    }
    double least = HUGE_VAL;
    int left = 0;
    for (int i = 0; i < (int)CORNERS; ++i) {
        const Point from = shape->points[i];
        const Point to = shape->points[(i + 1) % (int)CORNERS];
        const double side = (to.x - from.x) * (at.y - from.y) - (to.y - from.y) * (at.x - from.x);
        left += side >= 0.0 ? 1 : -1;
        least = fmin(least, to_line(at, from, to));
    }
    return left == (int)CORNERS || left == -(int)CORNERS ? 0.0 : least;
}

/* The number of steps along the middle line, or along the edge of an area. */
static size_t steps_of(const Shape *shape)
{
    double length = 0.0;
    if (shape->kind == LINE) {
        length = apart(shape->points[0], shape->points[1]);
    } else if (shape->kind == ARC) {
        length = shape->around * fabs(shape->turn);
    } else {
        for (int i = 0; i < (int)CORNERS; ++i) {
            length += apart(shape->points[i], shape->points[(i + 1) % (int)CORNERS]);
        }
    }
    return (size_t)ceil(length / STEP) + 1U;
}

/* Step number step of count. */
static Point step_of(const Shape *shape, size_t step, size_t count)
{
    const double part = (double)step / (double)(count - 1U + (count == 1U ? 1U : 0U));
    if (shape->kind == ARC) {
        return on_arc(shape, part);
    }
    if (shape->kind == LINE) {
        const Point result = {
            shape->points[0].x + part * (shape->points[1].x - shape->points[0].x),
            shape->points[0].y + part * (shape->points[1].y - shape->points[0].y)};
        return result;
    }
    const double all = part * (double)CORNERS;
    const int side = (int)fmin(floor(all), (double)((int)CORNERS - 1));
    const Point from = shape->points[side];
    const Point to = shape->points[(side + 1) % (int)CORNERS];
    const Point result = {from.x + (all - side) * (to.x - from.x),
                          from.y + (all - side) * (to.y - from.y)};
    return result;
}

/* The distance between the copper of two shapes. It can be too large by less than one step. */
static double between(const Shape *one, const Shape *two)
{
    const double radius = one->kind == CORNERED ? 0.0 : one->radius;
    const size_t count = steps_of(one);
    double least = HUGE_VAL;
    for (size_t i = 0U; i < count; ++i) {
        least = fmin(least, to_shape(step_of(one, i, count), two) - radius);
    }
    /* A small shape can be inside of an area. */
    const Point inside = two->kind == ARC ? on_arc(two, 0.0) : two->points[0];
    return fmax(0.0, fmin(least, to_shape(inside, one)));
}

/* ---- The board file ------------------------------------------------------------------------------ */

static const char *const layer_names[LAYERS] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};

static const char *net_name(int net)
{
    static const char *const names[] = {"SIG", "N1", "N2", "N3", "N4", "N5", "N6", "N7", "N8", "N9",
                                        "GND"};
    return names[net];
}

static Shape *add_shape(Kind kind, int net, unsigned layers)
{
    static const Shape none = {.kind = LINE};
    Shape *shape = &shapes[shape_count < (size_t)SHAPES ? shape_count : (size_t)SHAPES - 1U];
    CHECK(shape_count < (size_t)SHAPES, "the list of the shapes");
    shape_count += shape_count < (size_t)SHAPES ? 1U : 0U;
    *shape = none;
    shape->kind = kind;
    shape->net = net;
    shape->layers = layers;
    return shape;
}

static void add_track(Point from, Point to, double width, int layer, int net)
{
    Shape *shape = add_shape(LINE, net, 1U << layer);
    shape->points[0] = from;
    shape->points[1] = to;
    shape->radius = width / 2.0;
    mt_track(layer_names[layer], board_point(from), board_point(to), (int32_t)lround(width * MM),
             net_name(net));
}

/* An arc from one point to the other one. bend is the height of its middle over the line. */
static void add_arc(Point from, Point to, double bend, double width, int layer, int net)
{
    const double length = apart(from, to);
    const Point across = {-(to.y - from.y) / length, (to.x - from.x) / length};
    const Point middle = point((from.x + to.x) / 2.0 + bend * across.x,
                               (from.y + to.y) / 2.0 + bend * across.y);
    const double around = (length * length / 4.0 + bend * bend) / (2.0 * fabs(bend));
    const double back = bend > 0.0 ? around : -around;
    Shape *shape = add_shape(ARC, net, 1U << layer);
    shape->points[0].x = middle.x - back * across.x;
    shape->points[0].y = middle.y - back * across.y;
    shape->radius = width / 2.0;
    shape->around = around;
    shape->first = atan2(from.y - shape->points[0].y, from.x - shape->points[0].x);
    shape->turn = remainder(atan2(to.y - shape->points[0].y, to.x - shape->points[0].x)
                                - shape->first, 2.0 * PI);
    mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width %.6f) (layer \"%s\")"
           " (net \"%s\") (uuid arc%zu))\n", from.x, from.y, middle.x, middle.y, to.x, to.y, width,
           layer_names[layer], net_name(net), shape_count);
}

static void add_via(Point at, int last, int net, const char *more)
{
    Shape *shape = add_shape(LINE, net, (2U << last) - 1U);
    shape->points[0] = at;
    shape->points[1] = at;
    shape->radius = 0.3;
    mt_add("(via %s (at %.6f %.6f) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"%s\") %s"
           " (net \"%s\") (uuid via%zu))\n", last < 3 ? "blind" : "", at.x, at.y, layer_names[last],
           more, net_name(net), shape_count);
}

/* A part with one turned pad. */
static void add_pad(const char *name, Point at, const double size[2], double angle, int layer, int net)
{
    const double turn = angle * PI / 180.0;
    Shape *shape = add_shape(CORNERED, net, 1U << layer);
    for (int i = 0; i < (int)CORNERS; ++i) {
        const double x = (i == 0 || i == 3 ? -0.5 : 0.5) * size[0];
        const double y = (i < 2 ? -0.5 : 0.5) * size[1];
        shape->points[i].x = at.x + x * cos(turn) + y * sin(turn);
        shape->points[i].y = at.y - x * sin(turn) + y * cos(turn);
    }
    mt_add("(footprint \"T:P\" (layer \"%s\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0 %.3f) (size %.6f %.6f) (layers \"%s\") (net \"%s\")"
           " (uuid %s_1)))\n", layer_names[layer], name, at.x, at.y, name, angle, size[0], size[1],
           layer_names[layer], net_name(net), name);
}

static void set_box(Shape *shape, const double box[4])
{
    const Point corners[CORNERS] = {{box[0], box[1]}, {box[2], box[1]}, {box[2], box[3]},
                                    {box[0], box[3]}};
    memcpy(shape->points, corners, sizeof corners);
}

/* ---- The board ------------------------------------------------------------------------------------ */

/* What this file knows about the board. unknown is the smallest distance from SIG to copper that is not
 * known, cut is that to a counterbore, and cut_pads is the one from the pads of SIG to a counterbore. */
typedef struct {
    double narrow;
    double wide;
    unsigned vias;
    double cutout[3];
    double unknown;
    double cut;
    double cut_pads;
    Shape holes[WAY];
    double sizes[WAY]; /* Of a clearance hole with a pin, from corner to corner, or 0. */
    size_t hole_count;
    Point end;
    int end_layer;
} Facts;

static Facts facts;

static void draw_signal(void)
{
    Point at = point(12, any(20, 60));
    int layer = 0;
    char name[8] = "P1";
    const double size[2] = {any(1.2, 2.0), any(1.2, 2.0)};
    add_pad(name, at, size, any(0, 90), layer, SIGNAL);
    facts.narrow = HUGE_VAL;
    while (at.x < 82.0) {
        const Point next = point(at.x + any(5, 13), fmax(8.0, fmin(72.0, at.y + any(-9, 9))));
        const double width = round(any(0.1, 0.6) * 1000.0) / 1000.0;
        facts.narrow = fmin(facts.narrow, width);
        facts.wide = fmax(facts.wide, width);
        if (chance(0.35)) {
            add_arc(at, next, apart(at, next) * any(0.08, 0.3) * (chance(0.5) ? 1.0 : -1.0), width,
                    layer, SIGNAL);
        } else {
            add_track(at, next, width, layer, SIGNAL);
        }
        at = next;
        if (at.x < 78.0 && chance(0.3)) {
            add_via(at, 3, SIGNAL, "");
            facts.vias++;
            layer = 3 - layer;
        }
    }
    name[1] = '2';
    add_pad(name, at, size, any(0, 90), layer, SIGNAL);
    facts.end = at;
    facts.end_layer = layer;
}

/* The smallest distance from a shape to SIG on the layers of the shape. */
static double to_signal(const Shape *shape)
{
    double least = HUGE_VAL;
    for (size_t i = 0U; i < shape_count; ++i) {
        if (&shapes[i] != shape && shapes[i].net == (int)SIGNAL
            && (shapes[i].layers & shape->layers) != 0U) {
            least = fmin(least, between(&shapes[i], shape));
        }
    }
    return least;
}

/* One object of another net. */
static void draw_other(int kind, int number)
{
    const Point at = point(any(8, 92), any(6, 74));
    const Point to = point(at.x + any(-8, 8), at.y + any(-8, 8) + 0.1);
    const int layer = chance(0.5) ? 0 : 3;
    const int net = 1 + number % 9;
    const double width = any(0.1, 1.0);
    const double box[4] = {at.x, at.y, at.x + any(0.5, 6), at.y + any(0.5, 6)};
    const double size[2] = {any(0.5, 5), any(0.5, 2)};
    char name[16];
    (void)snprintf(name, sizeof name, "O%d", number);
    if (kind == 0) {
        add_track(at, to, width, layer, net);
    } else if (kind == 1) {
        add_arc(at, to, apart(at, to) * any(0.1, 0.45), width, layer, net);
    } else if (kind == 2) {
        add_pad(name, at, size, any(0, 180), layer, net);
    } else if (kind == 3) {
        add_via(at, chance(0.5) ? 3 : 1, net, "");
    } else if (kind == 4) {
        const CpBoardBox area = {board_point((Point){box[0], box[1]}),
                                 board_point((Point){box[2], box[3]})};
        set_box(add_shape(CORNERED, net, 1U << layer), box);
        mt_plane(net_name(net), layer_names[layer], area, NULL, 0U);
    } else if (kind == 5) {
        set_box(add_shape(CORNERED, net, 1U << layer), box);
        mt_add("(gr_poly (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))"
               " (stroke (width 0) (type solid)) (fill solid) (layer \"%s\") (net \"%s\")"
               " (uuid poly%d))\n", box[0], box[1], box[2], box[1], box[2], box[3], box[0], box[3],
               layer_names[layer], net_name(net), number);
    } else {
        Shape *round = add_shape(LINE, net, 1U << layer);
        round->points[0] = at;
        round->points[1] = at;
        round->radius = width;
        mt_add("(gr_circle (center %.6f %.6f) (end %.6f %.6f) (stroke (width 0) (type solid))"
               " (fill solid) (layer \"%s\") (net \"%s\") (uuid round%d))\n", at.x, at.y,
               at.x + width, at.y, layer_names[layer], net_name(net), number);
    }
}

/* Two pads that a net tie joins. Each pad keeps its net. */
static void draw_tie(void)
{
    const Point at = point(any(10, 90), any(8, 72));
    mt_add("(footprint \"T:Tie\" (layer \"F.Cu\") (uuid NT1) (at %.6f %.6f)\n"
           "(property \"Reference\" \"NT1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(net_tie_pad_groups \"1, 2\")\n", at.x, at.y);
    for (int i = 0; i < 2; ++i) {
        const double x = at.x + (i == 0 ? -0.5 : 0.5);
        const double box[4] = {x - 0.5, at.y - 0.4, x + 0.5, at.y + 0.4};
        set_box(add_shape(CORNERED, 1 + i, 1U), box);
        mt_add("(pad \"%d\" smd rect (at %.1f 0) (size 1 0.8) (layers \"F.Cu\") (net \"%s\")"
               " (uuid NT1_%d))\n", i + 1, i == 0 ? -0.5 : 0.5, net_name(1 + i), i + 1);
    }
    mt_add(")\n");
}

/* A pin of another net in the middle of a square opening of the plane. */
static void draw_pin(size_t number, const double box[4])
{
    const Point middle = {(box[0] + box[2]) / 2.0, (box[1] + box[3]) / 2.0};
    const double half = (box[2] - box[0]) / 2.0 - 0.5;
    const double pad[4] = {middle.x - half, middle.y - half, middle.x + half, middle.y + half};
    mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid H%zu) (at %.6f %.6f)\n"
           "(property \"Reference\" \"H%zu\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole rect (at 0 0) (size %.6f %.6f) (drill 0.2) (layers \"*.Cu\")"
           " (net \"N6\") (uuid H%zu_1)))\n", number, middle.x, middle.y, number, 2.0 * half,
           2.0 * half, number);
    set_box(add_shape(CORNERED, 6, (1U << (int)LAYERS) - 1U), pad);
    facts.sizes[facts.hole_count - 1U] = sqrt(2.0) * (box[2] - box[0]);
}

/* The ground plane with openings, with clearance holes of other pins, and with pins of the ground that
 * have a thermal relief. */
static void draw_plane(void)
{
    CpBoardBox holes[WAY];
    const size_t count = (size_t)any(0, 7);
    const size_t pins = (size_t)any(0, 4);
    for (size_t i = 0U; i < count + pins; ++i) {
        Point at = point(any(10, 88), any(8, 70));
        const bool pin = (bool)(i >= count);
        const bool other = (bool)(!pin && i % 2U == 1U);
        const double size = any(1.4, 4.4);
        if (other) {
            /* Beneath a trace of SIG. */
            const Shape *trace = &shapes[(size_t)any(1, 5)];
            const Point middle = step_of(trace, (size_t)any(0.0, (double)steps_of(trace)), steps_of(trace));
            at = point(middle.x - size / 2.0 + any(-1, 1), middle.y - size / 2.0 + any(-1, 1));
        }
        const double box[4] = {at.x, at.y, at.x + (pin ? 2.4 : other ? size : any(0.3, 9)),
                               at.y + (pin ? 2.4 : other ? size : any(0.3, 9))};
        holes[i].min = board_point((Point){box[0], box[1]});
        holes[i].max = board_point((Point){box[2], box[3]});
        if (!pin) {
            Shape *hole = &facts.holes[facts.hole_count];
            facts.hole_count++;
            hole->kind = CORNERED;
            set_box(hole, box);
            if (other) {
                draw_pin(i, box);
            }
            continue;
        }
        const Point middle = {at.x + 1.2, at.y + 1.2};
        mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid G%zu) (at %.6f %.6f)\n"
               "(property \"Reference\" \"G%zu\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole rect (at 0 0) (size 1.4 1.4) (drill 0.8) (layers \"*.Cu\")"
               " (net \"GND\") (uuid G%zu_1)))\n", i, middle.x, middle.y, i, i);
        for (int k = 0; k < 2; ++k) {
            const double x = k == 0 ? 1.3 : 0.2;
            const double y = k == 0 ? 0.2 : 1.3;
            const CpBoardBox spoke = {board_point((Point){middle.x - x, middle.y - y}),
                                      board_point((Point){middle.x + x, middle.y + y})};
            mt_plane("GND", "In1.Cu", spoke, NULL, 0U);
        }
        const double pad[4] = {middle.x - 0.7, middle.y - 0.7, middle.x + 0.7, middle.y + 0.7};
        set_box(add_shape(CORNERED, GROUND, (1U << (int)LAYERS) - 1U), pad);
    }
    mt_plane("GND", "In1.Cu", (CpBoardBox){{MM, MM}, {99 * MM, 79 * MM}}, holes, count + pins);
}

/* A round cutout that is not on SIG. */
static void draw_cutout(void)
{
    Shape hole = {.kind = LINE, .layers = 15U, .net = -1};
    do {
        hole.points[0] = point(any(15, 85), any(12, 68));
        hole.points[1] = hole.points[0];
        hole.radius = round(any(0.5, 4) * 1000.0) / 1000.0;
    } while (to_signal(&hole) < 0.02);
    facts.cutout[0] = hole.points[0].x;
    facts.cutout[1] = hole.points[0].y;
    facts.cutout[2] = hole.radius;
    mt_add("(gr_circle (center %.6f %.6f) (end %.6f %.6f) (stroke (width 0.05) (type solid))"
           " (fill none) (layer \"Edge.Cuts\") (uuid cutout))\n", hole.points[0].x,
           hole.points[0].y, hole.points[0].x + hole.radius, hole.points[0].y);
}

/* Copper that the reader does not know, near SIG. */
static void draw_unknown(int kind)
{
    /* The first shapes are those of SIG. */
    const Shape *near = &shapes[(size_t)any(1, 5)];
    const Point place = step_of(near, steps_of(near) / 2U, steps_of(near));
    const Point at = point(place.x + any(-3, 3), place.y + any(-3, 3));
    const double box[4] = {at.x, at.y, at.x + 4, at.y + 3};
    if (kind == 0) {
        add_via(at, 3, 4, "(front_post_machining counterbore (size 4) (depth 0.2))");
        const Shape *bored = &shapes[shape_count - 1U];
        facts.cut = to_signal(bored);
        for (size_t i = 0U; i < shape_count; ++i) {
            if (shapes[i].net == (int)SIGNAL && shapes[i].kind == CORNERED) {
                facts.cut_pads = fmin(facts.cut_pads, between(&shapes[i], bored));
            }
        }
    } else if (kind == 1 || kind == 2) {
        /* It has no known copper, but it can have copper up to its outline. */
        Shape *area = add_shape(CORNERED, 5, 1U);
        set_box(area, box);
        facts.unknown = to_signal(area);
        shape_count--;
        mt_add(kind == 1 ? "(zone (net \"N5\") (layer \"F.Cu\") (uuid open) (hatch edge 0.5)"
                           " (connect_pads (clearance 0.2)) (min_thickness 0.2) (fill"
                           " (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts"
                           " (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))\n"
                         : "(gr_poly (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)"
                           " (xy %.6f %.6f)) (stroke (width 0) (type solid)) (fill hatch)"
                           " (layer \"F.Cu\") (net \"N5\") (uuid hatched))\n",
               box[0], box[1], box[2], box[1], box[2], box[3], box[0], box[3]);
    } else {
        mt_add("(gr_text \"HV 400\" (at %.6f %.6f) (layer \"F.Cu\") (uuid text) (effects"
               " (font (size 1.5 1.5) (thickness 0.3))))\n", at.x, at.y);
    }
}

static void draw(uint32_t number)
{
    static const Facts none = {.unknown = HUGE_VAL, .cut = HUGE_VAL,
                               .cut_pads = HUGE_VAL};
    seed = number * 7919U + 1U;
    shape_count = 0U;
    facts = none;
    mt_again();
    draw_signal();
    draw_cutout();
    const int others = (int)any(4, 16);
    for (int i = 0; i < others; ++i) {
        draw_other((int)any(0, 7), i);
    }
    if (chance(0.5)) {
        draw_tie();
    }
    draw_plane();
    if (number % 3U == 0U) {
        draw_unknown((int)(number / 3U % 4U));
    }
}

/* ---- The independent values --------------------------------------------------------------------- */

/* The smallest and the largest possible value, in the unit of the rule. */
typedef struct {
    double low;
    double high;
} Truth;

/* The distance from SIG to each other net that is not the ground. */
static Truth spacing(void)
{
    Truth truth = {HUGE_VAL, HUGE_VAL};
    for (size_t i = 0U; i < shape_count; ++i) {
        if (shapes[i].net != (int)SIGNAL && shapes[i].net != (int)GROUND) {
            truth.high = fmin(truth.high, to_signal(&shapes[i]));
        }
    }
    truth.low = fmin(truth.high, facts.unknown) - STEP;
    return truth;
}

/* The distance from the traces of SIG to the edge of the board and to the cutout. */
static Truth edge(void)
{
    double least = HUGE_VAL;
    for (size_t i = 0U; i < shape_count; ++i) {
        const Shape *shape = &shapes[i];
        const double radius = shape->radius;
        /* The pads do not count. */
        const bool trace = (bool)(shape->net == (int)SIGNAL && shape->kind != CORNERED);
        const size_t count = steps_of(shape);
        for (size_t k = 0U; trace && k < count; ++k) {
            const Point at = step_of(shape, k, count);
            const Point middle = {facts.cutout[0], facts.cutout[1]};
            least = fmin(least, fmin(fmin(at.x, 100.0 - at.x), fmin(at.y, 80.0 - at.y)) - radius);
            least = fmin(least, apart(at, middle) - facts.cutout[2] - radius);
        }
    }
    const Truth truth = {least - STEP, least};
    return truth;
}

/* The straight distance of the two pads of SIG. */
static Truth pads(void)
{
    const Shape *ends[2] = {NULL, NULL};
    for (size_t i = 0U; i < shape_count; ++i) {
        if (shapes[i].net == (int)SIGNAL && shapes[i].kind == CORNERED) {
            ends[ends[0] == NULL ? 0 : 1] = &shapes[i];
        }
    }
    const double least = between(ends[0], ends[1]);
    const Truth truth = {least - STEP, least};
    return truth;
}

/* The copper of SIG on all layers, on a grid. The holes of the vias can count or not. */
static Truth area(void)
{
    static uint8_t cells[GRID_Y][GRID_X];
    double sum = 0.0;
    double border = 0.0;
    memset(cells, 0, sizeof cells);
    for (size_t i = 0U; i < shape_count; ++i) {
        const Shape *shape = &shapes[i];
        const size_t count = steps_of(shape);
        for (size_t k = 0U; shape->net == (int)SIGNAL && k < count; k += 40U) {
            /* The cells around each part of the shape. */
            const Point at = step_of(shape, k, count);
            const double around = shape->kind == CORNERED ? 2.0 : shape->radius;
            const int reach = (int)ceil((around + STEP * 40.0) / CELL);
            const int x = (int)(at.x / CELL);
            const int y = (int)(at.y / CELL);
            for (int cell = 0; cell < (2 * reach + 1) * (2 * reach + 1); ++cell) {
                const int column = x - reach + cell % (2 * reach + 1);
                const int row = y - reach + cell / (2 * reach + 1);
                const Point middle = {((double)column + 0.5) * CELL, ((double)row + 0.5) * CELL};
                if (column >= 0 && column < (int)GRID_X && row >= 0 && row < (int)GRID_Y
                    && to_shape(middle, shape) <= 0.0) {
                    cells[row][column] = (uint8_t)(cells[row][column] | shape->layers);
                }
            }
        }
        border += shape->net == (int)SIGNAL ? (double)count * STEP * 2.0 + 4.0 : 0.0;
    }
    for (int i = 0; i < (int)GRID_X * (int)GRID_Y; ++i) {
        const unsigned layers = cells[i / (int)GRID_X][i % (int)GRID_X];
        sum += CELL * CELL * (double)((layers & 1U) + ((layers >> 1U) & 1U) + ((layers >> 2U) & 1U)
                                      + ((layers >> 3U) & 1U));
    }
    /* Each cell on the border can be wrong by a half, and many of them together by much less. */
    const double error = 0.02 + border * CELL / 20.0;
    const Truth truth = {sum - error - 0.3 * (double)facts.vias, sum + error};
    return truth;
}

/* No other opening, via or pin is at this opening. own is the net of the pin in it. */
static bool is_alone(size_t number)
{
    const Shape *hole = &facts.holes[number];
    const Point middle = {(hole->points[0].x + hole->points[2].x) / 2.0,
                          (hole->points[0].y + hole->points[2].y) / 2.0};
    bool alone = true;
    for (size_t i = 0U; i < facts.hole_count; ++i) {
        alone = (bool)(alone && (i == number || between(&facts.holes[i], hole) > 0.1));
    }
    for (size_t i = 0U; i < shape_count; ++i) {
        const Shape *shape = &shapes[i];
        const bool own = (bool)(facts.sizes[number] > 0.0 && shape->kind == CORNERED
            && fabs(shape->points[0].x + shape->points[2].x - 2.0 * middle.x) < 1e-6
            && fabs(shape->points[0].y + shape->points[2].y - 2.0 * middle.y) < 1e-6);
        /* A pin of the ground has an opening of 0.5 mm. */
        alone = (bool)(alone && ((shape->layers & 2U) == 0U || own || between(shape, hole) > 0.6));
    }
    return alone;
}

/* The places where a trace of SIG has an opening beneath it. Two openings can be one place, and the trace
 * can cross an opening more than one time. So only 0 is clear. The same is true for an opening that the
 * trace only touches. The clearance hole of one pin counts only if it is larger than 4 mm. */
static Truth openings(void)
{
    Truth truth = {0.0, 0.0};
    for (size_t i = 0U; i < facts.hole_count; ++i) {
        const Shape *hole = &facts.holes[i];
        const double size = facts.sizes[i];
        const bool alone = is_alone(i);
        double deepest = 0.0;
        double nearest = HUGE_VAL;
        if (alone && size > 0.0 && size < 3.99) {
            continue;
        }
        for (size_t k = 0U; k < shape_count; ++k) {
            const Shape *shape = &shapes[k];
            const bool trace = (bool)(shape->net == (int)SIGNAL && shape->kind != CORNERED
                                      && (shape->layers == 1U || shape->layers == 8U));
            const size_t count = steps_of(shape);
            for (size_t step = 0U; trace && step < count; ++step) {
                const Point at = step_of(shape, step, count);
                const double x = fmin(at.x - hole->points[0].x, hole->points[2].x - at.x);
                const double y = fmin(at.y - hole->points[0].y, hole->points[2].y - at.y);
                deepest = fmax(deepest, fmin(x, y));
                nearest = fmin(nearest, to_shape(at, hole) - shape->radius);
            }
        }
        truth.low = deepest > 0.1 && (size > 4.01 || (alone && size == 0.0)) ? 1.0 : truth.low;
        truth.high += nearest < 0.1 ? 100.0 : 0.0;
    }
    return truth;
}

/* ---- The comparison ------------------------------------------------------------------------------- */

static size_t decided;
static size_t compared;

static void report(uint32_t item, uint32_t number, const Truth *truth)
{
    char where[96];
    (void)snprintf(where, sizeof where, "board %u, the independent value is %.6f to %.6f",
                   (unsigned)number, truth->low, truth->high);
    CHECK(false, cp_obl_rule(mt_rule(item))->name);
    ma_print(item, where);
}

/* A counterbore can only make a trace narrower and a distance larger, so a value that is already wrong stays
 * wrong. For the other rules it can correct the value. */
static bool stays_wrong(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_CURRENT_COPPER_WIDTH || rule == CP_OBL_DECOUPLING_PIN_DISTANCE
                  || rule == CP_OBL_GENERAL_VIA_COUNT);
}

/* The state agrees with the independent value for limits around it. Copper that a counterbore can cut
 * never passes. */
static void compare(uint32_t number, CpOblRuleId rule, const char *objects, Truth truth)
{
    static const double parts[] = {0.5, 0.9, 0.99, 0.999, 1.001, 1.01, 1.1, 2.0};
    const bool lower = (bool)(cp_obl_rule(rule)->bound == CP_OBL_BOUND_MIN);
    const bool count = (bool)(cp_obl_rule(rule)->quantity == CP_OBL_COUNT);
    const bool only_pads = (bool)(rule == CP_OBL_DECOUPLING_PIN_DISTANCE || rule == CP_OBL_GENERAL_DISTANCE);
    const bool cut = (bool)((only_pads ? facts.cut_pads : facts.cut) < 1.5);
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        const double base = isfinite(truth.high) ? truth.high : 5.0;
        /* The first limits of a count are just below the smallest possible count, and equal to it. */
        const double wanted = !count ? base * parts[i]
            : i < 2U ? fmax(0.0, truth.low - 1.0 + (double)i) : floor(base * parts[i]);
        const double small = count ? 0.0 : 1e-5 + 1e-6 * wanted;
        const int64_t limit = (int64_t)llround(wanted * 1e6);
        const uint32_t item = mt_obligation(rule, objects, lower ? limit : -1, lower ? -1 : limit);
        const CpOblState state = mt_judge_only(item)->state;
        const bool wrong_pass = lower ? truth.high < wanted - small : truth.low > wanted + small;
        /* A count that is equal to the limit is not a fault. */
        const bool wrong_fail = lower ? truth.low > wanted + small || (count && truth.low >= wanted)
                                      : truth.high < wanted - small || (count && truth.high <= wanted);
        compared++;
        decided += state == CP_OBL_PASS || state == CP_OBL_FAIL ? 1U : 0U;
        if ((state == CP_OBL_PASS && (wrong_pass || cut))
            || (state == CP_OBL_FAIL && (wrong_fail || (cut && !stays_wrong(rule))))) {
            report(item, number, &truth);
        }
    }
}

static void compare_board(uint32_t number)
{
    const Truth widths[2] = {{facts.narrow, facts.narrow}, {facts.wide, facts.wide}};
    const Truth vias = {(double)facts.vias, (double)facts.vias};
    compare(number, CP_OBL_CRITICAL_SPACING, "S:=SIG R:=GND", spacing());
    compare(number, CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=SIG", edge());
    compare(number, CP_OBL_CURRENT_COPPER_WIDTH, "S:=SIG", widths[0]);
    compare(number, CP_OBL_SWITCHING_NODE_AREA, "S:=SIG", area());
    compare(number, CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", openings());
    compare(number, CP_OBL_GENERAL_VIA_COUNT, "S:=SIG", vias);
    compare(number, CP_OBL_DECOUPLING_PIN_DISTANCE, "S:P1.1 V:P2.1", pads());
    compare(number, CP_OBL_GENERAL_DISTANCE, "S:P1 A:P2", pads());
    /* The rule has a minimum and a maximum, and here only the maximum decides. */
    compare(number, CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG", widths[1]);
}

void test_measure_shapes(void)
{
    mt_board();
    decided = 0U;
    compared = 0U;
    for (uint32_t i = 0U; i < (uint32_t)BOARDS; ++i) {
        draw(i);
        const bool good = mt_open();
        CHECK(good, "open a random board");
        if (good) {
            mt_measure_once();
            compare_board(i);
        }
    }
    printf("     %zu of %zu results pass or fail\n", decided, compared);
    CHECK(decided * 2U > compared, "most results are clear");
}
