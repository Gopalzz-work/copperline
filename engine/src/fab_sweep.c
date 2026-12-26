#include "fab_sweep.h"
#include <math.h>

/* All values are in nm. */
static const double pi = 3.14159265358979323846;
/* The straight lines of a circle are at most this far from it. */
static const double bend = 250.0;
/* Coordinates of KiCad are whole numbers, also after a turn. A difference that is not
 * wider than this comes from the rounding. */
static const double thin = 3.0;
/* Events that are nearer to each other are one event. */
static const double instant = 0.001;
/* Two edges that change their order by less than this have no crossing. */
static const double touch = 0.25;
/* An edge with less than this slope has the direction of the line. */
static const double level = 0.000001;
/* The first corner of a circle, so that no side has the direction of the line. */
static const double begin = 0.0577215664;
/* A part of this size needs only its middle. */
static const double grain = 100.0;

enum { CIRCLE_SIDES = 1024, PARTS = 128 };

/* A place between two edges and two events. sides are the parts of the edge of the shape
 * that its own edges have, or UINT32_MAX. */
typedef struct {
    double low;
    double high;
    double left[2];
    double right[2];
    uint32_t sides[2];
} Part;

void cp_fab_sweep_start(CpFabSweep *sweep, CpGerberGrid *grid, CpFabLocal middle, int way)
{
    /* No pad of a board has these angles. */
    double turn = 0.2718281828 + 0.3141592653 * (double)way;
    sweep->grid = grid;
    sweep->count = 0U;
    sweep->pieces = 0U;
    sweep->active_count = 0U;
    sweep->side_count = 0U;
    sweep->way.x = cos(turn);
    sweep->way.y = sin(turn);
    sweep->middle = middle;
    sweep->failed = false;
    sweep->flat = false;
    sweep->started = false;
}

/* The place of a point when the line is horizontal. */
static CpFabLocal placed(const CpFabSweep *sweep, CpFabLocal at)
{
    double x = at.x - sweep->middle.x;
    double y = at.y - sweep->middle.y;
    CpFabLocal result = {x * sweep->way.x - y * sweep->way.y, x * sweep->way.y + y * sweep->way.x};
    return result;
}

static void add_edge(CpFabSweep *sweep, CpFabSet set, CpFabLocal a, CpFabLocal b) // NOLINT(bugprone-easily-swappable-parameters)
{
    double height = fabs(b.y - a.y);
    double length = hypot(b.x - a.x, height);
    if (!(length > instant)) {
        return;
    }
    if (height <= level * fabs(b.x - a.x)) {
        sweep->flat = true;
        return;
    }
    if (sweep->count >= (size_t)CP_FAB_SWEEP_EDGES || sweep->pieces >= (uint32_t)CP_FAB_SWEEP_EDGES) {
        sweep->failed = true;
        return;
    }
    bool up = (bool)(a.y < b.y);
    CpFabSweepEdge *edge = &sweep->edges[sweep->count];
    edge->a = up ? a : b;
    edge->b = up ? b : a;
    edge->piece = sweep->pieces;
    edge->slope = (float)(height / length);
    edge->way = up ? 1 : -1;
    edge->set = (uint8_t)set;
    sweep->count++;
}

/* The parts of an arc of this angle. */
static int arc_parts(double radius, double angle) // NOLINT(bugprone-easily-swappable-parameters)
{
    double most = radius > bend ? 2.0 * acos(1.0 - bend / radius) : pi / 2.0;
    return (int)fmin(fmax(ceil(fabs(angle) / most), 1.0), (double)CIRCLE_SIDES);
}

