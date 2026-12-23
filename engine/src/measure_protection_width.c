#include "measure_protection.h"
#include "geom_math.h"

/* The narrowest copper of the way of a surge: from the connector through the protection part to
 * the ground plane. */

enum {
    /* A ring around a pad that is a little larger than a usual thermal relief. */
    RING = 600000,
    RING_PORTS = 128
};

/* One part of the way: from pads.from to the pad pads.to, or to ground for CP_BOARD_NONE. */
typedef struct {
    CpMeasureNarrow copper;
    CpProtectHop pads;
} Narrow;

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* ---- One part of the way ------------------------------------------------------------- */

/* Put the exits of the pads into CpMeasure.ports[side]. */
static bool read_exits(CpMeasure *m, const CpProtectPads *pads, uint32_t side, uint32_t *count)
{
    CpGeomNet *net = cp_measure_net(m, m->index->pads[pads->pads[0]].net);
    *count = 0U;
    for (uint32_t i = 0U; net != NULL && i < pads->count; ++i) {
        uint32_t more = 0U;
        const CpGeomStatus status = cp_geom_board_exits(
            m->index, pad_ref(pads->pads[i]), net->layers, &m->others, m->ports[side] + *count,
            (uint32_t)CP_GEOM_MAX_PORTS - *count, &more);
        if (status != CP_GEOM_OK) {
            cp_measure_geom_failed(m, status);
            return false;
        }
        *count += more;
    }
    return (bool)(net != NULL);
}

/* The narrowest place between CpMeasure.ports[0] and ports[1]. */
static void find_narrow(CpMeasure *m, uint32_t net, const uint32_t counts[2], Narrow *narrow)
{
    if (!cp_measure_narrow(m, net, (CpBoardLayer)CP_BOARD_NO_LAYER, counts, &narrow->copper)) {
        narrow->copper.found = false;
    }
    if (narrow->copper.object.kind == CP_BOARD_KIND_NONE) {
        narrow->copper.object = pad_ref(narrow->pads.from);
    }
}

/* ---- The way to ground --------------------------------------------------------------- */

static int64_t square(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return cp_geom_square(side);
}

/* Add a position to CpMeasure.ports[1]. When the list is full, the farthest one goes out. The
 * first ones are those of the ring and stay. */
static void add_port(CpMeasure *m, CpBoardPoint pad, uint32_t first, CpGeomPort port,
                     uint32_t *count)
{
    uint32_t place = *count;
    if (*count >= (uint32_t)CP_GEOM_MAX_PORTS) {
        int64_t most = square(pad, port.at);
        for (uint32_t i = first; i < *count; ++i) {
            const int64_t next = square(pad, m->ports[1][i].at);
            place = next > most ? i : place;
            most = next > most ? next : most;
        }
    } else {
        *count += 1U;
    }
    if (place < (uint32_t)CP_GEOM_MAX_PORTS) {
        m->ports[1][place] = port;
    }
}

/* A pad on the ground plane itself: positions around it. */
static bool add_ring(CpMeasure *m, const CpMeasureGround *ground, uint32_t pad, uint32_t *count)
{
    const CpBoardPad *record = &m->index->pads[pad];
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        CpGeomRing ring = {m->ports[1] + *count, (uint32_t)RING_PORTS, 0U, (int32_t)RING};
        if ((ground->planes & (1U << i)) == 0U || !cp_board_layer_has(record->layers, layer)
            || *count + (uint32_t)RING_PORTS > (uint32_t)CP_GEOM_MAX_PORTS / 2U
            || !cp_measure_on_main_area(m, record->net, record->position, layer)) {
            continue;
        }
        const CpGeomStatus status = cp_geom_board_ring(m->index, pad_ref(pad), layer,
                                                       &ground->net->layers[i], &m->others,
                                                       &ring);
        if (status != CP_GEOM_OK) {
            cp_measure_geom_failed(m, status);
            return false;
        }
        *count += ring.count;
    }
    return true;
}

/* The vias and holes that reach a ground plane. */
static void add_vias(CpMeasure *m, const CpMeasureGround *ground, uint32_t pad, uint32_t *count)
{
    const CpBoardPoint at = m->index->pads[pad].position;
    const uint32_t first = *count;
    const uint32_t layers = ground->net->layer_count;
    for (uint32_t i = 0U; i < ground->net->link_count * layers; ++i) {
        const uint32_t link = i / layers;
        const CpGeomPort port = {ground->net->links[link].at, i % layers, 0};
        if ((ground->reach[link] & (1U << port.layer)) != 0U) {
            add_port(m, at, first, port, count);
        }
    }
}

/* The ways to all vias that reach a ground plane count together: the widest one is the
 * result. */
static Narrow ground_way(CpMeasure *m, const CpProtectPins *pins, const CpProtectPads *pads)
{
    Narrow narrow = {.copper = {.found = false}, .pads = {pads->pads[0], CP_BOARD_NONE}};
    CpMeasureGround ground;
    uint32_t counts[2] = {0U, 0U};
    if (!cp_measure_ground_vias(m, pins->ground, &ground)) {
        return narrow;
    }
    for (uint32_t i = 0U; i < pads->count; ++i) {
        if (!add_ring(m, &ground, pads->pads[i], &counts[1])) {
            return narrow;
        }
    }
    add_vias(m, &ground, pads->pads[0], &counts[1]);
    if (read_exits(m, pads, 0U, &counts[0])) {
        find_narrow(m, pins->ground, counts, &narrow);
    }
    return narrow;
}

