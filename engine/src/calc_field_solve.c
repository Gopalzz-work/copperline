#include "calc_field_solve.h"

#include <math.h>
#include "calc_field_grid.h"

/* The method: linear triangles on the grid, two for each cell.
 *
 * Potential: 0 on the planes, on ground copper and on the end of the grid, 1 on
 * the trace. The energy of each such field is not below the exact energy, so the
 * capacitance is an upper bound.
 *
 * Flux: the unknown is a stream function. The flux density is its derivative
 * along the other axis. It has no source, and it goes only from the trace to
 * conductors. The energy of each such field for the charge 1 is not below the
 * exact energy 1 / C, so its reciprocal is a lower bound. A cut below the left
 * side of the trace, or the symmetry line, has the step of 1 for the charge. */

enum { ITERATION_CAP = 1000, WINDOW = 16, CORNERS = 3 };

typedef struct {
    const CpFieldTrace *trace;
    CpFieldMode mode;
    bool air;
    bool flux;
} Problem;

typedef struct {
    size_t node[CORNERS];
    double x[CORNERS];
    double y[CORNERS];
    double step[CORNERS]; /* Added to the value of the node in this cell. */
    double material;
} Triangle;

typedef struct {
    double x;
    double y;
} Side;

static const double stop_ratio = 1e-5;

/* The stream function has one value along each edge that no flux crosses: the
 * symmetry line of a trace or of equal voltages, and the open end of the grid. */
static bool fix_flux(const CpFieldGrid *grid, const Problem *problem,
                     size_t column, size_t row, double *value)
{
    const bool single = (bool)(problem->mode == CP_FIELD_SINGLE);
    const size_t cover = grid->ground_left < grid->columns ? grid->trace_top : 0U;
    const bool end = (bool)(!problem->trace->upper_plane
                            && (row + 1U == grid->rows
                                || (column + 1U == grid->columns && row >= cover)));
    if (end) {
        *value = single ? 1.0 : 0.0;
        return true;
    }
    *value = single && row >= grid->trace_top ? 1.0 : 0.0;
    if (problem->mode == CP_FIELD_ODD) {
        /* Between two planes nothing sets the level. One node does it. */
        return (bool)(problem->trace->upper_plane && column == 0U && row == 0U);
    }
    return (bool)(column == 0U);
}

static bool fix_potential(const CpFieldGrid *grid, const Problem *problem,
                          size_t column, size_t row, double *value)
{
    *value = 0.0;
    if (row >= grid->trace_bottom && row <= grid->trace_top) {
        if (column >= grid->trace_left && column <= grid->trace_right) {
            *value = 1.0;
            return true;
        }
        if (column >= grid->ground_left) {
            return true;
        }
    }
    return (bool)(row == 0U || row + 1U == grid->rows
                  || (column >= grid->fence && row <= grid->trace_bottom)
                  || column + 1U == grid->columns
                  || (problem->mode == CP_FIELD_ODD && column == 0U));
}

static void clear_system(const Problem *problem, CpFieldWork *work)
{
    const CpFieldGrid *grid = &work->grid;
    for (size_t row = 0U; row < grid->rows; ++row) {
        for (size_t column = 0U; column < grid->columns; ++column) {
            const size_t node = row * grid->columns + column;
            double value = 0.0;
            const bool fixed = problem->flux
                ? fix_flux(grid, problem, column, row, &value)
                : fix_potential(grid, problem, column, row, &value);
            work->fixed[node] = fixed ? 1U : 0U;
            work->potential[node] = fixed ? value : 0.0;
            work->diagonal[node] = 0.0;
            work->east[node] = 0.0;
            work->north[node] = 0.0;
            work->corner[node] = 0.0;
            work->residual[node] = 0.0;
            work->direction[node] = 0.0;
        }
    }
}

static CpFieldPlace cell_at(const CpFieldGrid *grid, size_t index)
{
    const CpFieldPlace cell = {index % (grid->columns - 1U),
                               index / (grid->columns - 1U)};
    return cell;
}

