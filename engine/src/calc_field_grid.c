#include "calc_field_grid.h"

#include <math.h>

enum {
    /* All layers of the stackup, the faces of the trace and of the coat, and
     * the ends. */
    EDGE_CAP = 2 * CP_FIELD_LAYER_CAP + 8,
    COARSEN_STEPS = 24
};

/* An edge of a material. The grid has a line on it. */
typedef struct {
    double lower; /* Position at the lower face of the trace. */
    double upper; /* Position at the upper face. */
    bool corner;  /* The corner of a conductor. The field has a peak here. */
} Edge;

typedef struct {
    Edge edges[EDGE_CAP];
    size_t count;
    bool complete;
} Axis;

/* The distance between two lines is first + growth * (distance to the nearest
 * corner). */
typedef struct {
    double first;
    double growth;
} Spacing;

/* The part of an axis between two edges. before and after are the distances
 * from its ends to the nearest corner on that side. */
typedef struct {
    double length;
    double before;
    double after;
} Part;

static const double open_reach = 100.0; /* Multiples of the cross section. */
static const double plane_reach = 6.0;  /* Multiples of the plane distance. */
static const double first_spacing = 2e-2; /* Of the smallest dimension. */
static const double fine_growth = 0.25;
static const double coarsen_factor = 1.1;
static const double no_corner = 1e30;

/* Keep the edges in order. Two edges at one position become one. */
static void add_edge(Axis *axis, Edge edge)
{
    size_t at = axis->count;
    while (at > 0U && axis->edges[at - 1U].lower >= edge.lower) {
        at--;
    }
    if (at < axis->count && axis->edges[at].lower <= edge.lower) {
        axis->edges[at].corner = (bool)(axis->edges[at].corner || edge.corner);
        return;
    }
    if (axis->count >= (size_t)EDGE_CAP) {
        axis->complete = false;
        return;
    }
    for (size_t i = axis->count; i > at; --i) {
        axis->edges[i] = axis->edges[i - 1U];
    }
    axis->edges[at] = edge;
    axis->count++;
}

static void add_level(Axis *axis, double position, bool corner)
{
    const Edge edge = {position, position, corner};
    add_edge(axis, edge);
}

static double wide_face(const CpFieldTrace *trace)
{
    return (double)(trace->width_lower_nm > trace->width_upper_nm
                        ? trace->width_lower_nm : trace->width_upper_nm);
}

/* The side of a conductor. wide is its position at the wider face. outward is 1
 * if the metal is left of the side and -1 if it is right of it. */
static Edge metal_side(const CpFieldTrace *trace, double wide, double outward)
{
    const double width = wide_face(trace);
    const Edge edge = {
        wide - outward * (width - (double)trace->width_lower_nm) / 2.0,
        wide - outward * (width - (double)trace->width_upper_nm) / 2.0,
        true
    };
    return edge;
}

static Edge moved(Edge edge, double distance)
{
    const Edge out = {edge.lower + distance, edge.upper + distance, false};
    return out;
}

static double coat_width(const CpFieldTrace *trace)
{
    return trace->upper_count == 0U && trace->coat.permittivity > 0.0
               ? (double)trace->coat.trace_nm : 0.0;
}

static double height_of(const CpFieldLayer *layers, size_t count)
{
    double height = 0.0;
    for (size_t i = 0U; i < count; ++i) {
        height += (double)layers[i].thickness_nm;
    }
    return height;
}

/* The distance from the outermost edge to the end of the grid. Between two
 * planes the field gets smaller by a factor of 23 for each plane distance. For
 * the same reason the grid has a fence between the plane and ground copper on
 * the layer of an outer trace. */
static double side_reach(const CpFieldTrace *trace)
{
    const double height = height_of(trace->lower, trace->lower_count)
                          + (double)trace->thickness_nm;
    if (trace->upper_plane) {
        return plane_reach
               * (height + height_of(trace->upper, trace->upper_count));
    }
    return open_reach * (height + (double)trace->pair_gap_nm
                         + 2.0 * wide_face(trace));
}

