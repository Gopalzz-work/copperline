#include "calc_copper_shape.h"

#include <math.h>

/* An open box: its sides do not belong to it. */
typedef struct {
    int64_t min_x;
    int64_t min_y;
    int64_t max_x;
    int64_t max_y;
} Box;

/* Polygons with fewer points need no bands. */
static const uint32_t small_polygon = 32U;
/* Rounding of a distance, in nanometres. */
static const double guard = 1e-3;

static Box cell_box(const CpTree *tree, uint32_t cell, int32_t margin)
{
    const int64_t size = cp_tree_size(tree, cell);
    Box box = {(int64_t)tree->cells[cell].x - margin, (int64_t)tree->cells[cell].y - margin,
               0, 0};
    box.max_x = (int64_t)tree->cells[cell].x + size + margin;
    box.max_y = (int64_t)tree->cells[cell].y + size + margin;
    return box;
}

static int64_t cross(CpBoardPoint a, CpBoardPoint b, int64_t x, int64_t y)
{
    return ((int64_t)b.x - a.x) * (y - a.y) - ((int64_t)b.y - a.y) * (x - a.x);
}

/* True if a line crosses the inside of a box. */
static bool line_crosses(CpBoardPoint a, CpBoardPoint b, const Box *box)
{
    const int64_t corners[4] = {
        cross(a, b, box->min_x, box->min_y), cross(a, b, box->max_x, box->min_y),
        cross(a, b, box->max_x, box->max_y), cross(a, b, box->min_x, box->max_y)
    };
    bool above = false;
    bool below = false;
    if ((a.x <= box->min_x && b.x <= box->min_x) || (a.x >= box->max_x && b.x >= box->max_x)
        || (a.y <= box->min_y && b.y <= box->min_y)
        || (a.y >= box->max_y && b.y >= box->max_y)) {
        return false;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        above = (bool)(above || corners[i] > 0);
        below = (bool)(below || corners[i] < 0);
    }
    return (bool)(above && below);
}

void cp_shape_walk_box(CpShapeWalk *walk, CpBoardBox box, int32_t margin)
{
    walk->min_x = box.min.x;
    walk->min_y = box.min.y;
    walk->max_x = box.max.x;
    walk->max_y = box.max.y;
    walk->line = false;
    walk->margin = margin;
    walk->used = 1U;
    walk->waiting[0] = 0U;
}

static void walk_line(CpShapeWalk *walk, CpBoardPoint start, CpBoardPoint end, int32_t margin)
{
    walk->start = start;
    walk->end = end;
    walk->line = true;
    walk->margin = margin;
    walk->used = 1U;
    walk->waiting[0] = 0U;
}

static bool walk_meets(const CpShapeWalk *walk, const CpTree *tree, uint32_t cell)
{
    const Box box = cell_box(tree, cell, walk->margin);
    if (walk->line) {
        return line_crosses(walk->start, walk->end, &box);
    }
    return (bool)(walk->min_x < box.max_x && walk->max_x > box.min_x
                  && walk->min_y < box.max_y && walk->max_y > box.min_y);
}

uint32_t cp_shape_walk_next(CpShapeWalk *walk, const CpTree *tree)
{
    for (uint32_t i = 0U; i < 2U * (uint32_t)CP_TREE_MAX_CELLS && walk->used > 0U; ++i) {
        const uint32_t cell = walk->waiting[walk->used - 1U];
        walk->used--;
        if (!walk_meets(walk, tree, cell)) {
            continue;
        }
        if (cp_tree_leaf(tree, cell)) {
            return cell;
        }
        for (uint32_t k = 0U; k < 4U && walk->used < (uint32_t)CP_SHAPE_WALK; ++k) {
            walk->waiting[walk->used] = tree->cells[cell].child + k;
            walk->used++;
        }
    }
    return CP_TREE_NONE;
}

static uint32_t next_point(const CpCopperShape *shape, uint32_t k)
{
    return shape->first_point + (k + 1U < shape->point_count ? k + 1U : 0U);
}

/* The order of two points, or of two lines by their lower and then their upper
 * point. */
