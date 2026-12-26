/* Change one file of a correct package of KiCad, and say if its image differs.
 * Usage: copperline-fab-mutate <file> <kind> <seed> <new file>
 *        copperline-fab-mutate <file> compare <first> <other file>
 * The first form writes the new file and "differs", "same" or "none" for a file without a
 * place for the change. The second one compares two files at each object of the first one,
 * from the object with this number. The reader and the image here are independent of the engine. There are two comparisons:
 * - A raster around the change. A place differs when it is more than TOLERANCE from the image
 *   of KiCad, or more than TOLERANCE in it and empty.
 * - The connected pieces and the holes, from the exact parts of rows and columns with a
 *   distance of ROW. This sees a slit or a strip of each width. A piece or a hole that is not
 *   larger than SMALL does not count.
 * A file with another attribute, with another hole, or with an aperture in a region, always
 * differs. */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TEXT = 4194304, POINTS = 400000, SHAPES = 40000, APERTURES = 2048, MACRO_POINTS = 200000, FLASHES = 20000,
       DRAWS = 100000, RUNS = 4096, NODES = 200000, STUBS = 4 };
/* All lengths are in mm. The largest tolerance of the check is 0.013 mm, and KiCad draws
 * round shapes with an error of 0.005 mm. */
#define TOLERANCE 0.022
#define STEP 0.004
#define ROW 0.001
#define SMALL 0.012
/* Two parts of the image with a smaller distance touch, because the files are rounded. */
#define TOUCH 0.00001
#define PI 3.14159265358979323846

typedef struct { double x; double y; } Point;
/* A line or a filled contour, with a radius around it. */
typedef struct {
    size_t first;
    size_t count;
    double radius;
    bool area;
    int aperture;
    Point low;
    Point high;
} Shape;
typedef struct { Point points[POINTS]; size_t point_count; Shape shapes[SHAPES]; size_t count; } Image;
typedef struct { char name[32]; int number; double p[24]; int count; } Aperture;
typedef struct { char name[32]; size_t first; size_t count; } Macro;
typedef struct { size_t line; size_t end; int aperture; Point at; } Flash;
/* A line, an arc or a region, with its bytes in the file. mode is 1 to 3, or 0 for a region. */
typedef struct { size_t line; size_t end; int mode; double width; Point from; Point to; Point middle; } Draw;

typedef enum {
    KIND_AREA = 0, KIND_FLASH, KIND_LINE, KIND_WIDTH, KIND_PIECES, KIND_WINDOW, KIND_APERTURE, KIND_ATTRIBUTE,
    KIND_DELETE, KIND_MOVE, KIND_ARC, KIND_HOLE, KIND_SLIT, KIND_COMPARE, KIND_COUNT
} Kind;

static char text[TEXT];
static char changed[TEXT];
static Image before;
static Image after;
static Aperture apertures[APERTURES];
static size_t aperture_count;
static Macro macros[APERTURES];
static size_t macro_count;
static Point macro_points[MACRO_POINTS];
static size_t macro_point_count;
static Flash flashes[FLASHES];
static size_t flash_count;
static Draw draws[DRAWS];
static size_t draw_count;
static unsigned random_state;

static unsigned random_to(unsigned limit)
{
    random_state = random_state * 1664525U + 1013904223U;
    return (random_state >> 8U) % limit;
}

static double random_between(double low, double high)
{
    return low + (high - low) * (double)random_to(1000000U) / 1000000.0;
}

static void stop(const char *message)
{
    printf("%s\n", message);
    exit(2);
}

static void add_point(Image *image, double x, double y)
{
    if (image->point_count >= (size_t)POINTS || image->count >= (size_t)SHAPES) {
        stop("The file is too large for this test.");
    }
    Point point = {x, y};
    Shape *shape = &image->shapes[image->count];
    image->points[image->point_count++] = point;
    shape->count++;
    shape->low.x = fmin(shape->low.x, x);
    shape->low.y = fmin(shape->low.y, y);
    shape->high.x = fmax(shape->high.x, x);
    shape->high.y = fmax(shape->high.y, y);
}

static void start_shape(Image *image, bool area, double radius)
{
    Shape shape = {image->point_count, 0U, radius, area, 0, {1e9, 1e9}, {-1e9, -1e9}};
    image->shapes[image->count] = shape;
}

static void end_shape(Image *image)
{
    image->count += image->shapes[image->count].count > 0U ? 1U : 0U;
}

/* The points of an arc after its start. */
static void add_arc(Image *image, Point from, Point to, Point middle, bool clockwise)
{
    double begin = atan2(from.y - middle.y, from.x - middle.x);
    double sweep = atan2(to.y - middle.y, to.x - middle.x) - begin;
    double radius = hypot(from.x - middle.x, from.y - middle.y);
    sweep += !clockwise && sweep <= 1e-12 ? 2.0 * PI : 0.0;
    sweep -= clockwise && sweep >= -1e-12 ? 2.0 * PI : 0.0;
    for (int i = 1; i <= 90; ++i) {
        double angle = begin + sweep * i / 90.0;
        add_point(image, middle.x + radius * cos(angle), middle.y + radius * sin(angle));
    }
}

static const Aperture *find_aperture(int number)
{
    const Aperture *found = NULL;
    for (size_t i = 0U; i < aperture_count && found == NULL; ++i) {
        found = apertures[i].number == number ? &apertures[i] : NULL;
    }
    if (found == NULL) {
        stop("An aperture is not defined.");
    }
    return found;
}

static Point turned(double x, double y, double degrees)
{
    double angle = degrees * PI / 180.0;
    Point point = {x * cos(angle) - y * sin(angle), x * sin(angle) + y * cos(angle)};
    return point;
}

/* The corners of an aperture around 0 0. radius is the radius around them, and a circle or
 * an oval has one or two points. */