/* A contour with the points of a circle. */
static void add_circle(CpFabSweep *sweep, CpFabSet set, CpFabLocal middle, double radius)
{
    int parts = arc_parts(fabs(radius), 2.0 * pi);
    parts = parts < 4 ? 4 : parts;
    CpFabLocal last = {middle.x + fabs(radius) * cos(begin), middle.y + radius * sin(begin)};
    const CpFabLocal first = last;
    for (int i = 1; i <= parts; ++i) {
        double turn = begin + 2.0 * pi * (double)i / (double)parts;
        CpFabLocal next = {middle.x + fabs(radius) * cos(turn), middle.y + radius * sin(turn)};
        next = i == parts ? first : next;
        add_edge(sweep, set, last, next);
        last = next;
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_fab_sweep_ring(CpFabSweep *sweep, CpFabSet set, CpFabLocal middle, double outer,
                       double inner)
{
    CpFabLocal at = placed(sweep, middle);
    if (!(outer > 0.0)) {
        return;
    }
    add_circle(sweep, set, at, outer);
    if (inner > 0.0) {
        /* A negative radius gives the other direction. */
        add_circle(sweep, set, at, -inner);
    }
    sweep->pieces++;
}

/* The rectangle around a side. */
static void add_band(CpFabSweep *sweep, CpFabSet set, CpFabSide side, double radius)
{
    double x = side.b.x - side.a.x;
    double y = side.b.y - side.a.y;
    double length = hypot(x, y);
    if (!(length > 0.0)) {
        return;
    }
    x *= radius / length;
    y *= radius / length;
    const CpFabLocal corners[4] = {{side.a.x + y, side.a.y - x}, {side.b.x + y, side.b.y - x},
                                   {side.b.x - y, side.b.y + x}, {side.a.x - y, side.a.y + x}};
    for (size_t i = 0U; i < 4U; ++i) {
        add_edge(sweep, set, corners[i], corners[(i + 1U) % 4U]);
    }
    sweep->pieces++;
}

/* The part of a circle on the outer side of a turn between two directions. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_fan(CpFabSweep *sweep, CpFabSet set, CpFabLocal at, CpFabLocal from, CpFabLocal to, double radius)
{
    double turn = atan2(from.x * to.y - from.y * to.x, from.x * to.x + from.y * to.y);
    double side = turn > 0.0 ? -radius : radius;
    double start = atan2(from.x * side, -from.y * side);
    int parts = arc_parts(radius, turn);
    if (!(fabs(turn) > 0.0)) {
        return;
    }
    CpFabLocal last = at;
    for (int i = 0; i <= parts; ++i) {
        double angle = start + turn * (double)i / (double)parts;
        const CpFabLocal next = {at.x + radius * cos(angle), at.y + radius * sin(angle)};
        add_edge(sweep, set, last, next);
        last = next;
    }
    add_edge(sweep, set, last, at);
    sweep->pieces++;
}

void cp_fab_sweep_outline(CpFabSweep *sweep, CpFabSet set, bool filled, double radius)
{
    sweep->set = set;
    sweep->filled = filled;
    sweep->radius = radius;
    sweep->started = false;
}

static CpFabLocal way_of(CpFabLocal a, CpFabLocal b) // NOLINT(bugprone-easily-swappable-parameters)
{
    double length = hypot(b.x - a.x, b.y - a.y);
    CpFabLocal way = {(b.x - a.x) / length, (b.y - a.y) / length};
    return way;
}

static CpFabLocal opposite(CpFabLocal way)
{
    CpFabLocal result = {-way.x, -way.y};
    return result;
}

void cp_fab_sweep_side(CpFabSweep *sweep, CpFabLocal a, CpFabLocal b)
{
    const CpFabSide side = {placed(sweep, a), placed(sweep, b)};
    if (!(hypot(side.b.x - side.a.x, side.b.y - side.a.y) > instant)) {
        if (!sweep->started) {
            sweep->first = side.a;
            sweep->last = side.b;
        }
        return;
    }
    if (sweep->filled) {
        add_edge(sweep, sweep->set, side.a, side.b);
        return;
    }
    CpFabLocal way = way_of(side.a, side.b);
    if (sweep->started) {
        bool joined = (bool)(hypot(side.a.x - sweep->last.x, side.a.y - sweep->last.y) <= thin);
        sweep->failed = (bool)(sweep->failed || !joined);
        add_fan(sweep, sweep->set, side.a, sweep->last_way, way, sweep->radius);
    } else {
        sweep->first = side.a;
        sweep->first_way = way;
        sweep->started = true;
    }
    add_band(sweep, sweep->set, side, sweep->radius);
    sweep->last = side.b;
    sweep->last_way = way;
}

void cp_fab_sweep_end(CpFabSweep *sweep)
{
    if (sweep->filled) {
        sweep->pieces++;
        return;
    }
    if (!sweep->started) {
        add_circle(sweep, sweep->set, sweep->first, sweep->radius);
        sweep->pieces++;
        return;
    }
    bool closed = (bool)(hypot(sweep->first.x - sweep->last.x, sweep->first.y - sweep->last.y) <= thin);
    if (closed) {
        add_fan(sweep, sweep->set, sweep->last, sweep->last_way, sweep->first_way, sweep->radius);
        return;
    }
    add_circle(sweep, sweep->set, sweep->last, sweep->radius);
    sweep->pieces++;
    add_circle(sweep, sweep->set, sweep->first, sweep->radius);
    sweep->pieces++;
}

static bool counted(CpFabSweep *sweep, size_t steps)
{
    sweep->failed = (bool)(sweep->failed || !cp_gerber_step(sweep->grid, (uint64_t)steps));
    return (bool)!sweep->failed;
}

/* Move one edge down in the heap of the order. The edge with the highest start is first. */
static void sift(CpFabSweep *sweep, size_t at, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t moved = sweep->order[at];
    double key = sweep->edges[moved].a.y;
    size_t child = 2U * at + 1U;
    while (child < count) {
        if (child + 1U < count
            && sweep->edges[sweep->order[child + 1U]].a.y > sweep->edges[sweep->order[child]].a.y) {
            child++;
        }
        if (sweep->edges[sweep->order[child]].a.y <= key) {
            break;
        }
        sweep->order[at] = sweep->order[child];
        at = child;
        child = 2U * at + 1U;
    }
    sweep->order[at] = moved;
}

/* Put the edges of these sets in the order of their starts. */
static size_t sort_edges(CpFabSweep *sweep, bool image)
{
    size_t count = 0U;
    for (size_t i = 0U; i < sweep->count; ++i) {
        sweep->last_side[i] = image ? sweep->last_side[i] : UINT32_MAX;
        if (image || sweep->edges[i].set != (uint8_t)CP_FAB_SET_IMAGE) {
            sweep->order[count] = (uint32_t)i;
            count++;
        }
    }
    for (size_t i = count / 2U; i > 0U; --i) {
        sift(sweep, i - 1U, count);
    }
    for (size_t i = count; i > 1U; --i) {
        uint32_t last = sweep->order[i - 1U];
        sweep->order[i - 1U] = sweep->order[0];
        sweep->order[0] = last;
        sift(sweep, 0U, i - 1U);
    }
    return count;
}

static double x_at(const CpFabSweepEdge *edge, double y)
{
    double part = (y - edge->a.y) / (edge->b.y - edge->a.y);
    return edge->a.x + part * (edge->b.x - edge->a.x);
}

/* Find the edges between two events, and put them in the order of their middles. Many new
 * edges at one event need the square of their number, so the moves count too. */
static void place_edges(CpFabSweep *sweep, double low, double high)
{
    size_t moves = 0U;
    for (size_t i = 0U; i < sweep->active_count; ++i) {
        CpFabCrossed crossed = sweep->active[i];
        crossed.low = x_at(&sweep->edges[crossed.edge], low);
        crossed.high = x_at(&sweep->edges[crossed.edge], high);
        size_t at = i;
        while (at > 0U && sweep->active[at - 1U].low + sweep->active[at - 1U].high > crossed.low + crossed.high) {
            sweep->active[at] = sweep->active[at - 1U];
            at--;
        }
        sweep->active[at] = crossed;
        moves += i - at;
    }
    (void)counted(sweep, moves);
}

/* The first crossing between two events, or high. */
static double first_crossing(const CpFabSweep *sweep, double low, double high)
{
    double first = high;
    for (size_t i = 0U; i + 1U < sweep->active_count; ++i) {
        double before = sweep->active[i + 1U].low - sweep->active[i].low;
        double after = sweep->active[i + 1U].high - sweep->active[i].high;
        if ((before < -touch && after > 0.0) || (after < -touch && before > 0.0)) {
            double at = low + (high - low) * before / (before - after);
            first = at < first && at > low + instant ? at : first;
        }
    }
    return first;
}

/* The part of the edge between two events is a part of the edge of the shape. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_side(CpFabSweep *sweep, const CpFabCrossed *at, bool start, double low, double high)
{
    uint32_t last = sweep->last_side[at->edge];
    int8_t way = start ? 1 : -1;
    if (last != UINT32_MAX && sweep->side_ways[last] == way && sweep->sides[last].b.y >= low - instant) {
        sweep->sides[last].b.x = at->high;
        sweep->sides[last].b.y = high;
        return;
    }
    if (sweep->side_count >= (size_t)CP_FAB_SWEEP_EDGES) {
        sweep->failed = true;
        return;
    }
    CpFabSide *side = &sweep->sides[sweep->side_count];
    side->a.x = at->low;
    side->a.y = low;
    side->b.x = at->high;
    side->b.y = high;
    sweep->side_ways[sweep->side_count] = way;
    sweep->last_side[at->edge] = (uint32_t)sweep->side_count;
    sweep->side_count++;
}

static double gap_to(const CpFabSide *side, double x, double y)
{
    double way_x = side->b.x - side->a.x;
    double way_y = side->b.y - side->a.y;
    double square = way_x * way_x + way_y * way_y;
    double part = (x - side->a.x) * way_x + (y - side->a.y) * way_y;
    part = part > 0.0 && square > 0.0 ? part / square : 0.0;
    part = part < 1.0 ? part : 1.0;
    double away_x = x - side->a.x - part * way_x;
    double away_y = y - side->a.y - part * way_y;
    return sqrt(away_x * away_x + away_y * away_y);
}

/* The largest distance of a corner of the part. The places near one side are a convex
 * shape, so the four corners are enough. */
static double corner_gap(const CpFabSide *side, const Part *part)
{
    double gap = fmax(gap_to(side, part->left[0], part->low), gap_to(side, part->right[0], part->low));
    return fmax(gap, fmax(gap_to(side, part->left[1], part->high),
                          gap_to(side, part->right[1], part->high)));
}

/* If one side has the complete part near it. The result is the distance of the middle of
 * the part from the nearest side. */
static bool near_one(CpFabSweep *sweep, const Part *part, double step, double *middle)
{
    double x = (part->left[0] + part->left[1] + part->right[0] + part->right[1]) / 4.0;
    double y = (part->low + part->high) / 2.0;
    *middle = INFINITY;
    for (size_t i = 0U; i < 2U; ++i) {
        if (part->sides[i] != UINT32_MAX && corner_gap(&sweep->sides[part->sides[i]], part) <= step) {
            return true;
        }
    }
    if (!counted(sweep, sweep->side_count + 1U)) {
        return false;
    }
    for (size_t i = 0U; i < sweep->side_count; ++i) {
        const CpFabSide *side = &sweep->sides[i];
        if (side->a.y - step > y || side->b.y + step < y) {
            continue;
        }
        double gap = gap_to(side, x, y);
        *middle = gap < *middle ? gap : *middle;
        if (gap <= step && corner_gap(side, part) <= step) {
            return true;
        }
    }
    return false;
}

/* Divide a part along its longer direction. */
static Part half_of(Part *part, bool wide)
{
    Part other = *part;
    if (wide) {
        for (size_t i = 0U; i < 2U; ++i) {
            part->right[i] = (part->left[i] + part->right[i]) / 2.0;
            other.left[i] = part->right[i];
        }
        return other;
    }
    part->high = (part->low + part->high) / 2.0;
    part->left[1] = (part->left[0] + part->left[1]) / 2.0;
    part->right[1] = (part->right[0] + part->right[1]) / 2.0;
    other.low = part->high;
    other.left[0] = part->left[1];
    other.right[0] = part->right[1];
    return other;
}

/* Each place of the part is near the edge of the shape. */
static bool all_near(CpFabSweep *sweep, const Part *whole, double step)
{
    Part parts[PARTS];
    size_t count = 1U;
    parts[0] = *whole;
    while (count > 0U && !sweep->failed) {
        Part part = parts[count - 1U];
        double middle = 0.0;
        double width = fmax(part.right[0] - part.left[0], part.right[1] - part.left[1]);
        double lean = fmax(fabs(part.left[1] - part.left[0]), fabs(part.right[1] - part.right[0]));
        double height = part.high - part.low;
        count--;
        if (near_one(sweep, &part, step, &middle)) {
            continue;
        }
        if (middle > step) {
            return false;
        }
        if (width <= grain && height <= grain && lean <= grain) {
            continue;
        }
        if (count + 2U > (size_t)PARTS) {
            sweep->failed = true;
            return false;
        }
        parts[count + 1U] = half_of(&part, (bool)(width > fmax(height, lean)));
        parts[count] = part;
        count += 2U;
    }
    return (bool)!sweep->failed;
}

/* The state of the places beside an edge. */
typedef struct {
    size_t inside[CP_FAB_SETS];
    /* A piece is around the place two times, so its files can mean two shapes. */
    size_t twice;
} Place;

static void pass_edge(CpFabSweep *sweep, Place *place, uint32_t index)
{
    const CpFabSweepEdge *edge = &sweep->edges[index];
    int32_t before = sweep->turns[edge->piece];
    int32_t after = before + edge->way;
    sweep->turns[edge->piece] = after;
    if (before == 0) {
        place->inside[edge->set]++;
    }
    if (after == 0) {
        place->inside[edge->set]--;
    }
    place->twice += after > 1 || after < -1 ? 1U : 0U;
    place->twice -= before > 1 || before < -1 ? 1U : 0U;
}

static bool in_shape(const Place *place)
{
    return (bool)(place->inside[CP_FAB_SET_BOARD] > 0U && place->inside[CP_FAB_SET_CUT] == 0U);
}

/* The places between two edges are not farther than the rounding from one of them. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool is_thin(const CpFabSweep *sweep, const CpFabCrossed *left, const CpFabCrossed *right, double low, double high)
{
    double wide = fmax(right->low - left->low, right->high - left->high);
    const CpFabSweepEdge *one = &sweep->edges[left->edge];
    const CpFabSweepEdge *other = &sweep->edges[right->edge];
    if (wide <= thin || wide * fmin((double)one->slope, (double)other->slope) > thin) {
        return (bool)(wide <= thin);
    }
    /* The width is along the line. The edges can still be near each other. */
    const CpFabSide sides[2] = {{one->a, one->b}, {other->a, other->b}};
    bool from_one = (bool)(gap_to(&sides[0], right->low, low) <= thin && gap_to(&sides[0], right->high, high) <= thin);
    bool from_other = (bool)(gap_to(&sides[1], left->low, low) <= thin && gap_to(&sides[1], left->high, high) <= thin);
    return (bool)(from_one || from_other);
}

/* Keep each edge where the shape starts or ends. A thin gap in the shape comes from the
 * rounding of two pieces that touch. */
static void keep_sides(CpFabSweep *sweep, double low, double high)
{
    Place place = {{0U, 0U, 0U}, 0U};
    const CpFabCrossed *end = NULL;
    bool inside = false;
    for (size_t i = 0U; i < sweep->active_count; ++i) {
        const CpFabCrossed *at = &sweep->active[i];
        pass_edge(sweep, &place, at->edge);
        if (place.twice > 0U && i + 1U < sweep->active_count
            && !is_thin(sweep, at, &sweep->active[i + 1U], low, high)) {
            sweep->failed = true;
        }
        if (in_shape(&place) == inside) {
            continue;
        }
        inside = (bool)!inside;
        if (!inside) {
            end = at;
            continue;
        }
        bool apart = (bool)(end == NULL || !is_thin(sweep, end, at, low, high));
        if (apart && end != NULL) {
            add_side(sweep, end, false, low, high);
        }
        if (apart) {
            add_side(sweep, at, true, low, high);
        }
        end = NULL;
    }
    if (end != NULL) {
        add_side(sweep, end, false, low, high);
    }
}

/* Compare each place between two events. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool compare_places(CpFabSweep *sweep, double low, double high, double step)
{
    Place place = {{0U, 0U, 0U}, 0U};
    size_t start = 0U;
    unsigned kind = 0U;
    bool same = true;
    for (size_t i = 0U; i < sweep->active_count; ++i) {
        const CpFabCrossed *at = &sweep->active[i];
        const CpFabCrossed *from = &sweep->active[start];
        pass_edge(sweep, &place, at->edge);
        bool image = (bool)(place.inside[CP_FAB_SET_IMAGE] > 0U);
        bool shape = in_shape(&place);
        unsigned next = image ? (unsigned)CP_FAB_SWEEP_EXTRA : (unsigned)CP_FAB_SWEEP_MISSING;
        next = image == shape ? 0U : next;
        if (place.twice > 0U && i + 1U < sweep->active_count && !is_thin(sweep, at, at + 1, low, high)) {
            sweep->failed = true;
        }
        if (next == kind) {
            continue;
        }
        if ((kind & sweep->kinds) != 0U && same && !is_thin(sweep, from, at, low, high)) {
            const Part part = {low, high, {from->low, from->high}, {at->low, at->high},
                               {sweep->last_side[from->edge], sweep->last_side[at->edge]}};
            same = all_near(sweep, &part, step);
        }
        kind = next;
        start = i;
    }
    return same;
}

/* The part of the line from one edge to the next one where the shape changes. An edge is
 * NULL at the end of the line. */
static CpFabRun run_between(const CpFabCrossed *from, const CpFabCrossed *to, bool inside) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpFabRun run = {{-INFINITY, -INFINITY}, {INFINITY, INFINITY}, 0U, inside};
    if (from != NULL) {
        run.left[0] = from->low;
        run.left[1] = from->high;
    }
    if (to != NULL) {
        run.right[0] = to->low;
        run.right[1] = to->high;
    }
    return run;
}

