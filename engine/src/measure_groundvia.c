#include "measure_return.h"
#include <math.h>

/* CP_OBL_RETURN_MISSING_GROUND_VIA and CP_OBL_RETURN_GROUND_VIA_DISTANCE.
 *
 * For each layer change of measure_hop.c, compare each area that is the reference before it
 * with each area that is the reference after it. If they are different, a ground via must be
 * on both. The same functions count new vias, so that a fix gives its exact result. */

enum {
    NEW_VIAS = CP_MEASURE_EDITS,
    PAIR_CELLS = CP_MEASURE_NEAR * CP_MEASURE_NEAR
};

/* The ground nets, and vias that are not on the board yet. */
typedef struct {
    CpMeasureNetList nets;
    uint32_t count;
    CpMeasureEdit added[NEW_VIAS];
    uint32_t added_net[NEW_VIAS];
} Grounds;

/* Two areas that the return current must connect. */
typedef struct {
    CpMeasureSpot from;
    CpMeasureSpot to;
} Link;

/* The nearest via for one link. distance is -1 without one. */
typedef struct {
    int64_t distance;
    int64_t error;
    CpBoardRef ref;
} Nearest;

/* ---- The areas to connect ------------------------------------------------------------------ */

static bool same_area(const CpMeasureSpot *one, const CpMeasureSpot *two)
{
    return (bool)(one->net == two->net && one->layer == two->layer && one->piece == two->piece);
}

/* Step through the links of a layer change. Start with *at = 0. */
static bool link_next(const CpMeasure *m, const CpMeasureHop *hop, uint32_t *at, Link *link)
{
    const uint32_t layers = m->index->copper_count;
    const uint32_t end = layers * layers * (uint32_t)PAIR_CELLS;
    while (*at < end) {
        const uint32_t cell = *at % (uint32_t)PAIR_CELLS;
        const uint32_t one = *at / (uint32_t)PAIR_CELLS / layers;
        const uint32_t two = *at / (uint32_t)PAIR_CELLS % layers;
        (*at)++;
        if (one >= two || (hop->layers & (1U << one)) == 0U || (hop->layers & (1U << two)) == 0U) {
            continue;
        }
        link->from = hop->spots[one][cell / (uint32_t)CP_MEASURE_NEAR];
        link->to = hop->spots[two][cell % (uint32_t)CP_MEASURE_NEAR];
        if (link->from.net != CP_BOARD_NONE && link->to.net != CP_BOARD_NONE
            && !same_area(&link->from, &link->to)) {
            return true;
        }
    }
    return false;
}

/* ---- The nearest ground via ------------------------------------------------------------------ */

static bool is_on(const CpGeomNet *net, const CpMeasureSpot *spot, CpBoardPoint at)
{
    int32_t part = 0;
    return (bool)(cp_geom_part_at(&net->layers[spot->layer], at, &part) == CP_GEOM_OK && part > 0
                  && (uint32_t)part == spot->piece);
}

/* The via or plated hole is on both areas, and it is a ground via. */
static bool connects(const CpMeasureGround *ground, uint32_t number, const Link *link)
{
    const CpGeomLink *hole = &ground->net->links[number];
    const uint32_t layers = (1U << link->from.layer) | (1U << link->to.layer);
    return (bool)(ground->reach[number] != 0U && (hole->layers & layers) == layers
                  && is_on(ground->net, &link->from, hole->at)
                  && is_on(ground->net, &link->to, hole->at));
}

/* One link that needs a via of the loaded ground net. */
typedef struct {
    const Grounds *grounds;
    const CpMeasureGround *ground;
    const CpMeasureHop *hop;
    uint32_t net;
    Link link;
} Search;

static void look_at_vias(CpMeasure *m, const Search *search, Nearest *nearest)
{
    const CpMeasureGround *ground = search->ground;
    for (uint32_t i = 0U; i < ground->net->link_count; ++i) {
        CpBoardFacts facts;
        CpMeasureGap gap = {.found = false};
        /* The box gives a distance that is never too large. The exact one is slow. */
        if (!cp_board_facts(m->index, ground->refs[i], &facts)
            || (nearest->distance >= 0
                && cp_measure_box_gap(facts.box, search->hop->box) > (double)nearest->distance)
            || !connects(ground, i, &search->link)
            || !cp_measure_gap(m, search->hop->ref, ground->refs[i], &gap) || !gap.found
            || (nearest->distance >= 0 && gap.distance > nearest->distance)) {
            continue;
        }
        const int64_t error = cp_measure_gap_error(m, &gap);
        const bool equal = (bool)(gap.distance == nearest->distance);
        nearest->error = equal && nearest->error > error ? nearest->error : error;
        nearest->distance = gap.distance;
        nearest->ref = ground->refs[i];
    }
}