/* One of the two triangles of a cell. The cell is not metal. */
static Triangle make_triangle(const Problem *problem, const CpFieldGrid *grid,
                              CpFieldPlace cell, bool second)
{
    const CpFieldPlace corners[CORNERS] = {
        cell,
        {cell.column + 1U, second ? cell.row + 1U : cell.row},
        {second ? cell.column : cell.column + 1U, cell.row + 1U}
    };
    const bool cut = (bool)(problem->flux && problem->mode != CP_FIELD_SINGLE
                            && cell.column >= grid->trace_left
                            && cell.row < grid->trace_bottom);
    Triangle out = {.material = 1.0};
    if (!problem->air) {
        out.material = cp_field_grid_permittivity(problem->trace, grid, cell);
    }
    if (problem->flux) {
        out.material = 1.0 / out.material;
    }
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        out.node[i] = corners[i].row * grid->columns + corners[i].column;
        out.x[i] = cp_field_grid_x(grid, corners[i]);
        out.y[i] = grid->y[corners[i].row];
        out.step[i] = cut && corners[i].column == grid->trace_left ? 1.0 : 0.0;
    }
    return out;
}

/* Two times the area. */
static double double_area(const Triangle *t)
{
    return (t->x[1] - t->x[0]) * (t->y[2] - t->y[0])
           - (t->x[2] - t->x[0]) * (t->y[1] - t->y[0]);
}

/* The side of the triangle that is opposite to a corner. */
static Side opposite(const Triangle *t, size_t corner)
{
    const size_t from = (corner + 1U) % (size_t)CORNERS;
    const size_t to = (corner + 2U) % (size_t)CORNERS;
    const Side side = {t->x[to] - t->x[from], t->y[to] - t->y[from]};
    return side;
}

/* Add the coefficient between two corners to the equation of the first one. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_pair(const Triangle *t, size_t i, size_t j, CpFieldWork *work)
{
    const Side a = opposite(t, i);
    const Side b = opposite(t, j);
    const double value = t->material * (a.x * b.x + a.y * b.y)
                         / (2.0 * double_area(t));
    const size_t from = t->node[i];
    const size_t to = t->node[j];
    const double known = t->step[j]
                         + (work->fixed[to] != 0U ? work->potential[to] : 0.0);
    work->residual[from] -= value * known;
    if (i == j) {
        work->diagonal[from] += value;
        return;
    }
    if (work->fixed[to] != 0U || to < from) {
        return;
    }
    if (to == from + 1U) {
        work->east[from] += value;
    } else if (to == from + work->grid.columns) {
        work->north[from] += value;
    } else {
        work->corner[from] += value;
    }
}

static void add_triangle(const Triangle *t, CpFieldWork *work)
{
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        for (size_t j = 0U; work->fixed[t->node[i]] == 0U && j < (size_t)CORNERS;
             ++j) {
            add_pair(t, i, j, work);
        }
    }
}

static void assemble(const Problem *problem, CpFieldWork *work)
{
    const CpFieldGrid *grid = &work->grid;
    const size_t cells = (grid->rows - 1U) * (grid->columns - 1U);
    clear_system(problem, work);
    for (size_t i = 0U; i < cells; ++i) {
        const CpFieldPlace cell = cell_at(grid, i);
        if (!cp_field_grid_metal(grid, cell)) {
            const Triangle first = make_triangle(problem, grid, cell, false);
            const Triangle second = make_triangle(problem, grid, cell, true);
            add_triangle(&first, work);
            add_triangle(&second, work);
        }
    }
}

/* Take the effect of node n, which has its last pivot, from the nodes after it.
 * The link that this makes between n + 1 and n + up has no place. Its size goes
 * to the diagonal (Ajiz and Jennings, 1984), so each pivot stays positive. */
