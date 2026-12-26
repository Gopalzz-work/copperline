#include "measure_critical.h"
#include <math.h>
#include "geom_math.h"
#include "measure_piece.h"

/* The gaps in a guard ring.
 *
 * The mesh of the guard net divides the area around its copper into triangles. A side of a
 * triangle between two corners of the copper is a possible gap. The gaps are the sides that
 * together with the copper close a line around the input, with the smallest total width. This
 * width is also the largest flow from the input to the outside, if the flow across each side
 * is at most its width. So the search adds flow until no way has room for more. The sides that
 * stop the last search are the gaps. */

enum {
    SOURCE = 1U, /* Copper of the input is in the triangle. */
    OUT = 2U,    /* The outside, without a guard net between. */
    SEEN = 4U,
    GAPS_MAX = 64,
    WAYS_MAX = 20000, /* Each way fills one side or more. */
    LENGTH_MAX = 1000000000
};

/* The search on one layer. The shapes of the input are in CpMeasure.shapes. */
typedef struct {
    const CpGeomMesh *mesh;
    uint32_t count;  /* In CpMeasureRing.queue. */
    uint32_t starts; /* The first ones, where each way starts. */
    bool touches;    /* The input touches the copper of the guard net. */
} Search;

/* A side of a triangle. */
typedef struct {
    int32_t triangle;
    int32_t side;
} Side;

/* ---- The triangles --------------------------------------------------------------------- */

/* The triangle at the other side, or -1 for copper and for the end of the mesh. */
static int32_t beyond(const CpGeomMesh *mesh, Side at)
{
    const int32_t next = mesh->triangles[at.triangle].next[at.side];
    return next >= 0 && mesh->triangles[next].part <= 0 ? next : -1;
}

static int32_t side_to(const CpGeomMesh *mesh, Side at)
{
    const CpGeomTriangle *next = &mesh->triangles[mesh->triangles[at.triangle].next[at.side]];
    int32_t side = 0;
    while (side < 2 && next->next[side] != at.triangle) {
        side++;
    }
    return side;
}

static CpGeomSide line_of(const CpGeomMesh *mesh, Side at)
{
    const CpGeomTriangle *triangle = &mesh->triangles[at.triangle];
    const CpGeomSide line = {mesh->vertices[triangle->vertex[at.side]].at,
                             mesh->vertices[triangle->vertex[cp_geom_after(at.side)]].at};
    return line;
}

/* The corner is one of the four around the mesh, and not on copper. */
static bool is_far(const CpGeomMesh *mesh, Side at)
{
    const CpGeomSide line = line_of(mesh, at);
    return (bool)(!cp_geom_in_range(line.from) || !cp_geom_in_range(line.to));
}

/* The input crosses the side, so the side does not hold it back. A side at the end of the mesh
 * needs no check here, because the triangles on both sides of it are outside. */
static bool is_crossed(const CpMeasure *m, const CpGeomMesh *mesh, Side at)
{
    const int32_t next = beyond(mesh, at);
    if ((m->ring.state[at.triangle] & (unsigned)SOURCE) == 0U
        || (m->ring.state[next] & (unsigned)SOURCE) == 0U) {
        return false;
    }
    const CpGeomSide line = line_of(mesh, at);
    const CpBoardPoint ends[2] = {line.from, line.to};
    const CpGeomShape shape = {ends, 2U, 0, false};
    bool crossed = false;
    for (uint32_t i = 0U; !crossed && i < m->shapes.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        crossed = (bool)(cp_geom_distance(&m->shapes.shapes[i], &shape, &gap) == CP_GEOM_OK
                         && gap.distance == 0);
    }
    return crossed;
}

/* ---- Where the input and the outside are ----------------------------------------------- */

static bool has_input(const CpMeasure *m, const CpMeasureTriangle *part)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->shapes.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        found = (bool)(cp_geom_distance(&m->shapes.shapes[i], &part->shape, &gap) == CP_GEOM_OK
                       && gap.distance == 0);
    }
    return found;
}