static int compare_points(CpBoardPoint a, CpBoardPoint b)
{
    if (a.x != b.x) {
        return a.x < b.x ? -1 : 1;
    }
    if (a.y != b.y) {
        return a.y < b.y ? -1 : 1;
    }
    return 0;
}

static int compare_lines(const CpCopperDrawing *drawing, const CpCopperShape *shape, // NOLINT(bugprone-easily-swappable-parameters)
                         uint32_t left, uint32_t right)
{
    CpBoardPoint a[2] = {drawing->points[shape->first_point + left],
                         drawing->points[next_point(shape, left)]};
    CpBoardPoint b[2] = {drawing->points[shape->first_point + right],
                         drawing->points[next_point(shape, right)]};
    const size_t a_low = compare_points(a[0], a[1]) <= 0 ? 0U : 1U;
    const size_t b_low = compare_points(b[0], b[1]) <= 0 ? 0U : 1U;
    const int low = compare_points(a[a_low], b[b_low]);
    return low != 0 ? low : compare_points(a[1U - a_low], b[1U - b_low]);
}

/* Move a line down in the heap to its place. */
static void sink(const CpCopperDrawing *drawing, const CpCopperShape *shape, // NOLINT(bugprone-easily-swappable-parameters)
                 uint32_t *order, uint32_t at, uint32_t count)
{
    for (uint32_t i = 0U; i < 32U && 2U * at + 1U < count; ++i) {
        uint32_t child = 2U * at + 1U;
        if (child + 1U < count
            && compare_lines(drawing, shape, order[child], order[child + 1U]) < 0) {
            child++;
        }
        if (compare_lines(drawing, shape, order[at], order[child]) >= 0) {
            return;
        }
        const uint32_t moved = order[at];
        order[at] = order[child];
        order[child] = moved;
        at = child;
    }
}

/* Two equal lines enclose nothing, so they are no edge. */
static void find_edges(CpShapeWork *work, const CpCopperDrawing *drawing,
                       const CpCopperShape *shape)
{
    uint32_t *order = &work->order[shape->first_point];
    bool *edge = &work->edge[shape->first_point];
    const uint32_t count = shape->point_count;
    for (uint32_t i = 0U; i < count; ++i) {
        order[i] = i;
        edge[i] = (bool)(compare_points(drawing->points[shape->first_point + i],
                                        drawing->points[next_point(shape, i)]) != 0);
    }
    for (uint32_t i = count / 2U; i > 0U; --i) {
        sink(drawing, shape, order, i - 1U, count);
    }
    for (uint32_t i = count; i > 1U; --i) {
        const uint32_t last = order[i - 1U];
        order[i - 1U] = order[0];
        order[0] = last;
        sink(drawing, shape, order, 0U, i - 1U);
    }
    for (uint32_t i = 1U; i < count; ++i) {
        if (edge[order[i - 1U]] && edge[order[i]]
            && compare_lines(drawing, shape, order[i - 1U], order[i]) == 0) {
            edge[order[i - 1U]] = false;
            edge[order[i]] = false;
        }
    }
}

static bool shape_valid(const CpCopperDrawing *drawing, const CpCopperShape *shape)
{
    if (shape->layer > (uint8_t)CP_COPPER_BOARD_LAYER) {
        return false;
    }
    if (shape->form != CP_COPPER_POLYGON) {
        return (bool)((shape->form == CP_COPPER_TRACK || shape->form == CP_COPPER_DISC)
                      && shape->width > 0);
    }
    return (bool)(shape->point_count >= 3U && drawing->points != NULL
                  && shape->first_point <= drawing->point_count
                  && shape->point_count <= drawing->point_count - shape->first_point);
}

bool cp_shape_prepare(CpShapeWork *work, const CpCopperDrawing *drawing)
{
    if (work == NULL || drawing == NULL || drawing->shapes == NULL
        || drawing->shape_count > (uint32_t)CP_COPPER_MAX_SHAPES
        || drawing->point_count > (uint32_t)CP_COPPER_MAX_POINTS) {
        return false;
    }
    for (uint32_t i = 0U; i < drawing->shape_count; ++i) {
        const CpCopperShape *shape = &drawing->shapes[i];
        if (!shape_valid(drawing, shape)) {
            return false;
        }
        if (shape->form == CP_COPPER_POLYGON) {
            find_edges(work, drawing, shape);
        }
    }
    return true;
}