/* Keep the parts of the line for one of the two shapes. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void keep_runs(CpFabSweep *sweep, CpFabForm form, double low, double high)
{
    Place place = {{0U, 0U, 0U}, 0U};
    const CpFabCrossed *from = NULL;
    bool inside = false;
    for (size_t i = 0U; i < sweep->active_count; ++i) {
        const CpFabCrossed *at = &sweep->active[i];
        pass_edge(sweep, &place, at->edge);
        bool next = form == CP_FAB_FORM_IMAGE ? (bool)(place.inside[CP_FAB_SET_IMAGE] > 0U) : in_shape(&place);
        if (next == inside) {
            continue;
        }
        const CpFabRun run = run_between(from, at, inside);
        bool narrow = (bool)(from != NULL && is_thin(sweep, from, at, low, high));
        cp_fab_pieces_run(&sweep->pieces_of, form, &run, narrow);
        from = at;
        inside = next;
    }
    const CpFabRun last = run_between(from, NULL, false);
    cp_fab_pieces_run(&sweep->pieces_of, form, &last, false);
}

/* Keep the pieces and the holes of both shapes between two events. */
static void keep_pieces(CpFabSweep *sweep, double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_fab_pieces_begin(&sweep->pieces_of, low);
    keep_runs(sweep, CP_FAB_FORM_IMAGE, low, high);
    keep_runs(sweep, CP_FAB_FORM_BOARD, low, high);
    cp_fab_pieces_step(&sweep->pieces_of, low, high);
    sweep->failed = (bool)(sweep->failed || sweep->pieces_of.full);
}