static void push(CpMeasure *m, Search *search, int32_t triangle)
{
    m->ring.queue[search->count] = triangle;
    search->count++;
}

/* Find the triangles with copper of the input, and those at the end of the mesh. */
static bool mark_triangles(CpMeasure *m, Search *search)
{
    CpMeasureWindow window = {{{0, 0}, {0, 0}}, 0};
    if (!cp_measure_list_box(m->shapes.shapes, m->shapes.shape_count, &window.box)) {
        return false;
    }
    for (uint32_t i = 0U; i < search->mesh->triangle_count; ++i) {
        CpMeasureTriangle part;
        const Side sides[2] = {{(int32_t)i, 0}, {(int32_t)i, 1}};
        const bool copper = (bool)(search->mesh->triangles[i].part > 0);
        const bool source = (bool)(cp_measure_triangle(search->mesh, i, window, &part)
                                   && has_input(m, &part));
        m->ring.state[i] = source ? (uint8_t)SOURCE : 0U;
        search->touches = (bool)(search->touches || (copper && source));
        if (!copper && (is_far(search->mesh, sides[0]) || is_far(search->mesh, sides[1]))) {
            m->ring.state[i] = (uint8_t)(m->ring.state[i] | (unsigned)OUT);
            push(m, search, (int32_t)i);
        }
    }
    return true;
}

/* The outside goes on across each side that the input crosses. */
static void spread(CpMeasure *m, Search *search, int32_t triangle)
{
    for (int32_t side = 0; side < 3; ++side) {
        const Side at = {triangle, side};
        const int32_t next = beyond(search->mesh, at);
        if (next >= 0 && (m->ring.state[next] & (unsigned)OUT) == 0U
            && is_crossed(m, search->mesh, at)) {
            m->ring.state[next] = (uint8_t)(m->ring.state[next] | (unsigned)OUT);
            push(m, search, next);
        }
    }
}

/* Return true if the outside has copper of the input. */
static bool spread_outside(CpMeasure *m, Search *search)
{
    bool open = false;
    for (uint32_t i = 0U; i < search->count; ++i) {
        const int32_t triangle = m->ring.queue[i];
        open = (bool)(open || (m->ring.state[triangle] & (unsigned)SOURCE) != 0U);
        spread(m, search, triangle);
    }
    return open;
}

/* ---- Ways to the outside --------------------------------------------------------------- */

static bool is_copper(const CpGeomMesh *mesh, Side at)
{
    const int32_t next = mesh->triangles[at.triangle].next[at.side];
    return (bool)(next >= 0 && mesh->triangles[next].part > 0);
}

/* A way across this side of the triangle also goes between the copper at one other side and the
 * corner opposite to it, so this distance is a limit too. Keep the shorter line. */
static CpGeomSide narrower(const CpMeasure *m, const CpGeomMesh *mesh, Side at, CpGeomSide best)
{
    const Side others[2] = {{at.triangle, cp_geom_after(at.side)},
                            {at.triangle, cp_geom_before(at.side)}};
    const bool copper[2] = {is_copper(mesh, others[0]), is_copper(mesh, others[1])};
    if (copper[0] == copper[1] || (m->ring.state[at.triangle] & (unsigned)SOURCE) != 0U) {
        return best;
    }
    const Side edge = copper[0] ? others[0] : others[1];
    const CpGeomTriangle *triangle = &mesh->triangles[at.triangle];
    const CpBoardPoint corner = mesh->vertices[triangle->vertex[cp_geom_before(edge.side)]].at;
    const CpGeomSide line = {corner, cp_geom_nearest(line_of(mesh, edge), corner)};
    return cp_geom_square(line) < cp_geom_square(best) ? line : best;
}

