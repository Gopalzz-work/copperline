#include "view_canvas.h"
#include "platform/platform.h"

enum {
    SAMPLES = 4,
    SAMPLE_STEP = CP_CANVAS_UNIT / SAMPLES,
    SAMPLE_HALF = SAMPLE_STEP / 2,
    ALL_SAMPLES = 16,
    CHECK_SHIFT = 22,
    ARC_STEPS = 256,
    PATH_POINTS = (2 * ARC_STEPS) + 1,
    /* The work for one sample line without its pixels. */
    LINE_WORK = 16,
    /* The work for one shape without its sample lines, also outside the
     * picture, and for one of the short lines of an arc. */
    SHAPE_WORK = 32,
    ARC_POINT_WORK = 64,
    /* A shorter line needs a finer unit for an exact direction. */
    SHORT_LINE = 1048576,
    FINER = 1024
};

/* One horizontal line of samples and the part of it that a shape covers, in
 * units. The part is empty when left is larger than right. */
typedef struct {
    int64_t y;
    int64_t left;
    int64_t right;
} Span;

/* Sample lines from first to last - 1. */
typedef struct {
    int64_t first;
    int64_t last;
} Lines;

typedef struct {
    double x;
    double y;
} Precise;

/* A part of a circle. from and to are relative to the centre. The sign of turn
 * is the direction from one to the other. */
typedef struct {
    Precise centre;
    Precise from;
    Precise to;
    double radius;
    double turn;
} ArcPart;

/* The corners of the short lines that replace an arc. */
typedef struct {
    CpCanvasPoint points[PATH_POINTS];
    size_t count;
} ArcPath;

static const CpCanvasRect no_pixels = {CP_CANVAS_MAX_SIDE, CP_CANVAS_MAX_SIDE, 0, 0};

static bool in_range(int32_t value)
{
    return (bool)(value >= -CP_CANVAS_MAX_COORD && value <= CP_CANVAS_MAX_COORD);
}

static bool point_ok(CpCanvasPoint point)
{
    return (bool)(in_range(point.x) && in_range(point.y));
}

static bool radius_ok(int32_t radius)
{
    return (bool)(radius >= 0 && radius <= CP_CANVAS_MAX_COORD);
}

/* About each 10 ms, look if the caller stops the operation. A stopped picture
 * is a picture with too much work. */
void cp_canvas_add_work(CpCanvas *canvas, uint64_t work)
{
    uint64_t before = canvas->work;
    uint64_t free_work = UINT64_MAX - before;
    canvas->work += work < free_work ? work : free_work;
    if ((before >> CHECK_SHIFT) != (canvas->work >> CHECK_SHIFT)
        && cp_platform_interrupted()) {
        canvas->work = UINT64_MAX;
    }
}

bool cp_canvas_too_much_work(const CpCanvas *canvas)
{
    return (bool)(canvas->work > CP_CANVAS_MAX_WORK);
}