static int32_t clamp_coordinate(int64_t value)
{
    if (value < INT32_MIN) {
        return INT32_MIN;
    }
    return value > INT32_MAX ? INT32_MAX : (int32_t)value;
}

static CpBoardBox grow_box(CpBoardBox box, CpBoardPoint point, int32_t by)
{
    const int32_t left = clamp_coordinate((int64_t)point.x - by);
    const int32_t right = clamp_coordinate((int64_t)point.x + by);
    const int32_t low = clamp_coordinate((int64_t)point.y - by);
    const int32_t high = clamp_coordinate((int64_t)point.y + by);
    box.min.x = left < box.min.x ? left : box.min.x;
    box.min.y = low < box.min.y ? low : box.min.y;
    box.max.x = right > box.max.x ? right : box.max.x;
    box.max.y = high > box.max.y ? high : box.max.y;
    return box;
}

CpBoardBox cp_shape_box(const CpCopperDrawing *drawing, const CpCopperShape *shape)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    if (shape->form == CP_COPPER_POLYGON) {
        for (uint32_t i = 0U; i < shape->point_count; ++i) {
            box = grow_box(box, drawing->points[shape->first_point + i], 0);
        }
        return box;
    }
    const int32_t radius = shape->width / 2 + shape->width % 2;
    box = grow_box(box, shape->start, radius);
    return shape->form == CP_COPPER_TRACK ? grow_box(box, shape->end, radius) : box;
}

/* True if the line from a point to the left crosses an edge. */
static bool left_of(CpBoardPoint a, CpBoardPoint b, int64_t x, int64_t y)
{
    if ((a.y <= y) == (b.y <= y)) {
        return false;
    }
    const int64_t side = cross(a, b, x, y);
    return a.y < b.y ? (bool)(side < 0) : (bool)(side > 0);
}

/* Count the edges of a polygon in each band. Return the sum. */
static uint64_t count_bands(CpShapeWork *work, const CpCopperDrawing *drawing,
                            const CpCopperShape *shape)
{
    uint64_t total = 0U;
    for (uint32_t i = 0U; i <= (uint32_t)CP_SHAPE_BANDS; ++i) {
        work->band_start[i] = 0U;
    }
    for (uint32_t i = 0U; i < shape->point_count; ++i) {
        const int64_t a = drawing->points[shape->first_point + i].y - work->band_low;
        const int64_t b = drawing->points[next_point(shape, i)].y - work->band_low;
        const int64_t low = (a < b ? a : b) / work->band_height;
        const int64_t high = (a < b ? b : a) / work->band_height;
        for (int64_t k = low; k <= high && work->edge[shape->first_point + i]; ++k) {
            work->band_start[k]++;
            total++;
        }
    }
    return total;
}

/* Divide the height of a polygon into bands, each with a list of its edges. */
static void make_bands(CpShapeWork *work, const CpCopperDrawing *drawing,
                       const CpCopperShape *shape, const CpBoardBox *box)
{
    work->band_low = box->min.y;
    work->band_count = (uint32_t)CP_SHAPE_BANDS;
    for (int attempt = 0; attempt < 11; ++attempt) {
        const int64_t height = (int64_t)box->max.y - box->min.y;
        work->band_height = height / (int64_t)work->band_count + 1;
        if (count_bands(work, drawing, shape) <= (uint64_t)CP_SHAPE_BAND_ENTRIES) {
            return;
        }
        work->band_count /= 2U;
    }
}

static void fill_bands(CpShapeWork *work, const CpCopperDrawing *drawing,
                       const CpCopperShape *shape)
{
    uint32_t end = 0U;
    for (uint32_t i = 0U; i < work->band_count; ++i) {
        end += work->band_start[i];
        work->band_start[i] = end;
    }
    work->band_start[work->band_count] = end;
    for (uint32_t i = 0U; i < shape->point_count; ++i) {
        const int64_t a = drawing->points[shape->first_point + i].y - work->band_low;
        const int64_t b = drawing->points[next_point(shape, i)].y - work->band_low;
        const int64_t low = (a < b ? a : b) / work->band_height;
        const int64_t high = (a < b ? b : a) / work->band_height;
        for (int64_t k = low; k <= high && work->edge[shape->first_point + i]; ++k) {
            work->band_start[k]--;
            work->band_edge[work->band_start[k]] = i;
        }
    }
}

