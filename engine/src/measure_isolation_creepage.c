#include "measure_isolation_way.h"

/* The smallest distance along the surface: only the two outer faces have one. */

enum {
    CORNER_ERROR = 1,   /* The rounding of each point of the way. */
    ROUND_ERROR = 5000, /* A way around curves, with an error of 1 um in the position of each. */
    CORNERS = 2,
    PIECE = 200000
};

static CpMeasureGap gap_of(const CpIsoWay *way)
{
    const CpBoardLayer none = (CpBoardLayer)CP_BOARD_NO_LAYER;
    const CpMeasureGap gap = {true, cp_geom_round(way->length), way->ends[0], way->ends[1],
                              way->layers[0] == way->layers[1] ? way->layers[0] : none,
                              way->refs[0], way->refs[1], false,
                              cp_geom_round(way->length) - (int64_t)CP_GEOM_ROUND_ERROR_NM};
    return gap;
}

/* The thickness of the board between its two outer copper layers, or 0 if it is not known: some
 * insulation has then no thickness. */
static int64_t thickness_of(const CpMeasure *m)
{
    const uint32_t count = m->index->copper_count;
    bool known = (bool)(count > 1U);
    for (uint32_t i = 0U; i < m->stack.sheet_count; ++i) {
        known = (bool)(known && m->stack.sheets[i].thickness > 0);
    }
    return known ? cp_measure_stack_between(&m->stack, 0U, count - 1U) : 0;
}

/* The two sides have copper on different faces, but the length between the faces is not known. */
static bool is_thickness_missing(CpMeasure *m)
{
    const uint32_t faces[2] = {1U, 1U << (m->index->copper_count - 1U)};
    bool opposite = false;
    for (unsigned i = 0U; faces[0] != faces[1] && !opposite && i < 2U; ++i) {
        CpBoardBox box = {{0, 0}, {0, 0}};
        opposite = (bool)(cp_iso_box(m, faces[i], &box, (unsigned)CP_ISO_FIRST)
                          && cp_iso_box(m, faces[1U - i], &box, (unsigned)CP_ISO_SECOND));
    }
    return (bool)(opposite && thickness_of(m) <= 0);
}

/* Compare the ways on each face. */
static bool search_faces(CpMeasure *m, CpIsoSurface *surface)
{
    bool good = true;
    surface->thickness = 0.0;
    for (unsigned i = 0U; good && i < 2U; ++i) {
        const uint32_t face = i == 0U ? 1U : 1U << (m->index->copper_count - 1U);
        surface->layers[0] = face;
        surface->layers[1] = face;
        good = (bool)((i > 0U && face == 1U) || cp_iso_search_way(m, surface));
    }
    return good;
}

/* Compare the ways from one face to the other one. */
static bool search_over(CpMeasure *m, CpIsoSurface *surface)
{
    const uint32_t faces[2] = {1U, 1U << (m->index->copper_count - 1U)};
    bool good = true;
    surface->thickness = (double)thickness_of(m);
    for (unsigned i = 0U; good && surface->thickness > 0.0 && i < 2U; ++i) {
        surface->layers[0] = faces[i];
        surface->layers[1] = faces[1U - i];
        good = cp_iso_search_way(m, surface);
    }
    return good;
}

/* The second search over the walls finds also the ways over more than one wall. */
static bool search_all(CpMeasure *m, CpIsoSurface *surface)
{
    surface->divided = false;
    surface->over = false;
    if (!search_faces(m, surface) || !search_over(m, surface)) {
        return false;
    }
    if (!surface->over) {
        return true;
    }
    surface->divided = true;
    if (!cp_wall_divide(&m->walls, (int64_t)PIECE)) {
        cp_measure_give_up(m, "The edge of the board is too long.");
        return false;
    }
    return search_over(m, surface);
}

/* A slot in the edge can have places that are narrower than the groove width. The search does
 * not know how far the way can go along them. So search again as if the way crosses the slot
 * everywhere: the correct length is between the two. */
static bool search_partly(CpMeasure *m, CpIsoSurface *surface)
{
    bool partly = false;
    for (uint32_t i = 0U; i < m->walls.loop_count; ++i) {
        partly = (bool)(partly || m->walls.loops[i].partly);
    }
    if (!partly) {
        return true;
    }
    CpIsoSurface other = {.least = surface->least};
    m->walls.closed_partly = true;
    const bool good = search_all(m, &other);
    m->walls.closed_partly = false;
    surface->least = fmin(surface->least, other.least);
    return good;
}

/* ---- The answer ---------------------------------------------------------------------- */

/* The narrowest slot between the ends of the way. */
static int64_t narrowest(const CpMeasure *m, const CpIsoWay *way)
{
    int64_t width = way->opening;
    for (uint32_t i = 0U; i < m->walls.loop_count; ++i) {
        const CpMeasureWallLoop *loop = &m->walls.loops[i];
        if (loop->slot && loop->width < width && cp_measure_boxes_touch(loop->box, way->box)) {
            width = loop->width;
        }
    }
    return width;
}