/* Take the edges that start at this event, and remove those that end. */
static double next_event(CpFabSweep *sweep, size_t *next, size_t count, double at)
{
    size_t kept = 0U;
    double event = INFINITY;
    for (size_t i = 0U; i < sweep->active_count; ++i) {
        double end = sweep->edges[sweep->active[i].edge].b.y;
        if (end > at + instant) {
            sweep->active[kept] = sweep->active[i];
            kept++;
            event = fmin(event, end);
        }
    }
    sweep->active_count = kept;
    while (*next < count && sweep->edges[sweep->order[*next]].a.y <= at + instant) {
        const CpFabSweepEdge *edge = &sweep->edges[sweep->order[*next]];
        if (sweep->active_count >= (size_t)CP_FAB_SWEEP_ACTIVE) {
            sweep->failed = true;
            return event;
        }
        if (edge->b.y > at + instant) {
            sweep->active[sweep->active_count].edge = sweep->order[*next];
            sweep->active_count++;
            event = fmin(event, edge->b.y);
        }
        (*next)++;
    }
    return *next < count ? fmin(event, sweep->edges[sweep->order[*next]].a.y) : event;
}

/* Move the line from one place to the next one, which is a crossing or the event. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static double next_place(CpFabSweep *sweep, double at, double event)
{
    double high = event;
    double before = INFINITY;
    while (high < before && counted(sweep, 2U * sweep->active_count)) {
        place_edges(sweep, at, high);
        before = high;
        high = first_crossing(sweep, at, high);
    }
    for (size_t i = 0U; i < sweep->active_count; ++i) {
        sweep->turns[sweep->edges[sweep->active[i].edge].piece] = 0;
    }
    return high;
}

/* Move the line to the next event. Without the image, keep the edge of the shape. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool move_to(CpFabSweep *sweep, bool image, double at, double event, double step)
{
    bool same = true;
    while (same && !sweep->failed && sweep->active_count > 0U && at < event) {
        double high = next_place(sweep, at, event);
        if (!image) {
            keep_sides(sweep, at, high);
        }
        same = (bool)(!image || compare_places(sweep, at, high, step));
        if (image && same && (sweep->kinds & (unsigned)CP_FAB_SWEEP_PIECES) != 0U) {
            keep_pieces(sweep, at, high);
        }
        at = high;
    }
    return same;
}

/* Move the line over all edges. */
static bool move_line(CpFabSweep *sweep, bool image, double step)
{
    size_t count = sort_edges(sweep, image);
    size_t next = 0U;
    bool same = true;
    double at = count > 0U ? sweep->edges[sweep->order[0]].a.y : 0.0;
    sweep->active_count = 0U;
    while (same && !sweep->failed && (next < count || sweep->active_count > 0U)) {
        double event = next_event(sweep, &next, count, at);
        same = move_to(sweep, image, at, event, step);
        at = event;
    }
    return same;
}