/* A new via is a ground via if one of the areas that it connects is the main area, or counts
 * together with it. */
static bool is_ground_via(CpMeasure *m, const Search *search, CpBoardPoint at)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->copper_count; ++i) {
        found = (bool)((search->ground->planes & (1U << i)) != 0U
                       && cp_measure_on_main_area(m, search->net, at, (CpBoardLayer)i));
    }
    return found;
}

/* The vias of the fix. They go through all layers. */
static void look_at_added(CpMeasure *m, const Search *search, Nearest *nearest)
{
    const CpGeomNet *net = search->ground->net;
    for (uint32_t i = 0U; i < search->grounds->count; ++i) {
        const CpMeasureEdit *via = &search->grounds->added[i];
        CpGeomShape shape = {&via->at, 1U, via->width / 2, false};
        const CpGeomShapes list = {.shapes = &shape, .shape_count = 1U};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        bool found = false;
        cp_geom_shapes_clear(&m->shapes);
        if (search->grounds->added_net[i] == search->net
            && is_on(net, &search->link.from, via->at) && is_on(net, &search->link.to, via->at)
            && is_ground_via(m, search, via->at)
            && cp_measure_all_shapes(m, search->hop->ref, &m->shapes)
            && cp_measure_list_gap(m, &m->shapes, &list, &gap, &found) && found
            && (nearest->distance < 0 || gap.distance < nearest->distance)) {
            nearest->distance = gap.distance;
        }
    }
}

/* ---- All layer changes -------------------------------------------------------------- */

static bool is_ground(const Grounds *grounds, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; i < grounds->nets.count; ++i) {
        found = (bool)(found || grounds->nets.nets[i] == net);
    }
    return found;
}

/* A via connects only areas of its own net. */
static bool is_possible(const Grounds *grounds, const Link *link)
{
    return (bool)(link->from.net == link->to.net && is_ground(grounds, link->from.net));
}

/* Keep the worst link: one without a via, or else the farthest one. */
static void keep_link(CpMeasureHop *hop, const Link *link, const Nearest *nearest)
{
    if (hop->missing) {
        return;
    }
    if (nearest->distance >= 0 && nearest->distance <= hop->distance) {
        /* The farthest one can also be this one, if its error is larger. */
        const int64_t error = nearest->distance + nearest->error - hop->distance;
        hop->error = error > hop->error ? error : hop->error;
        return;
    }
    const int64_t before = hop->distance < 0 ? 0 : hop->distance + hop->error - nearest->distance;
    hop->missing = (bool)(nearest->distance < 0);
    hop->distance = nearest->distance;
    hop->error = !hop->missing && before > nearest->error ? before : nearest->error;
    hop->ground = nearest->ref;
    hop->from = link->from;
    hop->to = link->to;
}

/* Start again. Only the links that no ground via can connect have a result. */
static void start_hop(const CpMeasure *m, const Grounds *grounds, CpMeasureHop *hop)
{
    const Nearest none = {-1, 0, {CP_BOARD_KIND_NONE, 0U}};
    uint32_t at = 0U;
    Link link;
    hop->changes = false;
    hop->missing = false;
    hop->distance = -1;
    hop->ground = none.ref;
    while (link_next(m, hop, &at, &link)) {
        hop->changes = true;
        if (!is_possible(grounds, &link)) {
            keep_link(hop, &link, &none);
        }
    }
}

/* Find the nearest via of the ground net of the search for each link of this net. */
static void search_hop(CpMeasure *m, Search *search, CpMeasureHop *hop)
{
    uint32_t at = 0U;
    search->hop = hop;
    while (!hop->missing && link_next(m, hop, &at, &search->link)) {
        Nearest nearest = {-1, 0, {CP_BOARD_KIND_NONE, 0U}};
        if (search->link.from.net == search->net) {
            look_at_vias(m, search, &nearest);
            look_at_added(m, search, &nearest);
            keep_link(hop, &search->link, &nearest);
        }
    }
}

/* A layer change has the plane of this net as a reference, and the copper of the net is
 * necessary. */
static bool is_wanted(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->hops.count; ++i) {
        const CpMeasureHop *hop = &m->hops.list[i];
        for (uint32_t k = 0U; !hop->missing && k < m->index->copper_count; ++k) {
            found = (bool)(found || hop->spots[k][0].net == net || hop->spots[k][1].net == net);
        }
    }
    return found;
}