static size_t corners_of(const Aperture *a, Point *out, double *radius)
{
    size_t count = 0U;
    *radius = 0.0;
    if (strcmp(a->name, "C") == 0) {
        Point zero = {0.0, 0.0};
        *radius = a->p[0] / 2.0;
        out[count++] = zero;
    } else if (strcmp(a->name, "O") == 0 || strcmp(a->name, "HorizOval") == 0) {
        bool turn = a->name[0] == 'H';
        *radius = turn ? a->p[0] / 2.0 : fmin(a->p[0], a->p[1]) / 2.0;
        Point one = {turn ? a->p[1] : a->p[0] / 2.0 - *radius, turn ? a->p[2] : a->p[1] / 2.0 - *radius};
        Point two = {turn ? a->p[3] : -one.x, turn ? a->p[4] : -one.y};
        out[count++] = one;
        out[count++] = two;
    } else if (strcmp(a->name, "R") == 0 || strcmp(a->name, "RotRect") == 0) {
        double x = a->p[0] / 2.0;
        double y = a->p[1] / 2.0;
        double angle = a->name[1] == '\0' ? 0.0 : a->p[2];
        out[count++] = turned(-x, -y, angle);
        out[count++] = turned(x, -y, angle);
        out[count++] = turned(x, y, angle);
        out[count++] = turned(-x, y, angle);
    } else if (strcmp(a->name, "RoundRect") == 0) {
        *radius = a->p[0];
        for (int i = 0; i < 4; ++i) {
            Point corner = {a->p[1 + 2 * i], a->p[2 + 2 * i]};
            out[count++] = corner;
        }
    } else if (strncmp(a->name, "Outline", 7U) == 0) {
        for (int i = 0; i < (a->count - 1) / 2; ++i) {
            out[count++] = turned(a->p[2 * i], a->p[2 * i + 1], a->p[a->count - 1]);
        }
    } else {
        for (size_t m = 0U; m < macro_count; ++m) {
            for (size_t i = 0U; strcmp(macros[m].name, a->name) == 0 && i < macros[m].count; ++i) {
                Point p = macro_points[macros[m].first + i];
                out[count++] = turned(p.x, p.y, a->p[0]);
            }
        }
    }
    return count;
}

static void read_macro(const char *start)
{
    Macro *macro = &macros[macro_count];
    if (sscanf(start, "%%AM%31[A-Za-z0-9]*", macro->name) != 1 || strncmp(macro->name, "FreePoly", 8U) != 0) {
        return;
    }
    const char *at = strstr(start, "4,1,");
    char *next = NULL;
    long count = strtol(at + 4, &next, 10);
    macro->first = macro_point_count;
    macro->count = (size_t)count;
    for (long i = 0; i < count; ++i) {
        Point point;
        point.x = strtod(next + 1, &next);
        point.y = strtod(next + 1, &next);
        macro_points[macro_point_count++] = point;
        next += next[1] == '\n' ? 1 : 0;
    }
    macro_count++;
}

static void read_aperture(const char *start)
{
    Aperture *a = &apertures[aperture_count];
    char *next = NULL;
    a->number = (int)strtol(start + 4, &next, 10);
    size_t len = strcspn(next, ",*");
    memcpy(a->name, next, len);
    a->name[len] = '\0';
    next += len;
    a->count = 0;
    while (*next == ',' || *next == 'X') {
        a->p[a->count++] = strtod(next + 1, &next);
    }
    aperture_count++;
}

static void add_flash(Image *image, const Aperture *a, Point at)
{
    static Point corners[MACRO_POINTS];
    double radius = 0.0;
    size_t count = corners_of(a, corners, &radius);
    start_shape(image, count > 2U, radius);
    image->shapes[image->count].aperture = a->number;
    for (size_t i = 0U; i < count; ++i) {
        add_point(image, at.x + corners[i].x, at.y + corners[i].y);
    }
    end_shape(image);
}

/* Read the forms of KiCad. clear objects do not occur in these files. */
static void read_image(const char *from, Image *image, bool keep)
{
    Point at = {0.0, 0.0};
    int selected = 0;
    int mode = 1;
    bool region = false;
    image->count = 0U;
    image->point_count = 0U;
    aperture_count = 0U;
    macro_count = 0U;
    macro_point_count = 0U;
    flash_count = keep ? 0U : flash_count;
    draw_count = keep ? 0U : draw_count;
    size_t region_line = 0U;
    for (const char *line = from; *line != '\0';) {
        const char *end = strchr(line, '\n');
        long x = 0;
        long y = 0;
        long i = 0;
        long j = 0;
        int op = 0;
        int number = 0;
        if (strncmp(line, "%AM", 3U) == 0) {
            read_macro(line);
        } else if (strncmp(line, "%ADD", 4U) == 0) {
            read_aperture(line);
        } else if (strncmp(line, "G36", 3U) == 0) {
            region = true;
            region_line = (size_t)(line - from);
        } else if (strncmp(line, "G37", 3U) == 0) {
            region = false;
            end_shape(image);
            if (keep && draw_count < (size_t)DRAWS && image->count > 0U) {
                Point low = image->shapes[image->count - 1U].low;
                Point high = image->shapes[image->count - 1U].high;
                Draw draw = {region_line, (size_t)(end + 1 - from), 0, 0.0, low, high, low};
                draws[draw_count++] = draw;
            }
        } else if (line[0] == 'G' && line[1] == '0' && line[2] >= '1' && line[2] <= '3') {
            mode = line[2] - '0';
        } else if (sscanf(line, "D%d*", &number) == 1) {
            selected = number;
        } else if (sscanf(line, "X%ldY%ldD0%d*", &x, &y, &op) == 3
                   || sscanf(line, "X%ldY%ldI%ldJ%ldD0%d*", &x, &y, &i, &j, &op) == 5) {
            Point to = {(double)x / 1e6, (double)y / 1e6};
            Point middle = {at.x + (double)i / 1e6, at.y + (double)j / 1e6};
            if (op == 3) {
                if (keep && flash_count < (size_t)FLASHES) {
                    Flash flash = {(size_t)(line - from), (size_t)(end + 1 - from), selected, to};
                    flashes[flash_count++] = flash;
                }
                add_flash(image, find_aperture(selected), to);
            } else if (region && op == 2) {
                start_shape(image, true, 0.0);
                add_point(image, to.x, to.y);
            } else if (op == 1) {
                if (!region) {
                    start_shape(image, false, find_aperture(selected)->p[0] / 2.0);
                    image->shapes[image->count].aperture = selected;
                    add_point(image, at.x, at.y);
                }
                if (mode == 1) {
                    add_point(image, to.x, to.y);
                } else {
                    add_arc(image, at, to, middle, mode == 2);
                }
                if (!region) {
                    end_shape(image);
                    if (keep && draw_count < (size_t)DRAWS) {
                        Draw draw = {(size_t)(line - from), (size_t)(end + 1 - from), mode,
                                     find_aperture(selected)->p[0], at, to, middle};
                        draws[draw_count++] = draw;
                    }
                }
            }
            at = to;
        }
        if (end == NULL) {
            break;
        }
        line = end + 1;
    }
}

static bool in_shape(const Image *image, const Shape *shape, double x, double y)
{
    double r = shape->radius;
    double best = 1e9;
    bool inside = false;
    if (x < shape->low.x - r || x > shape->high.x + r || y < shape->low.y - r || y > shape->high.y + r) {
        return false;
    }
    for (size_t i = 0U; i < shape->count; ++i) {
        Point a = image->points[shape->first + i];
        Point b = image->points[shape->first + (i + 1U) % shape->count];
        if (!shape->area && i + 1U == shape->count && shape->count > 1U) {
            break;
        }
        if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x)) {
            inside = !inside;
        }
        double dx = b.x - a.x;
        double dy = b.y - a.y;
        double square = dx * dx + dy * dy;
        double part = square > 0.0 ? fmin(fmax(((x - a.x) * dx + (y - a.y) * dy) / square, 0.0), 1.0) : 0.0;
        best = fmin(best, hypot(x - a.x - part * dx, y - a.y - part * dy));
    }
    return (shape->area && inside) || best < r;
}