static bool in_polygon_bands(const CpShapeWork *work, const CpCopperDrawing *drawing,
                             const CpCopperShape *shape, int64_t x, int64_t y)
{
    bool inside = false;
    const int64_t band = (y - work->band_low) / work->band_height;
    if (y < work->band_low || band >= (int64_t)work->band_count) {
        return false;
    }
    for (uint32_t k = work->band_start[band]; k < work->band_start[band + 1]; ++k) {
        const uint32_t i = work->band_edge[k];
        inside = (bool)(inside != left_of(drawing->points[shape->first_point + i],
                                          drawing->points[next_point(shape, i)], x, y));
    }
    return inside;
}

static bool in_polygon(const CpCopperDrawing *drawing, const CpCopperShape *shape,
                       int64_t x, int64_t y)
{
    bool inside = false;
    for (uint32_t i = 0U; i < shape->point_count; ++i) {
        inside = (bool)(inside != left_of(drawing->points[shape->first_point + i],
                                          drawing->points[next_point(shape, i)], x, y));
    }
    return inside;
}

static double square(double value)
{
    return value * value;
}

/* The distance from a point to the middle line of a track. */
static double line_distance(const CpCopperShape *shape, double x, double y)
{
    const double ax = (double)shape->start.x;
    const double ay = (double)shape->start.y;
    const double dx = shape->form == CP_COPPER_TRACK ? (double)shape->end.x - ax : 0.0;
    const double dy = shape->form == CP_COPPER_TRACK ? (double)shape->end.y - ay : 0.0;
    const double length = square(dx) + square(dy);
    double along = 0.0;
    if (length > 0.0) {
        along = ((x - ax) * dx + (y - ay) * dy) / length;
        along = fmin(fmax(along, 0.0), 1.0);
    }
    return sqrt(square(x - ax - along * dx) + square(y - ay - along * dy));
}

/* A side of a polygon, the line of a track, or the middle of a disc. */
static CpCopperShape line_of(const CpCopperDrawing *drawing, const CpCopperShape *shape,
                             uint32_t index)
{
    CpCopperShape line = *shape;
    if (shape->form == CP_COPPER_POLYGON) {
        line.form = CP_COPPER_TRACK;
        line.width = 0;
        line.start = drawing->points[shape->first_point + index];
        line.end = drawing->points[next_point(shape, index)];
    } else if (shape->form == CP_COPPER_DISC) {
        line.end = shape->start;
    }
    return line;
}

/* Positive if a point is on the left of a line, negative on the right. */
static double side_of(const CpCopperShape *line, CpBoardPoint point)
{
    return ((double)line->end.x - (double)line->start.x)
            * ((double)point.y - (double)line->start.y)
        - ((double)line->end.y - (double)line->start.y)
            * ((double)point.x - (double)line->start.x);
}

/* The distance between two lines. The nearest place is an end if they do not cross. */
static double lines_apart(const CpCopperShape *a, const CpCopperShape *b)
{
    if (side_of(a, b->start) * side_of(a, b->end) < 0.0
        && side_of(b, a->start) * side_of(b, a->end) < 0.0) {
        return 0.0;
    }
    return fmin(fmin(line_distance(a, (double)b->start.x, (double)b->start.y),
                     line_distance(a, (double)b->end.x, (double)b->end.y)),
                fmin(line_distance(b, (double)a->start.x, (double)a->start.y),
                     line_distance(b, (double)a->end.x, (double)a->end.y)));
}

static uint32_t line_count(const CpCopperShape *shape)
{
    return shape->form == CP_COPPER_POLYGON ? shape->point_count : 1U;
}