/* ---- The rule ------------------------------------------------------------------------ */

/* The narrowest place of all parts. least and most are the limits of its true width. */
typedef struct {
    Narrow worst;
    int64_t least;
    int64_t most;
} Narrowest;

static void compare(CpMeasure *m, const Narrow *narrow, Narrowest *all)
{
    if (!narrow->copper.found) {
        cp_measure_incomplete(m, "No complete copper connects ");
        cp_measure_say_object(m, pad_ref(narrow->pads.from));
        cp_measure_say(m, " with ");
        if (narrow->pads.to != CP_BOARD_NONE) {
            cp_measure_say_object(m, pad_ref(narrow->pads.to));
        } else {
            cp_measure_say(m, "a ground plane");
        }
        cp_measure_say(m, ".");
        return;
    }
    const bool first = (bool)!all->worst.copper.found;
    const int64_t least = narrow->copper.width - narrow->copper.error;
    const int64_t most = narrow->copper.width + narrow->copper.error;
    all->least = first || least < all->least ? least : all->least;
    all->most = first || most < all->most ? most : all->most;
    if (first || narrow->copper.width < all->worst.copper.width) {
        all->worst = *narrow;
    }
}

/* All nets between one pin of the connector and the protection part. */
static bool line_ways(CpMeasure *m, const CpProtectPins *pins, uint32_t pin, Narrowest *all)
{
    CpProtectRoute route;
    cp_protect_route(m, pins, pin, &route);
    for (uint32_t i = 0U; i < route.hop_count; ++i) {
        const CpProtectPads groups[2] = {{{route.hops[i].from}, 1U}, {{route.hops[i].to}, 1U}};
        Narrow narrow = {.copper = {.found = false}, .pads = route.hops[i]};
        uint32_t counts[2] = {0U, 0U};
        if (read_exits(m, &groups[0], 0U, &counts[0])
            && read_exits(m, &groups[1], 1U, &counts[1])) {
            find_narrow(m, m->index->pads[route.hops[i].from].net, counts, &narrow);
        }
        compare(m, &narrow, all);
    }
    return route.found;
}

static void read_ground_pads(const CpMeasure *m, const CpProtectPins *pins, CpProtectPads *pads)
{
    CpMeasureStep step = {0U, 0U};
    uint32_t pad = 0U;
    pads->count = 0U;
    if (!cp_protect_pad_next(m, pins, &step, &pad)) {
        return;
    }
    const CpBoardFootprint *part = &m->index->footprints[m->index->pads[pad].footprint];
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        if (m->index->pads[part->first_pad + i].net == pins->ground
            && pads->count < (uint32_t)CP_PROTECT_PADS) {
            pads->pads[pads->count] = part->first_pad + i;
            pads->count++;
        }
    }
}

static void say_narrow(CpMeasure *m, const Narrow *narrow)
{
    cp_measure_say(m, "The copper from ");
    cp_measure_say_object(m, pad_ref(narrow->pads.from));
    cp_measure_say(m, " to ");
    if (narrow->pads.to != CP_BOARD_NONE) {
        cp_measure_say_object(m, pad_ref(narrow->pads.to));
    } else {
        cp_measure_say(m, "the ground plane");
    }
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, narrow->copper.width);
    cp_measure_say(m, narrow->copper.hole
        ? " wide in the hole of a via, which is its narrowest place."
        : " wide at its narrowest place.");
}

void cp_protect_trace_width(CpMeasure *m)
{
    CpProtectPins pins;
    CpProtectPads pads;
    Narrowest all = {.worst = {.copper = {.found = false}}};
    if (!cp_protect_pins(m, &pins)) {
        return;
    }
    for (uint32_t i = 0U; i < pins.count; ++i) {
        if (!line_ways(m, &pins, pins.pads[i], &all)) {
            cp_measure_incomplete(m, "");
            cp_measure_say_object(m, pad_ref(pins.pads[i]));
            cp_measure_say(m, " has no complete way to the protection part.");
        }
        cp_measure_examined(m, 1U);
    }
    read_ground_pads(m, &pins, &pads);
    if (pads.count > 0U) {
        const Narrow narrow = ground_way(m, &pins, &pads);
        compare(m, &narrow, &all);
    } else {
        cp_measure_incomplete(m, "The protection part has no pad on a ground net.");
    }
    if (all.worst.copper.found) {
        const CpMeasureNarrow *worst = &all.worst.copper;
        const CpMeasurePlace place = {worst->at.at, (CpBoardLayer)worst->at.layer, worst->object,
                                      pad_ref(all.worst.pads.from)};
        const int64_t low = worst->width - all.least;
        const int64_t high = all.most - worst->width;
        const CpMeasureRange range = {worst->width, worst->width, low > high ? low : high};
        cp_measure_value(m, range);
        cp_measure_place(m, &place);
        say_narrow(m, &all.worst);
    }
}