/* Edges from the symmetry line to the end. sides gets the lower positions of
 * the trace sides, the ground copper and the coat, in the order of the columns
 * in CpFieldGrid. A position that does not exist stays negative. */
enum { LEFT = 0, RIGHT = 1, GROUND = 2, COAT_LEFT = 3, COAT_RIGHT = 4,
       COAT_GROUND = 5, SIDE_COUNT = 6 };

static void add_side(Axis *axis, Edge edge, double *side)
{
    add_edge(axis, edge);
    *side = edge.lower;
}

static void add_columns(const CpFieldTrace *trace, Axis *axis,
                        double sides[SIDE_COUNT])
{
    const double coat = coat_width(trace);
    const double gap = (double)trace->pair_gap_nm;
    const double ground = (double)trace->ground_gap_nm;
    const double wide = gap > 0.0 ? gap / 2.0 + wide_face(trace)
                                  : wide_face(trace) / 2.0;
    const Edge right = metal_side(trace, wide, 1.0);
    Edge last = right;
    add_level(axis, 0.0, false);
    add_side(axis, right, &sides[RIGHT]);
    if (gap > 0.0) {
        const Edge left = metal_side(trace, gap / 2.0, -1.0);
        add_side(axis, left, &sides[LEFT]);
        if (coat > 0.0 && gap > 2.0 * coat) {
            add_side(axis, moved(left, -coat), &sides[COAT_LEFT]);
        }
    }
    if (ground > 0.0) {
        last = metal_side(trace, wide + ground, -1.0);
        add_side(axis, last, &sides[GROUND]);
    }
    if (coat > 0.0 && (ground <= 0.0 || ground > 2.0 * coat)) {
        add_side(axis, moved(right, coat), &sides[COAT_RIGHT]);
        if (ground > 0.0) {
            add_side(axis, moved(last, -coat), &sides[COAT_GROUND]);
        }
    }
    add_level(axis, last.lower + side_reach(trace), false);
}

static void add_rows(const CpFieldTrace *trace, Axis *axis)
{
    double level = 0.0;
    add_level(axis, level, false);
    for (size_t i = trace->lower_count; i > 0U; --i) {
        level += (double)trace->lower[i - 1U].thickness_nm;
        add_level(axis, level, (bool)(i == 1U));
    }
    if (coat_width(trace) > 0.0) {
        add_level(axis, level + (double)trace->coat.laminate_nm, false);
    }
    level += (double)trace->thickness_nm;
    add_level(axis, level, true);
    if (coat_width(trace) > 0.0) {
        add_level(axis, level + coat_width(trace), false);
    }
    for (size_t i = 0U; i < trace->upper_count; ++i) {
        level += (double)trace->upper[i].thickness_nm;
        add_level(axis, level, false);
    }
    if (!trace->upper_plane) {
        add_level(axis, level + side_reach(trace), false);
    }
}

static Part find_part(const Axis *axis, size_t edge)
{
    Part part = {axis->edges[edge + 1U].lower - axis->edges[edge].lower,
                 no_corner, no_corner};
    for (size_t i = 0U; i <= edge; ++i) {
        if (axis->edges[i].corner) {
            part.before = axis->edges[edge].lower - axis->edges[i].lower;
        }
    }
    for (size_t i = axis->count; i > edge + 1U; --i) {
        if (axis->edges[i - 1U].corner) {
            part.after = axis->edges[i - 1U].lower
                         - axis->edges[edge + 1U].lower;
        }
    }
    return part;
}

/* The number of lines on a way away from a corner, from distance to distance +
 * length. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static double line_count(Spacing spacing, double distance, double length)
{
    const double start = spacing.first + spacing.growth * distance;
    return log1p(spacing.growth * length / start) / spacing.growth;
}

/* The length of the way that has this number of lines. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static double line_reach(Spacing spacing, double distance, double count)
{
    const double start = spacing.first + spacing.growth * distance;
    return start * expm1(spacing.growth * count) / spacing.growth;
}

/* The lines of a part that belong to the corner before it and after it. */
static double split_part(const Part *part, Spacing spacing, double *after)
{
    double split = (part->after + part->length - part->before) / 2.0;
    split = fmin(fmax(split, 0.0), part->length);
    *after = line_count(spacing, part->after, part->length - split);
    return line_count(spacing, part->before, split);
}