/* The shortest line that closes the way across the side. */
static CpGeomSide gap_at(const CpMeasure *m, const CpGeomMesh *mesh, Side at)
{
    const Side other = {mesh->triangles[at.triangle].next[at.side], side_to(mesh, at)};
    return narrower(m, mesh, other, narrower(m, mesh, at, line_of(mesh, at)));
}

/* How much more can go across the side in this direction. */
static int32_t room_at(CpMeasure *m, const CpGeomMesh *mesh, Side at)
{
    int32_t *room = &m->ring.room[at.triangle][at.side];
    if (*room < 0) {
        const double width = fmin(cp_geom_span(gap_at(m, mesh, at)), (double)LENGTH_MAX);
        /* With 1 more, the smaller number of gaps is better if the width is the same. */
        *room = (int32_t)width + 1;
        m->ring.room[mesh->triangles[at.triangle].next[at.side]][side_to(mesh, at)] = *room;
    }
    return *room;
}

static void find_starts(CpMeasure *m, Search *search)
{
    search->count = 0U;
    for (uint32_t i = 0U; i < search->mesh->triangle_count; ++i) {
        const unsigned state = m->ring.state[i];
        m->ring.from[i] = -1;
        for (int32_t side = 0; side < 3; ++side) {
            m->ring.room[i][side] = -1;
        }
        if ((state & ((unsigned)SOURCE | (unsigned)OUT)) == (unsigned)SOURCE) {
            m->ring.state[i] = (uint8_t)(state | (unsigned)SEEN);
            push(m, search, (int32_t)i);
        }
    }
    search->starts = search->count;
}

/* Forget the last search, but not the starts. */
static void start_again(CpMeasure *m, Search *search)
{
    for (uint32_t i = search->starts; i < search->count; ++i) {
        uint8_t *state = &m->ring.state[m->ring.queue[i]];
        *state = (uint8_t)(*state & ~(unsigned)SEEN);
    }
    search->count = search->starts;
}

/* Go across each side with room. Return the triangle outside, or -1. A side that the input
 * crosses has a start on both sides, so no way needs it. */
static int32_t step_ways(CpMeasure *m, Search *search, int32_t triangle)
{
    for (int32_t side = 0; side < 3; ++side) {
        const Side at = {triangle, side};
        const int32_t next = beyond(search->mesh, at);
        if (next < 0 || (m->ring.state[next] & (unsigned)SEEN) != 0U
            || room_at(m, search->mesh, at) <= 0) {
            continue;
        }
        m->ring.state[next] = (uint8_t)(m->ring.state[next] | (unsigned)SEEN);
        m->ring.from[next] = side_to(search->mesh, at);
        push(m, search, next);
        if ((m->ring.state[next] & (unsigned)OUT) != 0U) {
            return next;
        }
    }
    return -1;
}

/* The side that the search used to come into this triangle. */
static Side side_before(const CpMeasure *m, const CpGeomMesh *mesh, int32_t triangle)
{
    const Side back = {triangle, m->ring.from[triangle]};
    const Side at = {mesh->triangles[triangle].next[back.side], side_to(mesh, back)};
    return at;
}

/* Fill the way from a start to the triangle end. Each step goes back to a triangle that the
 * search found earlier. */
static void fill_way(CpMeasure *m, const Search *search, int32_t end)
{
    int32_t room = INT32_MAX;
    int32_t triangle = end;
    for (uint32_t i = 0U; i < search->count && m->ring.from[triangle] >= 0; ++i) {
        const Side at = side_before(m, search->mesh, triangle);
        const int32_t next = room_at(m, search->mesh, at);
        room = next < room ? next : room;
        triangle = at.triangle;
    }
    triangle = end;
    for (uint32_t i = 0U; i < search->count && m->ring.from[triangle] >= 0; ++i) {
        const Side at = side_before(m, search->mesh, triangle);
        m->ring.room[at.triangle][at.side] -= room;
        m->ring.room[triangle][m->ring.from[triangle]] += room;
        triangle = at.triangle;
    }
}

