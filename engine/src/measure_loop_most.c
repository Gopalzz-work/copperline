#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The upper bound of the inductance of one loop.
 *
 * The upper bound is the energy of one possible current. A plane of one of the two nets is a
 * mirror for it. The outermost mirrors on both sides of the board divide the loop: the part
 * above the first one, the part below the last one, and vias between them. The energy is
 * calculated with both mirrors, with only one of them, and without a mirror. Each result is an
 * upper bound, so the smallest one counts. Each result includes what the openings of its mirrors
 * add, also those between two mirrors. */

enum {
    MIDDLE_VIAS = 16
};

static const double NM = 1e-6;
static const double UNIT = 0.2; /* The magnetic constant divided by 2 pi, in nH for each mm. */
/* The errors of the model, from the comparison in docs/layout-measurements.md: for pieces
 * above a plane, and for vias between two planes. measure_loop_slot.c has that for openings. */
static const double CORE_MORE = 1.05;
static const double MIDDLE_MORE = 1.15;
/* In mm: a shorter line has no opening, the clearance hole of a via, and the error of a corner. */
static const double SHORT_LINE = 0.05;
static const double OWN_HOLE = 1.0;
static const double TOUCH = 0.005;

/* ---- Pieces above a mirror ----------------------------------------------------------------- */

/* The part of the board on one side of a mirror. down is true for the layers below it. */
typedef struct {
    uint32_t mirror;
    bool down;
} Region;

static bool is_in(const Region *region, uint32_t layer)
{
    return region->down ? (bool)(layer > region->mirror) : (bool)(layer < region->mirror);
}

/* The distance from the copper of a layer to the mirror in mm. */
static double height_of(const CpMeasure *m, const Region *region, uint32_t layer)
{
    return is_in(region, layer)
        ? fmax(1e-3, (double)cp_measure_stack_between(&m->stack, layer, region->mirror) * NM)
        : 0.0;
}

static double thickness_of(const CpMeasure *m, uint32_t layer)
{
    return (double)m->stack.copper[layer] * NM;
}

static CpLoopWire flat_wire(const CpMeasure *m, const CpLoopPiece *piece, double z)
{
    const CpLoopWire wire = {{piece->from[0], piece->from[1], z},
                             {piece->to[0], piece->to[1], z},
                             (piece->width + thickness_of(m, piece->first)) / 4.0, 0.0};
    return wire;
}

/* The wires of one region. ways[i] is the way of wire i. There is space for all pieces of the
 * three ways. */
typedef struct {
    uint32_t count;
    uint8_t ways[CP_LOOP_WIRES];
} Wires;

static void add_wire(CpMeasureLoop *loop, Wires *wires, const CpLoopWire *wire, uint32_t way)
{
    if (wires->count < (uint32_t)CP_LOOP_WIRES) {
        loop->wires[wires->count] = *wire;
        wires->ways[wires->count] = (uint8_t)way;
        wires->count++;
    }
}

/* Add the part of a piece that is in the region. */
static void add_in_region(CpMeasure *m, Wires *wires, const Region *region,
                          const CpLoopPiece *piece, uint32_t way)
{
    const double first = height_of(m, region, piece->first);
    const double last = height_of(m, region, piece->last);
    if (piece->width > 0.0 && first > 0.0) {
        const CpLoopStrip strip = {piece->width, thickness_of(m, piece->first), first};
        CpLoopWire wire = flat_wire(m, piece, first);
        wire.strip = cp_loop_strip(&strip);
        add_wire(&m->loop, wires, &wire, way);
    } else if (piece->width <= 0.0 && fabs(first - last) > 0.0) {
        const CpLoopWire wire = {{piece->from[0], piece->from[1], first},
                                 {piece->from[0], piece->from[1], last}, piece->radius, 0.0};
        add_wire(&m->loop, wires, &wire, way);
    }
}

static void add_free(CpMeasure *m, Wires *wires, const CpLoopPiece *piece, uint32_t way)
{
    const double first = (double)cp_measure_stack_middle(&m->stack, piece->first) * NM;
    const double last = (double)cp_measure_stack_middle(&m->stack, piece->last) * NM;
    const CpLoopWire via = {{piece->from[0], piece->from[1], first},
                            {piece->from[0], piece->from[1], last}, piece->radius, 0.0};
    const CpLoopWire wire = piece->width > 0.0 ? flat_wire(m, piece, first) : via;
    add_wire(&m->loop, wires, &wire, way);
}

/* Add the pieces of one way in the region, or all of them if region is NULL. */
static void add_way(CpMeasure *m, Wires *wires, const Region *region, const CpLoopWay *way,
                    uint32_t place)
{
    for (uint32_t i = 0U; i < way->count; ++i) {
        if (region != NULL) {
            add_in_region(m, wires, region, &way->pieces[i], place);
        } else {
            add_free(m, wires, &way->pieces[i], place);
        }
    }
}