/* True if a line is at one of the lines of a shape, or not farther than the gap. */
static bool line_meets(const CpCopperDrawing *drawing, const CpCopperShape *line, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpCopperShape *shape, double gap_nm)
{
    for (uint32_t i = 0U; i < line_count(shape); ++i) {
        const CpCopperShape other = line_of(drawing, shape, i);
        if (lines_apart(line, &other)
            <= gap_nm + 0.5 * ((double)line->width + (double)other.width)) {
            return true;
        }
    }
    return false;
}

bool cp_shape_meets(const CpCopperDrawing *drawing, const CpCopperShape *a,
                    const CpCopperShape *b, double gap_nm)
{
    for (uint32_t i = 0U; i < line_count(a); ++i) {
        const CpCopperShape line = line_of(drawing, a, i);
        if (line_meets(drawing, &line, b, gap_nm)) {
            return true;
        }
    }
    /* One of them can be fully inside the other. */
    const CpBoardPoint in_a = line_of(drawing, a, 0U).start;
    const CpBoardPoint in_b = line_of(drawing, b, 0U).start;
    return (bool)((a->form == CP_COPPER_POLYGON && in_polygon(drawing, a, in_b.x, in_b.y))
                  || (b->form == CP_COPPER_POLYGON && in_polygon(drawing, b, in_a.x, in_a.y)));
}

static double box_distance(const Box *box, CpBoardPoint point)
{
    const double x = fmax(fmax((double)(box->min_x - point.x), (double)(point.x - box->max_x)),
                          0.0);
    const double y = fmax(fmax((double)(box->min_y - point.y), (double)(point.y - box->max_y)),
                          0.0);
    return sqrt(square(x) + square(y));
}

static CpShapeFit fit_track(const CpCopperShape *shape, const Box *box)
{
    const double radius = 0.5 * (double)shape->width;
    const double corner[4] = {
        line_distance(shape, (double)box->min_x, (double)box->min_y),
        line_distance(shape, (double)box->max_x, (double)box->min_y),
        line_distance(shape, (double)box->max_x, (double)box->max_y),
        line_distance(shape, (double)box->min_x, (double)box->max_y)
    };
    const double farthest = fmax(fmax(corner[0], corner[1]), fmax(corner[2], corner[3]));
    double nearest = fmin(fmin(corner[0], corner[1]), fmin(corner[2], corner[3]));
    if (farthest <= radius - guard) {
        return CP_SHAPE_INSIDE;
    }
    nearest = fmin(nearest, box_distance(box, shape->start));
    if (shape->form == CP_COPPER_TRACK) {
        nearest = fmin(nearest, box_distance(box, shape->end));
        if (line_crosses(shape->start, shape->end, box)) {
            nearest = 0.0;
        }
    }
    return nearest < radius + guard ? CP_SHAPE_CUT : CP_SHAPE_OUTSIDE;
}

CpShapeFit cp_shape_fit(const CpCopperDrawing *drawing, const CpCopperShape *shape,
                        const CpTree *tree, uint32_t cell, int32_t edge_nm) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Box box = cell_box(tree, cell, edge_nm);
    if (shape->form != CP_COPPER_POLYGON) {
        return fit_track(shape, &box);
    }
    for (uint32_t i = 0U; i < shape->point_count; ++i) {
        if (line_crosses(drawing->points[shape->first_point + i],
                         drawing->points[next_point(shape, i)], &box)) {
            return CP_SHAPE_CUT;
        }
    }
    return in_polygon(drawing, shape, (box.min_x + box.max_x) / 2, (box.min_y + box.max_y) / 2)
        ? CP_SHAPE_INSIDE : CP_SHAPE_OUTSIDE;
}

static void classify_track(const CpCopperShape *shape, CpTree *tree, uint32_t first,
                           int32_t edge_nm, const CpBoardBox *around)
{
    const uint64_t bit = UINT64_C(1) << shape->layer;
    CpShapeWalk walk;
    cp_shape_walk_box(&walk, *around, edge_nm);
    for (uint32_t i = 0U; i < (uint32_t)CP_TREE_MAX_CELLS; ++i) {
        const uint32_t cell = cp_shape_walk_next(&walk, tree);
        if (cell == CP_TREE_NONE) {
            return;
        }
        if (cell < first || (tree->cells[cell].open & bit) == 0U) {
            continue;
        }
        const Box box = cell_box(tree, cell, edge_nm);
        const CpShapeFit fit = fit_track(shape, &box);
        if (fit != CP_SHAPE_OUTSIDE) {
            tree->cells[cell].touch |= bit;
        }
        if (fit == CP_SHAPE_INSIDE) {
            tree->cells[cell].inside |= bit;
        }
    }
}