/* Add the lines of one part without its first line. */
static bool add_lines(const Axis *axis, size_t edge, Spacing spacing,
                      double *lower, double *upper, size_t *used)
{
    const Part part = find_part(axis, edge);
    const Edge from = axis->edges[edge];
    const Edge to = axis->edges[edge + 1U];
    double after = 0.0;
    const double before = split_part(&part, spacing, &after);
    const double wanted = fmax(ceil(before + after), 1.0);
    if (wanted > (double)((size_t)CP_FIELD_LINE_CAP - *used)) {
        return false;
    }
    const size_t count = (size_t)wanted;
    for (size_t i = 1U; i <= count; ++i) {
        const double at = (before + after) * (double)i / wanted;
        const double reach = at <= before
            ? line_reach(spacing, part.before, at)
            : part.length - line_reach(spacing, part.after, before + after - at);
        const double share = i == count ? 1.0 : reach / part.length;
        lower[*used] = i == count ? to.lower : from.lower + reach;
        upper[*used] = i == count ? to.upper
                                  : from.upper + share * (to.upper - from.upper);
        if (lower[*used] <= lower[*used - 1U] || upper[*used] <= upper[*used - 1U]) {
            return false;
        }
        (*used)++;
    }
    return true;
}

static bool make_lines(const Axis *axis, Spacing spacing, double *lower,
                       double *upper, size_t *count)
{
    if (!axis->complete || axis->count < 2U) {
        return false;
    }
    for (int step = 0; step < (int)COARSEN_STEPS; ++step) {
        bool fits = true;
        size_t used = 1U;
        lower[0] = axis->edges[0].lower;
        upper[0] = axis->edges[0].upper;
        for (size_t i = 0U; fits && i + 1U < axis->count; ++i) {
            fits = add_lines(axis, i, spacing, lower, upper, &used);
        }
        if (fits) {
            *count = used;
            return true;
        }
        spacing.growth *= coarsen_factor;
    }
    return false;
}

/* The line at an edge. count: the edge does not exist. */
static size_t find_line(double position, const double *lines, size_t count)
{
    for (size_t i = 0U; position >= 0.0 && i < count; ++i) {
        if (lines[i] >= position) {
            return i;
        }
    }
    return count;
}

static double smallest(const CpFieldTrace *trace)
{
    const int32_t sizes[] = {
        trace->width_lower_nm, trace->width_upper_nm, trace->pair_gap_nm,
        trace->ground_gap_nm, trace->lower[0].thickness_nm,
        trace->upper_count > 0U ? trace->upper[0].thickness_nm : 0
    };
    int32_t least = trace->thickness_nm;
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        if (sizes[i] > 0 && sizes[i] < least) {
            least = sizes[i];
        }
    }
    return (double)least;
}

static void find_columns(const CpFieldTrace *trace,
                         const double sides[SIDE_COUNT], CpFieldGrid *grid)
{
    const double *x = grid->lower_x;
    const size_t end = grid->columns;
    const double height = height_of(trace->lower, trace->lower_count);
    const double fence = sides[GROUND] >= 0.0 && !trace->upper_plane
                             ? sides[GROUND] + plane_reach * height : -1.0;
    grid->trace_left = sides[LEFT] >= 0.0 ? find_line(sides[LEFT], x, end) : 0U;
    grid->trace_right = find_line(sides[RIGHT], x, end);
    grid->ground_left = find_line(sides[GROUND], x, end);
    grid->fence = find_line(fence, x, end);
    grid->coat_left = sides[COAT_LEFT] >= 0.0
                          ? find_line(sides[COAT_LEFT], x, end) : 0U;
    grid->coat_right = find_line(sides[COAT_RIGHT], x, end);
    grid->coat_ground = find_line(sides[COAT_GROUND], x, end);
}