/* The edge of the shape is known now. Use it in place of all edges of its pieces. Each line
 * of the comparison then has only the edges that count. */
static void join_shape(CpFabSweep *sweep)
{
    size_t count = 0U;
    for (size_t i = 0U; i < sweep->count; ++i) {
        if (sweep->edges[i].set == (uint8_t)CP_FAB_SET_IMAGE) {
            sweep->edges[count] = sweep->edges[i];
            sweep->last_side[count] = UINT32_MAX;
            count++;
        }
    }
    sweep->failed = (bool)(sweep->failed || sweep->side_count > (size_t)CP_FAB_SWEEP_EDGES - count
                           || sweep->pieces >= (uint32_t)CP_FAB_SWEEP_EDGES);
    for (size_t i = 0U; i < sweep->side_count && !sweep->failed; ++i) {
        const CpFabSide *side = &sweep->sides[i];
        double height = side->b.y - side->a.y;
        CpFabSweepEdge *edge = &sweep->edges[count];
        edge->a = side->a;
        edge->b = side->b;
        edge->piece = sweep->pieces;
        edge->slope = (float)(height / hypot(side->b.x - side->a.x, height));
        edge->way = sweep->side_ways[i];
        edge->set = (uint8_t)CP_FAB_SET_BOARD;
        sweep->last_side[count] = (uint32_t)i;
        count++;
    }
    sweep->count = count;
    sweep->pieces++;
}