/* Add the energy of the loop on one side of a mirror, or of all of it if region is NULL. */
static void add_region(CpMeasure *m, const CpMeasureLoopSum *sum, const Region *region,
                       double shares[3])
{
    Wires wires = {.count = 0U};
    for (uint32_t i = 0U; i < 3U; ++i) {
        add_way(m, &wires, region, sum->ways[i], i);
    }
    (void)cp_loop_energy(m->loop.wires, wires.count, (bool)(region != NULL), m->loop.rows);
    for (uint32_t i = 0U; i < wires.count; ++i) {
        shares[wires.ways[i]] += CORE_MORE * m->loop.rows[i];
    }
}

/* ---- Openings of a mirror --------------------------------------------------------------- */

/* Calculate the values more of a way for one mirror. */
static bool read_way(CpMeasure *m, CpLoopWay *way, uint32_t mirror, int place)
{
    const CpLoopSide side = (m->loop.planes[CP_LOOP_GROUND] & (1U << mirror)) != 0U
        ? CP_LOOP_GROUND : CP_LOOP_SUPPLY;
    const CpGeomMesh *mesh = cp_measure_loop_mesh(cp_measure_loop_net(m, side), mirror);
    CpMeasureLoopMirror state = {mesh, 0.0, 0.0, -1.0, 0};
    if (mesh == NULL) {
        return false;
    }
    way->mirrors[place] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < way->count; ++i) {
        CpLoopPiece *piece = &way->pieces[i];
        const Region region = {mirror, (bool)(piece->first > mirror)};
        state.height = height_of(m, &region, piece->first);
        piece->more[place] = 0.0;
        if (piece->width > 0.0 && state.height > 0.0
            && !cp_measure_loop_more(m, &state, piece, &piece->more[place])) {
            return false;
        }
    }
    way->mirrors[place] = mirror;
    way->copper[place] = state.copper;
    return true;
}

/* Add what the openings of a mirror add on one side of it. All ways must be above one piece of the
 * mirror. */
static bool add_more(CpMeasure *m, const CpMeasureLoopSum *sum, const Region *region, int place,
                     double shares[3])
{
    int32_t copper = 0;
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (sum->ways[i]->mirrors[place] != region->mirror
            && !read_way(m, sum->ways[i], region->mirror, place)) {
            return false;
        }
        const int32_t own = sum->ways[i]->copper[place];
        if (own > 0 && copper > 0 && own != copper) {
            return false;
        }
        copper = own > 0 ? own : copper;
        for (uint32_t k = 0U; k < sum->ways[i]->count; ++k) {
            const CpLoopPiece *piece = &sum->ways[i]->pieces[k];
            shares[i] += piece->width > 0.0 && is_in(region, piece->first)
                ? piece->more[place] : 0.0;
        }
    }
    return true;
}

/* ---- Vias between two mirrors ------------------------------------------------------------- */

/* The current of the vias that go through the space between two planes. way is their way. */
typedef struct {
    double at[MIDDLE_VIAS][2];
    double radius[MIDDLE_VIAS];
    double current[MIDDLE_VIAS];
    uint32_t way[MIDDLE_VIAS];
    uint32_t count;
} Vias;

/* Add the vias of a way that go through the space between two planes. */
static bool add_vias(Vias *vias, const CpLoopWay *way, const uint32_t planes[2], uint32_t place)
{
    for (uint32_t i = 0U; i < way->count; ++i) {
        const CpLoopPiece *piece = &way->pieces[i];
        const bool down = (bool)(piece->first < piece->last);
        const uint32_t top = down ? piece->first : piece->last;
        const uint32_t end = down ? piece->last : piece->first;
        if (piece->width > 0.0 || top > planes[0] || end < planes[1]) {
            continue;
        }
        if (vias->count >= (uint32_t)MIDDLE_VIAS) {
            return false;
        }
        vias->at[vias->count][0] = piece->from[0];
        vias->at[vias->count][1] = piece->from[1];
        vias->radius[vias->count] = piece->radius;
        vias->current[vias->count] = down ? 1.0 : -1.0;
        vias->way[vias->count] = place;
        vias->count++;
    }
    return true;
}

/* The line between two vias in mm. Return false if it is too short for a current. The clearance hole
 * of a via itself is no opening, so the line starts behind it. */