static bool in_image(const Image *image, double x, double y)
{
    for (size_t i = 0U; i < image->count; ++i) {
        if (in_shape(image, &image->shapes[i], x, y)) {
            return true;
        }
    }
    return false;
}

/* The state of the image of KiCad changes in the circle with the tolerance. */
static bool edge_near(double x, double y, bool state)
{
    int reach = (int)(TOLERANCE / STEP);
    for (int i = -reach; i <= reach; ++i) {
        for (int k = -reach; k <= reach; ++k) {
            if (i * i + k * k <= reach * reach && in_image(&before, x + i * STEP, y + k * STEP) != state) {
                return true;
            }
        }
    }
    return false;
}

/* Compare the two images in a box at the points of a coarse raster. A very small difference
 * can be between them, and then the file counts as the same. */
static bool differs(Point low, Point high)
{
    for (double x = low.x; x <= high.x; x += STEP * 4.0) {
        for (double y = low.y; y <= high.y; y += STEP * 4.0) {
            bool old = in_image(&before, x, y);
            if (in_image(&after, x, y) != old && !edge_near(x, y, old)) {
                return true;
            }
        }
    }
    return false;
}

/* The parts of one row that are in the image. */
typedef struct { double low; double high; bool in; int node; } Run;
/* A piece or a hole of one of the two images. */
typedef struct { int parent; int image; int partner; double low[2]; double high[2]; } Node;
static Node nodes[NODES];
static int node_count;
static Run rows[2][2][RUNS];
static size_t row_counts[2][2];

static int root(int node)
{
    while (nodes[node].parent != node) {
        nodes[node].parent = nodes[nodes[node].parent].parent;
        node = nodes[node].parent;
    }
    return node;
}

static void place_node(Node *node, double x, double y)
{
    node->low[0] = fmin(node->low[0], x);
    node->low[1] = fmin(node->low[1], y);
    node->high[0] = fmax(node->high[0], x);
    node->high[1] = fmax(node->high[1], y);
}

static int new_node(int image)
{
    if (node_count >= (int)NODES) {
        stop("The image has too many pieces for this test.");
    }
    Node node = {node_count, image, -1, {1e9, 1e9}, {-1e9, -1e9}};
    nodes[node_count] = node;
    return node_count++;
}

/* A coordinate along the row, or across it. */
static double along(Point point, bool columns)
{
    return columns ? point.y : point.x;
}

/* Add the part of the row in a circle, and in the band of a side with a radius. */
static size_t side_parts(Point a, Point b, double radius, double y, bool columns, Run *out)
{
    double ax = along(a, columns);
    double ay = along(a, !columns);
    double bx = along(b, columns);
    double by = along(b, !columns);
    double low = 1e9;
    double high = -1e9;
    if (fabs(y - ay) < radius) {
        double half = sqrt(radius * radius - (y - ay) * (y - ay));
        low = fmin(low, ax - half);
        high = fmax(high, ax + half);
    }
    if (fabs(y - by) < radius) {
        double half = sqrt(radius * radius - (y - by) * (y - by));
        low = fmin(low, bx - half);
        high = fmax(high, bx + half);
    }
    double length = hypot(bx - ax, by - ay);
    if (length > 0.0) {
        /* The four sides of the band cross the row at most two times. */
        double nx = -(by - ay) / length * radius;
        double ny = (bx - ax) / length * radius;
        const double cx[4] = {ax + nx, bx + nx, bx - nx, ax - nx};
        const double cy[4] = {ay + ny, by + ny, by - ny, ay - ny};
        for (int i = 0; i < 4; ++i) {
            int k = (i + 1) % 4;
            if ((cy[i] > y) != (cy[k] > y)) {
                double x = cx[i] + (y - cy[i]) / (cy[k] - cy[i]) * (cx[k] - cx[i]);
                low = fmin(low, x);
                high = fmax(high, x);
            }
        }
    }
    if (low >= high) {
        return 0U;
    }
    Run run = {low, high, true, -1};
    out[0] = run;
    return 1U;
}

static int by_low(const void *left, const void *right)
{
    double a = ((const Run *)left)->low;
    double b = ((const Run *)right)->low;
    return a < b ? -1 : a > b ? 1 : 0;
}

static int by_value(const void *left, const void *right)
{
    double a = *(const double *)left;
    double b = *(const double *)right;
    return a < b ? -1 : a > b ? 1 : 0;
}

static void need_place(size_t count)
{
    if (count + 2U >= (size_t)RUNS) {
        stop("A row has too many parts for this test.");
    }
}

/* All parts of the row in one shape. */
static size_t shape_parts(const Image *image, const Shape *shape, double y, bool columns, Run *out)
{
    static double crossings[RUNS];
    size_t count = 0U;
    size_t cross = 0U;
    double r = shape->radius;
    if (y < along(shape->low, !columns) - r || y > along(shape->high, !columns) + r) {
        return 0U;
    }
    for (size_t i = 0U; i < shape->count; ++i) {
        bool last = i + 1U == shape->count;
        Point a = image->points[shape->first + i];
        Point b = image->points[shape->first + (last && !shape->area ? i : (i + 1U) % shape->count)];
        double ay = along(a, !columns);
        double by = along(b, !columns);
        need_place(count);
        need_place(cross);
        if (shape->area && (ay > y) != (by > y)) {
            crossings[cross++] = along(a, columns) + (y - ay) / (by - ay) * (along(b, columns) - along(a, columns));
        }
        if (r > 0.0) {
            count += side_parts(a, b, r, y, columns, &out[count]);
        }
    }
    qsort(crossings, cross, sizeof crossings[0], by_value);
    for (size_t i = 0U; i + 1U < cross; i += 2U) {
        need_place(count);
        Run run = {crossings[i], crossings[i + 1U], true, -1};
        out[count++] = run;
    }
    return count;
}

/* The row of one image in the box: parts in the image and outside of it in turn. */
static size_t image_row(const Image *image, double y, Point low, Point high, bool columns, Run *out)
{
    static Run parts[RUNS];
    size_t count = 0U;
    size_t used = 0U;
    double start = along(low, columns);
    double end = along(high, columns);
    for (size_t i = 0U; i < image->count; ++i) {
        const Shape *shape = &image->shapes[i];
        double r = shape->radius;
        if (along(shape->high, columns) + r < start || along(shape->low, columns) - r > end) {
            continue;
        }
        need_place(count);
        static Run more[RUNS];
        size_t added = shape_parts(image, shape, y, columns, more);
        need_place(count + added);
        memcpy(&parts[count], more, added * sizeof parts[0]);
        count += added;
    }
    qsort(parts, count, sizeof parts[0], by_low);
    double at = start;
    for (size_t i = 0U; i < count; ++i) {
        double from = fmax(parts[i].low, start);
        double to = fmin(parts[i].high, end);
        if (to - from <= TOUCH || to <= at) {
            continue;
        }
        need_place(used);
        if (from > at + TOUCH || used == 0U) {
            Run gap = {at, from, false, -1};
            Run run = {from, to, true, -1};
            out[used] = gap;
            used += from > at + TOUCH ? 1U : 0U;
            out[used++] = run;
        } else {
            out[used - 1U].high = to;
        }
        at = to;
    }
    if (end > at + TOUCH || used == 0U) {
        Run gap = {at, end, false, -1};
        out[used++] = gap;
    }
    return used;
}