static int64_t smaller(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

/* The first sample whose centre is at or after a position. */
static int64_t sample_from(int64_t position)
{
    int64_t shifted = position - (int64_t)SAMPLE_HALF + (int64_t)SAMPLE_STEP - 1;
    int64_t index = shifted / (int64_t)SAMPLE_STEP;
    return (shifted % (int64_t)SAMPLE_STEP) < 0 ? index - 1 : index;
}

static int64_t sample_centre(int64_t index)
{
    return (index * (int64_t)SAMPLE_STEP) + (int64_t)SAMPLE_HALF;
}

/* The largest whole number whose square is not larger than value. */
static int64_t root(uint64_t value)
{
    uint64_t result = 0U;
    uint64_t rest = value;
    for (uint64_t bit = (uint64_t)1U << 62U; bit > 0U; bit >>= 2U) {
        if (rest >= result + bit) {
            rest -= result + bit;
            result = (result >> 1U) + bit;
        } else {
            result >>= 1U;
        }
    }
    return (int64_t)result;
}

static void grow(CpCanvasRect *rect, const CpCanvasRect *add)
{
    rect->left = add->left < rect->left ? add->left : rect->left;
    rect->top = add->top < rect->top ? add->top : rect->top;
    rect->right = add->right > rect->right ? add->right : rect->right;
    rect->bottom = add->bottom > rect->bottom ? add->bottom : rect->bottom;
}

/* Set the samples of one line from first to last - 1. */
static void set_samples(CpCanvas *canvas, int64_t line, int64_t first, int64_t last)
{
    int64_t from = larger(first, 0);
    int64_t to = smaller(last, (int64_t)canvas->width * SAMPLES);
    if (line < 0 || line >= (int64_t)canvas->height * SAMPLES || from >= to) {
        return;
    }
    size_t row = (size_t)(line / SAMPLES) * (size_t)canvas->width;
    unsigned int shift = (unsigned int)(line % SAMPLES) * (unsigned int)SAMPLES;
    int64_t last_pixel = (to - 1) / SAMPLES;
    for (int64_t pixel = from / SAMPLES; pixel <= last_pixel; ++pixel) {
        unsigned int bits = 0x0FU;
        if (pixel == from / SAMPLES) {
            bits &= 0x0FU << (unsigned int)(from % SAMPLES);
        }
        if (pixel == last_pixel) {
            bits &= 0x0FU >> (unsigned int)((SAMPLES - 1) - ((to - 1) % SAMPLES));
        }
        bits = (bits & 0x0FU) << shift;
        uint16_t *cell = &canvas->mask[row + (size_t)pixel];
        *cell = (uint16_t)(*cell | bits);
    }
    CpCanvasRect touched = {(int32_t)(from / SAMPLES), (int32_t)(line / SAMPLES),
                            (int32_t)last_pixel + 1, (int32_t)(line / SAMPLES) + 1};
    grow(&canvas->used, &touched);
    cp_canvas_add_work(canvas, (uint64_t)(last_pixel + 1 - (from / SAMPLES)));
}

static void draw_span(CpCanvas *canvas, int64_t line, const Span *span)
{
    cp_canvas_add_work(canvas, LINE_WORK);
    if (span->left <= span->right) {
        set_samples(canvas, line, sample_from(span->left), sample_from(span->right + 1));
    }
}

/* The sample lines of the picture that are between two points, or not more
 * than extra units above or below them. */
static Lines line_range(const CpCanvas *canvas, CpCanvasPoint a, CpCanvasPoint b,
                        int64_t extra)
{
    int64_t top = smaller(a.y, b.y) - extra;
    int64_t bottom = larger(a.y, b.y) + extra;
    Lines lines = {larger(sample_from(top), 0),
                   smaller(sample_from(bottom + 1), (int64_t)canvas->height * SAMPLES)};
    return lines;
}

/* Add the part of a line that a circle covers. */
static void add_circle(Span *span, CpCanvasPoint centre, int64_t radius)
{
    int64_t dy = span->y - centre.y;
    if (dy >= -radius && dy <= radius) {
        int64_t half = root((uint64_t)((radius * radius) - (dy * dy)));
        span->left = smaller(span->left, centre.x - half);
        span->right = larger(span->right, centre.x + half);
    }
}

/* The horizontal position of an edge at a height between its ends. The edge
 * must go down, so that both directions give the same result. */
static int64_t edge_at(CpCanvasPoint upper, CpCanvasPoint lower, int64_t y)
{
    int64_t height = (int64_t)lower.y - upper.y;
    int64_t product = (y - upper.y) * ((int64_t)lower.x - upper.x);
    int64_t offset = product / height;
    return (int64_t)upper.x + ((product % height) < 0 ? offset - 1 : offset);
}

static void add_edge(Span *span, CpCanvasPoint from, CpCanvasPoint to)
{
    CpCanvasPoint upper = from.y <= to.y ? from : to;
    CpCanvasPoint lower = from.y <= to.y ? to : from;
    if (span->y >= upper.y && span->y <= lower.y && upper.y != lower.y) {
        int64_t x = edge_at(upper, lower, span->y);
        span->left = smaller(span->left, x);
        span->right = larger(span->right, x);
    }
}

static Span empty_span(int64_t line)
{
    Span span = {sample_centre(line), INT64_MAX / 2, INT64_MIN / 2};
    return span;
}

bool cp_canvas_start(CpCanvas *canvas, int32_t width, int32_t height,
                     CpCanvasColour background)
{
    if (width < 1 || height < 1 || width > CP_CANVAS_MAX_SIDE
        || height > CP_CANVAS_MAX_SIDE) {
        return false;
    }
    canvas->width = width;
    canvas->height = height;
    canvas->work = 0U;
    canvas->used = no_pixels;
    canvas->polygon = no_pixels;
    size_t pixels = (size_t)width * (size_t)height;
    for (size_t i = 0U; i < pixels; ++i) {
        canvas->mask[i] = 0U;
        canvas->crossings[i] = 0U;
    }
    size_t at = 0U;
    for (int32_t y = 0; y < height; ++y) {
        canvas->rows[at] = 0U;
        at++;
        for (int32_t x = 0; x < width; ++x) {
            canvas->rows[at] = background.red;
            canvas->rows[at + 1U] = background.green;
            canvas->rows[at + 2U] = background.blue;
            at += 3U;
        }
    }
    return true;
}

bool cp_canvas_circle(CpCanvas *canvas, CpCanvasPoint centre, int32_t radius)
{
    if (!point_ok(centre) || !radius_ok(radius) || cp_canvas_too_much_work(canvas)) {
        return false;
    }
    cp_canvas_add_work(canvas, SHAPE_WORK);
    Lines lines = line_range(canvas, centre, centre, radius);
    for (int64_t line = lines.first; line < lines.last; ++line) {
        Span span = empty_span(line);
        add_circle(&span, centre, radius);
        draw_span(canvas, line, &span);
    }
    return true;
}

bool cp_canvas_ring(CpCanvas *canvas, CpCanvasPoint centre, int32_t inner,
                    int32_t outer)
{
    if (!point_ok(centre) || !radius_ok(inner) || !radius_ok(outer) || inner > outer
        || cp_canvas_too_much_work(canvas)) {
        return false;
    }
    cp_canvas_add_work(canvas, SHAPE_WORK);
    Lines lines = line_range(canvas, centre, centre, outer);
    for (int64_t line = lines.first; line < lines.last; ++line) {
        Span whole = empty_span(line);
        Span hole = empty_span(line);
        add_circle(&whole, centre, outer);
        add_circle(&hole, centre, inner);
        if (hole.left < hole.right) {
            Span left = {whole.y, whole.left, hole.left};
            whole.left = hole.right;
            draw_span(canvas, line, &left);
        }
        draw_span(canvas, line, &whole);
    }
    return true;
}

/* The vector from the middle of a line to its left side. */
static CpCanvasPoint line_side(CpCanvasPoint from, CpCanvasPoint to, int32_t radius)
{
    int64_t dx = (int64_t)to.x - from.x;
    int64_t dy = (int64_t)to.y - from.y;
    CpCanvasPoint side = {0, 0};
    for (unsigned int i = 0U; i < 2U && dx > -SHORT_LINE && dx < SHORT_LINE
             && dy > -SHORT_LINE && dy < SHORT_LINE; ++i) {
        dx *= FINER;
        dy *= FINER;
    }
    int64_t length = root((uint64_t)(dx * dx) + (uint64_t)(dy * dy));
    if (length > 0) {
        side.x = (int32_t)((-dy * radius) / length);
        side.y = (int32_t)((dx * radius) / length);
    }
    return side;
}

bool cp_canvas_line(CpCanvas *canvas, CpCanvasPoint from, CpCanvasPoint to,
                    int32_t radius)
{
    if (!point_ok(from) || !point_ok(to) || !radius_ok(radius)
        || cp_canvas_too_much_work(canvas)) {
        return false;
    }
    cp_canvas_add_work(canvas, SHAPE_WORK);
    CpCanvasPoint side = line_side(from, to, radius);
    const CpCanvasPoint corners[4] = {
        {from.x + side.x, from.y + side.y}, {to.x + side.x, to.y + side.y},
        {to.x - side.x, to.y - side.y}, {from.x - side.x, from.y - side.y}
    };
    Lines lines = line_range(canvas, from, to, radius);
    for (int64_t line = lines.first; line < lines.last; ++line) {
        Span span = empty_span(line);
        add_circle(&span, from, radius);
        add_circle(&span, to, radius);
        for (size_t i = 0U; i < 4U; ++i) {
            add_edge(&span, corners[i], corners[(i + 1U) % 4U]);
        }
        draw_span(canvas, line, &span);
    }
    return true;
}

bool cp_canvas_box(CpCanvas *canvas, CpCanvasPoint top_left, CpCanvasPoint bottom_right)
{
    if (!point_ok(top_left) || !point_ok(bottom_right)
        || top_left.x > bottom_right.x || top_left.y > bottom_right.y) {
        return false;
    }
    int64_t first = larger(sample_from(top_left.y), 0);
    int64_t last = smaller(sample_from(bottom_right.y), (int64_t)canvas->height * SAMPLES);
    for (int64_t line = first; line < last; ++line) {
        set_samples(canvas, line, sample_from(top_left.x), sample_from(bottom_right.x));
    }
    return true;
}

bool cp_canvas_edge(CpCanvas *canvas, CpCanvasPoint from, CpCanvasPoint to)
{
    if (!point_ok(from) || !point_ok(to) || cp_canvas_too_much_work(canvas)) {
        return false;
    }
    cp_canvas_add_work(canvas, SHAPE_WORK);
    CpCanvasPoint upper = from.y <= to.y ? from : to;
    CpCanvasPoint lower = from.y <= to.y ? to : from;
    int64_t first = larger(sample_from(upper.y), 0);
    int64_t last = smaller(sample_from(lower.y), (int64_t)canvas->height * SAMPLES);
    cp_canvas_add_work(canvas, last > first ? (uint64_t)(last - first) : 1U);
    for (int64_t line = first; line < last; ++line) {
        int64_t sample = larger(sample_from(edge_at(upper, lower, sample_centre(line))), 0);
        CpCanvasRect touched = {canvas->width, (int32_t)(line / SAMPLES), 0,
                                (int32_t)(line / SAMPLES) + 1};
        if (sample < (int64_t)canvas->width * SAMPLES) {
            unsigned int bit = (unsigned int)(((line % SAMPLES) * SAMPLES) + (sample % SAMPLES));
            size_t cell = ((size_t)(line / SAMPLES) * (size_t)canvas->width)
                + (size_t)(sample / SAMPLES);
            canvas->crossings[cell] = (uint16_t)(canvas->crossings[cell] ^ (1U << bit));
            touched.left = (int32_t)(sample / SAMPLES);
            touched.right = touched.left + 1;
        }
        grow(&canvas->polygon, &touched);
    }
    return true;
}

/* Each crossing changes between outside and inside for all samples to its
 * right. Do this for the four sample lines of a pixel row together. */
void cp_canvas_polygon_close(CpCanvas *canvas)
{
    CpCanvasRect area = canvas->polygon;
    for (int32_t y = area.top; y < area.bottom; ++y) {
        size_t row = (size_t)y * (size_t)canvas->width;
        unsigned int inside = 0U;
        int32_t right = area.right;
        for (int32_t x = area.left; x < canvas->width && (x < area.right || inside != 0U); ++x) {
            unsigned int cell = canvas->crossings[row + (size_t)x];
            canvas->crossings[row + (size_t)x] = 0U;
            cell ^= (cell << 1U) & 0xEEEEU;
            cell ^= (cell << 2U) & 0xCCCCU;
            cell ^= inside * 0x0FU;
            inside = (cell >> 3U) & 0x1111U;
            canvas->mask[row + (size_t)x] = (uint16_t)(canvas->mask[row + (size_t)x] | cell);
            right = x + 1;
        }
        CpCanvasRect touched = {area.left, y, right, y + 1};
        grow(&canvas->used, &touched);
        cp_canvas_add_work(canvas, right > area.left ? (uint64_t)(right - area.left) : 1U);
    }
    canvas->polygon = no_pixels;
}

static Precise precise(CpCanvasPoint point)
{
    Precise result = {(double)point.x, (double)point.y};
    return result;
}

static CpCanvasPoint nearest(Precise point)
{
    const double limit = (double)CP_CANVAS_MAX_COORD;
    double values[2] = {point.x, point.y};
    for (size_t i = 0U; i < 2U; ++i) {
        values[i] = values[i] < 0.0 ? values[i] - 0.5 : values[i] + 0.5;
        values[i] = values[i] > limit ? limit : values[i];
        values[i] = values[i] < -limit ? -limit : values[i];
    }
    CpCanvasPoint result = {(int32_t)values[0], (int32_t)values[1]};
    return result;
}

/* The length of a vector of at most 2^32 units. The functions for arcs put
 * each product in its own statement, so that no compiler joins a product and a
 * sum into one operation with a different last bit. */
static double length_of(Precise vector)
{
    double xx = vector.x * vector.x;
    double yy = vector.y * vector.y;
    double squared = xx + yy;
    if (squared < 1.0) {
        return 0.0;
    }
    double result = (double)root((uint64_t)squared);
    for (unsigned int step = 0U; step < 4U; ++step) {
        double quotient = squared / result;
        double sum = result + quotient;
        result = sum / 2.0;
    }
    return result;
}

static double cross_of(Precise a, Precise b)
{
    double first = a.x * b.y;
    double second = a.y * b.x;
    return first - second;
}

/* The point halfway along a part of a circle, relative to the centre. */
static Precise arc_middle(const ArcPart *part)
{
    Precise sum = {part->from.x + part->to.x, part->from.y + part->to.y};
    Precise result = {-part->from.y, part->from.x};
    double length = length_of(sum);
    double side = cross_of(part->from, part->to);
    bool reverse = (bool)(part->turn < 0.0);
    if (length <= 0.0) {
        /* Half of a circle: turn one end by 90 degrees. */
        result.x = reverse ? -result.x : result.x;
        result.y = reverse ? -result.y : result.y;
        return result;
    }
    /* The sum points to the wrong side for more than half of a circle. */
    double scale = part->radius / length;
    if ((side < 0.0) != reverse && side != 0.0) {
        scale = -scale;
    }
    result.x = sum.x * scale;
    result.y = sum.y * scale;
    return result;
}

/* Add the end points of short lines along a part of a circle, without its
 * start. More lines are necessary for a larger radius. */
static void add_arc_part(ArcPath *path, const ArcPart *part)
{
    Precise points[ARC_STEPS + 1];
    size_t steps = 4U;
    while (steps < (size_t)ARC_STEPS && (double)(steps * steps) * 6.0 < part->radius) {
        steps *= 2U;
    }
    points[0] = part->from;
    points[steps] = part->to;
    for (size_t step = steps; step > 1U; step /= 2U) {
        ArcPart piece = *part;
        for (size_t i = 0U; i < steps; i += step) {
            piece.from = points[i];
            piece.to = points[i + step];
            points[i + (step / 2U)] = arc_middle(&piece);
        }
    }
    for (size_t i = 1U; i <= steps && path->count < (size_t)PATH_POINTS; ++i) {
        Precise point = {points[i].x + part->centre.x, points[i].y + part->centre.y};
        path->points[path->count] = nearest(point);
        path->count++;
    }
}

/* The centre of the circle through the origin and two points. turn is their
 * cross product. Return false when the arc is almost straight: less than 1/16
 * pixel from its chord, or with a radius outside the coordinate limit. */
static bool find_centre(Precise middle, Precise end, double turn, Precise *centre)
{
    const double limit = (double)CP_CANVAS_MAX_COORD;
    double mx = middle.x * middle.x;
    double my = middle.y * middle.y;
    double ex = end.x * end.x;
    double ey = end.y * end.y;
    double middle_squared = mx + my;
    double end_squared = ex + ey;
    double x1 = end.y * middle_squared;
    double x2 = middle.y * end_squared;
    double y1 = middle.x * end_squared;
    double y2 = end.x * middle_squared;
    double divisor = 2.0 * turn;
    double height = (turn < 0.0 ? -turn : turn) / length_of(end);
    if (height < 4.0) {
        return false;
    }
    centre->x = (x1 - x2) / divisor;
    centre->y = (y1 - y2) / divisor;
    return (bool)(centre->x > -limit && centre->x < limit
                  && centre->y > -limit && centre->y < limit);
}

/* An arc with the same start and end is a full circle. middle is the opposite
 * point. */
static bool draw_full_circle(CpCanvas *canvas, CpCanvasPoint start, CpCanvasPoint middle,
                             int32_t radius)
{
    Precise across = {(double)middle.x - (double)start.x, (double)middle.y - (double)start.y};
    int64_t size = (int64_t)(length_of(across) / 2.0);
    CpCanvasPoint centre = {(int32_t)(((int64_t)start.x + middle.x) / 2),
                            (int32_t)(((int64_t)start.y + middle.y) / 2)};
    return cp_canvas_ring(canvas, centre, (int32_t)larger(size - radius, 0),
                          (int32_t)smaller(size + radius, CP_CANVAS_MAX_COORD));
}

/* Change an arc to short lines. Its start and end stay exact. */
static bool find_path(CpCanvas *canvas, ArcPath *path, const CpCanvasPoint points[3])
{
    if (!point_ok(points[0]) || !point_ok(points[1]) || !point_ok(points[2])
        || cp_canvas_too_much_work(canvas)) {
        return false;
    }
    Precise start = precise(points[0]);
    Precise middle = precise(points[1]);
    Precise end = precise(points[2]);
    middle.x -= start.x;
    middle.y -= start.y;
    end.x -= start.x;
    end.y -= start.y;
    double turn = cross_of(middle, end);
    Precise centre = {0.0, 0.0};
    path->points[0] = points[0];
    path->count = 1U;
    if (find_centre(middle, end, turn, &centre)) {
        const Precise board_centre = {centre.x + start.x, centre.y + start.y};
        const Precise rays[3] = {
            {-centre.x, -centre.y},
            {middle.x - centre.x, middle.y - centre.y},
            {end.x - centre.x, end.y - centre.y}
        };
        const ArcPart first = {board_centre, rays[0], rays[1], length_of(rays[0]), turn};
        const ArcPart second = {board_centre, rays[1], rays[2], length_of(rays[0]), turn};
        add_arc_part(path, &first);
        add_arc_part(path, &second);
    } else {
        path->points[1] = points[1];
        path->points[2] = points[2];
        path->count = 3U;
    }
    path->points[path->count - 1U] = points[2];
    cp_canvas_add_work(canvas, (uint64_t)path->count * (uint64_t)ARC_POINT_WORK);
    return true;
}

bool cp_canvas_arc(CpCanvas *canvas, const CpCanvasPoint points[3], int32_t radius)
{
    ArcPath path;
    if (!radius_ok(radius)) {
        return false;
    }
    if (points[0].x == points[2].x && points[0].y == points[2].y) {
        return (bool)(point_ok(points[0]) && point_ok(points[1])
                      && draw_full_circle(canvas, points[0], points[1], radius));
    }
    if (!find_path(canvas, &path, points)) {
        return false;
    }
    bool ok = true;
    for (size_t i = 1U; i < path.count && ok; ++i) {
        ok = cp_canvas_line(canvas, path.points[i - 1U], path.points[i], radius);
    }
    return ok;
}

bool cp_canvas_edge_arc(CpCanvas *canvas, const CpCanvasPoint points[3])
{
    ArcPath path;
    if (!find_path(canvas, &path, points)) {
        return false;
    }
    bool ok = true;
    for (size_t i = 1U; i < path.count && ok; ++i) {
        ok = cp_canvas_edge(canvas, path.points[i - 1U], path.points[i]);
    }
    return ok;
}

/* The number of samples in a pixel that are set. */
static unsigned int sample_count(unsigned int cell)
{
    unsigned int count = cell - ((cell >> 1U) & 0x5555U);
    count = (count & 0x3333U) + ((count >> 2U) & 0x3333U);
    count = (count + (count >> 4U)) & 0x0F0FU;
    return (count + (count >> 8U)) & 0x1FU;
}

static uint8_t blend(uint8_t below, uint8_t above, unsigned int amount)
{
    unsigned int full = (unsigned int)ALL_SAMPLES * 255U;
    unsigned int sum = (below * (full - amount)) + (above * amount);
    return (uint8_t)((sum + (full / 2U)) / full);
}

static void paint_pixel(uint8_t *pixel, CpCanvasColour colour, unsigned int amount)
{
    if (amount == 0U) {
        return;
    }
    pixel[0] = blend(pixel[0], colour.red, amount);
    pixel[1] = blend(pixel[1], colour.green, amount);
    pixel[2] = blend(pixel[2], colour.blue, amount);
}

void cp_canvas_paint(CpCanvas *canvas, CpCanvasColour colour)
{
    CpCanvasRect area = canvas->used;
    size_t stride = 1U + (3U * (size_t)canvas->width);
    for (int32_t y = area.top; y < area.bottom; ++y) {
        size_t cell = ((size_t)y * (size_t)canvas->width) + (size_t)area.left;
        uint8_t *pixel = canvas->rows + ((size_t)y * stride) + 1U + (3U * (size_t)area.left);
        for (int32_t x = area.left; x < area.right; ++x) {
            unsigned int amount = sample_count(canvas->mask[cell]) * colour.opacity;
            paint_pixel(pixel, colour, amount);
            canvas->mask[cell] = 0U;
            cell++;
            pixel += 3;
        }
    }
    canvas->used = no_pixels;
}

CpCanvasColour cp_canvas_pixel(const CpCanvas *canvas, int32_t x, int32_t y)
{
    CpCanvasColour colour = {0U, 0U, 0U, 0U};
    if (x >= 0 && y >= 0 && x < canvas->width && y < canvas->height) {
        size_t at = ((size_t)y * (1U + (3U * (size_t)canvas->width))) + 1U + (3U * (size_t)x);
        colour.red = canvas->rows[at];
        colour.green = canvas->rows[at + 1U];
        colour.blue = canvas->rows[at + 2U];
        colour.opacity = 255U;
    }
    return colour;
}