static bool shorten(const CpMeasure *m, const CpGeomMesh *mesh, CpLoopPiece *line)
{
    CpGeomOpening list[CP_LOOP_OPENINGS] = {{.part = 0}};
    CpGeomCover cover = {.openings = list, .capacity = (uint32_t)CP_LOOP_OPENINGS};
    const CpBoardPoint ends[2] = {
        cp_measure_loop_point(&m->loop, line->from[0], line->from[1]),
        cp_measure_loop_point(&m->loop, line->to[0], line->to[1])};
    const double length = hypot(line->to[0] - line->from[0], line->to[1] - line->from[1]);
    if (length < SHORT_LINE || cp_geom_cover(mesh, ends, 2U, &cover) != CP_GEOM_OK
        || cover.count == 0U) {
        return (bool)(length >= SHORT_LINE);
    }
    const CpGeomOpening *last = &list[cover.count - 1U];
    const double own = (double)list[0].length * NM;
    const double other = (double)last->length * NM;
    const double x = (line->to[0] - line->from[0]) / length;
    const double y = (line->to[1] - line->from[1]) / length;
    const CpGeomSide start = {list[0].from, ends[0]};
    const CpGeomSide end = {last->to, ends[1]};
    if (cp_geom_span(start) * NM < TOUCH && own <= OWN_HOLE) {
        line->from[0] += x * own;
        line->from[1] += y * own;
    }
    if (cp_geom_span(end) * NM < TOUCH && other <= OWN_HOLE) {
        line->to[0] -= x * other;
        line->to[1] -= y * other;
    }
    return (bool)((line->to[0] - line->from[0]) * x + (line->to[1] - line->from[1]) * y
                  >= SHORT_LINE);
}

/* The current between two vias goes through both planes. What the openings of one plane add is that
 * for a line above the plane at the distance of the other plane. In the planes, the current is wider
 * than below a line, so the part of it that goes around an opening is smaller. */
static bool add_between(CpMeasure *m, const uint32_t planes[2], const CpLoopPiece *pair,
                        double *more)
{
    const double high = (double)cp_measure_stack_between(&m->stack, planes[0], planes[1]) * NM;
    for (int i = 0; i < 2; ++i) {
        const CpLoopSide side = (m->loop.planes[CP_LOOP_GROUND] & (1U << planes[i])) != 0U
            ? CP_LOOP_GROUND : CP_LOOP_SUPPLY;
        const CpGeomMesh *mesh = cp_measure_loop_mesh(cp_measure_loop_net(m, side), planes[i]);
        CpMeasureLoopMirror state = {mesh, high, 0.0, -1.0, 0};
        CpLoopPiece line = *pair;
        double next = 0.0;
        if (mesh == NULL) {
            return false;
        }
        if (shorten(m, mesh, &line) && !cp_measure_loop_more(m, &state, &line, &next)) {
            return false;
        }
        *more += next;
    }
    return true;
}

/* Add what the openings of the two planes add for each pair of vias with opposite currents. */
static bool add_pairs(CpMeasure *m, const Vias *vias, const uint32_t planes[2], double shares[3])
{
    for (uint32_t i = 0U; i < vias->count * vias->count; ++i) {
        const uint32_t one = i / vias->count;
        const uint32_t two = i % vias->count;
        if (one >= two || vias->current[one] * vias->current[two] > 0.0) {
            continue;
        }
        const CpLoopPiece pair = {.from = {vias->at[one][0], vias->at[one][1]},
                                  .to = {vias->at[two][0], vias->at[two][1]},
                                  .width = 2.0 * fmin(vias->radius[one], vias->radius[two]),
                                  .first = planes[0], .last = planes[0]};
        double more = 0.0;
        if (!add_between(m, planes, &pair, &more)) {
            return false;
        }
        shares[vias->way[one]] += more / 2.0;
        shares[vias->way[two]] += more / 2.0;
    }
    return true;
}

/* Two planes with the distance high, and vias with the distance far: the field between the
 * planes is that of lines, so each pair has UNIT * high * log(far). The current of all vias
 * together is 0. */
static bool add_middle(CpMeasure *m, const CpMeasureLoopSum *sum, const uint32_t planes[2],
                       double shares[3])
{
    const double high = (double)cp_measure_stack_between(&m->stack, planes[0], planes[1]) * NM;
    double total = 0.0;
    Vias vias = {.count = 0U};
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (!add_vias(&vias, sum->ways[i], planes, i)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < vias.count; ++i) {
        total += vias.current[i];
        for (uint32_t k = 0U; k < vias.count; ++k) {
            const double far = i == k ? vias.radius[i]
                : fmax(vias.radius[i], hypot(vias.at[i][0] - vias.at[k][0],
                                             vias.at[i][1] - vias.at[k][1]));
            shares[vias.way[i]] -= MIDDLE_MORE * UNIT * high * vias.current[i]
                * vias.current[k] * log(far);
        }
    }
    return (bool)(fabs(total) < 0.5 && add_pairs(m, &vias, planes, shares));
}