/* Join the parts of this row with those of the last one, and add their places. */
static void join_row(int image, int now, double y, bool edge, double start, double end)
{
    Run *next = rows[image][now];
    const Run *last = rows[image][1 - now];
    size_t k = 0U;
    for (size_t i = 0U; i < row_counts[image][now]; ++i) {
        Run *run = &next[i];
        while (k > 0U && last[k - 1U].high > run->low) {
            k--;
        }
        for (; k < row_counts[image][1 - now] && last[k].low < run->high; ++k) {
            if (last[k].in != run->in || fmin(last[k].high, run->high) - fmax(last[k].low, run->low) <= TOUCH) {
                continue;
            }
            int other = root(last[k].node);
            if (run->node < 0) {
                run->node = other;
            } else if (root(run->node) != other) {
                int one = root(run->node);
                place_node(&nodes[other], nodes[one].low[0], nodes[one].low[1]);
                place_node(&nodes[other], nodes[one].high[0], nodes[one].high[1]);
                nodes[one].parent = other;
            }
        }
        run->node = run->node < 0 ? new_node(image) : root(run->node);
        place_node(&nodes[run->node], run->low, y);
        place_node(&nodes[run->node], run->high, y);
        /* What goes out of the box can be larger. */
        if (edge || run->low <= start || run->high >= end) {
            place_node(&nodes[run->node], -1e6, -1e6);
        }
    }
}

static bool is_large(int node)
{
    return nodes[node].high[0] - nodes[node].low[0] > SMALL || nodes[node].high[1] - nodes[node].low[1] > SMALL;
}

static bool other_partner(int one, int two)
{
    int last = nodes[one].partner;
    if (last < 0 || !is_large(last)) {
        nodes[one].partner = two;
        return false;
    }
    return last != two && is_large(one) && is_large(two);
}

/* Each piece and each hole of one image must have one partner in the other one. */
static bool other_pieces(Point low, Point high, bool columns)
{
    typedef struct { int one; int two; } Pair;
    static Pair pairs[NODES];
    size_t pair_count = 0U;
    double start = along(low, columns);
    double end = along(high, columns);
    double top = along(high, !columns);
    int now = 0;
    /* A row that is not on a rounded coordinate has no corner. */
    double y = along(low, !columns) + ROW * 0.3183;
    node_count = 0;
    row_counts[0][1] = 0U;
    row_counts[1][1] = 0U;
    for (bool first = true; y < top; y += ROW, first = false, now = 1 - now) {
        for (int image = 0; image < 2; ++image) {
            row_counts[image][now] = image_row(image == 0 ? &before : &after, y, low, high, columns, rows[image][now]);
            join_row(image, now, y, first || y + ROW >= top, start, end);
        }
        for (size_t i = 0U, k = 0U; i < row_counts[0][now] && k < row_counts[1][now];) {
            const Run *one = &rows[0][now][i];
            const Run *two = &rows[1][now][k];
            if (one->in == two->in && fmin(one->high, two->high) - fmax(one->low, two->low) > TOUCH) {
                if (pair_count >= (size_t)NODES) {
                    stop("The images have too many pairs for this test.");
                }
                Pair pair = {one->node, two->node};
                if (pair_count == 0U || memcmp(&pairs[pair_count - 1U], &pair, sizeof pair) != 0) {
                    pairs[pair_count++] = pair;
                }
            }
            bool step = one->high < two->high;
            i += step ? 1U : 0U;
            k += step ? 0U : 1U;
        }
    }
    for (size_t i = 0U; i < pair_count; ++i) {
        int one = root(pairs[i].one);
        int two = root(pairs[i].two);
        bool other = other_partner(one, two);
        if (other_partner(two, one) || other) {
            return true;
        }
    }
    for (int i = 0; i < node_count; ++i) {
        if (nodes[i].parent == i && nodes[i].partner < 0 && is_large(i)) {
            return true;
        }
    }
    return false;
}

static void put(char *out, size_t *used, const char *from, size_t len)
{
    if (*used + len + 1U >= (size_t)TEXT) {
        stop("The new file is too large.");
    }
    memcpy(&out[*used], from, len);
    *used += len;
    out[*used] = '\0';
}

/* Write the file again: list goes behind the apertures, macro before them, and image replaces
 * the bytes from start to end. */
static void write_text(const char *macro, const char *list, const char *image, size_t start, size_t end)
{
    size_t used = 0U;
    size_t head = (size_t)(strstr(text, "G04 APERTURE LIST*\n") + 19 - text);
    size_t lists = (size_t)(strstr(text, "G04 APERTURE END LIST*") - text);
    put(changed, &used, text, head);
    put(changed, &used, macro, strlen(macro));
    put(changed, &used, &text[head], lists - head);
    put(changed, &used, list, strlen(list));
    put(changed, &used, &text[lists], start - lists);
    put(changed, &used, image, strlen(image));
    put(changed, &used, &text[end], strlen(&text[end]));
}

static long nm(double value)
{
    return lround(value * 1e6);
}

static Point low_box;
static Point high_box;

static void in_box(double x, double y, double r)
{
    low_box.x = fmin(low_box.x, x - r);
    low_box.y = fmin(low_box.y, y - r);
    high_box.x = fmax(high_box.x, x + r);
    high_box.y = fmax(high_box.y, y + r);
}

/* A random point of the image. */
static Point some_point(void)
{
    return before.points[random_to((unsigned)before.point_count)];
}