/* Mark the open leaves of a walk along an edge of a shape. */
static void mark_edge(CpShapeWalk *walk, CpTree *tree, uint32_t index, uint32_t first, // NOLINT(bugprone-easily-swappable-parameters)
                      uint64_t bit)
{
    uint32_t cell = cp_shape_walk_next(walk, tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && cell != CP_TREE_NONE; ++k) {
        if (cell >= first && (tree->cells[cell].open & bit) != 0U) {
            tree->cells[cell].stamp = index + 1U;
            tree->cells[cell].touch |= bit;
        }
        cell = cp_shape_walk_next(walk, tree);
    }
}

/* Mark the leaves that an edge of a polygon crosses. */
static void mark_edges(const CpShapeWork *work, const CpCopperDrawing *drawing,
                       uint32_t index, CpTree *tree, uint32_t first, int32_t edge_nm)
{
    const CpCopperShape *shape = &drawing->shapes[index];
    const uint64_t bit = UINT64_C(1) << shape->layer;
    CpShapeWalk walk;
    for (uint32_t i = 0U; i < shape->point_count; ++i) {
        if (work->edge[shape->first_point + i]) {
            walk_line(&walk, drawing->points[shape->first_point + i],
                      drawing->points[next_point(shape, i)], edge_nm);
            mark_edge(&walk, tree, index, first, bit);
        }
    }
}

/* A leaf without an edge is fully inside or fully outside. */
static void mark_inside(CpShapeWork *work, const CpCopperDrawing *drawing, uint32_t index,
                        CpTree *tree, uint32_t first, const CpBoardBox *around)
{
    const CpCopperShape *shape = &drawing->shapes[index];
    const uint64_t bit = UINT64_C(1) << shape->layer;
    CpShapeWalk walk;
    if (shape->point_count > small_polygon) {
        make_bands(work, drawing, shape, around);
        fill_bands(work, drawing, shape);
    }
    cp_shape_walk_box(&walk, *around, 0);
    for (uint32_t i = 0U; i < (uint32_t)CP_TREE_MAX_CELLS; ++i) {
        const uint32_t cell = cp_shape_walk_next(&walk, tree);
        if (cell == CP_TREE_NONE) {
            return;
        }
        if (cell < first || (tree->cells[cell].open & bit) == 0U
            || (tree->cells[cell].inside & bit) != 0U
            || tree->cells[cell].stamp == index + 1U) {
            continue;
        }
        const int64_t half = cp_tree_size(tree, cell) / 2;
        const int64_t x = tree->cells[cell].x + half;
        const int64_t y = tree->cells[cell].y + half;
        const bool inside = shape->point_count > small_polygon
            ? in_polygon_bands(work, drawing, shape, x, y)
            : in_polygon(drawing, shape, x, y);
        if (inside) {
            tree->cells[cell].inside |= bit;
            tree->cells[cell].touch |= bit;
        }
    }
}

void cp_shape_classify(CpShapeWork *work, const CpCopperDrawing *drawing, // NOLINT(bugprone-easily-swappable-parameters)
                       CpTree *tree, uint32_t first, int32_t edge_nm)
{
    for (uint32_t i = first; i < tree->count; ++i) {
        CpTreeCell *cell = &tree->cells[i];
        if (cp_tree_leaf(tree, i)) {
            cell->open = cell->touch & ~cell->inside;
            cell->touch = cell->inside;
        }
    }
    for (uint32_t i = 0U; i < drawing->shape_count; ++i) {
        const CpBoardBox box = cp_shape_box(drawing, &drawing->shapes[i]);
        if (drawing->shapes[i].form != CP_COPPER_POLYGON) {
            classify_track(&drawing->shapes[i], tree, first, edge_nm, &box);
            continue;
        }
        mark_edges(work, drawing, i, tree, first, edge_nm);
        mark_inside(work, drawing, i, tree, first, &box);
    }
}