static void eliminate(CpFieldWork *work, size_t count, size_t n)
{
    const size_t up = work->grid.columns;
    const double east = work->pivot_east[n];
    const double north = work->pivot_north[n];
    const double corner = work->corner[n];
    const double inverse = work->inverse[n];
    const double lost = fabs(east * north);
    if (n + 1U < count) {
        work->inverse[n + 1U] -= (east * east - lost) * inverse;
        work->pivot_north[n + 1U] -= east * corner * inverse;
    }
    if (n + up < count) {
        work->inverse[n + up] -= (north * north - lost) * inverse;
        work->pivot_east[n + up] -= north * corner * inverse;
    }
    if (n + up + 1U < count) {
        work->inverse[n + up + 1U] -= corner * corner * inverse;
    }
}

/* An incomplete factorization. inverse has the pivot of a node until its turn,
 * and then 1 / pivot. A node without an equation gets 1. */
static void factorize(CpFieldWork *work, size_t count)
{
    for (size_t n = 0U; n < count; ++n) {
        work->inverse[n] = work->diagonal[n];
        work->pivot_east[n] = work->east[n];
        work->pivot_north[n] = work->north[n];
    }
    for (size_t n = 0U; n < count; ++n) {
        const double least = 1e-12 * work->diagonal[n];
        work->inverse[n] = work->diagonal[n] > 0.0
                               ? 1.0 / fmax(work->inverse[n], least) : 1.0;
        eliminate(work, count, n);
    }
}

/* Solve the factorized system for the residual. The result is in product. */
static void precondition(CpFieldWork *work, size_t count)
{
    const size_t up = work->grid.columns;
    double *z = work->product;
    for (size_t n = 0U; n < count; ++n) {
        double sum = work->residual[n];
        if (n >= 1U) {
            sum -= work->pivot_east[n - 1U] * z[n - 1U];
        }
        if (n >= up) {
            sum -= work->pivot_north[n - up] * z[n - up];
        }
        if (n >= up + 1U) {
            sum -= work->corner[n - up - 1U] * z[n - up - 1U];
        }
        z[n] = sum * work->inverse[n];
    }
    for (size_t n = count; n > 0U; --n) {
        const size_t i = n - 1U;
        double sum = 0.0;
        if (n < count) {
            sum += work->pivot_east[i] * z[n];
        }
        if (i + up < count) {
            sum += work->pivot_north[i] * z[i + up];
        }
        if (i + up + 1U < count) {
            sum += work->corner[i] * z[i + up + 1U];
        }
        z[i] -= sum * work->inverse[i];
    }
}

/* product = system * direction. Gives direction * product. */
static double apply(CpFieldWork *work, size_t count)
{
    const size_t up = work->grid.columns;
    const double *p = work->direction;
    double total = 0.0;
    for (size_t n = 0U; n < count; ++n) {
        double sum = work->diagonal[n] * p[n];
        if (n + 1U < count) {
            sum += work->east[n] * p[n + 1U];
        }
        if (n + up < count) {
            sum += work->north[n] * p[n + up];
        }
        if (n + up + 1U < count) {
            sum += work->corner[n] * p[n + up + 1U];
        }
        if (n >= 1U) {
            sum += work->east[n - 1U] * p[n - 1U];
        }
        if (n >= up) {
            sum += work->north[n - up] * p[n - up];
        }
        if (n >= up + 1U) {
            sum += work->corner[n - up - 1U] * p[n - up - 1U];
        }
        work->product[n] = sum;
        total += p[n] * sum;
    }
    return total;
}

static double size_of_residual(const CpFieldWork *work, size_t count)
{
    double total = 0.0;
    for (size_t n = 0U; n < count; ++n) {
        total += work->residual[n] * work->product[n];
    }
    return total;
}

static double triangle_energy(const Triangle *t, const CpFieldWork *work)
{
    const double area = double_area(t);
    double value[CORNERS];
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        value[i] = work->potential[t->node[i]] + t->step[i];
    }
    const double u = value[1] - value[0];
    const double v = value[2] - value[0];
    const double dx = u * (t->y[2] - t->y[0]) - v * (t->y[1] - t->y[0]);
    const double dy = v * (t->x[1] - t->x[0]) - u * (t->x[2] - t->x[0]);
    return t->material * (dx * dx + dy * dy) / (2.0 * area);
}