/* An area, a flash or a line at a random place near the image. */
static void draw_more(Kind kind)
{
    char list[256] = "";
    char image[512];
    size_t end = (size_t)(strstr(text, "M02*") - text);
    Point at = some_point();
    double size = random_between(0.02, 1.0);
    at.x += random_between(-0.5, 0.5) * (random_to(3U) == 0U ? 0.0 : 1.0);
    at.y += random_between(-0.5, 0.5) * (random_to(3U) == 0U ? 0.0 : 1.0);
    in_box(at.x, at.y, 1.6);
    if (kind == KIND_AREA) {
        Point b = {at.x + size, at.y + random_between(-1.0, 1.0)};
        Point c = random_to(2U) == 0U ? some_point() : b;
        c = hypot(c.x - at.x, c.y - at.y) > 1.5 || c.x == b.x ? (Point){at.x, at.y + size} : c;
        (void)snprintf(image, sizeof image, "G36*\nX%ldY%ldD02*\nX%ldY%ldD01*\nX%ldY%ldD01*\nX%ldY%ldD01*\nG37*\n",
                       nm(at.x), nm(at.y), nm(b.x), nm(b.y), nm(c.x), nm(c.y), nm(at.x), nm(at.y));
    } else {
        (void)snprintf(list, sizeof list, "%%ADD9999C,%.6f*%%\n", size);
        if (kind == KIND_FLASH) {
            (void)snprintf(image, sizeof image, "D9999*\nX%ldY%ldD03*\n", nm(at.x), nm(at.y));
        } else {
            (void)snprintf(image, sizeof image, "D9999*\nX%ldY%ldD02*\nX%ldY%ldD01*\n", nm(at.x), nm(at.y),
                           nm(at.x + 0.3), nm(at.y));
        }
    }
    write_text("", list, image, end, end);
}

/* Another width of a round aperture, which draws lines or flashes. */
static bool change_width(void)
{
    static const char start[] = "C,";
    size_t used = 0U;
    char *at = strstr(text, "%ADD");
    for (unsigned skip = random_to(4U); at != NULL && skip > 0U; --skip) {
        at = strstr(at + 1, "%ADD") != NULL ? strstr(at + 1, "%ADD") : at;
    }
    if (at == NULL || (at = strstr(at, start)) == NULL) {
        return false;
    }
    int number = 0;
    for (const char *line = strstr(text, "%ADD"); line != NULL && line < at; line = strstr(line + 1, "%ADD")) {
        number = (int)strtol(line + 4, NULL, 10);
    }
    for (size_t i = random_to((unsigned)before.count), left = before.count; left > 0U; --left, ++i) {
        const Shape *shape = &before.shapes[i % before.count];
        if (shape->aperture == number) {
            /* No pad has this size, so no edge of a pad is exactly on the edge of the box. */
            in_box(before.points[shape->first].x, before.points[shape->first].y, 1.03771);
            break;
        }
    }
    char *rest = NULL;
    double width = strtod(at + 2, &rest) + random_between(-0.1, 0.3);
    char value[32];
    (void)snprintf(value, sizeof value, "%.6f", fmax(width, 0.0));
    put(changed, &used, text, (size_t)(at + 2 - text));
    put(changed, &used, value, strlen(value));
    put(changed, &used, rest, strlen(rest));
    return true;
}

/* Write a free shape with its aperture. extra points on its first side have no effect. */
static size_t free_shape(char *macro, size_t size, int number, const Point *points, size_t count, int extra)
{
    int used = snprintf(macro, size, "%%AMFreePoly%d*\n4,1,%zu", number, count + (size_t)extra);
    for (size_t i = 0U; i < count + (size_t)extra + 1U; ++i) {
        double part = i > 0U && i <= (size_t)extra ? (double)i / (double)(extra + 1) : 0.0;
        size_t k = i <= (size_t)extra ? 0U : (i - (size_t)extra) % count;
        Point a = points[k];
        Point b = points[(k + 1U) % count];
        used += snprintf(&macro[used], size - (size_t)used, ",%.6f,%.6f", a.x + part * (b.x - a.x), a.y + part * (b.y - a.y));
    }
    used += snprintf(&macro[used], size - (size_t)used, ",$1*%%\n");
    return (size_t)used;
}

static bool in_corners(const Point *points, size_t count, double x, double y)
{
    bool inside = false;
    for (size_t i = 0U; i < count; ++i) {
        Point a = points[i];
        Point b = points[(i + 1U) % count];
        if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x)) {
            inside = !inside;
        }
    }
    return inside;
}

/* The corners of a pad without a radius, or 0. */
static size_t some_pad(const Flash **flash, Point *corners)
{
    for (int i = 0; i < 200 && flash_count > 0U; ++i) {
        double radius = 0.0;
        *flash = &flashes[random_to((unsigned)flash_count)];
        size_t count = corners_of(find_aperture((*flash)->aperture), corners, &radius);
        if (count > 2U && count < 1500U && !(radius > 0.0)) {
            return count;
        }
    }
    return 0U;
}

/* Replace a rectangle by four rectangles around a window. They cover each other. */
static bool four_pieces(void)
{
    static char macro[65536];
    static Point corners[MACRO_POINTS];
    char list[512] = "";
    char image[1024] = "";
    const Flash *flash = NULL;
    if (some_pad(&flash, corners) == 0U || strcmp(find_aperture(flash->aperture)->name, "R") != 0) {
        return false;
    }
    double x = fabs(corners[0].x);
    double y = fabs(corners[0].y);
    double w = random_between(0.0, fmin(x, y));
    Point at = {random_between(-x + w, x - w), random_between(-y + w, y - w)};
    w = random_to(4U) == 0U ? 0.0 : w;
    const Point parts[4][4] = {{{-x, y}, {-x, -y}, {at.x - w, -y}, {at.x - w, y}},
                               {{x, -y}, {x, y}, {at.x + w, y}, {at.x + w, -y}},
                               {{-x, -y}, {x, -y}, {x, at.y - w}, {-x, at.y - w}},
                               {{x, y}, {-x, y}, {-x, at.y + w}, {x, at.y + w}}};
    int extra = random_to(2U) == 0U ? 0 : 32;
    size_t used = 0U;
    for (int i = 0; i < 4; ++i) {
        used += free_shape(&macro[used], sizeof macro - used, 9000 + i, parts[i], 4U, extra);
        (void)snprintf(&list[strlen(list)], sizeof list - strlen(list), "%%ADD%dFreePoly%d,0.000000*%%\n", 9990 + i, 9000 + i);
        (void)snprintf(&image[strlen(image)], sizeof image - strlen(image), "D%d*\nX%ldY%ldD03*\n", 9990 + i,
                       nm(flash->at.x), nm(flash->at.y));
    }
    (void)snprintf(&image[strlen(image)], sizeof image - strlen(image), "D%d*\n", flash->aperture);
    in_box(flash->at.x + at.x, flash->at.y + at.y, w + 0.05);
    write_text(macro, list, image, flash->line, flash->end);
    return true;
}