static void say_way(CpMeasure *m, const CpIsoWay *way, const CpMeasureGap *gap)
{
    const int64_t width = narrowest(m, way);
    cp_measure_say_object(m, gap->one);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, gap->two);
    cp_measure_say(m, " are ");
    cp_measure_say_mm(m, gap->distance);
    cp_measure_say(m, " apart along the surface");
    cp_measure_say(m, way->bends ? ", around a corner" : "");
    cp_measure_say(m, way->across ? ", over the edge to the other face." : ".");
    cp_measure_say(m, " The smallest groove width of the project is ");
    cp_measure_say_mm(m, m->walls.groove);
    cp_measure_say(m, ".");
    if (width < INT64_MAX) {
        cp_measure_say(m, " The narrowest slot between them is ");
        cp_measure_say_mm(m, width);
        cp_measure_say(m, " wide.");
    }
}

/* Copper over the edge hides the place where a way starts. */
static bool is_over_edge(const CpMeasure *m, const CpGeomShape *shape, CpBoardBox box)
{
    bool over = false;
    for (uint32_t i = 0U; !over && i < m->walls.count; ++i) {
        const CpGeomSide side = cp_wall_side(&m->walls, i);
        const CpBoardPoint ends[2] = {side.from, side.to};
        const CpGeomShape wall = {ends, 2U, 0, false};
        CpGeomGap gap = {1, {0, 0}, {0, 0}};
        over = (bool)(cp_measure_boxes_touch(box, cp_measure_line_box(side))
                      && cp_geom_distance(shape, &wall, &gap) == CP_GEOM_OK
                      && gap.distance == 0);
    }
    return over;
}

/* The first shape of one side that goes over the edge, or the number of shapes. */
static uint32_t find_over_edge(const CpMeasure *m, const CpMeasureCounted *kept)
{
    uint32_t i = 0U;
    while (i < kept->list.shape_count && !is_over_edge(m, &kept->shapes[i], kept->boxes[i])) {
        i++;
    }
    return i;
}

/* Look at the copper that can have a shorter way than the best one. */
static void check_edge(CpMeasure *m, const CpIsoSurface *surface)
{
    const uint32_t faces = 1U | 1U << (m->index->copper_count - 1U);
    const CpIsoPair pair = {{faces, faces}, surface->way.found
                            ? cp_geom_round(surface->way.length) : INT64_MAX, false, true};
    if (!cp_iso_read_pair(m, &pair)) {
        return;
    }
    cp_measure_examined(m, (size_t)m->counted[0].list.shape_count
                               + m->counted[1].list.shape_count);
    for (unsigned i = 0U; i < 2U; ++i) {
        const CpMeasureCounted *kept = &m->counted[i];
        const uint32_t shape = find_over_edge(m, kept);
        if (shape < kept->list.shape_count) {
            cp_measure_say(m, " ");
            cp_measure_say_object(m, kept->refs[shape]);
            cp_measure_incomplete(m, " goes over the edge of the board or of a hole.");
            return;
        }
    }
}

static void answer(CpMeasure *m, const CpIsoSurface *surface)
{
    const CpIsoWay *way = &surface->way;
    const CpMeasureGap gap = gap_of(way);
    const double more = ceil(fmax(0.0, way->length - surface->least));
    const CpMeasureRange range = {
        gap.distance, gap.distance,
        cp_measure_gap_error(&gap) + (way->bends || way->across ? CORNERS * CORNER_ERROR : 0)
            + (way->round ? (int64_t)ROUND_ERROR : 0) + (int64_t)more};
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &gap);
    say_way(m, way, &gap);
    if (m->walls.groove <= 0 && way->opening < INT64_MAX) {
        cp_measure_incomplete(m, " The way goes around a slot, so the check needs this width.");
    }
}

void cp_iso_creepage(CpMeasure *m)
{
    CpIsoSurface surface = {.least = (double)INFINITY};
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    m->quiet = true; /* See cp_iso_check_known. */
    if (!cp_iso_read_sides(m) || !cp_wall_read(m, m->revision.groove)) {
        return;
    }
    if (!search_all(m, &surface) || !search_partly(m, &surface)) {
        return;
    }
    if (surface.way.found) {
        answer(m, &surface);
    } else {
        cp_measure_incomplete(m, "No way along the surface connects the two sides.");
    }
    if (is_thickness_missing(m)) {
        cp_measure_incomplete(m, " The thickness of the board is not known, so the check does not"
                                 " compare the ways over the edge.");
    }
    check_edge(m, &surface);
    if (surface.way.found) {
        const CpIsoResult result = {{surface.way.ends[0], surface.way.ends[1]}, surface.way.box,
                                    cp_geom_round(surface.way.length), true};
        cp_iso_check_known(m, &result);
    }
}