/* ---- The upper bound ----------------------------------------------------------------------- */

/* The layers with a plane of one of the nets that can be a mirror for this loop. The parts are
 * not on it, and the other net has no current on it. */
static uint32_t find_mirrors(const CpMeasure *m, const CpMeasureLoopSum *sum)
{
    uint32_t mirrors = m->loop.planes[CP_LOOP_SUPPLY] | m->loop.planes[CP_LOOP_GROUND];
    for (uint32_t i = 0U; i < 3U; ++i) {
        const CpLoopWay *way = sum->ways[i];
        const uint32_t own = i == (uint32_t)CP_LOOP_PARTS
            ? 0U : m->loop.planes[i];
        for (uint32_t k = 0U; k < sum->ways[i]->count; ++k) {
            const uint32_t layer = 1U << way->pieces[k].first;
            mirrors &= way->pieces[k].width > 0.0 && (own & layer) == 0U ? ~layer : UINT32_MAX;
        }
    }
    return mirrors;
}

/* A calculation with the mirrors from the first to the last one. Both can be the same. places has
 * where each way keeps the values for them, so that the next calculation can use them again. */
typedef struct {
    uint32_t mirrors;
    uint32_t first;
    uint32_t last;
    int places[2];
} Mode;

/* The layer is between the first and the last mirror, and is no mirror. */
static bool is_between(const Mode *mode, uint32_t layer)
{
    return (bool)(layer > mode->first && layer < mode->last
                  && (mode->mirrors & (1U << layer)) == 0U);
}

/* Between the first and the last mirror there are only vias that go from mirror to mirror. */
static bool only_vias(const CpMeasureLoopSum *sum, const Mode *mode)
{
    bool good = true;
    for (uint32_t i = 0U; i < 3U; ++i) {
        for (uint32_t k = 0U; k < sum->ways[i]->count; ++k) {
            const CpLoopPiece *piece = &sum->ways[i]->pieces[k];
            good = (bool)(good && !is_between(mode, piece->first)
                          && !is_between(mode, piece->last));
        }
    }
    return good;
}

/* The energy with these mirrors, if it is valid. */
static bool with_mirrors(CpMeasure *m, const CpMeasureLoopSum *sum, const Mode *mode,
                         double shares[3])
{
    const Region above = {mode->first, false};
    const Region below = {mode->last, true};
    uint32_t planes[2] = {mode->first, mode->first};
    if (!only_vias(sum, mode)) {
        return false;
    }
    add_region(m, sum, &above, shares);
    add_region(m, sum, &below, shares);
    if (!add_more(m, sum, &above, mode->places[0], shares)
        || !add_more(m, sum, &below, mode->places[1], shares)) {
        return false;
    }
    for (uint32_t i = mode->first + 1U; i <= mode->last; ++i) {
        if ((mode->mirrors & (1U << i)) == 0U) {
            continue;
        }
        planes[1] = i;
        if (!add_middle(m, sum, planes, shares)) {
            return false;
        }
        planes[0] = i;
    }
    return true;
}

static void keep_smaller(CpMeasureLoopSum *sum, const double shares[3])
{
    const double most = shares[0] + shares[1] + shares[2];
    if (most < sum->most) {
        sum->most = most;
        for (int i = 0; i < 3; ++i) {
            sum->shares[i] = shares[i];
        }
    }
}

bool cp_measure_loop_most(CpMeasure *m, CpMeasureLoopSum *sum)
{
    const uint32_t mirrors = find_mirrors(m, sum);
    uint32_t first = 0U;
    uint32_t last = (uint32_t)CP_GEOM_MAX_LAYERS - 1U;
    double free[3] = {0.0, 0.0, 0.0};
    sum->most = INFINITY;
    add_region(m, sum, NULL, free);
    keep_smaller(sum, free);
    while (mirrors != 0U && (mirrors & (1U << first)) == 0U) {
        first++;
    }
    while (mirrors != 0U && (mirrors & (1U << last)) == 0U) {
        last--;
    }
    const Mode modes[3] = {{mirrors, first, last, {0, first == last ? 0 : 1}},
                           {mirrors, first, first, {0, 0}}, {mirrors, last, last, {1, 1}}};
    for (uint32_t i = 0U; mirrors != 0U && i < (first == last ? 1U : 3U); ++i) {
        double shares[3] = {0.0, 0.0, 0.0};
        if (with_mirrors(m, sum, &modes[i], shares)) {
            keep_smaller(sum, shares);
        }
    }
    return (bool)(!m->answer->value.incomplete);
}