/* The number of other sides at this end, and the direction of one of them away from the
 * end. *done is true when it comes before this side. */
static size_t find_joint(const CpFabSweep *sweep, size_t index, CpFabLocal end, CpFabLocal *way,
                         bool *done)
{
    size_t found = 0U;
    for (size_t i = 0U; i < sweep->side_count; ++i) {
        const CpFabSide *side = &sweep->sides[i];
        bool first = (bool)(fabs(side->a.x - end.x) <= thin && fabs(side->a.y - end.y) <= thin);
        bool last = (bool)(fabs(side->b.x - end.x) <= thin && fabs(side->b.y - end.y) <= thin);
        if (i != index && first != last) {
            *way = first ? way_of(side->a, side->b) : way_of(side->b, side->a);
            *done = (bool)(i < index);
        }
        /* A side that is not longer than the rounding has no direction. */
        found += (i != index && first ? 1U : 0U) + (i != index && last ? 1U : 0U);
    }
    return found;
}

/* Remove the round part at one end of a side. way is the direction to this end. */
static void cut_end(CpFabSweep *sweep, size_t index, CpFabLocal end, CpFabLocal way, double cut)
{
    CpFabLocal other = {0.0, 0.0};
    bool done = false;
    size_t joints = find_joint(sweep, index, end, &other, &done);
    if (joints != 1U) {
        add_circle(sweep, CP_FAB_SET_CUT, end, cut);
        sweep->pieces++;
    } else if (!done) {
        add_fan(sweep, CP_FAB_SET_CUT, end, way, other, cut);
    }
}