static double field_energy(const Problem *problem, const CpFieldWork *work)
{
    const CpFieldGrid *grid = &work->grid;
    const size_t cells = (grid->rows - 1U) * (grid->columns - 1U);
    double energy = 0.0;
    for (size_t i = 0U; i < cells; ++i) {
        const CpFieldPlace cell = cell_at(grid, i);
        if (!cp_field_grid_metal(grid, cell)) {
            const Triangle first = make_triangle(problem, grid, cell, false);
            const Triangle second = make_triangle(problem, grid, cell, true);
            energy += triangle_energy(&first, work) + triangle_energy(&second, work);
        }
    }
    return energy;
}

/* Move the potential along the direction. Gives the energy that this takes
 * away. 0: no better field was found. */
static double advance(CpFieldWork *work, double size)
{
    const size_t count = work->grid.rows * work->grid.columns;
    const double curve = apply(work, count);
    if (!(size > 0.0) || !(curve > 0.0)) {
        return 0.0;
    }
    const double length = size / curve;
    for (size_t n = 0U; n < count; ++n) {
        work->potential[n] += length * work->direction[n];
        work->residual[n] -= length * work->product[n];
    }
    return length * size;
}

/* Conjugate gradients. Each step makes the energy of the field smaller, so the
 * result is a correct bound after each step. Stop when a window of steps does
 * not change the energy. */
static void iterate(const Problem *problem, CpFieldWork *work)
{
    const size_t count = work->grid.rows * work->grid.columns;
    double energy = field_energy(problem, work);
    double recent = 0.0;
    double size = 1.0;
    for (int step = 0; step < (int)ITERATION_CAP; ++step) {
        precondition(work, count);
        const double next = size_of_residual(work, count);
        const double share = step == 0 ? 0.0 : next / size;
        for (size_t n = 0U; n < count; ++n) {
            work->direction[n] = work->product[n] + share * work->direction[n];
        }
        size = next;
        const double less = advance(work, size);
        energy -= less;
        recent += less;
        if (!(less > 0.0)
            || ((step + 1) % (int)WINDOW == 0 && recent <= stop_ratio * energy)) {
            return;
        }
        if ((step + 1) % (int)WINDOW == 0) {
            recent = 0.0;
        }
    }
}

/* The energy of the field for one half of the cross section. */
static double solve(const Problem *problem, CpFieldWork *work)
{
    assemble(problem, work);
    factorize(work, work->grid.columns * work->grid.rows);
    iterate(problem, work);
    return field_energy(problem, work);
}

static bool is_usable(const CpFieldTrace *trace, const CpFieldWork *work)
{
    return (bool)(trace != NULL && work != NULL && work->grid.columns >= 2U
                  && work->grid.rows >= 2U
                  && work->grid.columns <= (size_t)CP_FIELD_LINE_CAP
                  && work->grid.rows <= (size_t)CP_FIELD_LINE_CAP);
}

bool cp_field_solve_upper(const CpFieldTrace *trace, CpFieldMode mode,
                          CpFieldWork *work, double *capacitance)
{
    if (!is_usable(trace, work) || capacitance == NULL) {
        return false;
    }
    const Problem potential = {trace, mode, true, false};
    const double energy = solve(&potential, work);
    *capacitance = mode == CP_FIELD_SINGLE ? 2.0 * energy : energy;
    return (bool)(energy > 0.0);
}

bool cp_field_solve(const CpFieldTrace *trace, CpFieldMode mode, bool air,
                    CpFieldWork *work, CpFieldRange *capacitance)
{
    if (!is_usable(trace, work) || capacitance == NULL) {
        return false;
    }
    const double halves = mode == CP_FIELD_SINGLE ? 2.0 : 1.0;
    const Problem potential = {trace, mode, air, false};
    const Problem flux = {trace, mode, air, true};
    const double upper = solve(&potential, work);
    const double lower = solve(&flux, work);
    if (!(upper > 0.0) || !(lower > 0.0)) {
        return false;
    }
    capacitance->high = halves * upper;
    capacitance->low = halves / lower;
    return true;
}
