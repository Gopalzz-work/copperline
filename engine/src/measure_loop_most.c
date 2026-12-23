#include "measure_work.h"
#include <math.h>

/* The upper bound of the inductance of one loop.
 *
 * The upper bound is the energy of one possible current. A plane of one of the two nets is a
 * mirror for it. The outermost mirrors on both sides of the board divide the loop: the part
 * above the first one, the part below the last one, and vias between them. The energy is
 * calculated with both mirrors, with only one of them, and without a mirror. Each result is an
 * upper bound, so the smallest one counts. */

enum {
    MIDDLE_VIAS = 16
};

static const double NM = 1e-6;
static const double UNIT = 0.2; /* The magnetic constant divided by 2 pi, in nH for each mm. */
/* The errors of the model, from the comparison in docs/layout-measurements.md: for pieces
 * above a plane, for vias between two planes, and for openings. */
static const double CORE_MORE = 1.05;
static const double MIDDLE_MORE = 1.15;
static const double SLOT_MORE = 1.3;
static const double SLOT_STEP = 0.25;
static const double SLOT_END = 1.5;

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

/* What the openings of a mirror add at one place, for each mm. half is half of the width of
 * the largest opening. */
typedef struct {
    double more;
    double half;
} Slots;

/* Return false if the plane is not there. */
static bool read_slots(CpMeasure *m, const CpGeomMesh *mesh, const CpLoopPlace *place,
                       double height, Slots *slots)
{
    const double far = 4.0 * CP_LOOP_REACH_MM;
    CpMeasureLoopCut cut;
    const Slots none = {0.0, 0.0};
    *slots = none;
    if (!cp_measure_loop_cut(m, mesh, place, &cut)) {
        return false;
    }
    for (uint32_t i = 0U; i < cut.count; ++i) {
        const bool left = (bool)(cut.from[i] > CP_LOOP_REACH_MM - 1e-3);
        const bool right = (bool)(cut.to[i] < 1e-3 - CP_LOOP_REACH_MM);
        /* An opening that goes to the end of the line is possibly longer. If it goes to both
         * ends, the current cannot go below the way at all. */
        const CpLoopSlot slot = {right ? -far : cut.to[i], left ? far : cut.from[i], height};
        if (left && right) {
            return false;
        }
        slots->more += cp_loop_slot(&slot);
        slots->half = fmax(slots->half, (slot.right - slot.left) / 2.0);
    }
    return true;
}

/* Calculate the value more of one piece for one mirror. The current in the plane also goes
 * around both ends of an opening, and this is similar to a longer opening. last has the
 * opening at the end of the piece before. */
static bool read_more(CpMeasure *m, const CpGeomMesh *mesh, CpLoopPiece *piece, double height,
                      Slots *last, double *more)
{
    const double x = piece->to[0] - piece->from[0];
    const double y = piece->to[1] - piece->from[1];
    const double length = hypot(x, y);
    const int count = (int)fmin(200.0, ceil(length / SLOT_STEP));
    double sum = 0.0;
    for (int i = 0; i < count; ++i) {
        const double part = ((double)i + 0.5) / (double)count;
        const CpLoopPlace place = {.at = {piece->from[0] + part * x, piece->from[1] + part * y},
                                   .along = {x / length, y / length}};
        Slots slots;
        if (!read_slots(m, mesh, &place, height, &slots)) {
            return false;
        }
        const double change = last->half >= 0.0 ? fabs(slots.more - last->more) : 0.0;
        sum += slots.more * length / (double)count
            + 0.6 * change * fmin(SLOT_END, fmax(slots.half, last->half));
        *last = slots;
    }
    *more = SLOT_MORE * sum;
    return true;
}

/* Calculate the values more of a way for one mirror. */
static bool read_way(CpMeasure *m, CpLoopWay *way, uint32_t mirror, int place)
{
    const CpLoopSide side = (m->loop.planes[CP_LOOP_GROUND] & (1U << mirror)) != 0U
        ? CP_LOOP_GROUND : CP_LOOP_SUPPLY;
    const CpGeomMesh *mesh = cp_measure_loop_mesh(cp_measure_loop_net(m, side), mirror);
    Slots last = {0.0, -1.0};
    if (mesh == NULL) {
        return false;
    }
    way->mirrors[place] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < way->count; ++i) {
        CpLoopPiece *piece = &way->pieces[i];
        const Region region = {mirror, (bool)(piece->first > mirror)};
        const double height = height_of(m, &region, piece->first);
        piece->more[place] = 0.0;
        if (piece->width > 0.0 && height > 0.0
            && !read_more(m, mesh, piece, height, &last, &piece->more[place])) {
            return false;
        }
    }
    way->mirrors[place] = mirror;
    return true;
}

/* Add what the openings of a mirror add on one side of it. */
static bool add_more(CpMeasure *m, const CpMeasureLoopSum *sum, const Region *region, int place,
                     double shares[3])
{
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (sum->ways[i]->mirrors[place] != region->mirror
            && !read_way(m, sum->ways[i], region->mirror, place)) {
            return false;
        }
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

/* Two planes with the distance high, and vias with the distance far: the field between the
 * planes is that of lines, so each pair has UNIT * high * log(far). The current of all vias
 * together is 0. */
static bool add_middle(const CpMeasure *m, const CpMeasureLoopSum *sum, const uint32_t planes[2],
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
    return (bool)(fabs(total) < 0.5);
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

/* A calculation with the mirrors from the first to the last one. Both can be the same. */
typedef struct {
    uint32_t mirrors;
    uint32_t first;
    uint32_t last;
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
    if (!add_more(m, sum, &above, 0, shares)
        || !add_more(m, sum, &below, mode->first == mode->last ? 0 : 1, shares)) {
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
    const Mode modes[3] = {{mirrors, first, last}, {mirrors, first, first},
                           {mirrors, last, last}};
    for (uint32_t i = 0U; mirrors != 0U && i < (first == last ? 1U : 3U); ++i) {
        double shares[3] = {0.0, 0.0, 0.0};
        if (with_mirrors(m, sum, &modes[i], shares)) {
            keep_smaller(sum, shares);
        }
    }
    return (bool)(!m->answer->value.incomplete);
}