/* Cut a window in a pad, as KiCad writes a contour with a hole. */
static bool cut_window(void)
{
    static char macro[65536];
    static Point corners[MACRO_POINTS];
    char list[128];
    char image[256];
    const Flash *flash = NULL;
    size_t count = some_pad(&flash, corners);
    Point low = {1e9, 1e9};
    Point high = {-1e9, -1e9};
    for (size_t i = 0U; i < count; ++i) {
        low.x = fmin(low.x, corners[i].x);
        low.y = fmin(low.y, corners[i].y);
        high.x = fmax(high.x, corners[i].x);
        high.y = fmax(high.y, corners[i].y);
    }
    for (int i = 0; i < 200 && count > 0U; ++i) {
        double w = random_between(0.002, 0.3);
        Point at = {random_between(low.x, high.x), random_between(low.y, high.y)};
        const Point window[5] = {{at.x - w, at.y - w}, {at.x - w, at.y + w}, {at.x + w, at.y + w},
                                 {at.x + w, at.y - w}, {at.x - w, at.y - w}};
        bool inside = in_corners(corners, count, at.x, at.y);
        for (int k = 0; k < 4; ++k) {
            Point side = {(window[k].x + window[k + 1].x) / 2.0, (window[k].y + window[k + 1].y) / 2.0};
            inside = inside && in_corners(corners, count, window[k].x, window[k].y)
                && in_corners(corners, count, side.x, side.y);
        }
        if (!inside) {
            continue;
        }
        size_t total = count;
        corners[total++] = corners[0];
        for (int k = 0; k < 5; ++k) {
            corners[total++] = window[k];
        }
        (void)free_shape(macro, sizeof macro, 9000, corners, total, 0);
        (void)snprintf(list, sizeof list, "%%ADD9990FreePoly9000,0.000000*%%\n");
        (void)snprintf(image, sizeof image, "D9990*\nX%ldY%ldD03*\nD%d*\n", nm(flash->at.x), nm(flash->at.y), flash->aperture);
        in_box(flash->at.x + at.x, flash->at.y + at.y, w + 0.05);
        write_text(macro, list, image, flash->line, flash->end);
        return true;
    }
    return false;
}

/* Define an aperture before the last line of a region, and draw more lines after it. The last
 * one goes to 0 0: a reader that puts the lines in the aperture then has a closed contour. */
static bool aperture_in_region(void)
{
    char *start = strstr(text, "\nG36*");
    size_t used = 0U;
    char more[256];
    if (start == NULL) {
        return false;
    }
    char *end = strstr(start, "\nG37*") - 1;
    while (*end != '\n') {
        end--;
    }
    Point at = some_point();
    (void)snprintf(more, sizeof more, "\n%%ADD9999C,1.0*%%\nX%ldY%ldD01*\nX%ldY%ldD01*\nX0Y0D01*", nm(at.x + 3.0),
                   nm(at.y), nm(at.x), nm(at.y + 3.0));
    put(changed, &used, text, (size_t)(end - text));
    put(changed, &used, more, strlen(more));
    char *rest = strstr(end, "\nG37*");
    put(changed, &used, rest, strlen(rest));
    return true;
}

/* The other kind of hole in a drill file, or another net at one object of a copper file. */
static bool change_attribute(void)
{
    static const char via[] = "ViaDrill";
    static const char part[] = "ComponentDrill";
    bool drill = strncmp(text, "M48", 3U) == 0;
    const char *start = drill ? "; #@! TA.AperFunction," : "%TO.N,";
    const char *found[1024];
    size_t used = 0U;
    size_t count = 0U;
    for (const char *at = strstr(text, start); at != NULL && count < 1024U; at = strstr(at + 1, start)) {
        found[count++] = at;
    }
    if (count == 0U) {
        return false;
    }
    const char *at = found[random_to((unsigned)count)] + strlen(start);
    const char *end = at + strcspn(at, "*\r\n");
    const char *name = "OTHER_NET";
    if (drill) {
        bool is_via = strncmp(end - strlen(via), via, strlen(via)) == 0;
        name = is_via ? part : via;
        at = end - strlen(is_via ? via : part);
    }
    put(changed, &used, text, (size_t)(at - text));
    put(changed, &used, name, strlen(name));
    put(changed, &used, end, strlen(end));
    return true;
}

/* Remove one object. A line becomes a move, because the next line starts at its end. */
static bool delete_one(void)
{
    char image[64] = "";
    size_t total = flash_count + draw_count;
    if (total == 0U) {
        return false;
    }
    size_t index = random_to((unsigned)total);
    if (index < flash_count) {
        in_box(flashes[index].at.x, flashes[index].at.y, 1.6);
        write_text("", "", image, flashes[index].line, flashes[index].end);
        return true;
    }
    const Draw *draw = &draws[index - flash_count];
    if (draw->mode > 0) {
        (void)snprintf(image, sizeof image, "X%ldY%ldD02*\n", nm(draw->to.x), nm(draw->to.y));
    }
    /* The middle of the line, so that the box is not too large. */
    in_box((draw->from.x + draw->to.x) / 2.0, (draw->from.y + draw->to.y) / 2.0, 1.6);
    in_box(draw->to.x, draw->to.y, 0.2);
    write_text("", "", image, draw->line, draw->end);
    return true;
}

/* Move a flash, or the end of a line, by a small or a large distance. */
static bool move_one(void)
{
    char image[64];
    size_t total = flash_count + draw_count;
    double size = random_to(2U) == 0U ? 0.1 : 1.0;
    double x = random_between(-size, size);
    double y = random_between(-size, size);
    for (int i = 0; i < 200 && total > 0U; ++i) {
        size_t index = random_to((unsigned)total);
        const Draw *draw = index < flash_count ? NULL : &draws[index - flash_count];
        if (draw != NULL && draw->mode != 1) {
            continue;
        }
        Point at = draw == NULL ? flashes[index].at : draw->to;
        size_t line = draw == NULL ? flashes[index].line : draw->line;
        size_t end = draw == NULL ? flashes[index].end : draw->end;
        (void)snprintf(image, sizeof image, "X%ldY%ldD0%d*\n", nm(at.x + x), nm(at.y + y), draw == NULL ? 3 : 1);
        in_box(at.x, at.y, 1.6);
        write_text("", "", image, line, end);
        return true;
    }
    return false;
}

static size_t put_arc(char *out, size_t size, Point from, Point to, Point middle, bool clockwise)
{
    int used = snprintf(out, size, "X%ldY%ldD02*\nG75*\nG0%d*\nX%ldY%ldI%ldJ%ldD01*\nG01*\n", nm(from.x), nm(from.y),
                        clockwise ? 2 : 3, nm(to.x), nm(to.y), nm(middle.x) - nm(from.x), nm(middle.y) - nm(from.y));
    return (size_t)used;
}

/* An arc that KiCad did not draw: a new one, one in place of a line, or a line or short
 * parts in place of an arc. */