/* Find one more way from the input to the outside, and fill it. */
static bool add_way(CpMeasure *m, Search *search)
{
    int32_t end = -1;
    start_again(m, search);
    for (uint32_t i = 0U; end < 0 && i < search->count; ++i) {
        end = step_ways(m, search, m->ring.queue[i]);
    }
    if (end >= 0) {
        fill_way(m, search, end);
    }
    return (bool)(end >= 0);
}

/* Return false if there are too many ways. */
static bool fill_ways(CpMeasure *m, Search *search)
{
    bool more = true;
    find_starts(m, search);
    for (uint32_t i = 0U; more && i < (uint32_t)WAYS_MAX; ++i) {
        more = add_way(m, search);
    }
    return (bool)!more;
}

/* ---- The gaps ---------------------------------------------------------------------------- */

/* The angle between the two ends of the side, as the input sees it. */
static double view_of(CpBoardPoint from, CpGeomSide line)
{
    const double ax = (double)line.from.x - (double)from.x;
    const double ay = (double)line.from.y - (double)from.y;
    const double bx = (double)line.to.x - (double)from.x;
    const double by = (double)line.to.y - (double)from.y;
    return fabs(atan2(ax * by - ay * bx, ax * bx + ay * by));
}

/* The middle of all lines of the input. The order of its pieces has no effect, and also not the angle of the
 * board. A corner of the input can be very near to a gap, and then a small gap fills a large part of the view. */
static CpBoardPoint middle_of_input(const CpMeasure *m)
{
    double sums[3] = {0.0, 0.0, 0.0};
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        const CpGeomShape *shape = &m->shapes.shapes[i];
        for (uint32_t k = 0U; k < shape->count; ++k) {
            const uint32_t last = shape->filled ? 0U : k;
            const CpGeomSide line = {shape->points[k], shape->points[k + 1U < shape->count ? k + 1U : last]};
            const double weight = cp_geom_span(line) + 2.0 * (double)shape->radius / (double)shape->count;
            sums[0] += weight * ((double)line.from.x + (double)line.to.x) / 2.0;
            sums[1] += weight * ((double)line.from.y + (double)line.to.y) / 2.0;
            sums[2] += weight;
        }
    }
    if (!(sums[2] > 0.0)) {
        return m->shapes.shapes[0].points[0];
    }
    const CpBoardPoint middle = {(int32_t)lround(sums[0] / sums[2]), (int32_t)lround(sums[1] / sums[2])};
    return middle;
}

typedef struct {
    CpBoardPoint places[GAPS_MAX];
    uint32_t count;
    double view; /* The sum of their angles. */
} Gaps;

/* The sides that stopped the last search. */
static void read_gaps(const CpMeasure *m, const Search *search, Gaps *gaps)
{
    const CpBoardPoint from = middle_of_input(m);
    for (uint32_t i = 0U; i < 3U * search->mesh->triangle_count; ++i) {
        const Side at = {(int32_t)(i / 3U), (int32_t)(i % 3U)};
        const int32_t next = beyond(search->mesh, at);
        if (search->mesh->triangles[at.triangle].part > 0 || next < 0
            || (m->ring.state[at.triangle] & (unsigned)SEEN) == 0U
            || (m->ring.state[next] & (unsigned)SEEN) != 0U) {
            continue;
        }
        const CpGeomSide line = gap_at(m, search->mesh, at);
        gaps->view += view_of(from, line);
        if (gaps->count < (uint32_t)GAPS_MAX) {
            gaps->places[gaps->count] = cp_geom_at(line, 0.5);
        }
        gaps->count++;
    }
}

/* What the check found on one layer. */
typedef struct {
    CpBoardLayer layer;
    CpBoardRef input;
    uint32_t gaps;
    bool open; /* Copper of the input has no ring. */
} Found;