/* Give each layer change its result. Return false if the copper could not be read. */
static bool judge_hops(CpMeasure *m, const Grounds *grounds)
{
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        start_hop(m, grounds, &m->hops.list[i]);
    }
    for (uint32_t i = 0U; i < grounds->nets.count; ++i) {
        CpMeasureGround ground;
        Search search = {.grounds = grounds, .ground = &ground, .net = grounds->nets.nets[i]};
        if (!is_wanted(m, search.net)) {
            continue;
        }
        if (!cp_measure_ground_vias(m, search.net, &ground)) {
            return false;
        }
        for (uint32_t k = 0U; k < m->hops.count; ++k) {
            search_hop(m, &search, &m->hops.list[k]);
        }
    }
    return true;
}

static bool read_all(CpMeasure *m, Grounds *grounds, CpMeasureTraces *traces)
{
    grounds->count = 0U;
    cp_measure_grounds(m, &grounds->nets);
    return (bool)(cp_measure_traces(m, traces) && cp_measure_read_hops(m, traces)
                  && judge_hops(m, grounds));
}

/* The tracks and vias of the traces, and the pads that change the layer. */
static size_t count_items(const CpMeasure *m, const CpMeasureTraces *traces)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < traces->count; ++i) {
        const CpBoardNet *net = &m->index->nets[traces->list[i].net];
        count += (size_t)net->track_count + net->via_count;
    }
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        count += m->hops.list[i].ref.kind == CP_BOARD_KIND_PAD ? 1U : 0U;
    }
    return count;
}

/* ---- The answer --------------------------------------------------------------------- */

static void say_spot(CpMeasure *m, const CpMeasureSpot *spot)
{
    cp_measure_say_net(m, spot->net);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, (CpBoardLayer)spot->layer);
}

/* "At a via of CLK, the reference changes from GND on In1.Cu to GND on In2.Cu" */
static void say_hop(CpMeasure *m, const CpMeasureHop *hop)
{
    const bool apart = (bool)(hop->from.net == hop->to.net && hop->from.layer == hop->to.layer);
    cp_measure_say(m, "At ");
    cp_measure_say_object(m, hop->ref);
    cp_measure_say(m, ", the reference changes from ");
    say_spot(m, &hop->from);
    cp_measure_say(m, apart ? " to another area of " : " to ");
    say_spot(m, &hop->to);
}

static void place_hop(CpMeasure *m, const CpMeasureHop *hop)
{
    const CpMeasurePlace place = {hop->at, (CpBoardLayer)CP_BOARD_NO_LAYER, hop->ref, hop->ground};
    cp_measure_place(m, &place);
}

/* The layer changes at which one side of the trace has no plane. */
static void say_open(CpMeasure *m)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        const CpMeasureHop *hop = &m->hops.list[i];
        bool open = false;
        for (uint32_t k = 0U; !hop->unclear && k < m->index->copper_count; ++k) {
            open = (bool)(open || ((hop->layers & (1U << k)) != 0U
                                   && hop->spots[k][0].net == CP_BOARD_NONE
                                   && hop->spots[k][1].net == CP_BOARD_NONE));
        }
        count += open ? 1U : 0U;
    }
    if (count > 0U) {
        cp_measure_say(m, "At ");
        cp_measure_say_count(m, count, "layer change");
        cp_measure_say(m, ", one side of the trace has no plane. See return.plane_crossings.");
    }
}

/* Put the layer changes without a via into the places, and return their number. */
static size_t place_missing(CpMeasure *m)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        const CpMeasureHop *hop = &m->hops.list[i];
        if (!hop->missing) {
            continue;
        }
        if (count == 0U) {
            say_hop(m, hop);
            cp_measure_say(m, hop->from.net == hop->to.net
                ? ", and no ground via connects these two areas."
                : ". A ground via cannot connect two nets.");
        }
        place_hop(m, hop);
        count++;
    }
    if (count > 1U) {
        cp_measure_say_count(m, count, "layer change");
        cp_measure_say(m, " have no ground via.");
    }
    return count;
}

void cp_measure_missing_vias(CpMeasure *m)
{
    Grounds grounds;
    CpMeasureTraces traces;
    if (!read_all(m, &grounds, &traces)) {
        return;
    }
    cp_measure_examined(m, count_items(m, &traces));
    cp_measure_count(m, place_missing(m));
    say_open(m);
}

/* The layer change that is farthest from its ground via, or NULL. */
static const CpMeasureHop *farthest_hop(const CpMeasure *m)
{
    const CpMeasureHop *worst = NULL;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        const CpMeasureHop *hop = &m->hops.list[i];
        const bool worse = (bool)(hop->changes
            && (worst == NULL || (hop->missing && !worst->missing)
                || (!worst->missing && hop->distance > worst->distance)));
        worst = worse ? hop : worst;
    }
    return worst;
}