static bool change_arc(void)
{
    char image[1024] = "";
    char list[128] = "";
    unsigned choice = random_to(3U);
    if (choice == 0U) {
        size_t end = (size_t)(strstr(text, "M02*") - text);
        Point middle = some_point();
        double radius = random_between(0.05, 1.0);
        double begin = random_between(0.0, 2.0 * PI);
        double sweep = random_between(0.2, 6.0);
        Point from = {middle.x + radius * cos(begin), middle.y + radius * sin(begin)};
        Point to = {middle.x + radius * cos(begin + sweep), middle.y + radius * sin(begin + sweep)};
        (void)snprintf(list, sizeof list, "%%ADD9999C,%.6f*%%\n", random_between(0.02, 0.5));
        (void)snprintf(image, sizeof image, "D9999*\n");
        (void)put_arc(&image[6], sizeof image - 6U, from, to, middle, false);
        in_box(middle.x, middle.y, 1.6);
        write_text("", list, image, end, end);
        return true;
    }
    for (int i = 0; i < 400 && draw_count > 0U; ++i) {
        const Draw *draw = &draws[random_to((unsigned)draw_count)];
        double x = draw->to.x - draw->from.x;
        double y = draw->to.y - draw->from.y;
        double chord = hypot(x, y);
        Point half = {(draw->from.x + draw->to.x) / 2.0, (draw->from.y + draw->to.y) / 2.0};
        if (choice == 1U && draw->mode == 1 && chord > 0.05) {
            /* The height of the arc is from 0.002 mm to the half of the line. */
            double height = chord / 2.0 * pow(random_between(0.0, 1.0), 4.0) + 0.002;
            double back = (chord * chord / 4.0 - height * height) / (2.0 * height);
            Point middle = {half.x - y / chord * back, half.y + x / chord * back};
            (void)put_arc(image, sizeof image, draw->from, draw->to, middle, false);
            in_box(half.x, half.y, 1.6);
            write_text("", "", image, draw->line, draw->end);
            return true;
        }
        if (choice == 2U && draw->mode >= 2) {
            bool clockwise = draw->mode == 2;
            double begin = atan2(draw->from.y - draw->middle.y, draw->from.x - draw->middle.x);
            double sweep = atan2(draw->to.y - draw->middle.y, draw->to.x - draw->middle.x) - begin;
            double radius = hypot(draw->from.x - draw->middle.x, draw->from.y - draw->middle.y);
            sweep += !clockwise && sweep <= 1e-12 ? 2.0 * PI : 0.0;
            sweep -= clockwise && sweep >= -1e-12 ? 2.0 * PI : 0.0;
            size_t used = 0U;
            /* Short parts at equal distances have the same ends and the same middle. */
            for (int k = 0; k <= (int)STUBS; ++k) {
                double from = begin + sweep * fmax((double)k / STUBS - 0.01, 0.0);
                double to = begin + sweep * fmin((double)k / STUBS + 0.01, 1.0);
                Point a = {draw->middle.x + radius * cos(from), draw->middle.y + radius * sin(from)};
                Point b = {draw->middle.x + radius * cos(to), draw->middle.y + radius * sin(to)};
                used += put_arc(&image[used], sizeof image - used, k == 0 ? draw->from : a,
                                k == (int)STUBS ? draw->to : b, draw->middle, clockwise);
            }
            double open = begin + sweep * 0.5 / STUBS;
            in_box(draw->middle.x + radius * cos(open), draw->middle.y + radius * sin(open), 1.0);
            write_text("", "", image, draw->line, draw->end);
            return true;
        }
    }
    return false;
}

/* The part of a contour on one side of a line. */
static size_t cut_corners(const Point *corners, size_t count, Point at, Point way, double side, Point *out)
{
    size_t used = 0U;
    for (size_t i = 0U; i < count; ++i) {
        Point a = corners[i];
        Point b = corners[(i + 1U) % count];
        double one = side * ((a.x - at.x) * way.x + (a.y - at.y) * way.y);
        double two = side * ((b.x - at.x) * way.x + (b.y - at.y) * way.y);
        if (one >= 0.0) {
            out[used++] = a;
        }
        if ((one > 0.0 && two < 0.0) || (one < 0.0 && two > 0.0)) {
            Point cross = {a.x + (b.x - a.x) * one / (one - two), a.y + (b.y - a.y) * one / (one - two)};
            out[used++] = cross;
        }
    }
    return used;
}

/* Cut a pad in two parts with a slit that can be much narrower than the tolerance. */
static bool cut_slit(void)
{
    static char macro[400000];
    static Point corners[MACRO_POINTS];
    static Point part[MACRO_POINTS];
    char list[256] = "";
    char image[256] = "";
    const Flash *flash = NULL;
    size_t count = some_pad(&flash, corners);
    if (count == 0U) {
        return false;
    }
    Point low = {1e9, 1e9};
    Point high = {-1e9, -1e9};
    for (size_t i = 0U; i < count; ++i) {
        low.x = fmin(low.x, corners[i].x);
        low.y = fmin(low.y, corners[i].y);
        high.x = fmax(high.x, corners[i].x);
        high.y = fmax(high.y, corners[i].y);
    }
    double angle = random_between(0.0, PI);
    double half = random_between(0.0002, 0.006);
    Point way = {cos(angle), sin(angle)};
    Point at = {(low.x + high.x) / 2.0 + random_between(-0.3, 0.3) * (high.x - low.x),
                (low.y + high.y) / 2.0 + random_between(-0.3, 0.3) * (high.y - low.y)};
    size_t used = 0U;
    for (int i = 0; i < 2; ++i) {
        double side = i == 0 ? 1.0 : -1.0;
        Point edge = {at.x + way.x * half * side, at.y + way.y * half * side};
        size_t total = cut_corners(corners, count, edge, way, side, part);
        if (total < 3U) {
            return false;
        }
        used += free_shape(&macro[used], sizeof macro - used, 9000 + i, part, total, 0);
        (void)snprintf(&list[strlen(list)], sizeof list - strlen(list), "%%ADD%dFreePoly%d,0.000000*%%\n", 9990 + i, 9000 + i);
        (void)snprintf(&image[strlen(image)], sizeof image - strlen(image), "D%d*\nX%ldY%ldD03*\n", 9990 + i,
                       nm(flash->at.x), nm(flash->at.y));
    }
    (void)snprintf(&image[strlen(image)], sizeof image - strlen(image), "D%d*\n", flash->aperture);
    in_box(flash->at.x + low.x, flash->at.y + low.y, 0.05);
    in_box(flash->at.x + high.x, flash->at.y + high.y, 0.05);
    write_text(macro, list, image, flash->line, flash->end);
    return true;
}

/* The position, the diameter or the presence of a hole. The drill file of KiCad has a header
 * with the tools, and then the holes of each tool. */