static void say_found(CpMeasure *m, CpCriticalRing ring, const Found *found)
{
    if (found->gaps > 0U) {
        cp_measure_say(m, "The guard ring of ");
        cp_measure_say_net(m, ring.guard);
        cp_measure_say(m, " has ");
        cp_measure_say_count(m, found->gaps, "gap");
        cp_measure_say(m, " on ");
        cp_measure_say_layer(m, found->layer);
        cp_measure_say(m, ".");
    }
    if (found->open) {
        /* A ring with gaps is better than no ring, so this passes with no limit. */
        m->answer->value.incomplete = true;
        const CpMeasurePlace place = {m->shapes.shapes[0].points[0], found->layer, found->input,
                                      {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
        cp_measure_say_net(m, ring.input);
        cp_measure_say(m, " has no guard ring of ");
        cp_measure_say_net(m, ring.guard);
        cp_measure_say(m, " on ");
        cp_measure_say_layer(m, found->layer);
        cp_measure_say(m, ".");
    }
}

/* Count the gaps with the mesh of the guard net. */
static bool count_gaps(CpMeasure *m, const CpGeomMesh *mesh, Found *found)
{
    static const double half = 3.14159265358979;
    Gaps gaps = {.count = 0U};
    Search search = {mesh, 0U, 0U, false};
    if (mesh->triangle_count > (uint32_t)CP_MEASURE_RING_TRIANGLES
        || !mark_triangles(m, &search)) {
        cp_measure_give_up(m, "The copper of the guard net has too many corners.");
        return false;
    }
    if (search.touches) {
        cp_measure_incomplete(m, "Copper of the guard net touches the input.");
        return false;
    }
    found->open = spread_outside(m, &search);
    const bool good = fill_ways(m, &search);
    read_gaps(m, &search, &gaps);
    if (!good || gaps.count > (uint32_t)GAPS_MAX) {
        cp_measure_incomplete(m, "The ring has more gaps than the check counts.");
        return false;
    }
    /* Some pads far away on all sides are no ring. */
    const bool ring = (bool)(gaps.count < 2U || gaps.view <= half);
    found->open = (bool)(found->open || !ring);
    found->gaps = ring ? gaps.count : 0U;
    for (uint32_t i = 0U; i < found->gaps; ++i) {
        const CpMeasurePlace place = {gaps.places[i], found->layer, found->input,
                                      {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
    }
    return true;
}

/* ---- The layers ---------------------------------------------------------------------------- */

/* Copy the copper of the input on this layer to CpMeasure.shapes. */
static bool read_input(CpMeasure *m, const CpBoardNet *record, Found *found)
{
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        if (!cp_piece_shapes(m, ref, found->layer, &m->shapes)) {
            return false;
        }
        if (found->input.kind == CP_BOARD_KIND_NONE && m->shapes.shape_count > 0U) {
            found->input = ref;
        }
    }
    return true;
}

/* Look at one layer with copper of the input. Return false if it was not measured. */
static bool look_at_layer(CpMeasure *m, CpCriticalRing ring, Found *found)
{
    const CpGeomMesh *mesh = cp_measure_mesh(m, ring.guard, found->layer);
    if (mesh == NULL || mesh->unfilled > 0U || mesh->hatched > 0U) {
        return false;
    }
    if (mesh->piece_count == 0U) {
        found->open = true;
        return true;
    }
    return count_gaps(m, mesh, found);
}

size_t cp_critical_ring_gaps(CpMeasure *m, CpCriticalRing ring)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Found found = {.layer = (CpBoardLayer)i, .input = {CP_BOARD_KIND_NONE, 0U}};
        const bool read = read_input(m, &m->index->nets[ring.input], &found);
        if (read && m->shapes.shape_count == 0U) {
            continue;
        }
        if (!read || !look_at_layer(m, ring, &found)) {
            cp_measure_skipped(m, 1U);
            continue;
        }
        cp_measure_examined(m, 1U);
        say_found(m, ring, &found);
        count += (size_t)found.gaps + (found.open ? 1U : 0U);
    }
    return count;
}