static void find_rows(const CpFieldTrace *trace, CpFieldGrid *grid)
{
    const double bottom = height_of(trace->lower, trace->lower_count);
    const double top = bottom + (double)trace->thickness_nm;
    const double coat = coat_width(trace);
    grid->trace_bottom = find_line(bottom, grid->y, grid->rows);
    grid->trace_top = find_line(top, grid->y, grid->rows);
    grid->coat_low = 0U;
    grid->coat_high = 0U;
    if (coat > 0.0) {
        grid->coat_low = find_line(bottom + (double)trace->coat.laminate_nm,
                                   grid->y, grid->rows);
        grid->coat_high = find_line(top + coat, grid->y, grid->rows);
    }
}

bool cp_field_grid_build(const CpFieldTrace *trace, CpFieldGrid *grid)
{
    if (trace == NULL || grid == NULL || trace->lower_count == 0U
        || trace->lower_count > (size_t)CP_FIELD_LAYER_CAP
        || trace->upper_count > (size_t)CP_FIELD_LAYER_CAP) {
        return false;
    }
    Axis columns = {.count = 0U, .complete = true};
    Axis rows = {.count = 0U, .complete = true};
    double sides[SIDE_COUNT] = {-1.0, -1.0, -1.0, -1.0, -1.0, -1.0};
    const Spacing spacing = {first_spacing * smallest(trace), fine_growth};
    add_columns(trace, &columns, sides);
    add_rows(trace, &rows);
    double same[CP_FIELD_LINE_CAP];
    if (!make_lines(&columns, spacing, grid->lower_x, grid->upper_x, &grid->columns)
        || !make_lines(&rows, spacing, grid->y, same, &grid->rows)) {
        return false;
    }
    find_columns(trace, sides, grid);
    find_rows(trace, grid);
    return true;
}

bool cp_field_grid_metal(const CpFieldGrid *grid, CpFieldPlace cell)
{
    if (cell.row < grid->trace_bottom) {
        return (bool)(cell.column >= grid->fence);
    }
    return (bool)(cell.row < grid->trace_top
                  && ((cell.column >= grid->trace_left
                       && cell.column < grid->trace_right)
                      || cell.column >= grid->ground_left));
}

static double layer_at(double distance, const CpFieldLayer *layers, size_t count)
{
    double end = 0.0;
    for (size_t i = 0U; i < count; ++i) {
        end += (double)layers[i].thickness_nm;
        if (distance < end) {
            return layers[i].permittivity;
        }
    }
    return 1.0;
}

double cp_field_grid_permittivity(const CpFieldTrace *trace,
                                  const CpFieldGrid *grid, CpFieldPlace cell)
{
    const size_t row = cell.row;
    const double middle = (grid->y[row] + grid->y[row + 1U]) / 2.0;
    if (row < grid->trace_bottom) {
        return layer_at(grid->y[grid->trace_bottom] - middle, trace->lower,
                        trace->lower_count);
    }
    if (trace->upper_count > 0U) {
        return row < grid->trace_top
                   ? trace->side_permittivity
                   : layer_at(middle - grid->y[grid->trace_top], trace->upper,
                              trace->upper_count);
    }
    const bool beside = (bool)((cell.column >= grid->coat_left
                                && cell.column < grid->coat_right)
                               || cell.column >= grid->coat_ground);
    return row < grid->coat_low || (beside && row < grid->coat_high)
               ? trace->coat.permittivity : 1.0;
}

double cp_field_grid_x(const CpFieldGrid *grid, CpFieldPlace node)
{
    const double bottom = grid->y[grid->trace_bottom];
    const double top = grid->y[grid->trace_top];
    const double share = fmin(fmax((grid->y[node.row] - bottom) / (top - bottom),
                                   0.0), 1.0);
    return grid->lower_x[node.column]
           + share * (grid->upper_x[node.column] - grid->lower_x[node.column]);
}