/* A layer change with a smaller distance and a larger error can be the farthest one too. */
static int64_t error_of(const CpMeasure *m, const CpMeasureHop *worst)
{
    int64_t error = worst->error;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        const CpMeasureHop *hop = &m->hops.list[i];
        const int64_t other = hop->distance + hop->error - worst->distance;
        error = hop->changes && !hop->missing && other > error ? other : error;
    }
    return error;
}

void cp_measure_via_distance(CpMeasure *m)
{
    Grounds grounds;
    CpMeasureTraces traces;
    if (!read_all(m, &grounds, &traces)) {
        return;
    }
    const CpMeasureHop *worst = farthest_hop(m);
    cp_measure_examined(m, count_items(m, &traces));
    if (worst == NULL) {
        cp_measure_none_found(m, "The trace has no layer change to another reference plane.");
    } else if (worst->missing) {
        cp_measure_absent(m, "");
        (void)place_missing(m);
    } else {
        const CpMeasureRange range = {worst->distance, worst->distance, error_of(m, worst)};
        cp_measure_value(m, range);
        say_hop(m, worst);
        cp_measure_say(m, ". The nearest ground via that connects them is ");
        cp_measure_say_mm(m, worst->distance);
        cp_measure_say(m, " away.");
        place_hop(m, worst);
    }
    say_open(m);
}

/* ---- The fix ------------------------------------------------------------------------ */

/* Add a ground via at the nearest free place beside a layer change. */
static bool add_via(CpMeasure *m, Grounds *grounds, const CpMeasureHop *hop)
{
    CpMeasureEdit *edit = &grounds->added[grounds->count];
    const CpMeasureNewVias others = {grounds->added, grounds->count};
    if (grounds->count >= (uint32_t)NEW_VIAS || hop->from.net != hop->to.net
        || !is_ground(grounds, hop->from.net)
        || !cp_measure_free_via(m, hop, &others, edit)) {
        return false;
    }
    grounds->added_net[grounds->count] = hop->from.net;
    grounds->count++;
    return true;
}

static size_t count_missing(const CpMeasure *m)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        count += m->hops.list[i].missing ? 1U : 0U;
    }
    return count;
}

/* The layer change that the next via must help: one without a via, or else one that is too
 * far away. A net cannot connect to another one, so skip these. */
static const CpMeasureHop *next_hop(const CpMeasure *m, const Grounds *grounds, int64_t most)
{
    const CpMeasureHop *worst = NULL;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        const CpMeasureHop *hop = &m->hops.list[i];
        const Link link = {hop->from, hop->to};
        if (!hop->changes || !is_possible(grounds, &link)
            || (!hop->missing && hop->distance <= most)) {
            continue;
        }
        const bool worse = (bool)(worst == NULL || (hop->missing && !worst->missing)
                                  || (!worst->missing && hop->distance > worst->distance));
        worst = worse ? hop : worst;
    }
    return worst;
}

/* Add vias until nothing is worse than most. */
static bool add_vias(CpMeasure *m, Grounds *grounds, int64_t most)
{
    for (uint32_t i = 0U; i < (uint32_t)NEW_VIAS; ++i) {
        const CpMeasureHop *hop = next_hop(m, grounds, most);
        if (hop == NULL) {
            break;
        }
        if (!add_via(m, grounds, hop) || !judge_hops(m, grounds)) {
            return false;
        }
    }
    return (bool)(grounds->count > 0U);
}

static void write_vias(CpMeasure *m, const Grounds *grounds, int64_t predicted)
{
    for (uint32_t i = 0U; i < grounds->count; ++i) {
        m->fix.edits[i] = grounds->added[i];
    }
    m->fix.count = grounds->count;
    m->fix.predicted = predicted;
}

void cp_measure_fix_missing_vias(CpMeasure *m)
{
    enum { ONE = 1000000 };
    Grounds grounds;
    CpMeasureTraces traces;
    if (!read_all(m, &grounds, &traces)) {
        return;
    }
    const size_t before = count_missing(m);
    if (add_vias(m, &grounds, INT64_MAX) && count_missing(m) < before) {
        write_vias(m, &grounds, (int64_t)count_missing(m) * ONE);
    }
}

void cp_measure_fix_via_distance(CpMeasure *m, const CpOblLimit *limit)
{
    Grounds grounds;
    CpMeasureTraces traces;
    if (!limit->has_max || !read_all(m, &grounds, &traces)
        || !add_vias(m, &grounds, limit->max)) {
        return;
    }
    /* Only offer it if the rule then passes. */
    const CpMeasureHop *worst = farthest_hop(m);
    if (worst != NULL && !worst->missing && worst->distance <= limit->max) {
        write_vias(m, &grounds, worst->distance);
    }
}