/* Remove a band along each side of the shape. */
static void cut_shape(CpFabSweep *sweep, double cut)
{
    for (size_t i = 0U; i < sweep->side_count && counted(sweep, 2U * sweep->side_count); ++i) {
        const CpFabSide side = sweep->sides[i];
        CpFabLocal way = way_of(side.a, side.b);
        add_band(sweep, CP_FAB_SET_CUT, side, cut);
        cut_end(sweep, i, side.a, opposite(way), cut);
        cut_end(sweep, i, side.b, way, cut);
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
CpFabSwept cp_fab_sweep_compare(CpFabSweep *sweep, unsigned kinds, double cut, double step)
{
    sweep->kinds = kinds;
    (void)counted(sweep, 4U * sweep->count);
    if (!sweep->flat) {
        (void)move_line(sweep, false, step);
        join_shape(sweep);
    }
    if (cut > 0.0 && !sweep->failed && !sweep->flat) {
        cut_shape(sweep, cut);
        sweep->side_count = 0U;
        (void)move_line(sweep, false, step);
        join_shape(sweep);
    }
    if (sweep->flat) {
        return CP_FAB_SWEEP_FLAT;
    }
    cp_fab_pieces_start(&sweep->pieces_of);
    bool same = (bool)(!sweep->failed && move_line(sweep, true, step));
    if (same && (kinds & (unsigned)CP_FAB_SWEEP_PIECES) != 0U) {
        same = cp_fab_pieces_same(&sweep->pieces_of, (double)CP_FAB_SWEEP_SMALL_NM);
        sweep->failed = (bool)(sweep->failed || sweep->pieces_of.full);
    }
    if (sweep->failed) {
        return CP_FAB_SWEEP_UNKNOWN;
    }
    return same ? CP_FAB_SWEEP_SAME : CP_FAB_SWEEP_OTHER;
}