static bool change_hole(void)
{
    const char *found[4096];
    size_t used = 0U;
    size_t count = 0U;
    unsigned choice = random_to(4U);
    const char *body = strstr(text, "\n%\n");
    if (body == NULL) {
        return false;
    }
    for (const char *at = choice == 0U ? text : body; at != NULL && count < 4096U; at = strchr(at + 1, '\n')) {
        bool tool = at < body && at[1] == 'T' && strchr("0123456789", at[2]) != NULL && strchr(at, 'C') != NULL;
        bool hole = at >= body && at[1] == 'X' && strcspn(at + 1, "G") > strcspn(at + 1, "\n");
        if (choice == 0U ? tool : hole) {
            found[count++] = at + 1;
        }
    }
    if (count == 0U) {
        return false;
    }
    const char *at = found[random_to((unsigned)count)];
    const char *end = strchr(at, '\n') + 1;
    double x = random_between(0.02, 0.5) * (random_to(2U) == 0U ? 1.0 : -1.0);
    char line[96] = "";
    if (choice == 0U) {
        /* No tool is smaller than 0.02 mm. */
        const char *size = strchr(at, 'C') + 1;
        (void)snprintf(line, sizeof line, "%.*s%.3f\n", (int)(size - at), at, fmax(strtod(size, NULL) + x, 0.01));
    } else if (choice != 3U) {
        double hole_x = 0.0;
        double hole_y = 0.0;
        (void)sscanf(at, "X%lfY%lf", &hole_x, &hole_y);
        /* Another place, or one more hole. */
        (void)snprintf(line, sizeof line, "%.*sX%.3fY%.3f\n", choice == 2U ? (int)(end - at) : 0, at, hole_x + x, hole_y);
    }
    put(changed, &used, text, (size_t)(at - text));
    put(changed, &used, line, strlen(line));
    put(changed, &used, end, strlen(end));
    return true;
}

static bool change(Kind kind)
{
    switch (kind) {
    case KIND_AREA:
    case KIND_FLASH:
    case KIND_LINE:
        draw_more(kind);
        return true;
    case KIND_WIDTH:
        return change_width();
    case KIND_PIECES:
        return four_pieces();
    case KIND_WINDOW:
        return cut_window();
    case KIND_APERTURE:
        return aperture_in_region();
    case KIND_DELETE:
        return delete_one();
    case KIND_MOVE:
        return move_one();
    case KIND_ARC:
        return change_arc();
    case KIND_HOLE:
        return change_hole();
    case KIND_SLIT:
        return cut_slit();
    case KIND_COMPARE:
    case KIND_ATTRIBUTE:
    case KIND_COUNT:
    default:
        return change_attribute();
    }
}

/* The next shape at a place, from this number. */
static size_t near_shape(const Image *image, size_t at, Point low, Point high)
{
    for (; at < image->count; ++at) {
        const Shape *shape = &image->shapes[at];
        double r = shape->radius;
        if (shape->low.x - r <= high.x && shape->high.x + r >= low.x && shape->low.y - r <= high.y
            && shape->high.y + r >= low.y) {
            break;
        }
    }
    return at;
}

/* Both images have the same shapes there. This needs no other comparison. */
static bool same_shapes(Point low, Point high)
{
    size_t i = near_shape(&before, 0U, low, high);
    size_t k = near_shape(&after, 0U, low, high);
    while (i < before.count && k < after.count) {
        const Shape *one = &before.shapes[i];
        const Shape *two = &after.shapes[k];
        if (one->count != two->count || one->area != two->area || fabs(one->radius - two->radius) > 0.0
            || memcmp(&before.points[one->first], &after.points[two->first], one->count * sizeof(Point)) != 0) {
            return false;
        }
        i = near_shape(&before, i + 1U, low, high);
        k = near_shape(&after, k + 1U, low, high);
    }
    return i >= before.count && k >= after.count;
}

static bool other_image(Point low, Point high)
{
    if (same_shapes(low, high)) {
        return false;
    }
    return differs(low, high) || other_pieces(low, high, false) || other_pieces(low, high, true);
}

/* The middle of a line, of an arc or of a region. */
static Point draw_place(const Draw *draw)
{
    Point half = {(draw->from.x + draw->to.x) / 2.0, (draw->from.y + draw->to.y) / 2.0};
    if (draw->mode < 2) {
        return half;
    }
    double x = half.x - draw->middle.x;
    double y = half.y - draw->middle.y;
    double radius = hypot(draw->from.x - draw->middle.x, draw->from.y - draw->middle.y);
    /* The middle of a half circle has no direction here. */
    double length = fmax(hypot(x, y), 1e-9);
    Point place = {draw->middle.x + x / length * radius, draw->middle.y + y / length * radius};
    return place;
}

/* Compare two files at all objects of the first one. */
static void compare_files(const char *first, const char *other)
{
    FILE *stream = fopen(other, "rb");
    size_t len = stream == NULL ? 0U : fread(changed, 1U, sizeof changed - 1U, stream);
    if (stream == NULL || len == 0U) {
        stop("The other file cannot be read.");
    }
    (void)fclose(stream);
    changed[len] = '\0';
    read_image(changed, &after, false);
    bool found = false;
    for (size_t i = strtoul(first, NULL, 10); i < flash_count + draw_count && !found; ++i) {
        Point at = i < flash_count ? flashes[i].at : draw_place(&draws[i - flash_count]);
        bool again = i > 0U && i < flash_count && flashes[i - 1U].at.x == at.x && flashes[i - 1U].at.y == at.y;
        Point low = {at.x - 1.6, at.y - 1.6};
        Point high = {at.x + 1.6, at.y + 1.6};
        found = !again && other_image(low, high);
    }
    printf("%s", found ? "differs" : "same");
}

int main(int argc, char **argv)
{
    static const char *const names[KIND_COUNT] = {
        "area", "flash", "line", "width", "pieces", "window", "aperture", "attribute",
        "delete", "move", "arc", "hole", "slit", "compare"};
    Kind kind = KIND_AREA;
    FILE *stream = argc == 5 ? fopen(argv[1], "rb") : NULL;
    if (stream == NULL) {
        stop("Usage: copperline-fab-mutate <file> <kind> <seed> <new file>");
    }
    while (kind < KIND_COUNT && strcmp(names[kind], argv[2]) != 0) {
        kind = (Kind)(kind + 1);
    }
    if (kind == KIND_COUNT) {
        stop("The kind is not known.");
    }
    size_t len = fread(text, 1U, sizeof text - 1U, stream);
    (void)fclose(stream);
    text[len] = '\0';
    random_state = (unsigned)strtoul(argv[3], NULL, 10) * 7919U + 17U;
    (void)random_to(2U);
    bool image = kind != KIND_ATTRIBUTE && kind != KIND_HOLE;
    if (image) {
        read_image(text, &before, true);
    }
    if (kind == KIND_COMPARE) {
        compare_files(argv[3], argv[4]);
        return 0;
    }
    low_box = (Point){1e9, 1e9};
    high_box = (Point){-1e9, -1e9};
    if ((image && before.count == 0U) || !change(kind)) {
        printf("none");
        return 0;
    }
    bool other = true;
    if (image && kind != KIND_APERTURE) {
        read_image(changed, &after, false);
        other = other_image(low_box, high_box);
    }
    stream = fopen(argv[4], "wb");
    if (stream == NULL || fwrite(changed, 1U, strlen(changed), stream) != strlen(changed) || fclose(stream) != 0) {
        stop("The new file cannot be written.");
    }
    printf("%s", other ? "differs" : "same");
    return 0;
}
